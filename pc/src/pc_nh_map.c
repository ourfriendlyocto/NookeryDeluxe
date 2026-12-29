/* pc_nh_map.c - The town map in the style of New Horizons. See pc_nh_map.h. */
#include "pc_nh_map.h"

#include "audio.h"
#include "m_common_data.h"
#include "m_font.h"
#include "m_house.h"
#include "m_mail.h"
#include "m_map_ovl.h"
#include "m_npc.h"
#include "m_play.h"
#include "m_player_lib.h"
#include "m_private.h"
#include "m_submenu_ovl.h"
#include "game_pointer.h"
#include "pc_nh_ui.h"
#include "sys_matrix.h"

#include <math.h>
#include <string.h>

#define UNIT 1.84f /* pixels to a unit of the ground */
#define ACRE (16.0f * UNIT)
#define MAP_X (160.0f - 0.5f * 80.0f * UNIT)
#define MAP_Y 41.0f
#define PAD_PX ((f32)NH_GROUND_PAD * UNIT)

#define PAGE_COLOR 0x7ED6CB
#define PANEL_COLOR 0x5BBDB4
#define INK 0x3F6E6A
#define HOME_COLOR 0xF7C548
#define PICK_COLOR 0xF08A24
#define MARK_COLOR 0x3D5A58

#define PLACE_MAX (PLAYER_NUM + ANIMAL_NUM_MAX + mMP_LABEL_NUM)
#define RESIDENT_COLUMNS 3
#define BUILDING_COLUMNS 2

enum { ZONE_ACRES, ZONE_RESIDENTS, ZONE_BUILDINGS };

typedef struct {
    u8 name[16];
    int len;
    f32 x; /* on the map, in units */
    f32 z;
    s8 animal; /* a villager, or -1 */
    s8 player; /* a player, or -1 */
    u8 label;
    u8 girl;
} Place;

static Place residents[PLAYER_NUM + ANIMAL_NUM_MAX];
static Place buildings[mMP_LABEL_NUM];
static int resident_num;
static int building_num;
static int zone;
static int picked;
static f32 here_x;
static f32 here_z;
static f32 page_time;

/* ---- What is on the map ---- */

static void set_name(Place* place, const char* name) {
    place->len = (int)strlen(name);
    memcpy(place->name, name, (size_t)place->len);
}

static void find_building(Place* place, int label, int bx, int bz) {
    static const struct {
        const char* name;
        mActor_name_t first;
        mActor_name_t last;
        f32 x;
        f32 z;
    } info[mMP_LABEL_NUM] = {
        { "", 0, 0, 0.0f, 0.0f },
        { "", 0, 0, 0.0f, 0.0f },
        { "Shop", SHOP0, POST_OFFICE - 1, 10.0f, 9.0f },
        { "Police Station", POLICE_STATION, POLICE_STATION, 5.0f, 5.0f },
        { "Post Office", POST_OFFICE, POST_OFFICE, 10.0f, 8.0f },
        { "Wishing Well", WISHING_WELL, WISHING_WELL, 8.0f, 8.0f },
        { "Train Station", TRAIN_STATION, TRAIN_STATION, 8.0f, 6.5f },
        { "Dump", DUMP, DUMP, 9.0f, 9.0f },
        { "Museum", MUSEUM, MUSEUM, 8.0f, 8.0f },
        { "Tailor's Shop", NEEDLEWORK_SHOP, NEEDLEWORK_SHOP, 9.0f, 5.0f },
        { "Dock", PORT_SIGN, PORT_SIGN, 9.0f, 8.0f },
    };
    int x;
    int z;

    place->label = (u8)label;
    place->animal = place->player = -1;
    place->x = 16.0f * (f32)bx + info[label].x;
    place->z = 16.0f * (f32)bz + info[label].z;
    set_name(place, info[label].name);
    for (z = 0; z < UT_Z_NUM; z++) {
        for (x = 0; x < UT_X_NUM; x++) {
            mActor_name_t item = Save_Get(fg[bz][bx]).items[z][x];

            if (item >= info[label].first && item <= info[label].last) {
                place->x = 16.0f * (f32)bx + (f32)x + 0.5f;
                place->z = 16.0f * (f32)bz + (f32)z;
                return;
            }
        }
    }
}

static void find_player_position(mMP_Ovl_c* map_ovl) {
    PLAYER_ACTOR* player = get_player_actor_withoutCheck((GAME_PLAY*)gamePT);
    xyz_t pos;

    here_x = 16.0f * (f32)map_ovl->player_bx + 8.0f;
    here_z = 16.0f * (f32)map_ovl->player_bz + 8.0f;
    if (Common_Get(field_type) != mFI_FIELDTYPE2_FG && Common_Get(door_data.next_scene_id) != 0) {
        xyz_t_move_s_xyz(&pos, Common_GetPointer(structure_exit_door_data.exit_position));
    } else if (player != NULL) {
        pos = player->actor_class.world.position;
    } else {
        return;
    }

    /* the first row and column of acres are outside of the map */
    if (pos.x > 640.0f && pos.x < 640.0f * 6.0f && pos.z > 640.0f && pos.z < 640.0f * 7.0f) {
        here_x = pos.x / 40.0f - 16.0f;
        here_z = pos.z / 40.0f - 16.0f;
    }
}

