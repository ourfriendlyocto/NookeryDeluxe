#include "pc_storage.h"

#include "m_common_data.h"
#include "m_field_info.h"
#include "m_font.h"
#include "m_name_table.h"
#include "m_private.h"
#include "pc_settings.h"

#include <string.h>

#define STORAGE_MAGIC "ACWS"
#define STORAGE_VERSION 1

/* Bytes only: this is copied to and from disk as it is, so numbers are kept in the disk's byte order. */
typedef struct {
    u8 player_name[PLAYER_NAME_LEN];
    u8 land_name[LAND_NAME_SIZE];
    u8 player_id[2];
    u8 land_id[2];
    u8 page_name[PC_STORAGE_PAGE_NUM][PC_STORAGE_NAME_LEN];
    u8 item[PC_STORAGE_PAGE_NUM][PC_STORAGE_PAGE_SIZE][2];
} PlayerStorage;

typedef struct {
    u8 magic[4];
    u8 version[2];
    u8 land_id[2];
    u8 land_name[LAND_NAME_SIZE];
    PlayerStorage player[PLAYER_NUM];
} Storage;

_Static_assert(sizeof(Storage) <= sizeof(Save) - sizeof(Save_t), "storage does not fit in the save's spare space");
_Static_assert(EMPTY_NO == 0, "a cleared slot must be empty");

static u16 get16(const u8* p) {
    return (u16)((p[0] << 8) | p[1]);
}

static void put16(u8* p, u16 value) {
    p[0] = (u8)(value >> 8);
    p[1] = (u8)value;
}

static void reset_player(PlayerStorage* storage, const PersonalID_c* id) {
    int page;

    memset(storage, 0, sizeof(*storage));
    memcpy(storage->player_name, id->player_name, sizeof(storage->player_name));
    memcpy(storage->land_name, id->land_name, sizeof(storage->land_name));
    put16(storage->player_id, id->player_id);
    put16(storage->land_id, id->land_id);

    for (page = 0; page < PC_STORAGE_PAGE_NUM; page++) {
        memset(storage->page_name[page], CHAR_SPACE, PC_STORAGE_NAME_LEN);
        memcpy(storage->page_name[page], "Storage", 7);
        storage->page_name[page][8] = (u8)('1' + page);
    }
}

/* The current player's storage, cleared if the space belonged to another town or to someone who moved out. */
static PlayerStorage* player_storage(void) {
    Storage* storage = (Storage*)((u8*)Common_GetPointer(save) + sizeof(Save_t));
    const mLd_land_info_c* land = Save_GetPointer(land_info);
    const PersonalID_c* id;
    PlayerStorage* mine;
    int player_no = Common_Get(player_no);

    if (player_no < 0 || player_no >= PLAYER_NUM) {
        return NULL;
    }

    id = &Save_Get(private_data[player_no]).player_ID;
    if (mPr_NullCheckPersonalID((PersonalID_c*)id)) {
        return NULL;
    }

    if (memcmp(storage->magic, STORAGE_MAGIC, sizeof(storage->magic)) != 0 ||
        get16(storage->version) != STORAGE_VERSION || get16(storage->land_id) != land->id ||
        memcmp(storage->land_name, land->name, sizeof(storage->land_name)) != 0) {
        memset(storage, 0, sizeof(*storage));
        memcpy(storage->magic, STORAGE_MAGIC, sizeof(storage->magic));
        put16(storage->version, STORAGE_VERSION);
        put16(storage->land_id, land->id);
        memcpy(storage->land_name, land->name, sizeof(storage->land_name));
    }

    mine = &storage->player[player_no];
    if (get16(mine->player_id) != id->player_id || get16(mine->land_id) != id->land_id ||
        memcmp(mine->player_name, id->player_name, sizeof(mine->player_name)) != 0 ||
        memcmp(mine->land_name, id->land_name, sizeof(mine->land_name)) != 0) {
        reset_player(mine, id);
    }

    return mine;
}

static u8* slot(int page, int idx) {
    PlayerStorage* storage = player_storage();

    if (storage == NULL || page < 0 || page >= PC_STORAGE_PAGE_NUM || idx < 0 || idx >= PC_STORAGE_PAGE_SIZE) {
        return NULL;
    }
    return storage->item[page][idx];
}

int pc_storage_is_available(void) {
    /* The island cottage is shared by everyone in town, so its furniture keeps its own items. */
    return g_pc_settings.wardrobe_storage && Common_Get(field_type) == mFI_FIELDTYPE2_PLAYER_ROOM &&
           Save_Get(scene_no) != SCENE_COTTAGE_MY && player_storage() != NULL;
}

int pc_storage_can_store(mActor_name_t item, u32 item_cond) {
    if (item == EMPTY_NO) {
        return TRUE;
    }

    /* Turnips would never spoil in here. The rest belong to an errand or an event. */
    return item_cond == mPr_ITEM_COND_NORMAL &&
           !(ITEM_NAME_GET_TYPE(item) == NAME_TYPE_ITEM1 && ITEM_NAME_GET_CAT(item) == ITEM1_CAT_KABU) &&
           !ITEM_IS_EXERCISE_CARD(item) && item != ITM_KNIFE_AND_FORK && !ITEM_IS_WISP(item);
}

mActor_name_t pc_storage_get(int page, int idx) {
    const u8* p = slot(page, idx);

    return p != NULL ? (mActor_name_t)get16(p) : EMPTY_NO;
}

void pc_storage_set(int page, int idx, mActor_name_t item) {
    u8* p = slot(page, idx);

    if (p != NULL) {
        put16(p, item);
    }
}

u8* pc_storage_page_name(int page) {
    static u8 none[PC_STORAGE_NAME_LEN];
    PlayerStorage* storage = player_storage();

    if (storage == NULL || page < 0 || page >= PC_STORAGE_PAGE_NUM) {
        memset(none, CHAR_SPACE, sizeof(none));
        return none;
    }
    return storage->page_name[page];
}

int pc_storage_find_empty(int first_page, int* page, int* idx) {
    int i;

    if (player_storage() == NULL) {
        return FALSE;
    }

    /* -1 stands for the preferred page. */
    for (i = -1; i < PC_STORAGE_PAGE_NUM; i++) {
        int check = i < 0 ? first_page : i;
        int j;

        for (j = 0; j < PC_STORAGE_PAGE_SIZE; j++) {
            if (pc_storage_get(check, j) == EMPTY_NO) {
                *page = check;
                *idx = j;
                return TRUE;
            }
        }
    }

    return FALSE;
}

int pc_storage_put(mActor_name_t item, int first_page) {
    int page;
    int idx;

    if (!pc_storage_find_empty(first_page, &page, &idx)) {
        return FALSE;
    }
    pc_storage_set(page, idx, item);
    return TRUE;
}
