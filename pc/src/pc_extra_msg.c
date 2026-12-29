/* pc_extra_msg.c - Lines that characters say on top of what is on the disc. See pc_extra_msg.h. */
#include "pc_extra_msg.h"

#include "m_choice.h"
#include "m_common_data.h"
#include "m_font.h"
#include "m_home.h"
#include "m_house.h"
#include "m_item_name.h"
#include "m_msg.h"
#include "m_msg_data.h"
#include "m_museum_display.h"
#include "m_private.h"
#include "m_shop.h"

#include <string.h>

#define CODE "\x7F"
#define NL "\xCD"
/* Wait for a button, then clear the window. */
#define PAGE CODE "\x04" CODE "\x02"
#define PAUSE CODE "\x03\x14"
#define GREEN(n) CODE "\x50\x1E\x96\x1E" n

#define MSG_FOSSIL 0x2F65
#define MSG_GYROID_OTHER 0x0931

/* What Nook says when one of these is bought: how it is used, one message each */
#define MSG_TOOL_FIRST 0x2C13
#define MSG_TOOL_LAST 0x2C17

/* Numbers past the end of the disc's own tables */
enum { MSG_TOOL_HELP = 0x7E10, MSG_TOOL_KNOWN };
enum { STR_NICKNAME = 0x7E10, STR_TOOL_HELP, STR_TOOL_KNOWN };
_Static_assert(STR_NICKNAME >= mChoice_SELECT_STR_NUM && MSG_TOOL_HELP >= MSG_MAX, "numbers overlap the disc's");

/* These have zeros in them, so their size counts rather than strlen */
static const char text_new_catch[] =
    PAGE
    "Hey, that's a " GREEN("\x09") "new catch!" NL
    "I've never caught one of these" NL
    "before!";

static const char text_shop_nook[] =
    "Oh, that one? It doesn't look" NL
    "like you " GREEN("\x08") "own this yet, hm?" PAGE;

static const char text_shop[] =
    "Ooh! It doesn't look like you" NL
    GREEN("\x08") "own this yet!" PAGE;

static const char text_fossil[] =
    CODE "\x72" CODE "\x09\x00\x00\x07"
    "Hoo! An unexamined fossil!" NL
    "And with all you've donated," NL
    "I've earned my certification" NL
    "at long last!" PAGE
    "Allow me to take a look..." NL
    "Hmm." PAUSE "." PAUSE "." PAUSE " Hoo hoo." PAUSE "." PAUSE "." PAGE
    "Eureka! Beyond all doubt," NL
    "this is " CODE "\x31" "!";

static const char text_tool_known[] =
    CODE "\x09\x00\x00\x15"
    "Good, saves me the trouble," NL
    "hm?" PAUSE NL
    "Use it well!";

static u8 s_tool_help[mMsg_MSG_BUF_MAX];
static int s_tool_help_len;

/* What is waiting for its message */
static const char* s_text;
static int s_text_len;
static int s_msg_no;
static enum { AT_START, AT_END, INSTEAD } s_where;

static int s_menu_has_nickname;

static void ask(int msg_no, const char* text, int len, int where) {
    s_msg_no = msg_no;
    s_text = text;
    s_text_len = len - 1; /* the final zero */
    s_where = where;
}

static u8* find(u8* text, int len, const char* str, int str_len) {
    int i;

    for (i = 0; i + str_len <= len; i++) {
        if (memcmp(&text[i], str, str_len) == 0) {
            return &text[i];
        }
    }

    return NULL;
}

/* Puts the text in place of cut_len bytes at this position */
static int replace(u8* text, int len, int max, int pos, int cut_len, const char* str, int str_len) {
    if (pos < 0 || pos + cut_len > len || len - cut_len + str_len > max) {
        return len;
    }

    memmove(&text[pos + str_len], &text[pos + cut_len], len - pos - cut_len);
    memcpy(&text[pos], str, str_len);
    return len - cut_len + str_len;
}

void pc_extra_msg_new_catch(int msg_no) {
    ask(msg_no, text_new_catch, sizeof(text_new_catch), AT_END);
}