void pc_nh_map_open(Submenu* submenu) {
    static const f32 house_pos[4][2] = { { 4.0f, 4.0f }, { 12.5f, 4.0f }, { 4.0f, 10.0f }, { 12.5f, 10.0f } };
    mMP_Ovl_c* map_ovl = submenu->overlay->map_ovl;
    int now = Common_Get(player_no);
    int i;
    int bx;
    int bz;

    memset(residents, 0, sizeof(residents));
    memset(buildings, 0, sizeof(buildings));
    resident_num = 0;
    building_num = 0;
    zone = ZONE_ACRES;
    picked = 0;

    for (i = 0; i < PLAYER_NUM; i++) {
        Private_c* priv = Save_GetPointer(private_data[i]);

        if (mPr_CheckPrivate(priv) == TRUE && (Common_Get(now_private) != priv || mEv_CheckFirstIntro() == FALSE)) {
            Place* place = &residents[resident_num++];
            int house = mHS_get_arrange_idx(i) & 3;

            mPr_CopyPlayerName(place->name, priv->player_ID.player_name);
            place->len = mMl_strlen(place->name, PLAYER_NAME_LEN, CHAR_SPACE);
            place->x = 16.0f * 2.0f + house_pos[house][0];
            place->z = 16.0f * 1.0f + house_pos[house][1];
            place->animal = -1;
            place->player = (s8)(i == now ? 0 : 1);
            place->label = mMP_LABEL_PLAYER;
            place->girl = priv->gender != mPr_SEX_MALE;
        }
    }

    for (i = 0; i < ANIMAL_NUM_MAX; i++) {
        Animal_c* animal = Save_GetPointer(animals[i]);

        if (mNpc_CheckFreeAnimalInfo(animal) == FALSE && animal->home_info.block_x > 0 &&
            animal->home_info.block_z > 0) {
            Place* place = &residents[resident_num++];

            mNpc_GetNpcWorldNameAnm(place->name, &animal->id);
            place->len = mMl_strlen(place->name, ANIMAL_NAME_LEN, CHAR_SPACE);
            place->x = 16.0f * (f32)(animal->home_info.block_x - 1) + (f32)animal->home_info.ut_x + 0.5f;
            place->z = 16.0f * (f32)(animal->home_info.block_z - 1) + (f32)animal->home_info.ut_z - 1.0f;
            place->animal = (s8)i;
            place->player = -1;
            place->label = mMP_LABEL_NPC;
        }
    }

    for (bz = 0; bz < FG_BLOCK_Z_NUM; bz++) {
        for (bx = 0; bx < FG_BLOCK_X_NUM; bx++) {
            mMP_LabelInfo_c* info = &map_ovl->label_info[bz][bx];

            if (info->label_cnt > 0 && info->label_no >= mMP_LABEL_SHOP && info->label_no < mMP_LABEL_NUM &&
                building_num < mMP_LABEL_NUM) {
                find_building(&buildings[building_num++], info->label_no, bx, bz);
            }
        }
    }

    find_player_position(map_ovl);
    pc_nh_heads_open();
    if (g_pc_ui_style == PC_UI_NEW_HORIZONS) {
        pc_nh_ground_paint();
    }
}

/* ---- Where things are on the screen ---- */

static void map_place(const Place* place, f32* x, f32* y) {
    *x = MAP_X + place->x * UNIT;
    *y = MAP_Y + place->z * UNIT;
}

static f32 resident_step(void) {
    int rows = (resident_num + RESIDENT_COLUMNS - 1) / RESIDENT_COLUMNS;

    return MIN(30.0f, 172.0f / (f32)MAX(rows, 1));
}

static void resident_place(int i, f32* x, f32* y) {
    *x = 17.0f + 23.5f * (f32)(i % RESIDENT_COLUMNS);
    *y = 62.0f + resident_step() * (f32)(i / RESIDENT_COLUMNS);
}

static void building_place(int i, f32* x, f32* y) {
    *x = 262.0f + 36.0f * (f32)(i % BUILDING_COLUMNS);
    *y = 62.0f + 35.0f * (f32)(i / BUILDING_COLUMNS);
}

/* ---- Moving around ---- */

static int nearest_row(int count, int columns, void (*where)(int, f32*, f32*), f32 y) {
    f32 best = 1e6f;
    int row = 0;
    int i;

    for (i = 0; i < count; i += columns) {
        f32 px;
        f32 py;

        where(i, &px, &py);
        if (fabsf(py - y) < best) {
            best = fabsf(py - y);
            row = i / columns;
        }
    }
    return row;
}

void pc_nh_map_move(Submenu* submenu, int trigger) {
    mMP_Ovl_c* map_ovl = submenu->overlay->map_ovl;
    int dx = (trigger & BUTTON_CLEFT) ? -1 : (trigger & BUTTON_CRIGHT) ? 1 : 0;
    int dz = (trigger & BUTTON_CUP) ? -1 : (trigger & BUTTON_CDOWN) ? 1 : 0;
    int old_zone = zone;
    int old_picked = picked;
    int old_bx = map_ovl->sel_bx;
    int old_bz = map_ovl->sel_bz;
    f32 acre_y = MAP_Y + ACRE * ((f32)map_ovl->sel_bz + 0.5f);

    if (dx == 0 && dz == 0) {
        return;
    }

    if (zone == ZONE_ACRES) {
        int bx = map_ovl->sel_bx + dx;
        int bz = map_ovl->sel_bz + dz;

        if (bx < 0 && resident_num > 0) {
            zone = ZONE_RESIDENTS;
            picked = MIN(nearest_row(resident_num, RESIDENT_COLUMNS, resident_place, acre_y) * RESIDENT_COLUMNS +
                             RESIDENT_COLUMNS - 1,
                         resident_num - 1);
        } else if (bx >= FG_BLOCK_X_NUM && building_num > 0) {
            zone = ZONE_BUILDINGS;
            picked = nearest_row(building_num, BUILDING_COLUMNS, building_place, acre_y) * BUILDING_COLUMNS;
        } else if (bx >= 0 && bx < FG_BLOCK_X_NUM && bz >= 0 && bz < FG_BLOCK_Z_NUM) {
            map_ovl->sel_bx = (u8)bx;
            map_ovl->sel_bz = (u8)bz;
        }
    } else {
        int left = zone == ZONE_RESIDENTS;
        int count = left ? resident_num : building_num;
        int columns = left ? RESIDENT_COLUMNS : BUILDING_COLUMNS;
        int column = picked % columns + dx;
        int next = picked + dx + dz * columns;

        if ((left && dx > 0 && (column >= columns || next >= count)) || (!left && dx < 0 && column < 0)) {
            f32 x;
            f32 y;

            (left ? resident_place : building_place)(picked, &x, &y);
            zone = ZONE_ACRES;
            map_ovl->sel_bx = (u8)(left ? 0 : FG_BLOCK_X_NUM - 1);
            map_ovl->sel_bz = (u8)MIN(MAX((int)((y - MAP_Y) / ACRE), 0), FG_BLOCK_Z_NUM - 1);
        } else if (column >= 0 && column < columns && next >= 0 && next < count) {
            picked = next;
        } else if (dz > 0 && picked / columns < (count - 1) / columns) {
            picked = count - 1;
        }
    }

    if (zone != old_zone || picked != old_picked || map_ovl->sel_bx != old_bx || map_ovl->sel_bz != old_bz) {
        sAdo_SysTrgStart(NA_SE_CURSOL);
    }
}

