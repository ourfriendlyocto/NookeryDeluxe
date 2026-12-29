/* pc_outdoor_ftr.c - Furniture that stands outside. See pc_outdoor_ftr.h. */
#include "pc_outdoor_ftr.h"

#include "ac_my_room.h"
#include "audio.h"
#include "audio_defs.h"
#include "m_collision_bg.h"
#include "m_common_data.h"
#include "m_controller.h"
#include "m_demo.h"
#include "m_event.h"
#include "m_field_info.h"
#include "m_island.h"
#include "m_land.h"
#include "m_lib.h"
#include "m_name_table.h"
#include "m_play.h"
#include "m_player.h"
#include "m_player_lib.h"
#include "m_police_box.h"
#include "m_room_type.h"
#include "m_skin_matrix.h"

#include "pc_platform.h"
#include "pc_shortcuts.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#ifdef _WIN32
#include <direct.h>
#endif

/* m_tag_ovl.c */
extern int mTG_outdoor_ftr_ground_ok(const xyz_t* pos_p);
extern int mTG_outdoor_ftr_wall_between(const xyz_t* from_p, const xyz_t* to_p);

#define TILE_NUM (FG_BLOCK_Z_NUM * FG_BLOCK_X_NUM * UT_TOTAL_NUM)
#define LAYER_NUM 2 /* ground, and on top of furniture (reserved: kept in the file, not used yet) */
#define FILE_LAYER_SWITCH 2 /* in the file only: what has been switched on or off */

typedef enum {
    SHOW_ALL,   /* normal play */
    HIDE_INTRO, /* the introduction is running: Nook walks a fixed route */
    HIDE_ACRE,  /* the introduction is over, the player has not left the acre yet */
    REVEALING,  /* pieces come back one at a time, out of sight */
} show_state;

/* What was placed on each tile. Only valid while the item grid still holds the same item. */
static mActor_name_t l_record[LAYER_NUM][TILE_NUM];
static u8 l_hidden[TILE_NUM];
static show_state l_show = SHOW_ALL;
static int l_intro_bx;
static int l_intro_bz;

/* The other tiles of larger pieces: the piece's own tile plus one. They are RSV_NO in the grid. */
static u16 l_part[TILE_NUM];
/* The piece in the world, plus one, while it is awake. See ac_my_room_outdoor.c_inc. */
static u8 l_actor[TILE_NUM];
/* Switched on, as saved. */
static u8 l_switch[TILE_NUM];
static int l_own_write;       /* this file is writing to the grid */
static int l_sliding_tile = -1; /* a piece being pushed or pulled blocks nobody until it has arrived */

typedef enum {
    HOLD_NONE,
    HOLD_WAIT,       /* hands on the piece */
    HOLD_READY_PUSH, /* leaning in, or out */
    HOLD_READY_PULL,
    HOLD_PUSH, /* the player has yet to start */
    HOLD_PULL,
    HOLD_SLIDE, /* both are on their way */
    HOLD_TURN_LEFT,
    HOLD_TURN_RIGHT,
    HOLD_RELEASE,
} hold_state;

static struct {
    hold_state state;
    int tile;      /* the piece */
    int dir;       /* where the player looks, aMR_DIRECT_* */
    f32 time;      /* since A went down */
    f32 ready;     /* how long the stick has been held */
    int tap;       /* nothing has happened yet, so letting go is a tap */
    int refused;   /* it did not move, wait for the stick to come back */
    int turned;    /* the same after turning */
    int started;   /* the player's own state has changed */
    f32 waiting;   /* for that */
    xyz_t pos;     /* where the player stands */
} l_hold;

#define HOLD_TAP_FRAMES 14.0f
#define HOLD_MOVE_FRAMES 16.0f

static const int l_dir_tile[4][2] = { { 0, -1 }, { -1, 0 }, { 0, 1 }, { 1, 0 } };

/* --- Tiles --- */

static const mActor_name_t* town_grid(void) {
    return Save_Get(fg[0][0]).items[0];
}

static int tile_index(const mActor_name_t* fg_p) {
    const mActor_name_t* grid = town_grid();

    if (fg_p == NULL || fg_p < grid || fg_p >= grid + TILE_NUM) {
        return -1;
    }
    return (int)(fg_p - grid);
}

/* The tile this many steps east and south, or -1 */
static int tile_offset(int tile, int dx, int dz) {
    int block = tile / UT_TOTAL_NUM;
    int unit = tile % UT_TOTAL_NUM;
    int x = block % FG_BLOCK_X_NUM * UT_X_NUM + unit % UT_X_NUM + dx;
    int z = block / FG_BLOCK_X_NUM * UT_Z_NUM + unit / UT_X_NUM + dz;

    if (x < 0 || z < 0 || x >= FG_BLOCK_X_NUM * UT_X_NUM || z >= FG_BLOCK_Z_NUM * UT_Z_NUM) {
        return -1;
    }
    return (z / UT_Z_NUM * FG_BLOCK_X_NUM + x / UT_X_NUM) * UT_TOTAL_NUM + z % UT_Z_NUM * UT_X_NUM + x % UT_X_NUM;
}

static int tile_index_at(const xyz_t* pos) {
    if (!mFI_CheckFieldData() || mFI_GET_TYPE(mFI_GetFieldId()) != mFI_TYPE(mFI_FIELDTYPE_FG)) {
        return -1;
    }
    return tile_index(mFI_GetUnitFG(*pos));
}

static void tile_center(int tile, xyz_t* pos) {
    int block = tile / UT_TOTAL_NUM;
    int unit = tile % UT_TOTAL_NUM;

    mFI_BkandUtNum2CenterWpos(pos, block % FG_BLOCK_X_NUM + 1, block / FG_BLOCK_X_NUM + 1, unit % UT_X_NUM,
                              unit / UT_X_NUM);
    pos->y = mCoBG_GetBgY_OnlyCenter_FromWpos2(*pos, 0.0f);
}

static int title_demo_running(void) {
    int demo = mEv_CheckTitleDemo();

    return demo != mEv_TITLEDEMO_NONE && demo != mEv_TITLEDEMO_STAFFROLL;
}

/* Things like shirts, fish and tools only turn into furniture when they are put down in a room. */
static mActor_name_t furniture_of(mActor_name_t item) {
    return ITEM_IS_FTR(item) ? item : mRmTp_Item1ItemNo2FtrItemNo_AtPlayerRoom(item, FALSE);
}