static int is_in_catalogs(mActor_name_t item) {
    if (ITEM_IS_FTR(item)) {
        return TRUE;
    }
    if (ITEM_NAME_GET_TYPE(item) != NAME_TYPE_ITEM1) {
        return FALSE;
    }

    switch (ITEM_NAME_GET_CAT(item)) {
        case ITEM1_CAT_PAPER:
        case ITEM1_CAT_CLOTH:
        case ITEM1_CAT_CARPET:
        case ITEM1_CAT_WALL:
        case ITEM1_CAT_MINIDISK:
            return TRUE;
        case ITEM1_CAT_TOOL:
            return item >= ITM_UMBRELLA_START && item < ITM_UMBRELLA_END;
        default:
            return FALSE;
    }
}

void pc_extra_msg_shop_item(int msg_no, mActor_name_t item, int is_nook) {
    if (is_in_catalogs(item) && !mSP_CollectCheck(item)) {
        if (is_nook) {
            ask(msg_no, text_shop_nook, sizeof(text_shop_nook), AT_START);
        } else {
            ask(msg_no, text_shop, sizeof(text_shop), AT_START);
        }
    } else {
        s_text = NULL;
    }
}

int pc_blathers_can_identify(void) {
    return mMmd_CountDisplayedFossil() >= PC_BLATHERS_FOSSILS;
}

mActor_name_t pc_blathers_identify(int pocket) {
    /* The same chances as fossils that come back in the mail: every other one is new to the museum, while there are
     * any */
    mActor_name_t fossil = mSP_RandomOneFossilSelect(RANDOM(2));

    if (pocket < 0 || pocket >= mPr_POCKETS_SLOT_COUNT || Now_Private->inventory.pockets[pocket] != ITM_FOSSIL ||
        !ITEM_IS_FTR(fossil)) {
        return ITM_FOSSIL;
    }

    mPr_SetPossessionItem(Now_Private, pocket, fossil, mPr_ITEM_COND_NORMAL);
    ask(MSG_FOSSIL, text_fossil, sizeof(text_fossil), INSTEAD);
    return fossil;
}

/* "May I be of further assistance?" gets a fifth choice. The disc has: door, message, go back, never mind. */
static int edit_gyroid_menu(u8* text, int len, int max) {
    static const char next[] = CODE "\x0F\x09\x32" CODE "\x10\x09\x27" CODE "\x11\x09\x33" CODE "\x12\x09\x26";
    static const char new_next[] = CODE "\x0F\x09\x32" CODE "\x10\x09\x27" CODE "\x11\x09\x27" CODE "\x12\x09\x33"; /* and the fifth */
    u8 select[2 + 5 * 2];
    u8 fifth[4] = { CHAR_CONTROL_CODE, mFont_CONT_CODE_SET_NEXT_MESSAGE_4, 0x09, 0x26 };
    u8* sel = find(text, len, CODE "\x18\x01\xF1\x02\x59", 6);
    u8* nxt = find(text, len, next, sizeof(next) - 1);
    int pos;

    s_menu_has_nickname = FALSE;
    if (sel == NULL || nxt == NULL || nxt < sel || len + 6 > max) {
        return len;
    }

    memcpy(nxt, new_next, sizeof(new_next) - 1);
    len = replace(text, len, max, (int)(nxt - text) + (int)sizeof(next) - 1, 0, (const char*)fifth, sizeof(fifth));

    pos = (int)(sel - text);
    memcpy(select, sel, 6);
    select[1] = mFont_CONT_CODE_SET_SELECT_STRING_5;
    select[6] = STR_NICKNAME >> 8;
    select[7] = STR_NICKNAME & 0xFF;
    memcpy(&select[8], &sel[6], 4);
    s_menu_has_nickname = TRUE;
    return replace(text, len, max, pos, 10, (const char*)select, sizeof(select));
}

static u8* put_code(u8* p, int code, int value) {
    *p++ = CHAR_CONTROL_CODE;
    *p++ = (u8)code;
    if (value >= 0) {
        *p++ = (u8)(value >> 8);
        *p++ = (u8)value;
    }
    return p;
}