void pc_nh_map_mouse(Submenu* submenu, f32 x, f32 y) {
    mMP_Ovl_c* map_ovl = submenu->overlay->map_ovl;
    int new_zone = zone;
    int new_picked = picked;
    int bx = map_ovl->sel_bx;
    int bz = map_ovl->sel_bz;
    f32 px;
    f32 py;
    int i;

    for (i = 0; i < resident_num; i++) {
        resident_place(i, &px, &py);
        if (fabsf(x - px) < 11.7f && fabsf(y - py) < 0.5f * resident_step()) {
            new_zone = ZONE_RESIDENTS;
            new_picked = i;
        }
    }
    for (i = 0; i < building_num; i++) {
        building_place(i, &px, &py);
        if (fabsf(x - px) < 18.0f && fabsf(y - py) < 17.0f) {
            new_zone = ZONE_BUILDINGS;
            new_picked = i;
        }
    }
    if (x >= MAP_X && y >= MAP_Y && x < MAP_X + ACRE * FG_BLOCK_X_NUM && y < MAP_Y + ACRE * FG_BLOCK_Z_NUM) {
        new_zone = ZONE_ACRES;
        bx = (int)((x - MAP_X) / ACRE);
        bz = (int)((y - MAP_Y) / ACRE);
    }

    if (new_zone != zone || (zone != ZONE_ACRES && new_picked != picked) || bx != map_ovl->sel_bx ||
        bz != map_ovl->sel_bz) {
        sAdo_SysTrgStart(NA_SE_CURSOL);
    }
    zone = new_zone;
    picked = new_picked;
    map_ovl->sel_bx = (u8)bx;
    map_ovl->sel_bz = (u8)bz;
}

/* ---- Pictures ---- */

/* What a building is, in a few strokes. About 10 pixels wide at a size of 1. */
static void draw_glyph(NhPen* pen, int label, f32 x, f32 y, f32 s, NhColor c, NhColor back) {
    int i;

    switch (label) {
        case mMP_LABEL_SHOP: /* an awning over a counter */
            nh_box(pen, x - 4.4f * s, y - 0.6f * s, 8.8f * s, 5.0f * s, 0.8f * s, c);
            nh_box(pen, x - 5.4f * s, y - 4.4f * s, 10.8f * s, 3.6f * s, 0.8f * s, c);
            for (i = 0; i < 4; i++) {
                nh_oval(pen, x + (-4.05f + 2.7f * (f32)i) * s, y - 0.9f * s, 1.35f * s, 1.3f * s, c);
            }
            nh_box(pen, x - 1.4f * s, y + 1.4f * s, 2.8f * s, 3.0f * s, 0.4f * s, back);
            break;
        case mMP_LABEL_POLICE: { /* a badge */
            static const NhPoint badge[] = { { 0.0f, -1.0f }, { 0.9f, -0.7f }, { 0.85f, 0.2f },
                                             { 0.0f, 1.0f },  { -0.85f, 0.2f }, { -0.9f, -0.7f } };
            nh_curve(pen, badge, 6, x, y, 4.6f * s, 5.2f * s, c);
            nh_oval(pen, x, y - 0.6f * s, 1.7f * s, 1.7f * s, back);
            break;
        }
        case mMP_LABEL_POST: /* an envelope */
            nh_box(pen, x - 5.2f * s, y - 3.6f * s, 10.4f * s, 7.2f * s, 1.0f * s, c);
            nh_line(pen, x - 4.0f * s, y - 2.3f * s, x, y + 0.7f * s, 1.1f * s, back);
            nh_line(pen, x, y + 0.7f * s, x + 4.0f * s, y - 2.3f * s, 1.1f * s, back);
            break;
        case mMP_LABEL_SHRINE: { /* a drop */
            static const NhPoint drop[] = { { 0.0f, -1.0f }, { 0.45f, -0.25f }, { 0.8f, 0.35f }, { 0.5f, 0.9f },
                                            { 0.0f, 1.0f },  { -0.5f, 0.9f },   { -0.8f, 0.35f }, { -0.45f, -0.25f } };
            nh_curve(pen, drop, 8, x, y, 4.8f * s, 5.4f * s, c);
            break;
        }
        case mMP_LABEL_STATION: /* the front of a train */
            nh_box(pen, x - 4.0f * s, y - 4.6f * s, 8.0f * s, 8.2f * s, 2.0f * s, c);
            nh_box(pen, x - 2.7f * s, y - 3.2f * s, 5.4f * s, 3.0f * s, 0.6f * s, back);
            nh_oval(pen, x - 2.0f * s, y + 1.6f * s, 0.8f * s, 0.8f * s, back);
            nh_oval(pen, x + 2.0f * s, y + 1.6f * s, 0.8f * s, 0.8f * s, back);
            nh_line(pen, x - 3.0f * s, y + 4.8f * s, x - 1.8f * s, y + 3.4f * s, 1.0f * s, c);
            nh_line(pen, x + 3.0f * s, y + 4.8f * s, x + 1.8f * s, y + 3.4f * s, 1.0f * s, c);
            break;
        case mMP_LABEL_JUNK: /* a bin */
            nh_box(pen, x - 3.6f * s, y - 2.2f * s, 7.2f * s, 7.0f * s, 1.0f * s, c);
            nh_box(pen, x - 4.8f * s, y - 4.2f * s, 9.6f * s, 1.5f * s, 0.7f * s, c);
            nh_box(pen, x - 1.5f * s, y - 5.4f * s, 3.0f * s, 1.6f * s, 0.6f * s, c);
            nh_line(pen, x - 1.3f * s, y - 0.4f * s, x - 1.3f * s, y + 3.0f * s, 0.8f * s, back);
            nh_line(pen, x + 1.3f * s, y - 0.4f * s, x + 1.3f * s, y + 3.0f * s, 0.8f * s, back);
            break;
        case mMP_LABEL_MUSEUM: /* pillars under a gable */
            nh_triangle(pen, x - 5.6f * s, y - 1.6f * s, x, y - 5.2f * s, x + 5.6f * s, y - 1.6f * s, c);
            for (i = -1; i <= 1; i++) {
                nh_box(pen, x + (3.3f * (f32)i - 0.9f) * s, y - 1.0f * s, 1.8f * s, 4.0f * s, 0.2f * s, c);
            }
            nh_box(pen, x - 5.2f * s, y + 3.2f * s, 10.4f * s, 1.5f * s, 0.4f * s, c);
            break;
        case mMP_LABEL_NEEDLE: /* a shirt */
            nh_box(pen, x - 2.8f * s, y - 4.0f * s, 5.6f * s, 8.6f * s, 0.9f * s, c);
            nh_line(pen, x - 2.2f * s, y - 2.8f * s, x - 4.4f * s, y - 0.8f * s, 2.6f * s, c);
            nh_line(pen, x + 2.2f * s, y - 2.8f * s, x + 4.4f * s, y - 0.8f * s, 2.6f * s, c);
            nh_oval(pen, x, y - 4.0f * s, 1.5f * s, 1.3f * s, back);
            break;
        case mMP_LABEL_PORT: /* an anchor */
            nh_oval(pen, x, y - 3.8f * s, 1.7f * s, 1.7f * s, c);
            nh_oval(pen, x, y - 3.8f * s, 0.7f * s, 0.7f * s, back);
            nh_line(pen, x, y - 2.4f * s, x, y + 4.0f * s, 1.4f * s, c);
            nh_line(pen, x - 2.4f * s, y - 1.0f * s, x + 2.4f * s, y - 1.0f * s, 1.2f * s, c);
            nh_line(pen, x, y + 4.2f * s, x - 3.6f * s, y + 2.6f * s, 1.4f * s, c);
            nh_line(pen, x, y + 4.2f * s, x + 3.6f * s, y + 2.6f * s, 1.4f * s, c);
            nh_line(pen, x - 3.6f * s, y + 2.6f * s, x - 4.4f * s, y + 0.8f * s, 1.3f * s, c);
            nh_line(pen, x + 3.6f * s, y + 2.6f * s, x + 4.4f * s, y + 0.8f * s, 1.3f * s, c);
            break;
    }
}