static int same_piece(mActor_name_t record, mActor_name_t grid) {
    if (record == grid) {
        return TRUE;
    }
    return ITEM_NAME_GET_TYPE(grid) == NAME_TYPE_ITEM1 && ITEM_IS_FTR(furniture_of(grid)) &&
           mRmTp_FtrItemNo2FtrIdx(furniture_of(grid)) == mRmTp_FtrItemNo2FtrIdx(record);
}

static int tile_is_placed(int tile) {
    return tile >= 0 && l_record[0][tile] != EMPTY_NO && same_piece(l_record[0][tile], town_grid()[tile]);
}

/* The tile of the piece that stands here, or -1 */
static int main_tile(int tile) {
    if (tile_is_placed(tile)) {
        return tile;
    }
    if (tile >= 0 && l_part[tile] != 0 && town_grid()[tile] == RSV_NO && tile_is_placed(l_part[tile] - 1)) {
        return l_part[tile] - 1;
    }
    return -1;
}

static int tile_is_hidden(int tile) {
    return l_show == HIDE_INTRO || l_show == HIDE_ACRE || (l_show == REVEALING && l_hidden[tile]);
}

static int actor_of(int tile) {
    return l_actor[tile] - 1;
}

int pc_outdoor_ftr_is_placed(const mActor_name_t* fg_p) {
    return tile_is_placed(tile_index(fg_p)) && !title_demo_running();
}

int pc_outdoor_ftr_is_hidden(const mActor_name_t* fg_p) {
    return pc_outdoor_ftr_is_placed(fg_p) && tile_is_hidden(tile_index(fg_p));
}

int pc_outdoor_ftr_is_solid(const mActor_name_t* fg_p) {
    int tile;

    if (fg_p == NULL || *fg_p == EMPTY_NO) {
        return FALSE;
    }
    tile = main_tile(tile_index(fg_p));
    return tile >= 0 && tile != l_sliding_tile && !tile_is_hidden(tile) && !title_demo_running();
}

f32 pc_outdoor_ftr_height(const mActor_name_t* fg_p) {
    int tile = main_tile(tile_index(fg_p));

    return tile >= 0 ? aMR_GetFurnitureHeight(l_record[0][tile]) : 0.0f;
}

const mActor_name_t* pc_outdoor_ftr_main_tile(const mActor_name_t* fg_p, xyz_t* center) {
    int tile = main_tile(tile_index(fg_p));

    if (tile < 0 || title_demo_running()) {
        return NULL;
    }
    tile_center(tile, center);
    return town_grid() + tile;
}

mActor_name_t pc_outdoor_ftr_npc_item(const mActor_name_t* fg_p) {
    /* Hidden pieces count too, so that nobody settles where one is about to return. */
    return pc_outdoor_ftr_is_placed(fg_p) ? RSV_NO : *fg_p;
}

static void write_grid(int tile, mActor_name_t item) {
    xyz_t pos;

    tile_center(tile, &pos);
    l_own_write = TRUE;
    mFI_SetFG_common(item, pos, TRUE);
    l_own_write = FALSE;
}

/* Gives back the other tiles of a piece that is leaving its place. */
static void release_parts(int tile) {
    int ofs[4][2];
    int count = aMR_OutdoorTiles(l_record[0][tile], ofs);
    int i;

    for (i = 1; i < count; i++) {
        int part = tile_offset(tile, ofs[i][0], ofs[i][1]);

        if (part >= 0 && l_part[part] == tile + 1) {
            l_part[part] = 0;
            if (town_grid()[part] == RSV_NO) {
                write_grid(part, EMPTY_NO);
            }
        }
    }
}

static void forget(int tile) {
    if (l_record[0][tile] != EMPTY_NO) {
        release_parts(tile);
    }
    if (l_actor[tile] != 0) {
        aMR_OutdoorRemove(actor_of(tile));
        l_actor[tile] = 0;
    }
    l_record[0][tile] = EMPTY_NO;
    l_hidden[tile] = FALSE;
    if (l_hold.tile == tile && l_hold.state != HOLD_NONE) {
        l_hold.state = HOLD_RELEASE;
    }
    if (l_sliding_tile == tile) {
        l_sliding_tile = -1;
    }
}

void pc_outdoor_ftr_on_fg_write(const mActor_name_t* fg_p) {
    int tile = tile_index(fg_p);

    if (tile < 0 || l_own_write) {
        return;
    }
    if (l_part[tile] != 0) {
        int main = l_part[tile] - 1;

        /* Something else has taken a part of the ground, so the piece can no longer stand here. */
        l_part[tile] = 0;
        forget(main);
    }
    forget(tile);
}

/* Puts a piece on tiles that are known to be free. */
static void occupy(int tile, mActor_name_t grid_item, mActor_name_t record) {
    int ofs[4][2];
    int count = aMR_OutdoorTiles(record, ofs);
    int i;

    write_grid(tile, grid_item);
    l_record[0][tile] = record;
    for (i = 1; i < count; i++) {
        int part = tile_offset(tile, ofs[i][0], ofs[i][1]);

        write_grid(part, RSV_NO);
        l_part[part] = (u16)(tile + 1);
    }
}

/* Reserves the other tiles again after the town has been loaded. */
static void reserve_parts(void) {
    mActor_name_t* grid = Save_Get(fg[0][0]).items[0];
    int tile;

    for (tile = 0; tile < TILE_NUM; tile++) {
        int ofs[4][2];
        int count;
        int fits = TRUE;
        int i;

        if (!tile_is_placed(tile)) {
            continue;
        }
        count = aMR_OutdoorTiles(l_record[0][tile], ofs);
        for (i = 1; i < count; i++) {
            int part = tile_offset(tile, ofs[i][0], ofs[i][1]);

            if (part < 0 || (grid[part] != EMPTY_NO && (grid[part] != RSV_NO || l_part[part] != tile + 1))) {
                fits = FALSE;
            }
        }
        if (!fits) {
            /* Another version of the game has put something there. The piece becomes a leaf. */
            for (i = 1; i < count; i++) {
                int part = tile_offset(tile, ofs[i][0], ofs[i][1]);

                if (part >= 0 && l_part[part] == tile + 1) {
                    l_part[part] = 0;
                    if (grid[part] == RSV_NO) {
                        grid[part] = EMPTY_NO;
                    }
                }
            }
            l_record[0][tile] = EMPTY_NO;
            continue;
        }
        for (i = 1; i < count; i++) {
            int part = tile_offset(tile, ofs[i][0], ofs[i][1]);

            grid[part] = RSV_NO;
            l_part[part] = (u16)(tile + 1);
        }
    }
}