/* "That'll be 500 Bells. Thanks much! / To use the shovel..." gets a question in the middle */
static int edit_tool_sold(int msg_no, u8* text, int len, int max) {
    static const char* const tool[] = { "shovel?", "net?", "fishing rod?", "axe?", "sign?" };
    static const char ask_1[] = PAGE CODE "\x09\x00\x00\x0B" "I have to ask, do you know" NL "how to use that ";
    const char* name = tool[msg_no - MSG_TOOL_FIRST];
    u8* page = find(text, len, CODE "\x04", 2);
    u8* help = find(text, len, CODE "\x02", 2);
    u8* p;

    if (page == NULL || help == NULL || help < page ||
        (int)(page - text) + (int)sizeof(ask_1) + (int)strlen(name) + 32 > max) {
        return len;
    }

    help += 2;
    s_tool_help_len = len - (int)(help - text);
    memcpy(s_tool_help, help, s_tool_help_len);

    p = page;
    memcpy(p, ask_1, sizeof(ask_1) - 1);
    p += sizeof(ask_1) - 1;
    memcpy(p, name, strlen(name));
    p += strlen(name);
    p = put_code(p, mFont_CONT_CODE_SET_SELECT_STRING_2, STR_TOOL_HELP);
    *p++ = (u8)(STR_TOOL_KNOWN >> 8);
    *p++ = (u8)STR_TOOL_KNOWN;
    p = put_code(p, mFont_CONT_CODE_SET_SELECT_WINDOW, -1);
    p = put_code(p, mFont_CONT_CODE_SET_NEXT_MESSAGE_0, MSG_TOOL_HELP);
    p = put_code(p, mFont_CONT_CODE_SET_NEXT_MESSAGE_1, MSG_TOOL_KNOWN);
    p = put_code(p, mFont_CONT_CODE_SET_FORCE_NEXT, -1);
    p = put_code(p, mFont_CONT_CODE_CONTINUE, -1);
    return (int)(p - text);
}

int pc_extra_msg_is_msg(int msg_no) {
    return msg_no == MSG_TOOL_HELP || msg_no == MSG_TOOL_KNOWN;
}

int pc_extra_msg_load_msg(int msg_no, u8* dst, int max) {
    int len = (int)sizeof(text_tool_known) - 1;

    if (msg_no == MSG_TOOL_HELP && s_tool_help_len > 0 && s_tool_help_len <= max) {
        memcpy(dst, s_tool_help, s_tool_help_len);
        return s_tool_help_len;
    }
    if (msg_no == MSG_TOOL_KNOWN) {
        memcpy(dst, text_tool_known, len);
        put_code(&dst[len], mFont_CONT_CODE_LAST, -1);
        return len + 2;
    }
    return 0;
}

int pc_extra_msg_edit(int msg_no, u8* text, int len, int max) {
    const char* str = s_text;
    u8* p;
    int pos;

    if (msg_no == MSG_GYROID_OTHER) {
        return edit_gyroid_menu(text, len, max);
    }
    if (msg_no >= MSG_TOOL_FIRST && msg_no <= MSG_TOOL_LAST) {
        return edit_tool_sold(msg_no, text, len, max);
    }
    if (str == NULL || msg_no != s_msg_no) {
        return len;
    }
    s_text = NULL;

    switch (s_where) {
        case AT_START:
            /* A message that is centered says so first */
            pos = len > 2 && text[0] == CHAR_CONTROL_CODE && text[1] == mFont_CONT_CODE_SET_CURSOR_JUST ? 2 : 0;
            return replace(text, len, max, pos, 0, str, s_text_len);
        case AT_END:
            for (pos = len - 2; pos >= 0; pos--) {
                if (text[pos] == CHAR_CONTROL_CODE &&
                    (text[pos + 1] == mFont_CONT_CODE_LAST || text[pos + 1] == mFont_CONT_CODE_CONTINUE)) {
                    /* It may be on a line of its own */
                    while (pos > 0 && text[pos - 1] == CHAR_NEW_LINE) {
                        pos--;
                    }
                    return replace(text, len, max, pos, 0, str, s_text_len);
                }
            }
            return len;
        default:
            /* The part that hands the fossil back stays */
            p = find(text, len, CODE "\x09\x01\x00\x0A", 5);
            if (p == NULL) {
                return len;
            }
            len = replace(text, len, max, 0, (int)(p - text), str, s_text_len);

            /* No need for the Farway Museum's letter. He asks if there is anything else instead. */
            p = find(text, len, CODE "\x0E\x2F\x97", 4);
            if (p != NULL) {
                p[3] = 0x66;
            }
            return len;
    }
}

