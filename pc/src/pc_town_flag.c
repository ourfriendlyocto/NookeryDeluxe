/* pc_town_flag.c - The flagpole beside the station. See pc_town_flag.h. */
#include "pc_town_flag.h"

#include "m_common_data.h"
#include "m_event.h"
#include "m_field_info.h"
#include "m_land.h"
#include "m_name_table.h"
#include "m_needlework.h"

#include <string.h>

#define FLAG_MAGIC "ACFL"

/* Bytes only, like the wardrobe storage at the other end of the same spare space. */
typedef struct {
    u8 magic[4];
    u8 land_id[2];
    u8 land_name[LAND_NAME_SIZE];
    u8 palette;
    u8 unused[17];
    u8 texture[mNW_DESIGN_TEX_SIZE];
} TownFlag;

_Static_assert(sizeof(TownFlag) + 0x1400 <= sizeof(Save) - sizeof(Save_t), "no room left beside the storage");

/* The texture has to be aligned the way the renderer expects any pattern to be. */
ATTRIBUTE_ALIGN(32) static u8 l_texture[mNW_DESIGN_TEX_SIZE];

static TownFlag* saved_flag(void) {
    return (TownFlag*)((u8*)Common_GetPointer(save) + sizeof(Save) - sizeof(TownFlag));
}

static int is_set(const TownFlag* flag) {
    const mLd_land_info_c* land = Save_GetPointer(land_info);

    return memcmp(flag->magic, FLAG_MAGIC, sizeof(flag->magic)) == 0 && flag->land_id[0] == (u8)(land->id >> 8) &&
           flag->land_id[1] == (u8)land->id && memcmp(flag->land_name, land->name, sizeof(flag->land_name)) == 0 &&
           flag->palette < mNW_PALETTE_NUM;
}

void pc_town_flag_scene_init(void) {
    /* Right of the station steps. The rest is for towns where something already grows or lies there. */
    static const u8 spots[][2] = { { 12, 7 }, { 11, 7 }, { 12, 8 }, { 12, 6 }, { 13, 7 }, { 11, 8 }, { 12, 9 } };
    mActor_name_t(*units)[UT_X_NUM] = NULL;
    int bx;
    int x;
    int z;
    int i;

    if (Save_Get(scene_no) != SCENE_FG || mLd_PlayerManKindCheck() || mEv_CheckTitleDemo() != mEv_TITLEDEMO_NONE) {
        return;
    }

    for (bx = 0; bx < FG_BLOCK_X_NUM && units == NULL; bx++) {
        mActor_name_t(*items)[UT_X_NUM] = Save_Get(fg[0][bx]).items;

        for (z = 0; z < UT_Z_NUM; z++) {
            for (x = 0; x < UT_X_NUM; x++) {
                if (items[z][x] == FLAG) {
                    return; /* already up */
                }
                if (items[z][x] == TRAIN_STATION) {
                    units = items;
                }
            }
        }
    }
    if (units == NULL) {
        return;
    }

    for (i = 0; i < ARRAY_COUNT(spots); i++) {
        mActor_name_t* item = &units[spots[i][1]][spots[i][0]];

        if (*item == EMPTY_NO) {
            *item = FLAG;
            return;
        }
    }
}

int pc_town_flag_is_town(const ACTOR* actor) {
    int bx;
    int bz;

    return mFI_Wpos2BlockNum(&bx, &bz, actor->home.position) && bz <= FG_BLOCK_Z_NUM;
}

int pc_town_flag_can_change(const ACTOR* actor) {
    return !pc_town_flag_is_town(actor) || (!mLd_PlayerManKindCheck() && !mEv_CheckFirstIntro());
}

u8* pc_town_flag_get(int* palette) {
    const TownFlag* flag = saved_flag();

    if (!is_set(flag)) {
        return NULL;
    }
    memcpy(l_texture, flag->texture, sizeof(l_texture));
    *palette = flag->palette;
    return l_texture;
}

void pc_town_flag_set(const u8* texture, int palette) {
    const mLd_land_info_c* land = Save_GetPointer(land_info);
    TownFlag* flag = saved_flag();

    memset(flag, 0, sizeof(*flag));
    memcpy(flag->magic, FLAG_MAGIC, sizeof(flag->magic));
    flag->land_id[0] = (u8)(land->id >> 8);
    flag->land_id[1] = (u8)land->id;
    memcpy(flag->land_name, land->name, sizeof(flag->land_name));
    flag->palette = (u8)palette;
    memcpy(flag->texture, texture, sizeof(flag->texture));
}
