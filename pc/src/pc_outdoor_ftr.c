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
#include "m_room_type.h"
#include "m_skin_matrix.h"

#include "pc_platform.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#ifdef _WIN32
#include <direct.h>
#endif

#define TILE_NUM (FG_BLOCK_Z_NUM * FG_BLOCK_X_NUM * UT_TOTAL_NUM)
#define LAYER_NUM 2 /* ground, and on top of furniture (reserved: kept in the file, not used yet) */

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

static int l_turn_tile = -1;
static s16 l_turn_from;
static f32 l_turn_time;
#define TURN_FRAMES 12.0f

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

static int tile_is_placed(int tile) {
    return tile >= 0 && l_record[0][tile] != EMPTY_NO && l_record[0][tile] == town_grid()[tile];
}

static int tile_is_hidden(int tile) {
    return l_show == HIDE_INTRO || l_show == HIDE_ACRE || (l_show == REVEALING && l_hidden[tile]);
}

int pc_outdoor_ftr_is_placed(const mActor_name_t* fg_p) {
    return tile_is_placed(tile_index(fg_p)) && !title_demo_running();
}

int pc_outdoor_ftr_is_hidden(const mActor_name_t* fg_p) {
    return pc_outdoor_ftr_is_placed(fg_p) && tile_is_hidden(tile_index(fg_p));
}

int pc_outdoor_ftr_is_solid(const mActor_name_t* fg_p) {
    return pc_outdoor_ftr_is_placed(fg_p) && !tile_is_hidden(tile_index(fg_p));
}

mActor_name_t pc_outdoor_ftr_npc_item(const mActor_name_t* fg_p) {
    /* Hidden pieces count too, so that nobody settles where one is about to return. */
    return pc_outdoor_ftr_is_placed(fg_p) ? RSV_NO : *fg_p;
}

void pc_outdoor_ftr_on_fg_write(const mActor_name_t* fg_p) {
    int tile = tile_index(fg_p);

    if (tile >= 0) {
        l_record[0][tile] = EMPTY_NO;
        l_hidden[tile] = FALSE;
        if (tile == l_turn_tile) {
            l_turn_tile = -1;
        }
    }
}

static void set_tile(int tile, const xyz_t* pos, mActor_name_t item) {
    /* Writing the grid clears the record, so the record goes last. */
    mFI_SetFG_common(item, *pos, TRUE);
    l_record[0][tile] = item;
}

/* --- Placing --- */

int pc_outdoor_ftr_can_edit(void) {
    return mFI_CheckFieldData() && mFI_GET_TYPE(mFI_GetFieldId()) == mFI_TYPE(mFI_FIELDTYPE_FG) &&
           Common_Get(player_no) < PLAYER_NUM && !mLd_PlayerManKindCheck() && !mFI_CheckInIsland() &&
           !mEv_CheckFirstIntro() && mEv_CheckTitleDemo() == mEv_TITLEDEMO_NONE;
}