int pc_outdoor_ftr_make_room(const mActor_name_t* fg_p) {
    mActor_name_t* grid = Save_Get(fg[0][0]).items[0];
    int tile = main_tile(tile_index(fg_p));
    mActor_name_t item;
    int i;

    if (tile < 0 || title_demo_running()) {
        return FALSE;
    }
    item = grid[tile];
    mPB_keep_item(ITEM_IS_FTR(item) ? mRmTp_FtrIdx2FtrItemNo(mRmTp_FtrItemNo2FtrIdx(item), mRmTp_DIRECT_SOUTH) : item);
    grid[tile] = EMPTY_NO;
    l_record[0][tile] = EMPTY_NO; /* the piece itself goes with the next update */
    l_hidden[tile] = FALSE;
    for (i = 0; i < TILE_NUM; i++) {
        if (l_part[i] == tile + 1) {
            l_part[i] = 0;
            if (grid[i] == RSV_NO) {
                grid[i] = EMPTY_NO;
            }
        }
    }
    if (l_hold.state != HOLD_NONE && l_hold.tile == tile) {
        l_hold.state = HOLD_RELEASE;
    }
    if (l_sliding_tile == tile) {
        l_sliding_tile = -1;
    }
    return TRUE;
}

static void write_parts(mActor_name_t from, mActor_name_t to) {
    mActor_name_t* grid = Save_Get(fg[0][0]).items[0];
    int tile;

    for (tile = 0; tile < TILE_NUM; tile++) {
        if (l_part[tile] != 0 && grid[tile] == from) {
            grid[tile] = to;
        }
    }
}

void pc_outdoor_ftr_grid_for_save_begin(void) {
    write_parts(RSV_NO, EMPTY_NO);
}

void pc_outdoor_ftr_grid_for_save_end(void) {
    write_parts(EMPTY_NO, RSV_NO);
}

/* --- Placing --- */

int pc_outdoor_ftr_can_edit(void) {
    return mFI_CheckFieldData() && mFI_GET_TYPE(mFI_GetFieldId()) == mFI_TYPE(mFI_FIELDTYPE_FG) &&
           Common_Get(player_no) < PLAYER_NUM && !mLd_PlayerManKindCheck() && !mFI_CheckInIsland() &&
           !mEv_CheckFirstIntro() && mEv_CheckTitleDemo() == mEv_TITLEDEMO_NONE;
}

int pc_outdoor_ftr_can_place_item(mActor_name_t item) {
    return ITEM_IS_FTR(furniture_of(item)) && aMR_IsOutdoorFurniture(furniture_of(item));
}

/* Buildings are ground that has been raised above its original height. */
static int building_on_tile(const xyz_t* pos) {
    const mCoBG_Collision_u* col = mFI_GetUnitCol(*pos);
    int ut_x;
    int ut_z;

    return col != NULL && mFI_Wpos2UtNum(&ut_x, &ut_z, *pos) &&
           (int)col->data.center > (int)mFI_UtNum2UtKeepH(ut_x, ut_z);
}

/* Doors open to the south. Keep two tiles in front of every building clear, and a little more around
 * the station and player houses, where characters walk set paths. */
static int in_front_of_building(const xyz_t* pos) {
    int dx;
    int dz;

    if (building_on_tile(pos)) {
        return TRUE;
    }

    for (dz = -5; dz <= 5; dz++) {
        for (dx = -5; dx <= 5; dx++) {
            xyz_t check = *pos;
            const mActor_name_t* fg_p;

            check.x += (f32)dx * mFI_UT_WORLDSIZE_X_F;
            check.z += (f32)dz * mFI_UT_WORLDSIZE_Z_F;
            if (abs(dx) <= 1 && (dz == -1 || dz == -2) && building_on_tile(&check)) {
                return TRUE;
            }

            fg_p = mFI_GetUnitFG(check);
            if (fg_p == NULL) {
                continue;
            }
            if (*fg_p == TRAIN_STATION) {
                return TRUE;
            }
            /* Player houses have their door on a front corner. */
            if (ITEM_IS_PLAYER_HOUSE(*fg_p) && abs(dx) <= 3 && dz >= -3 && dz <= 0) {
                return TRUE;
            }
        }
    }
    return FALSE;
}

int pc_outdoor_ftr_can_place_at(const xyz_t* pos) {
    const mCoBG_Collision_u* col = mFI_GetUnitCol(*pos);
    u32 attribute;

    if (tile_index_at(pos) < 0 || col == NULL) {
        return FALSE;
    }

    attribute = col->data.unit_attribute;
    if (attribute >= mCoBG_ATTRIBUTE_27 && attribute <= mCoBG_ATTRIBUTE_35) {
        return FALSE; /* bridges */
    }
    return !in_front_of_building(pos);
}

static int direction_towards(const xyz_t* from, const xyz_t* to) {
    /* Quarter turns, rounded: 0 south, 1 east, 2 north, 3 west, as aMR_angle_table. */
    u16 angle = (u16)search_position_angleY(from, to);

    return ((angle + 0x2000) >> 14) & 3;
}

static int l_pulling_to = -1; /* the player is about to leave this tile */

static int player_on_tile(const xyz_t* center) {
    ACTOR* actor = GET_PLAYER_ACTOR_ACTOR((GAME_PLAY*)gamePT);

    if (l_pulling_to >= 0 && tile_index_at(center) == l_pulling_to) {
        return FALSE;
    }
    return actor != NULL && fabsf(actor->world.position.x - center->x) < 28.0f &&
           fabsf(actor->world.position.z - center->z) < 28.0f;
}

static int villager_near(const xyz_t* pos, f32 distance) {
    ACTOR* actor = ((GAME_PLAY*)gamePT)->actor_info.list[ACTOR_PART_NPC].actor;

    for (; actor != NULL; actor = actor->next_actor) {
        if (fabsf(actor->world.position.x - pos->x) < distance && fabsf(actor->world.position.z - pos->z) < distance) {
            return TRUE;
        }
    }
    return FALSE;
}

/* Every tile that the piece would need is free, flat and level with the rest. The piece that is_moving may already be
 * in the way of itself. */
