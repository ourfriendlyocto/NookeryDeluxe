/* pc_museum_save.c - The town's constellations and cups of coffee. See pc_museum_save.h. */
#include "pc_museum_save.h"

#include "m_common_data.h"

#include <string.h>

/* Bytes only, as this is copied to and from disk as it is. A star is its column and row in the sky, col * 16 + row. */
typedef struct {
    u8 name[PC_CONST_NAME_LEN];
    u8 owner; /* and 0x80 when there is one */
    u8 link_num;
    u8 link[PC_CONST_LINKS][2][2];
} SavedConstellation;

typedef struct {
    u8 year[2], month, day, cups[2];
} SavedCup;

typedef struct {
    u8 magic[4];
    u8 land_id[2];
    u8 celeste[2];
    u8 land_name[LAND_NAME_SIZE];
    SavedCup cup[PLAYER_NUM - 1];
    SavedConstellation constellation[PC_CONST_MAX];
} MuseumSave;

#define MAGIC "ACMU"
/* the town flag (pc_town_flag.c) and the gyroids' nicknames (pc_extra_msg.c) are behind it, the storage in front */
#define SPACE_BEHIND 0x450
#define STORAGE_SPACE 0x1400
_Static_assert(sizeof(MuseumSave) + SPACE_BEHIND + STORAGE_SPACE <= sizeof(Save) - sizeof(Save_t), "no room left");
_Static_assert(PLAYER_NUM - 1 >= 3, "a cup for each player");

static MuseumSave s_seen; /* what s_data was made from */
static pc_museum_save_c s_data;

static u16 get16(const u8* p) {
    return (u16)(p[0] << 8 | p[1]);
}

static void put16(u8* p, u16 value) {
    p[0] = (u8)(value >> 8);
    p[1] = (u8)value;
}

static MuseumSave* saved(void) {
    return (MuseumSave*)((u8*)Common_GetPointer(save) + sizeof(Save) - SPACE_BEHIND - sizeof(MuseumSave));
}

static int is_this_town(const MuseumSave* save) {
    const mLd_land_info_c* land = Save_GetPointer(land_info);

    return memcmp(save->magic, MAGIC, sizeof(save->magic)) == 0 && get16(save->land_id) == land->id &&
           memcmp(save->land_name, land->name, sizeof(save->land_name)) == 0;
}

static void unpack(const MuseumSave* save) {
    int i;
    int k;

    memset(&s_data, 0, sizeof(s_data));
    if (!is_this_town(save)) {
        return;
    }
    memcpy(s_data.celeste, save->celeste, sizeof(s_data.celeste));
    for (i = 0; i < ARRAY_COUNT(save->cup); i++) {
        s_data.cup[i].year = get16(save->cup[i].year);
        s_data.cup[i].month = save->cup[i].month;
        s_data.cup[i].day = save->cup[i].day;
        s_data.cup[i].cups = get16(save->cup[i].cups);
    }
    for (i = 0; i < PC_CONST_MAX; i++) {
        const SavedConstellation* src = &save->constellation[i];
        pc_constellation_c* dst = &s_data.constellation[i];

        dst->used = (src->owner & 0x80) != 0 && src->link_num > 0 && src->link_num <= PC_CONST_LINKS;
        if (!dst->used) {
            continue;
        }
        dst->owner = src->owner & 0x7F;
        dst->link_num = src->link_num;
        memcpy(dst->name, src->name, sizeof(dst->name));
        for (k = 0; k < dst->link_num * 2; k++) {
            const u16 star = get16(src->link[k / 2][k % 2]);

            dst->link[k / 2][k % 2].col = (s16)((star >> 4) % PC_CONST_COLS);
            dst->link[k / 2][k % 2].row = (s16)(star & 15);
        }
    }
}

pc_museum_save_c* pc_museum_save(void) {
    const MuseumSave* save = saved();

    /* another town was loaded, or this one again */
    if (memcmp(&s_seen, save, sizeof(s_seen)) != 0) {
        s_seen = *save;
        unpack(save);
    } else if (!is_this_town(save)) {
        memset(&s_data, 0, sizeof(s_data));
    }
    return &s_data;
}

void pc_museum_save_changed(void) {
    MuseumSave* save = saved();
    const mLd_land_info_c* land = Save_GetPointer(land_info);
    int i;
    int k;

    memset(save, 0, sizeof(*save));
    memcpy(save->magic, MAGIC, sizeof(save->magic));
    put16(save->land_id, land->id);
    memcpy(save->land_name, land->name, sizeof(save->land_name));
    memcpy(save->celeste, s_data.celeste, sizeof(save->celeste));
    for (i = 0; i < ARRAY_COUNT(save->cup); i++) {
        put16(save->cup[i].year, s_data.cup[i].year);
        save->cup[i].month = s_data.cup[i].month;
        save->cup[i].day = s_data.cup[i].day;
        put16(save->cup[i].cups, s_data.cup[i].cups);
    }
    for (i = 0; i < PC_CONST_MAX; i++) {
        const pc_constellation_c* src = &s_data.constellation[i];
        SavedConstellation* dst = &save->constellation[i];

        if (!src->used) {
            continue;
        }
        dst->owner = (u8)(src->owner | 0x80);
        dst->link_num = src->link_num;
        memcpy(dst->name, src->name, sizeof(dst->name));
        for (k = 0; k < src->link_num * 2; k++) {
            put16(dst->link[k / 2][k % 2], (u16)(src->link[k / 2][k % 2].col << 4 | src->link[k / 2][k % 2].row));
        }
    }
    s_seen = *save;
}