/* A little house with a round-cornered roof */
static void draw_home(NhPen* pen, f32 x, f32 y, f32 s, NhColor c) {
    static const NhPoint shape[] = { { 0.0f, -1.0f },  { 0.5f, -0.62f }, { 1.0f, -0.12f }, { 0.86f, 0.1f }, { 0.76f, 0.3f },
                                     { 0.74f, 0.9f },  { 0.0f, 0.94f },  { -0.74f, 0.9f }, { -0.76f, 0.3f }, { -0.86f, 0.1f },
                                     { -1.0f, -0.12f }, { -0.5f, -0.62f } };

    nh_curve(pen, shape, ARRAY_COUNT(shape), x, y, 5.0f * s, 5.0f * s, c);
}

/* The buildings of the list on their little islands */
static void draw_building(NhPen* pen, int label, f32 x, f32 y, int is_picked) {
    static const u32 roof[mMP_LABEL_NUM] = { 0,        0,        0x4F9E5B, 0x5D7FC4, 0xE0605A, 0,
                                             0xD98A3D, 0,        0x7C8FA6, 0xD977A8, 0 };
    static const u32 wall[mMP_LABEL_NUM] = { 0,        0,        0xF2DDB0, 0xF1EEE2, 0xFBE8D8, 0,
                                             0xF4E2B8, 0,        0xECE7DA, 0xF7E6EC, 0 };
    NhColor white = nh_rgb(0xFFFFFF);

    nh_oval(pen, x, y + 9.0f, 17.0f, 6.6f, nh_rgb(is_picked ? 0xC96A12 : 0x3E9A94));
    nh_oval(pen, x, y + 7.6f, 17.0f, 6.6f, nh_rgb(is_picked ? PICK_COLOR : 0xB6DE7E));

    switch (label) {
        case mMP_LABEL_SHRINE: /* a fountain */
            nh_oval(pen, x, y + 5.0f, 11.0f, 5.0f, nh_rgb(0xD8D2C0));
            nh_oval(pen, x, y + 4.0f, 9.0f, 3.6f, nh_rgb(0x58BFD6));
            nh_line(pen, x, y - 5.0f, x, y + 3.0f, 3.0f, nh_rgb(0xD8D2C0));
            nh_oval(pen, x, y - 3.6f, 5.4f, 2.2f, nh_rgb(0xE8E3D3));
            nh_line(pen, x, y - 8.4f, x - 4.2f, y - 4.6f, 1.6f, nh_rgb(0xA8E6F2));
            nh_line(pen, x, y - 8.4f, x + 4.2f, y - 4.6f, 1.6f, nh_rgb(0xA8E6F2));
            nh_oval(pen, x, y - 8.6f, 1.6f, 1.6f, nh_rgb(0xC9F1F7));
            break;
        case mMP_LABEL_JUNK: /* odds and ends behind a fence */
            nh_box(pen, x - 7.0f, y - 6.0f, 8.0f, 10.0f, 1.4f, nh_rgb(0x8FA0A6));
            nh_oval(pen, x + 5.0f, y + 0.0f, 5.0f, 5.0f, nh_rgb(0x5A5F63));
            nh_oval(pen, x + 5.0f, y + 0.0f, 2.2f, 2.2f, nh_rgb(0xB6DE7E));
            nh_box(pen, x - 5.6f, y - 4.4f, 5.2f, 3.4f, 0.8f, nh_rgb(0xD7E4E6));
            nh_line(pen, x - 11.0f, y + 3.6f, x + 11.0f, y + 3.6f, 1.6f, nh_rgb(0xA9774A));
            nh_line(pen, x - 11.0f, y + 7.4f, x + 11.0f, y + 7.4f, 1.6f, nh_rgb(0xA9774A));
            nh_line(pen, x - 9.0f, y + 1.6f, x - 9.0f, y + 9.4f, 2.0f, nh_rgb(0x8E5F37));
            nh_line(pen, x, y + 1.6f, x, y + 9.4f, 2.0f, nh_rgb(0x8E5F37));
            nh_line(pen, x + 9.0f, y + 1.6f, x + 9.0f, y + 9.4f, 2.0f, nh_rgb(0x8E5F37));
            break;
        case mMP_LABEL_PORT: { /* a boat */
            static const NhPoint hull[] = { { -1.0f, -1.0f }, { 0.0f, -0.8f }, { 1.0f, -1.0f }, { 0.75f, 0.6f },
                                            { 0.0f, 1.0f },   { -0.75f, 0.6f } };

            nh_oval(pen, x, y + 7.6f, 14.0f, 4.8f, nh_rgb(0x58BFD6));
            nh_line(pen, x - 0.5f, y - 10.0f, x - 0.5f, y + 3.0f, 1.4f, nh_rgb(0x8E5F37));
            nh_triangle(pen, x + 0.8f, y - 9.0f, x + 0.8f, y + 0.4f, x + 8.4f, y + 0.4f, white);
            nh_triangle(pen, x - 1.8f, y - 7.0f, x - 1.8f, y + 0.4f, x - 7.0f, y + 0.4f, nh_rgb(0xF5D9A8));
            nh_curve(pen, hull, 6, x, y + 4.6f, 10.5f, 3.8f, nh_rgb(0xC98548));
            break;
        }
        default: {
            NhPoint top[4];

            top[0].x = x - 8.0f;
            top[0].y = y - 10.0f;
            top[1].x = x + 8.0f;
            top[1].y = y - 10.0f;
            top[2].x = x + 13.0f;
            top[2].y = y - 1.6f;
            top[3].x = x - 13.0f;
            top[3].y = y - 1.6f;
            nh_box(pen, x - 10.6f, y - 5.0f, 21.2f, 14.0f, 1.0f, nh_rgb(wall[label]));
            nh_shape(pen, top, 4, nh_rgb(roof[label]));
            nh_line(pen, x - 12.4f, y - 1.6f, x + 12.4f, y - 1.6f, 1.6f, nh_rgb(roof[label]));
            nh_box(pen, x + 3.4f, y + 2.0f, 4.6f, 7.0f, 1.2f, nh_rgb(0x9A6A3F));
            nh_box(pen, x - 8.4f, y + 2.0f, 6.4f, 4.4f, 0.8f, nh_rgb(0x9FDCE8));
            nh_oval(pen, x, y - 4.6f, 5.8f, 5.8f, white);
            draw_glyph(pen, label, x, y - 4.6f, 0.72f, nh_rgb(roof[label]), white);
            break;
        }
    }
}