int pc_extra_msg_load_choice(int str_no, u8* dst, int max) {
    const char* str = str_no == STR_NICKNAME     ? "Your nickname..."
                      : str_no == STR_TOOL_HELP  ? "Nope!"
                      : str_no == STR_TOOL_KNOWN ? "I know already."
                                                 : NULL;
    int len;

    if (str == NULL) {
        return FALSE;
    }

    len = (int)strlen(str);
    memset(dst, CHAR_SPACE, max);
    memcpy(dst, str, len < max ? len : max);
    return TRUE;
}

/* ---- Nicknames ---- */

#define NAMES_MAGIC "ACGN"

/* Bytes only. Right before the town flag, which is at the very end of the save's spare space. */
typedef struct {
    u8 owner_id[2];
    u8 owner[PLAYER_NAME_LEN];
    u8 name[PC_GYROID_NAME_LEN];
} GyroidName;

typedef struct {
    u8 magic[4];
    u8 unused[4];
    GyroidName house[mHS_HOUSE_NUM];
} GyroidNames;

#define TOWN_FLAG_SPACE 0x400
_Static_assert(PC_GYROID_NAME_LEN == ANIMAL_NAME_LEN && PC_GYROID_NAME_LEN == PLAYER_NAME_LEN, "name length changed");
_Static_assert(sizeof(GyroidNames) + TOWN_FLAG_SPACE + 0x1400 <= sizeof(Save) - sizeof(Save_t),
               "no room left beside the storage");

static u8 s_name[PC_GYROID_NAME_LEN];

static GyroidNames* saved_names(void) {
    return (GyroidNames*)((u8*)Common_GetPointer(save) + sizeof(Save) - TOWN_FLAG_SPACE - sizeof(GyroidNames));
}

int pc_gyroid_menu_has_nickname(void) {
    return s_menu_has_nickname;
}

u8* pc_gyroid_name_buffer(void) {
    memset(s_name, CHAR_SPACE, sizeof(s_name));
    return s_name;
}

void pc_gyroid_name_save(int house_idx) {
    GyroidNames* names = saved_names();
    const PersonalID_c* owner;
    GyroidName* house;

    if (house_idx < 0 || house_idx >= mHS_HOUSE_NUM) {
        return;
    }

    if (memcmp(names->magic, NAMES_MAGIC, sizeof(names->magic)) != 0) {
        memset(names, 0, sizeof(*names));
        memcpy(names->magic, NAMES_MAGIC, sizeof(names->magic));
    }

    owner = &Save_Get(homes[house_idx]).ownerID;
    house = &names->house[house_idx];
    house->owner_id[0] = (u8)(owner->player_id >> 8);
    house->owner_id[1] = (u8)owner->player_id;
    memcpy(house->owner, owner->player_name, sizeof(house->owner));
    memcpy(house->name, s_name, sizeof(house->name));
}

int pc_gyroid_name_get(u8* dst, mActor_name_t npc_id) {
    const GyroidNames* names = saved_names();
    const PersonalID_c* owner;
    const GyroidName* house;
    int i;

    if (npc_id < ACTOR_PROP_HANIWA0 || npc_id > ACTOR_PROP_HANIWA3 ||
        memcmp(names->magic, NAMES_MAGIC, sizeof(names->magic)) != 0) {
        return FALSE;
    }

    /* Whoever moves in next starts with a gyroid without a name */
    owner = &Save_Get(homes[npc_id - ACTOR_PROP_HANIWA0]).ownerID;
    house = &names->house[npc_id - ACTOR_PROP_HANIWA0];
    if (house->owner_id[0] != (u8)(owner->player_id >> 8) || house->owner_id[1] != (u8)owner->player_id ||
        memcmp(house->owner, owner->player_name, sizeof(house->owner)) != 0) {
        return FALSE;
    }

    for (i = 0; i < PC_GYROID_NAME_LEN; i++) {
        if (house->name[i] != CHAR_SPACE && house->name[i] != 0) {
            memcpy(dst, house->name, PC_GYROID_NAME_LEN);
            return TRUE;
        }
    }

    return FALSE;
}