static int fits(mActor_name_t record, int tile, int is_moving) {
    int ofs[4][2];
    int count = aMR_OutdoorTiles(record, ofs);
    f32 height = 0.0f;
    int i;

    for (i = 0; i < count; i++) {
        int part = tile_offset(tile, ofs[i][0], ofs[i][1]);
        xyz_t pos;

        if (part < 0) {
            return FALSE;
        }
        tile_center(part, &pos);
        if (i == 0) {
            height = pos.y;
        }
        if (is_moving >= 0 && main_tile(part) == is_moving) {
            continue; /* it is standing there */
        }
        if (town_grid()[part] != EMPTY_NO || pos.y != height || !pc_outdoor_ftr_can_place_at(&pos) ||
            !mTG_outdoor_ftr_ground_ok(&pos) || ((count > 1 || is_moving >= 0) && player_on_tile(&pos)) ||
            (is_moving >= 0 && villager_near(&pos, 34.0f))) {
            return FALSE;
        }
    }
    return TRUE;
}

static mActor_name_t turned(mActor_name_t record, int direction) {
    return mRmTp_FtrIdx2FtrItemNo(mRmTp_FtrItemNo2FtrIdx(record), direction & 3);
}

static int wake(int tile, int appear) {
    xyz_t pos;

    if (l_actor[tile] == 0) {
        tile_center(tile, &pos);
        l_actor[tile] = (u8)(aMR_OutdoorMake(l_record[0][tile], &pos, l_switch[tile], appear) + 1);
    }
    return l_actor[tile] != 0;
}

int pc_outdoor_ftr_place(mActor_name_t item, const xyz_t* pos, const xyz_t* face_pos) {
    static const int turns[4] = { 0, 2, 1, 3 };
    int tile = tile_index_at(pos);
    mActor_name_t furniture = furniture_of(item);
    int direction;
    xyz_t center;
    int i;
    int j;

    if (tile < 0 || town_grid()[tile] != EMPTY_NO || !pc_outdoor_ftr_can_place_item(item)) {
        return FALSE;
    }

    tile_center(tile, &center);
    direction = direction_towards(&center, face_pos);
    for (i = 0; i < 4; i++) {
        mActor_name_t record = turned(furniture, direction + turns[i]);
        int ofs[4][2];
        int count = aMR_OutdoorTiles(record, ofs);

        for (j = 0; j < count; j++) {
            int main = tile_offset(tile, -ofs[j][0], -ofs[j][1]);

            if (main >= 0 && fits(record, main, -1)) {
                occupy(main, ITEM_IS_FTR(item) ? record : item, record);
                l_hidden[main] = FALSE;
                l_switch[main] = (u8)aMR_OutdoorFirstSwitch(record);
                tile_center(main, &center);
                wake(main, TRUE);
                sAdo_OngenTrgStart(NA_SE_ITEM_HORIDASHI, &center);
                return TRUE;
            }
        }
    }
    return FALSE;
}

int pc_outdoor_ftr_pick_up(const xyz_t* pos) {
    int tile = tile_index_at(pos);

    if (!tile_is_placed(tile) || title_demo_running()) {
        return FALSE;
    }
    if (l_actor[tile] != 0) {
        aMR_OutdoorPickUp(actor_of(tile));
        l_actor[tile] = 0;
    }
    forget(tile);
    return TRUE;
}

/* --- Using a piece --- */

/* step is 1 for a quarter turn to the left, -1 to the right */
static int turn(int tile, int step) {
    mActor_name_t record = turned(l_record[0][tile], FTR_GET_ROTATION(l_record[0][tile]) + step);
    mActor_name_t grid_item = town_grid()[tile];
    xyz_t pos;

    if (!fits(record, tile, tile)) {
        return FALSE;
    }
    wake(tile, FALSE);
    release_parts(tile);
    occupy(tile, ITEM_IS_FTR(grid_item) ? record : grid_item, record);
    aMR_OutdoorTurn(actor_of(tile), record, step);
    tile_center(tile, &pos);
    sAdo_OngenTrgStart(NA_SE_ROTATE, &pos);
    return TRUE;
}

/* Where the piece goes is known to be free. */
static int slide(int tile, int dir, int pull) {
    mActor_name_t record = l_record[0][tile];
    mActor_name_t grid_item = town_grid()[tile];
    int to = tile_offset(tile, l_dir_tile[dir][0], l_dir_tile[dir][1]);
    int actor;
    u8 on = l_switch[tile];
    xyz_t pos;

    if (!wake(tile, FALSE)) {
        return FALSE;
    }
    actor = l_actor[tile];
    l_actor[tile] = 0;
    release_parts(tile);
    l_record[0][tile] = EMPTY_NO;
    write_grid(tile, EMPTY_NO);
    occupy(to, grid_item, record);
    l_actor[to] = (u8)actor;
    l_switch[to] = on;
    l_hidden[to] = FALSE;
    l_sliding_tile = to;
    l_hold.tile = to;
    tile_center(to, &pos);
    aMR_OutdoorSlide(actor - 1, &pos, dir, pull);
    aMR_OutdoorSlideSound(&pos);
    return TRUE;
}

/* The tile behind the player, who has to walk backwards when pulling. */
static int can_step_back(int dir) {
    xyz_t from = l_hold.pos;
    xyz_t to = l_hold.pos;
    xyz_t center;
    const mActor_name_t* fg_p;

    to.x -= (f32)l_dir_tile[dir][0] * mFI_UT_WORLDSIZE_X_F;
    to.z -= (f32)l_dir_tile[dir][1] * mFI_UT_WORLDSIZE_Z_F;
    fg_p = mFI_GetUnitFG(to);
    if (fg_p == NULL || !mFI_CheckFGNpcOn(*fg_p) || pc_outdoor_ftr_is_solid(fg_p) || building_on_tile(&to) ||
        villager_near(&to, 34.0f)) {
        return FALSE;
    }
    center = to;
    center.y = mCoBG_GetBgY_OnlyCenter_FromWpos2(to, 0.0f);
    from.y = mCoBG_GetBgY_OnlyCenter_FromWpos2(from, 0.0f);
    return fabsf(center.y - from.y) < 1.0f && !mCoBG_CheckWaterAttribute(mCoBG_Wpos2Attribute(to, NULL)) &&
           !mTG_outdoor_ftr_wall_between(&from, &center);
}

static int stick_points(int dir) {
    const f32 x = gamePT->mcon.move_pX;
    const f32 y = gamePT->mcon.move_pY;

    if (gamePT->mcon.move_pR < 0.8f) {
        return FALSE;
    }
    switch (dir) {
        case aMR_DIRECT_UP:
            return y > 0.8f;
        case aMR_DIRECT_LEFT:
            return x < -0.8f;
        case aMR_DIRECT_DOWN:
            return y < -0.8f;
        default:
            return x > 0.8f;
    }
}