int pc_outdoor_ftr_can_place_item(mActor_name_t item) {
    return ITEM_IS_FTR(item) && aMR_IsOutdoorFurniture(item);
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

int pc_outdoor_ftr_place(mActor_name_t item, const xyz_t* pos, const xyz_t* face_pos) {
    int tile = tile_index_at(pos);
    xyz_t center;

    if (tile < 0 || town_grid()[tile] != EMPTY_NO || !pc_outdoor_ftr_can_place_item(item)) {
        return FALSE;
    }

    tile_center(tile, &center);
    set_tile(tile, &center,
             mRmTp_FtrIdx2FtrItemNo(mRmTp_FtrItemNo2FtrIdx(item), direction_towards(&center, face_pos)));
    l_hidden[tile] = FALSE;
    sAdo_OngenTrgStart(NA_SE_ITEM_HORIDASHI, &center);
    return TRUE;
}

/* --- Turning --- */

static s16 item_angle(mActor_name_t item) {
    return (s16)(FTR_GET_ROTATION(item) << 14);
}

static void check_turn(GAME_PLAY* play) {
    PLAYER_ACTOR* player = GET_PLAYER_ACTOR(play);
    ACTOR* actor;
    xyz_t pos;
    mActor_name_t item;
    int tile;

    if (player == NULL || l_turn_tile >= 0 || !chkTrigger(BUTTON_A) || mCon_mouse_action_pressed() ||
        !pc_outdoor_ftr_can_edit()) { /* a right click also counts as A, but means pick up */
        return;
    }
    actor = &player->actor_class;
    if (player->now_main_index != mPlayer_INDEX_WAIT && player->now_main_index != mPlayer_INDEX_WALK) {
        return;
    }
    /* With a tool out, A uses the tool. */
    if (Now_Private == NULL || Now_Private->equipment != EMPTY_NO || play->submenu.open_flag ||
        mDemo_CheckDemo() || mDemo_Get_talk_actor() != NULL) {
        return;
    }

    /* Same reach as picking the piece up. */
    pos = actor->world.position;
    pos.x += 35.0f * sin_s(actor->shape_info.rotation.y);
    pos.z += 35.0f * cos_s(actor->shape_info.rotation.y);
    tile = tile_index_at(&pos);
    if (!tile_is_placed(tile) || tile_is_hidden(tile)) {
        return;
    }

    item = l_record[0][tile];
    tile_center(tile, &pos);
    if (fabsf(pos.y - actor->world.position.y) > 15.0f) {
        return;
    }
    set_tile(tile, &pos, mRmTp_FtrIdx2FtrItemNo(mRmTp_FtrItemNo2FtrIdx(item), (FTR_GET_ROTATION(item) + 1) & 3));
    l_turn_tile = tile;
    l_turn_from = item_angle(item);
    l_turn_time = 0.0f;
    sAdo_OngenTrgStart(NA_SE_ROTATE, &pos);
}

/* --- Hiding during the introduction --- */

void pc_outdoor_ftr_scene_init(void) {
    l_turn_tile = -1;
    memset(l_hidden, 0, sizeof(l_hidden));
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

void pc_outdoor_ftr_move(GAME_PLAY* play, const int (*blocks)[2], int block_count) {
    update_show(play, blocks, block_count);

    if (l_turn_tile >= 0) {
        l_turn_time += (f32)play->game.graph->dt_num_60fps_frames;
        if (l_turn_time >= TURN_FRAMES) {
            l_turn_tile = -1;
        }
    }
    check_turn(play);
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
        xyz_t pos;
        s16 angle;

        if (l_record[0][i] == EMPTY_NO || !tile_is_placed(i) || tile_is_hidden(i)) {
            continue;
        }
        tile_center(i, &pos);
        if (!on_screen(play, &pos)) {
            continue;
        }
        if (!has_draw_space(play->game.graph)) {
            return;
        }

        angle = item_angle(l_record[0][i]);
        if (i == l_turn_tile) {
            angle = (s16)(l_turn_from + (s16)(0x4000 * (l_turn_time / TURN_FRAMES)));
        }
        aMR_DrawOutdoorFurniture(play, l_record[0][i], &pos, angle);
    }
}

/* --- Saving --- */

#define FILE_MAGIC 0x464F4B4Eu /* "NKOF" */
#define FILE_VERSION 1
#define FILE_HEADER_SIZE 20
#define FILE_ENTRY_SIZE 6
#define FILE_MAX_SIZE (FILE_HEADER_SIZE + LAYER_NUM * TILE_NUM * FILE_ENTRY_SIZE + 4)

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
    if (count > LAYER_NUM * TILE_NUM || size != FILE_HEADER_SIZE + (size_t)count * FILE_ENTRY_SIZE + 4 ||
        get32(l_file + size - 4) != checksum(l_file, size - 4)) {
        return FALSE;
    }

    for (i = 0; i < count; i++) {
        const u8* entry = l_file + FILE_HEADER_SIZE + i * FILE_ENTRY_SIZE;
        u32 tile = get16(entry);
        u32 layer = get16(entry + 2);

        if (tile < TILE_NUM && layer < LAYER_NUM) {
            l_record[layer][tile] = (mActor_name_t)get16(entry + 4);
        }
    }
    return TRUE;
}

void pc_outdoor_ftr_load(void) {
    char path[1024];

    memset(l_record, 0, sizeof(l_record));
    memset(l_hidden, 0, sizeof(l_hidden));
    l_turn_tile = -1;

    if (file_path(path, sizeof(path), "") && read_file(path)) {
        return;
    }
    if (file_path(path, sizeof(path), ".bak") && read_file(path)) {
        OSReport("[PC] Outdoor furniture: using the backup file %s\n", path);
    }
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