/* For players who aren't here: a plain face */
static void draw_plain_face(NhPen* pen, const Place* place, f32 x, f32 y, f32 s) {
    NhColor ink = nh_rgb(NH_BROWN_DARK);

    nh_oval(pen, x, y, 7.4f * s, 7.0f * s, nh_rgb(0xF9D3AE));
    nh_oval(pen, x, y - 5.0f * s, 7.6f * s, 3.4f * s, nh_rgb(place->girl ? 0xE77F9C : 0x5FA8D8));
    nh_oval(pen, x - 2.6f * s, y + 0.8f * s, 1.0f * s, 1.5f * s, ink);
    nh_oval(pen, x + 2.6f * s, y + 0.8f * s, 1.0f * s, 1.5f * s, ink);
}

static void draw_pin(NhPen* pen, f32 x, f32 y) {
    static const NhPoint shape[] = { { 0.0f, -1.0f },  { 0.66f, -0.86f }, { 0.96f, -0.36f }, { 0.74f, 0.16f },
                                     { 0.22f, 0.68f }, { 0.0f, 1.0f },    { -0.22f, 0.68f }, { -0.74f, 0.16f },
                                     { -0.96f, -0.36f }, { -0.66f, -0.86f } };

    nh_oval(pen, x, y + 0.4f, 3.2f, 1.4f, nh_rgba(0x2E4A34, 90));
    nh_curve(pen, shape, ARRAY_COUNT(shape), x, y - 12.0f, 10.4f, 12.6f, nh_rgb(0xFFFFFF));
    nh_curve(pen, shape, ARRAY_COUNT(shape), x, y - 12.2f, 9.2f, 11.2f, nh_rgb(0xF47B20));
    nh_oval(pen, x, y - 15.8f, 6.8f, 6.8f, nh_rgb(0xFFF6DF));
}

static void text(GAME* game, const u8* str, int len, f32 x, f32 y, f32 scale, u32 rgb) {
    NhColor c = nh_rgb(rgb);

    mFont_SetLineStrings(game, (u8*)str, len, x, y, c.r, c.g, c.b, 255, FALSE, TRUE, scale, scale, mFont_MODE_POLY);
}

static f32 text_width(const u8* str, int len, f32 scale) {
    return scale * (f32)mFont_GetStringWidth((u8*)str, len, TRUE);
}