/* The piece within reach, or -1. Same reach as picking it up. */
static int tile_in_front(ACTOR* actor) {
    xyz_t pos = actor->world.position;
    int tile;

    pos.x += 35.0f * sin_s(actor->shape_info.rotation.y);
    pos.z += 35.0f * cos_s(actor->shape_info.rotation.y);
    tile = main_tile(tile_index_at(&pos));
    if (tile < 0 || tile_is_hidden(tile)) {
        return -1;
    }
    tile_center(tile, &pos);
    return fabsf(pos.y - actor->world.position.y) > 15.0f ? -1 : tile;
}

static void refuse(ACTOR* actor) {
    l_hold.refused = TRUE;
    aMR_OutdoorRefuse(actor);
}

/* A short press: lamps and the like go on and off, everything else turns. */
static void use(ACTOR* actor, int tile) {
    if (aMR_OutdoorHasSwitch(l_record[0][tile])) {
        l_switch[tile] = !l_switch[tile];
        if (wake(tile, FALSE)) {
            aMR_OutdoorSetSwitch(actor_of(tile), l_switch[tile]);
        }
    } else if (!turn(tile, 1) && !turn(tile, -1)) {
        aMR_OutdoorRefuse(actor);
    }
}

static int player_can_start(GAME_PLAY* play, PLAYER_ACTOR* player) {
    return (player->now_main_index == mPlayer_INDEX_WAIT || player->now_main_index == mPlayer_INDEX_WALK) &&
           pc_outdoor_ftr_can_edit() && Now_Private != NULL && !play->submenu.open_flag && !mDemo_CheckDemo() &&
           mDemo_Get_talk_actor() == NULL;
}

static void check_hold_start(GAME_PLAY* play, PLAYER_ACTOR* player) {
    ACTOR* actor = &player->actor_class;
    int tile;
    int unit;
    xyz_t front;
    s16 angle = actor->shape_info.rotation.y;

    if (!player_can_start(play, player)) {
        return;
    }

    if (pc_shortcut_pressed(PC_SHORTCUT_TURN_FURNITURE)) {
        tile = tile_in_front(actor);
        if (tile >= 0 && !aMR_OutdoorIsBusy(actor_of(tile))) {
            pc_shortcut_take(PC_SHORTCUT_TURN_FURNITURE);
            if (!turn(tile, 1) && !turn(tile, -1)) {
                aMR_OutdoorRefuse(actor);
            }
        }
        return;
    }

    /* With a tool out, A uses the tool. A right click also counts as A, but means pick up. */
    if (!chkTrigger(BUTTON_A) || mCon_mouse_action_pressed() || Now_Private->equipment != EMPTY_NO) {
        return;
    }
    tile = tile_in_front(actor);
    if (tile < 0 || (l_actor[tile] != 0 && aMR_OutdoorIsBusy(actor_of(tile)))) {
        return;
    }

    /* Stand straight in front of the nearest side, one tile away. */
    front = actor->world.position;
    front.x += 35.0f * sin_s(angle);
    front.z += 35.0f * cos_s(angle);
    unit = tile_index_at(&front);
    tile_center(unit, &front);
    if (fabsf(front.x - actor->world.position.x) > fabsf(front.z - actor->world.position.z)) {
        l_hold.dir = front.x > actor->world.position.x ? aMR_DIRECT_RIGHT : aMR_DIRECT_LEFT;
    } else {
        l_hold.dir = front.z > actor->world.position.z ? aMR_DIRECT_DOWN : aMR_DIRECT_UP;
    }
    l_hold.pos = front;
    l_hold.pos.x -= (f32)l_dir_tile[l_hold.dir][0] * mFI_UT_WORLDSIZE_X_F;
    l_hold.pos.z -= (f32)l_dir_tile[l_hold.dir][1] * mFI_UT_WORLDSIZE_Z_F;
    l_hold.pos.y = actor->world.position.y;

    if (mPlib_request_main_hold_type1(&play->game, 0, l_hold.dir, &l_hold.pos)) {
        l_hold.state = HOLD_WAIT;
        l_hold.tile = tile;
        l_hold.time = 0.0f;
        l_hold.ready = 0.0f;
        l_hold.waiting = 0.0f;
        l_hold.tap = TRUE;
        l_hold.refused = FALSE;
        l_hold.turned = FALSE;
        l_hold.started = FALSE;
    }
}

static int still_in_front(void) {
    xyz_t front = l_hold.pos;

    front.x += (f32)l_dir_tile[l_hold.dir][0] * mFI_UT_WORLDSIZE_X_F;
    front.z += (f32)l_dir_tile[l_hold.dir][1] * mFI_UT_WORLDSIZE_Z_F;
    return main_tile(tile_index_at(&front)) == l_hold.tile;
}

static void update_hold(GAME_PLAY* play, PLAYER_ACTOR* player) {
    const f32 dt = (f32)play->game.graph->dt_num_60fps_frames;
    const int back = (l_hold.dir + 2) & 3;
    ACTOR* actor = &player->actor_class;
    int index = player->now_main_index;
    int holding = index == mPlayer_INDEX_HOLD || index == mPlayer_INDEX_PUSH || index == mPlayer_INDEX_PULL ||
                  index == mPlayer_INDEX_ROTATE_FURNITURE;

    if (holding) {
        l_hold.started = TRUE;
    } else if (l_hold.started || (l_hold.waiting += dt) > 10.0f) {
        /* Let go, or something else has happened to the player */
        l_hold.state = HOLD_NONE;
        return;
    }

    if (l_hold.state == HOLD_RELEASE) {
        return;
    }
    if (l_hold.state == HOLD_PUSH || l_hold.state == HOLD_PULL) {
        if (index != mPlayer_INDEX_PUSH && index != mPlayer_INDEX_PULL) {
            return;
        }
        l_hold.state = HOLD_SLIDE;
    }
    if (l_hold.tile < 0 || aMR_OutdoorIsBusy(actor_of(l_hold.tile))) {
        return;
    }
    if (l_hold.state == HOLD_SLIDE) {
        if (index != mPlayer_INDEX_HOLD) {
            return;
        }
        l_hold.state = HOLD_WAIT;
        l_hold.ready = 0.0f;
    } else if (l_hold.state == HOLD_TURN_LEFT || l_hold.state == HOLD_TURN_RIGHT) {
        l_hold.state = HOLD_WAIT;
        l_hold.turned = TRUE;
    }

    l_hold.time += dt;
    if (!chkButton(BUTTON_A)) {
        if (l_hold.tap && l_hold.time < HOLD_TAP_FRAMES) {
            use(actor, l_hold.tile);
        }
        l_hold.state = HOLD_RELEASE;
        return;
    }
    if (!still_in_front()) {
        l_hold.state = HOLD_RELEASE;
        return;
    }

    if (stick_points(l_hold.dir) || stick_points(back)) {
        int pull = stick_points(back);
        int dir = pull ? back : l_hold.dir;
        hold_state ready = pull ? HOLD_READY_PULL : HOLD_READY_PUSH;

        l_hold.tap = FALSE;
        if (l_hold.state != ready) {
            l_hold.state = ready;
            l_hold.ready = 0.0f;
            l_hold.refused = FALSE;
        }
        if (index != mPlayer_INDEX_HOLD || l_hold.refused) {
            return;
        }
        l_hold.ready += dt;
        if (l_hold.ready <= HOLD_MOVE_FRAMES) {
            return;
        }
        if (pull) {
            int to = tile_offset(l_hold.tile, l_dir_tile[dir][0], l_dir_tile[dir][1]);
            int ok;

            l_sliding_tile = l_hold.tile; /* not in its own way */
            l_pulling_to = tile_index_at(&l_hold.pos);
            ok = to >= 0 && can_step_back(l_hold.dir) && fits(l_record[0][l_hold.tile], to, l_hold.tile);
            l_pulling_to = -1;
            l_sliding_tile = -1;
            if (!ok || !slide(l_hold.tile, dir, TRUE)) {
                refuse(actor);
                return;
            }
        } else {
            int to = tile_offset(l_hold.tile, l_dir_tile[dir][0], l_dir_tile[dir][1]);
            int ok;

            l_sliding_tile = l_hold.tile;
            ok = to >= 0 && fits(l_record[0][l_hold.tile], to, l_hold.tile);
            l_sliding_tile = -1;
            if (!ok || !slide(l_hold.tile, dir, FALSE)) {
                refuse(actor);
                return;
            }
        }
        l_hold.pos.x += (f32)l_dir_tile[dir][0] * mFI_UT_WORLDSIZE_X_F;
        l_hold.pos.z += (f32)l_dir_tile[dir][1] * mFI_UT_WORLDSIZE_Z_F;
        l_hold.state = pull ? HOLD_PULL : HOLD_PUSH;
        return;
    }

    l_hold.state = HOLD_WAIT;
    l_hold.refused = FALSE;
    if (stick_points((l_hold.dir + 1) & 3) || stick_points((l_hold.dir + 3) & 3)) {
        int left = stick_points((l_hold.dir + 1) & 3);

        l_hold.tap = FALSE;
        if (l_hold.turned || index != mPlayer_INDEX_HOLD) {
            return;
        }
        if (turn(l_hold.tile, left ? 1 : -1)) {
            l_hold.state = left ? HOLD_TURN_LEFT : HOLD_TURN_RIGHT;
        } else {
            l_hold.turned = TRUE;
            aMR_OutdoorRefuse(actor);
        }
    } else if (gamePT->mcon.move_pR < 0.1f) {
        l_hold.turned = FALSE;
    }
}

int pc_outdoor_ftr_judge_player(xyz_t* pos0, xyz_t* pos1) {
    if (pos0 != NULL) {
        *pos0 = l_hold.pos;
    }
    if (pos1 != NULL) {
        *pos1 = l_hold.pos;
    }
    switch (l_hold.state) {
        case HOLD_NONE:
        case HOLD_RELEASE:
            return 0;
        case HOLD_READY_PUSH:
            return 9;
        case HOLD_READY_PULL:
            return 10;
        case HOLD_PUSH:
            return 2;
        case HOLD_PULL:
            return 3;
        case HOLD_TURN_LEFT:
            return 5;
        case HOLD_TURN_RIGHT:
            return 4;
        default:
            return 1;
    }
}

/* --- Hiding during the introduction --- */

void pc_outdoor_ftr_scene_init(void) {
    memset(l_hidden, 0, sizeof(l_hidden));
    memset(l_actor, 0, sizeof(l_actor));
    memset(&l_hold, 0, sizeof(l_hold));
    l_sliding_tile = -1;
    if (!title_demo_running()) {
        reserve_parts();
    }
    aMR_OutdoorInit();
    /* Coming outside through a door shows everything: the screen is black. */
    l_show = mEv_CheckFirstIntro() ? HIDE_INTRO : SHOW_ALL;
}

static int on_screen(GAME_PLAY* play, const xyz_t* pos) {
    xyz_t point = *pos;
    xyz_t view;
    f32 w;
    f32 x_edge = 1.0f;
    f32 aspect = pc_widescreen_get_aspect_factor();

    if (aspect > 0.0f && aspect < 1.0f) {
        x_edge = 1.0f / aspect;
    }
    point.y += 20.0f;
    Skin_Matrix_PrjMulVector(&play->projection_matrix, &point, &view, &w);
    if (w < 1.0f) {
        w = 1.0f;
    }
    /* Keep a margin of about two tiles around the screen. */
    return view.z > -100.0f && fabsf(view.x) - 100.0f < w * x_edge && fabsf(view.y) - 150.0f < w;
}

static int actor_near(GAME_PLAY* play, const xyz_t* pos) {
    static const int parts[] = { ACTOR_PART_PLAYER, ACTOR_PART_NPC };
    int i;

    for (i = 0; i < ARRAY_COUNT(parts); i++) {
        ACTOR* actor = play->actor_info.list[parts[i]].actor;

        for (; actor != NULL; actor = actor->next_actor) {
            if (fabsf(actor->world.position.x - pos->x) < 45.0f && fabsf(actor->world.position.z - pos->z) < 45.0f) {
                return TRUE;
            }
        }
    }
    return FALSE;
}

static int block_is_loaded(int tile, const int (*blocks)[2], int block_count) {
    int block = tile / UT_TOTAL_NUM;
    int i;

    for (i = 0; i < block_count; i++) {
        if (blocks[i][0] == block % FG_BLOCK_X_NUM + 1 && blocks[i][1] == block / FG_BLOCK_X_NUM + 1) {
            return TRUE;
        }
    }
    return FALSE;
}