static void draw_ground(GRAPH* graph, f32 oy) {
    static const Gfx mode[] = {
        gsDPPipeSync(),
        gsSPLoadGeometryMode(G_SHADE | G_SHADING_SMOOTH | G_DECAL_LEQUAL),
        gsDPSetOtherMode(G_AD_DISABLE | G_CD_DISABLE | G_CK_NONE | G_TC_FILT | G_TF_BILERP | G_TT_NONE | G_TL_TILE |
                             G_TD_CLAMP | G_TP_PERSP | G_CYC_1CYCLE | G_PM_NPRIMITIVE,
                         G_AC_NONE | G_ZS_PRIM | G_RM_XLU_SURF | G_RM_XLU_SURF2),
        gsSPTexture(0, 0, 0, G_TX_RENDERTILE, G_ON),
        gsDPSetCombineLERP(0, 0, 0, TEXEL0, 0, 0, 0, TEXEL0, 0, 0, 0, TEXEL0, 0, 0, 0, TEXEL0),
        gsSPEndDisplayList(),
    };
    Vtx* v = GRAPH_ALLOC_TYPE(graph, Vtx, 4);
    f32 w = (f32)NH_GROUND_UNITS_X * UNIT;
    f32 h = (f32)NH_GROUND_UNITS_Z * UNIT;
    Gfx* gfx;
    int i;

    if (v == NULL) {
        return;
    }
    memset(v, 0, sizeof(Vtx) * 4);
    for (i = 0; i < 4; i++) {
        f32 x = MAP_X - PAD_PX + ((i & 1) ? w : 0.0f);
        f32 y = MAP_Y - PAD_PX + oy + ((i & 2) ? h : 0.0f);

        v[i].v.ob[0] = (s16)((x - 160.0f) * 16.0f);
        v[i].v.ob[1] = (s16)((120.0f - y) * 16.0f);
        v[i].v.tc[0] = (s16)((i & 1) ? NH_GROUND_UNITS_X * 8 * 32 : 0);
        v[i].v.tc[1] = (s16)((i & 2) ? NH_GROUND_UNITS_Z * 8 * 32 : 0);
        v[i].v.cn[0] = v[i].v.cn[1] = v[i].v.cn[2] = v[i].v.cn[3] = 255;
    }

    Matrix_push();
    Matrix_translate(0.0f, 0.0f, 140.0f, MTX_LOAD);
    OPEN_DISP(graph);
    gfx = NOW_POLY_OPA_DISP;
    gSPDisplayList(gfx++, mode);
    gDPSetTextureAdjustMode(gfx++, G_TA_DOLPHIN);
    gSPMatrix(gfx++, _Matrix_to_Mtx_new(graph), G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_MODELVIEW);
    gDPSetTextureImage_Dolphin(gfx++, G_IM_FMT_RGBA, G_IM_SIZ_16b, NH_GROUND_UNITS_Z * 8, NH_GROUND_UNITS_X * 8,
                               pc_nh_ground_picture());
    gDPSetTile_Dolphin(gfx++, G_DOLPHIN_TLUT_DEFAULT_MODE, 0, 0, GX_CLAMP, GX_CLAMP, 0, 0);
    gSPVertex(gfx++, v, 4, 0);
    gSP2Triangles(gfx++, 0, 1, 2, 0, 1, 3, 2, 0);
    gDPSetTextureAdjustMode(gfx++, G_TA_N64);
    gDPPipeSync(gfx++);
    SET_POLY_OPA_DISP(gfx);
    CLOSE_DISP(graph);
    Matrix_pull();
}

static void draw_page(NhPen* pen, f32 oy, int name_width) {
    static const f32 waves[][2] = { { 30.0f, 22.0f },   { 262.0f, 26.0f },  { 306.0f, 12.0f }, { 12.0f, 232.0f },
                                    { 60.0f, 224.0f },  { 250.0f, 226.0f }, { 84.0f, 120.0f }, { 243.0f, 150.0f },
                                    { -40.0f, 60.0f },  { -80.0f, 150.0f }, { -30.0f, 190.0f }, { 352.0f, 50.0f },
                                    { 396.0f, 130.0f }, { 350.0f, 200.0f }, { -110.0f, 30.0f }, { 430.0f, 210.0f } };
    static const NhPoint panel[] = { { 0.0f, -1.0f },   { 0.7f, -0.985f },  { 0.97f, -0.90f }, { 1.0f, -0.4f },
                                     { 0.96f, 0.2f },   { 1.0f, 0.7f },     { 0.90f, 0.95f },  { 0.4f, 0.99f },
                                     { -0.3f, 0.97f },  { -0.88f, 0.96f },  { -1.0f, 0.75f },  { -0.965f, 0.1f },
                                     { -1.0f, -0.5f },  { -0.93f, -0.93f }, { -0.5f, -0.98f } };
    f32 half = MAX(0.5f * (f32)name_width + 14.0f, 40.0f);
    int i;

    nh_box(pen, -500.0f, oy - 300.0f, 1320.0f, 545.0f, 0.1f, nh_rgb(PAGE_COLOR));
    for (i = 0; i < ARRAY_COUNT(waves); i++) {
        f32 x = waves[i][0] + 1.5f * sinf(page_time * 0.02f + (f32)i);
        f32 y = waves[i][1] + oy;
        NhColor c = nh_rgba(0xFFFFFF, 70);

        nh_line(pen, x - 6.0f, y, x - 3.0f, y - 2.0f, 1.2f, c);
        nh_line(pen, x - 3.0f, y - 2.0f, x, y, 1.2f, c);
        nh_line(pen, x, y, x + 3.0f, y - 2.0f, 1.2f, c);
        nh_line(pen, x + 3.0f, y - 2.0f, x + 6.0f, y, 1.2f, c);
    }
    nh_curve(pen, panel, ARRAY_COUNT(panel), 40.5f, oy + 131.0f, 38.0f, 98.0f, nh_rgb(PANEL_COLOR));

    /* the ribbon with the town's name */
    for (i = -1; i <= 1; i += 2) {
        NhPoint tail[5];
        f32 side = (f32)i;

        tail[0].x = 160.0f + side * (half - 8.0f);
        tail[0].y = oy + 10.0f;
        tail[1].x = 160.0f + side * (half + 15.0f);
        tail[1].y = oy + 10.0f;
        tail[2].x = 160.0f + side * (half + 9.0f);
        tail[2].y = oy + 19.0f;
        tail[3].x = 160.0f + side * (half + 15.0f);
        tail[3].y = oy + 28.0f;
        tail[4].x = 160.0f + side * (half - 8.0f);
        tail[4].y = oy + 28.0f;
        /* the notch bends inward, so it takes two shapes */
        nh_triangle(pen, tail[0].x, tail[0].y, tail[1].x, tail[1].y, tail[2].x, tail[2].y, nh_rgb(0xE0A92B));
        nh_triangle(pen, tail[4].x, tail[4].y, tail[3].x, tail[3].y, tail[2].x, tail[2].y, nh_rgb(0xE0A92B));
        nh_triangle(pen, tail[0].x, tail[0].y, tail[2].x, tail[2].y, tail[4].x, tail[4].y, nh_rgb(0xE0A92B));
        nh_triangle(pen, 160.0f + side * half, oy + 25.0f, 160.0f + side * (half - 7.0f), oy + 25.0f,
                    160.0f + side * (half - 7.0f), oy + 28.4f, nh_rgb(0xA97A17));
    }
    nh_box(pen, 160.0f - half, oy + 6.0f, 2.0f * half, 19.0f, 2.5f, nh_rgb(0xFBD75B));
}