static void update_show(GAME_PLAY* play, const int (*blocks)[2], int block_count) {
    PLAYER_ACTOR* player = GET_PLAYER_ACTOR(play);
    int remaining = 0;
    int bx;
    int bz;
    int i;

    if (player == NULL || !mFI_Wpos2BlockNum(&bx, &bz, player->actor_class.world.position)) {
        return;
    }
    if (mEv_CheckFirstIntro()) {
        l_show = HIDE_INTRO;
        return;
    }

    if (l_show == HIDE_INTRO) {
        l_show = HIDE_ACRE;
        l_intro_bx = bx;
        l_intro_bz = bz;
    }
    if (l_show == HIDE_ACRE && (bx != l_intro_bx || bz != l_intro_bz || mFI_GetPlayerWade() != mFI_WADE_NONE)) {
        l_show = REVEALING;
        memset(l_hidden, TRUE, sizeof(l_hidden));
    }
    if (l_show != REVEALING) {
        return;
    }

    for (i = 0; i < TILE_NUM; i++) {
        if (!l_hidden[i]) {
            continue;
        }
        if (tile_is_placed(i) && block_is_loaded(i, blocks, block_count)) {
            xyz_t pos;

            tile_center(i, &pos);
            if (on_screen(play, &pos) || actor_near(play, &pos)) {
                remaining++;
                continue;
            }
        }
        l_hidden[i] = FALSE;
    }
    if (remaining == 0) {
        l_show = SHOW_ALL;
    }
}

/* Pieces near the screen are awake, the others only exist in the list. */
static void update_awake(GAME_PLAY* play, const int (*blocks)[2], int block_count) {
    int tile;
    int i;

    for (tile = 0; tile < TILE_NUM; tile++) {
        if (l_actor[tile] != 0 && (!tile_is_placed(tile) || tile_is_hidden(tile))) {
            aMR_OutdoorRemove(actor_of(tile));
            l_actor[tile] = 0;
        }
    }
    for (i = 0; i < block_count; i++) {
        int base = ((blocks[i][1] - 1) * FG_BLOCK_X_NUM + (blocks[i][0] - 1)) * UT_TOTAL_NUM;

        if (blocks[i][0] < 1 || blocks[i][0] > FG_BLOCK_X_NUM || blocks[i][1] < 1 || blocks[i][1] > FG_BLOCK_Z_NUM) {
            continue;
        }
        for (tile = base; tile < base + UT_TOTAL_NUM; tile++) {
            xyz_t pos;
            int visible;

            if (l_record[0][tile] == EMPTY_NO || !tile_is_placed(tile) || tile_is_hidden(tile)) {
                continue;
            }
            tile_center(tile, &pos);
            visible = on_screen(play, &pos);
            if (visible && l_actor[tile] == 0) {
                wake(tile, FALSE);
            } else if (!visible && l_actor[tile] != 0 && !aMR_OutdoorIsBusy(actor_of(tile))) {
                aMR_OutdoorRemove(actor_of(tile));
                l_actor[tile] = 0;
            }
        }
    }
    for (tile = 0; tile < TILE_NUM; tile++) {
        /* Acres that are no longer loaded */
        if (l_actor[tile] != 0 && !block_is_loaded(tile, blocks, block_count) &&
            !aMR_OutdoorIsBusy(actor_of(tile))) {
            aMR_OutdoorRemove(actor_of(tile));
            l_actor[tile] = 0;
        }
    }
}

void pc_outdoor_ftr_move(GAME_PLAY* play, const int (*blocks)[2], int block_count) {
    PLAYER_ACTOR* player = GET_PLAYER_ACTOR(play);

    if (title_demo_running()) {
        return;
    }
    update_show(play, blocks, block_count);
    update_awake(play, blocks, block_count);

    if (player != NULL) {
        if (l_hold.state != HOLD_NONE) {
            update_hold(play, player);
        } else {
            check_hold_start(play, player);
        }
    }

    aMR_OutdoorMove(&play->game);
    if (l_sliding_tile >= 0 && !aMR_OutdoorIsBusy(actor_of(l_sliding_tile))) {
        l_sliding_tile = -1;
    }
}

/* A frame that overflows these buffers is not shown at all. Leave the rest of the scene what the
 * original game had, and skip furniture before that is at risk. */
static int has_draw_space(GRAPH* graph) {
    return THA_GA_getFreeBytes(&graph->polygon_opaque_thaga) > (int)(9952 * sizeof(Gfx)) &&
           THA_GA_getFreeBytes(&graph->polygon_translucent_thaga) > (int)(2048 * sizeof(Gfx));
}

void pc_outdoor_ftr_draw(GAME_PLAY* play, int bx, int bz) {
    int base;
    int i;

    if (bx < 1 || bx > FG_BLOCK_X_NUM || bz < 1 || bz > FG_BLOCK_Z_NUM || title_demo_running()) {
        return;
    }

    base = ((bz - 1) * FG_BLOCK_X_NUM + (bx - 1)) * UT_TOTAL_NUM;
    for (i = base; i < base + UT_TOTAL_NUM; i++) {
        if (l_actor[i] == 0) {
            continue;
        }
        if (!has_draw_space(play->game.graph)) {
            return;
        }

        aMR_OutdoorDraw(play, actor_of(i));
    }
}

void pc_outdoor_ftr_draw_leaving(GAME_PLAY* play) {
    if (!title_demo_running() && has_draw_space(play->game.graph)) {
        aMR_OutdoorDrawLeaving(play);
    }
}

/* --- Saving --- */

#define FILE_MAGIC 0x464F4B4Eu /* "NKOF" */
#define FILE_VERSION 1
#define FILE_HEADER_SIZE 20
#define FILE_ENTRY_SIZE 6
#define FILE_MAX_SIZE (FILE_HEADER_SIZE + (LAYER_NUM + 1) * TILE_NUM * FILE_ENTRY_SIZE + 4)

static u8 l_file[FILE_MAX_SIZE];

static void put16(u8* p, u32 v) {
    p[0] = (u8)v;
    p[1] = (u8)(v >> 8);
}

static void put32(u8* p, u32 v) {
    put16(p, v);
    put16(p + 2, v >> 16);
}

static u32 get16(const u8* p) {
    return (u32)p[0] | ((u32)p[1] << 8);
}

static u32 get32(const u8* p) {
    return get16(p) | (get16(p + 2) << 16);
}

static u32 checksum(const u8* data, size_t size) {
    u32 hash = 2166136261u;
    size_t i;

    for (i = 0; i < size; i++) {
        hash = (hash ^ data[i]) * 16777619u;
    }
    return hash;
}

static FILE* open_file(const char* path, const char* mode) {
#ifdef _MSC_VER
    FILE* file = NULL;
    return fopen_s(&file, path, mode) == 0 ? file : NULL;
#else
    return fopen(path, mode);
#endif
}

/* One file per town, so that swapping or moving town saves can never mix up their furniture. */
static int file_path(char* out, size_t size, const char* suffix) {
    const mLd_land_info_c* land = Save_GetPointer(land_info);
    char relative[96];
    char name[LAND_NAME_SIZE * 2 + 1];
    int i;

    if (!mLd_CheckId(land->id) || mLd_NullCheckLandName(Save_Get(land_info).name)) {
        return FALSE;
    }
    for (i = 0; i < LAND_NAME_SIZE; i++) {
        snprintf(name + i * 2, 3, "%02X", land->name[i]);
    }
    snprintf(relative, sizeof(relative), "save/outdoor_furniture/%04X_%s.dat%s", land->id, name, suffix);
    return pc_platform_user_path(relative, out, size);
}

static int read_file(const char* path) {
    const mLd_land_info_c* land = Save_GetPointer(land_info);
    FILE* file = open_file(path, "rb");
    size_t size;
    u32 count;
    u32 i;

    if (file == NULL) {
        return FALSE;
    }
    size = fread(l_file, 1, sizeof(l_file), file);
    fclose(file);

    if (size < FILE_HEADER_SIZE + 4 || get32(l_file) != FILE_MAGIC || get16(l_file + 4) != FILE_VERSION ||
        get16(l_file + 6) != land->id || memcmp(l_file + 8, land->name, LAND_NAME_SIZE) != 0) {
        return FALSE;
    }
    count = get32(l_file + 16);
    if (count > (LAYER_NUM + 1) * TILE_NUM || size != FILE_HEADER_SIZE + (size_t)count * FILE_ENTRY_SIZE + 4 ||
        get32(l_file + size - 4) != checksum(l_file, size - 4)) {
        return FALSE;
    }

    for (i = 0; i < count; i++) {
        const u8* entry = l_file + FILE_HEADER_SIZE + i * FILE_ENTRY_SIZE;
        u32 tile = get16(entry);
        u32 layer = get16(entry + 2);

        if (tile < TILE_NUM && layer < LAYER_NUM) {
            l_record[layer][tile] = (mActor_name_t)get16(entry + 4);
            if (layer == 0) {
                l_switch[tile] = (u8)aMR_OutdoorFirstSwitch(l_record[0][tile]);
            }
        } else if (tile < TILE_NUM && layer == FILE_LAYER_SWITCH) {
            l_switch[tile] = get16(entry + 4) != 0;
        }
    }
    return TRUE;
}

void pc_outdoor_ftr_load(void) {
    char path[1024];

    memset(l_record, 0, sizeof(l_record));
    memset(l_hidden, 0, sizeof(l_hidden));
    memset(l_part, 0, sizeof(l_part));
    memset(l_switch, 0, sizeof(l_switch));
    memset(&l_hold, 0, sizeof(l_hold));

    if (!file_path(path, sizeof(path), "") || !read_file(path)) {
        if (file_path(path, sizeof(path), ".bak") && read_file(path)) {
            OSReport("[PC] Outdoor furniture: using the backup file %s\n", path);
        }
    }
    reserve_parts();
}

int pc_outdoor_ftr_save(void) {
    const mLd_land_info_c* land = Save_GetPointer(land_info);
    char path[1024];
    char backup[1024];
    char pending[1024];
    char dir[1024];
    FILE* file;
    u32 count = 0;
    size_t size;
    int layer;
    int tile;
    int ok;

    for (tile = 0; tile < TILE_NUM; tile++) {
        /* An overwritten piece is gone, and so is whatever stood on it. */
        if (!tile_is_placed(tile)) {
            l_record[0][tile] = EMPTY_NO;
            l_record[1][tile] = EMPTY_NO;
        }
        for (layer = 0; layer < LAYER_NUM; layer++) {
            if (l_record[layer][tile] != EMPTY_NO) {
                u8* entry = l_file + FILE_HEADER_SIZE + count * FILE_ENTRY_SIZE;

                put16(entry, (u32)tile);
                put16(entry + 2, (u32)layer);
                put16(entry + 4, l_record[layer][tile]);
                count++;
            }
        }
        if (l_record[0][tile] != EMPTY_NO && l_switch[tile] != aMR_OutdoorFirstSwitch(l_record[0][tile])) {
            u8* entry = l_file + FILE_HEADER_SIZE + count * FILE_ENTRY_SIZE;

            put16(entry, (u32)tile);
            put16(entry + 2, FILE_LAYER_SWITCH);
            put16(entry + 4, l_switch[tile]);
            count++;
        }
    }

    if (!file_path(path, sizeof(path), "") || !file_path(backup, sizeof(backup), ".bak") ||
        !file_path(pending, sizeof(pending), ".write") ||
        !pc_platform_user_path("save/outdoor_furniture", dir, sizeof(dir))) {
        return count == 0;
    }
    if (count == 0) {
        /* Don't create files for towns that never used this. */
        file = open_file(path, "rb");
        if (file == NULL) {
            return TRUE;
        }
        fclose(file);
    }

    put32(l_file, FILE_MAGIC);
    put16(l_file + 4, FILE_VERSION);
    put16(l_file + 6, land->id);
    memcpy(l_file + 8, land->name, LAND_NAME_SIZE);
    put32(l_file + 16, count);
    size = FILE_HEADER_SIZE + count * FILE_ENTRY_SIZE;
    put32(l_file + size, checksum(l_file, size));
    size += 4;

#ifdef _WIN32
    _mkdir(dir);
#else
    mkdir(dir, 0755);
#endif
    file = open_file(pending, "wb");
    if (file == NULL) {
        OSReport("[PC] Outdoor furniture: could not write %s\n", pending);
        return FALSE;
    }
    ok = fwrite(l_file, 1, size, file) == size;
    ok = pc_platform_flush_file(file) && ok;
    ok = fclose(file) == 0 && ok;
    if (!ok) {
        OSReport("[PC] Outdoor furniture: writing %s failed; the previous file was kept\n", pending);
        remove(pending);
        return FALSE;
    }

    /* The old file becomes the backup; the reader falls back to it if anything stops us in between. */
    file = open_file(path, "rb");
    if (file != NULL) {
        fclose(file);
        remove(backup);
        rename(path, backup);
    }
    if (rename(pending, path) != 0) {
        OSReport("[PC] Outdoor furniture: could not replace %s\n", path);
        return FALSE;
    }
    return TRUE;
}