/* What the bubble over the picked place says */
static int bubble_lines(mMP_Ovl_c* map_ovl, const Place** lines, f32* x, f32* y) {
    int count = 0;
    int i;

    if (zone == ZONE_ACRES) {
        for (i = 0; i < resident_num + building_num && count < 5; i++) {
            const Place* place = i < resident_num ? &residents[i] : &buildings[i - resident_num];

            if ((int)(place->x / 16.0f) == map_ovl->sel_bx && (int)(place->z / 16.0f) == map_ovl->sel_bz) {
                lines[count++] = place;
            }
        }
        *x = MAP_X + ACRE * ((f32)map_ovl->sel_bx + 0.5f);
        *y = MAP_Y + ACRE * (f32)map_ovl->sel_bz + 2.0f;
    } else {
        lines[count++] = zone == ZONE_RESIDENTS ? &residents[picked] : &buildings[picked];
        map_place(lines[0], x, y);
        *y -= 6.0f;
    }

    return count;
}

void pc_nh_map_draw(Submenu* submenu, GAME* game, f32 pos_y) {
    static const u8 letters[] = "ABCDEF12345";
    static const u8 title[] = "Residents";
    static const u8 close[] = "Close";
    static const u8 b_button[] = "B";
    mMP_Ovl_c* map_ovl = submenu->overlay->map_ovl;
    GRAPH* graph = game->graph;
    f32 oy = -pos_y;
    u8* land = Save_Get(land_info).name;
    int name_width = (int)text_width(land, map_ovl->land_name_str_len, 1.1f);
    const Place* lines[5];
    const Place* picked_place = zone == ZONE_RESIDENTS   ? &residents[picked]
                                : zone == ZONE_BUILDINGS ? &buildings[picked]
                                                         : NULL;
    int line_num;
    f32 bx;
    f32 by;
    f32 bw = 0.0f;
    f32 bh;
    f32 x;
    f32 y;
    f32 hand_x;
    f32 hand_y;
    f32 head = MIN(1.0f, resident_step() / 25.0f);
    NhPen pen;
    int i;

    page_time += (f32)graph->dt_num_60fps_frames;
    if (page_time > 36000.0f) {
        page_time = 0.0f;
    }

    /* The page, the lists and what lies under the heads */
    nh_begin(&pen, graph, mFont_MODE_POLY);
    draw_page(&pen, oy, name_width);
    for (i = 0; i < resident_num; i++) {
        resident_place(i, &x, &y);
        if (&residents[i] == picked_place) {
            draw_home(&pen, x, y + oy - 1.0f, 2.75f, nh_rgb(0xFFFFFF));
            draw_home(&pen, x, y + oy - 1.0f, 2.5f, nh_rgb(PICK_COLOR));
        }
        if (residents[i].animal < 0 && residents[i].player != 0) {
            draw_plain_face(&pen, &residents[i], x, y + oy, 1.1f * head);
        }
    }
    for (i = 0; i < building_num; i++) {
        building_place(i, &x, &y);
        draw_building(&pen, buildings[i].label, x, y + oy, &buildings[i] == picked_place);
    }
    nh_end(&pen);

    draw_ground(graph, oy);

    /* Marks on the map */
    nh_begin(&pen, graph, mFont_MODE_POLY);
    if (zone == ZONE_ACRES) {
        x = MAP_X + ACRE * (f32)map_ovl->sel_bx;
        y = MAP_Y + ACRE * (f32)map_ovl->sel_bz + oy;
        nh_box(&pen, x, y, ACRE, ACRE, 4.0f, nh_rgba(0xFFF3B0, 120 + (int)(35.0f * sinf(page_time * 0.09f))));
    }
    for (i = 0; i < resident_num; i++) {
        map_place(&residents[i], &x, &y);
        if (&residents[i] != picked_place) {
            draw_home(&pen, x, y + oy, 1.12f, nh_rgb(0xFFFFFF));
            draw_home(&pen, x, y + oy, 0.86f, nh_rgb(residents[i].animal < 0 ? 0xF4994A : HOME_COLOR));
        }
    }
    for (i = 0; i < building_num; i++) {
        map_place(&buildings[i], &x, &y);
        nh_oval(&pen, x, y + oy, 6.2f, 6.2f, nh_rgb(&buildings[i] == picked_place ? 0xFFFFFF : MARK_COLOR));
        if (&buildings[i] == picked_place) {
            nh_oval(&pen, x, y + oy, 7.6f, 7.6f, nh_rgb(0xFFFFFF));
            nh_oval(&pen, x, y + oy, 6.6f, 6.6f, nh_rgb(PICK_COLOR));
        }
        draw_glyph(&pen, buildings[i].label, x, y + oy, 0.78f, nh_rgb(0xFFFFFF),
                   nh_rgb(&buildings[i] == picked_place ? PICK_COLOR : MARK_COLOR));
    }
    if (zone == ZONE_RESIDENTS) {
        map_place(picked_place, &x, &y);
        draw_home(&pen, x, y + oy, 1.9f, nh_rgb(0xFFFFFF));
        draw_home(&pen, x, y + oy, 1.6f, nh_rgb(PICK_COLOR));
    }
    draw_pin(&pen, MAP_X + here_x * UNIT, MAP_Y + here_z * UNIT + oy);
    nh_end(&pen);

    /* Heads */
    for (i = 0; i < resident_num; i++) {
        resident_place(i, &x, &y);
        if (residents[i].animal >= 0 || residents[i].player == 0) {
            pc_nh_head_draw(game, residents[i].animal, x, y + oy, head);
        }
    }
    pc_nh_head_draw(game, -1, MAP_X + here_x * UNIT, MAP_Y + here_z * UNIT + oy - 15.8f, 0.55f);
    submenu->overlay->setup_view_proc(submenu, graph, FALSE);

    /* The name of what is picked, and the hand */
    line_num = bubble_lines(map_ovl, lines, &bx, &by);
    by += oy;
    for (i = 0; i < line_num; i++) {
        bw = MAX(bw, text_width(lines[i]->name, lines[i]->len, 0.875f));
    }
    bw = line_num == 0 ? 30.0f : bw + 18.0f;
    bh = 13.0f * (f32)MAX(line_num, 1) + 5.0f;
    y = MAP_Y + here_z * UNIT + oy;
    if (fabsf(bx - (MAP_X + here_x * UNIT)) < 0.5f * bw + 4.0f && by > y - 26.0f && by - 5.0f - bh < y) {
        by = y - 26.0f; /* over the pin */
    }
    if (by - bh - 5.0f < oy + 2.0f) {
        by = oy + bh + 7.0f; /* stays on the page, over the ribbon at most */
    }

    nh_begin(&pen, graph, mFont_MODE_POLY);
    nh_triangle(&pen, bx - 4.0f, by - 6.0f, bx + 4.0f, by - 6.0f, bx, by, nh_rgb(NH_CREAM));
    nh_box(&pen, bx - 0.5f * bw, by - 5.0f - bh + 0.8f, bw, bh, 8.0f, nh_rgba(0x2E4A34, 70));
    nh_box(&pen, bx - 0.5f * bw, by - 5.0f - bh, bw, bh, 8.0f, nh_rgb(NH_CREAM));
    nh_oval(&pen, 273.0f, oy + 230.0f, 5.6f, 5.6f, nh_rgb(INK));
    nh_end(&pen);

    submenu->overlay->set_char_matrix_proc(graph);
    text(game, land, map_ovl->land_name_str_len, 160.0f - 0.5f * (f32)name_width, oy + 7.0f, 1.1f, 0x6B4A1E);
    text(game, title, sizeof(title) - 1, 40.5f - 0.5f * text_width(title, sizeof(title) - 1, 0.8f), oy + 36.0f, 0.8f,
         0xF3FFFB);
    for (i = 0; i < FG_BLOCK_Z_NUM; i++) {
        text(game, &letters[i], 1, MAP_X - PAD_PX - 4.0f, MAP_Y + ACRE * ((f32)i + 0.5f) - 6.0f + oy, 0.75f, INK);
    }
    for (i = 0; i < FG_BLOCK_X_NUM; i++) {
        text(game, &letters[6 + i], 1, MAP_X + ACRE * ((f32)i + 0.5f) - 3.0f, MAP_Y + ACRE * 6.0f + 6.0f + oy, 0.75f, INK);
    }
    text(game, b_button, 1, 270.4f, oy + 224.6f, 0.7f, 0xFFFFFF);
    text(game, close, sizeof(close) - 1, 281.0f, oy + 224.0f, 0.75f, INK);
    if (line_num == 0) {
        u8 acre[3];

        acre[0] = letters[map_ovl->sel_bz];
        acre[1] = '-';
        acre[2] = letters[6 + map_ovl->sel_bx];
        text(game, acre, 3, bx - 0.5f * text_width(acre, 3, 0.875f), by - 5.0f - bh + 2.5f, 0.875f, NH_BROWN_DARK);
    }
    for (i = 0; i < line_num; i++) {
        text(game, lines[i]->name, lines[i]->len, bx - 0.5f * text_width(lines[i]->name, lines[i]->len, 0.875f),
             by - 5.0f - bh + 2.5f + 13.0f * (f32)i, 0.875f, NH_BROWN_DARK);
    }

#ifdef MOUSE_INPUT
    if (acgc_pointer_frame()->visible) {
        return; /* the mouse has a hand of its own */
    }
#endif
    if (zone == ZONE_ACRES) {
        hand_x = MAP_X + ACRE * ((f32)map_ovl->sel_bx + 0.72f);
        hand_y = MAP_Y + ACRE * ((f32)map_ovl->sel_bz + 0.72f);
    } else {
        (zone == ZONE_RESIDENTS ? resident_place : building_place)(picked, &hand_x, &hand_y);
        hand_x += 6.0f;
        hand_y += 6.0f;
    }
    nh_begin(&pen, graph, mFont_MODE_POLY);
    nh_transform(&pen, hand_x, hand_y + oy, 1.0f, -125.0f);
    pc_nh_draw_hand(&pen, hand_x, hand_y + oy, 1.1f);
    nh_end(&pen);
}
