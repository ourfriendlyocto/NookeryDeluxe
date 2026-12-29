#include "pc_skip_nook_job.h"

#include "m_choice.h"
#include "m_font.h"
#include "m_msg.h"
#include "m_msg_data.h"

#include <string.h>

#define MSG_NOOK_JOB 0x07EC

/* Numbers past the end of the disc's own tables. */
enum { MSG_ACCEPTED = 0x7E00, MSG_REFUSED };
enum { STR_YES = 0x7E00, STR_NO };

#define CODE "\x7F"
#define NL "\xCD"
/* Wait for a button, then clear the window. */
#define PAGE CODE "\x04" CODE "\x02"
/* Nook's faces, as his other messages use them */
#define FACE_NORMAL CODE "\x09\x00\x00\xFF"
#define FACE_ASKING CODE "\x09\x00\x00\x0B"
#define FACE_SAD CODE "\x09\x00\x00\x0F"

_Static_assert(CHAR_CONTROL_CODE == 0x7F && CHAR_NEW_LINE == 0xCD, "text codes changed");
_Static_assert(mFont_CONT_CODE_BUTTON == 4 && mFont_CONT_CODE_CLEAR == 2, "text codes changed");
_Static_assert(MSG_ACCEPTED >= MSG_MAX && STR_YES >= mChoice_SELECT_STR_NUM, "numbers overlap the disc's");

/* These have zeros in them, so their size counts rather than strlen */
static const char text_question[] =
    PAGE FACE_ASKING
    "So, how about it?" NL
    "Does a part-time job sound" NL
    "acceptable?";

static const char text_refused[] =
    FACE_SAD
    "A shame. That's that then." NL
    "Kids these days!" NL
    "Now then, you can pay back" NL
    "your debt at the " CODE "\x50\x4B\xA0\x00\x0B" "Post Office." PAGE
    FACE_NORMAL
    "Take this " CODE "\x50\xC8\x00\xB4\x03" "map, hm?" NL
    "Usually I give these to my" NL
    "part-time workers.";

static const char choice_yes[] = "Sure thing!";
static const char choice_no[] = "No, thanks...";

static u8 s_rest[mMsg_MSG_BUF_MAX]; /* what Nook says next on the disc */
static int s_rest_len;
static int s_refused;

void pc_skip_job_reset(void) {
    s_refused = FALSE;
}

static int find(const u8* text, int len, const char* str) {
    int str_len = (int)strlen(str);
    int i;

    for (i = 0; i + str_len <= len; i++) {
        if (memcmp(&text[i], str, str_len) == 0) {
            return i;
        }
    }

    return -1;
}

static u8* put_code(u8* p, int code) {
    *p++ = CHAR_CONTROL_CODE;
    *p++ = (u8)code;
    return p;
}

static u8* put_u16(u8* p, int value) {
    *p++ = (u8)(value >> 8);
    *p++ = (u8)value;
    return p;
}

int pc_skip_job_edit_msg(int msg_no, u8* text, int len, int max) {
    int cut;
    int rest;
    u8* p;

    if (msg_no != MSG_NOOK_JOB) {
        return len;
    }

    /* "...to pay off the rest! / Yes, that's acceptable! / [next page] Splendid! We're all set!..." */
    cut = find(text, len, "Yes, that's acceptable!");
    rest = find(text, len, "Splendid!");
    if (cut < 1 || rest < cut || text[cut - 1] != CHAR_NEW_LINE || cut + (int)sizeof(text_question) + 40 > max) {
        return len;
    }

    s_rest_len = len - rest;
    memcpy(s_rest, &text[rest], s_rest_len);

    p = &text[cut - 1];
    memcpy(p, text_question, sizeof(text_question) - 1);
    p += sizeof(text_question) - 1;
    p = put_code(p, mFont_CONT_CODE_SET_SELECT_STRING_2);
    p = put_u16(p, STR_YES);
    p = put_u16(p, STR_NO);
    p = put_code(p, mFont_CONT_CODE_SET_SELECT_WINDOW);
    p = put_code(p, mFont_CONT_CODE_SET_NEXT_MESSAGE_0);
    p = put_u16(p, MSG_ACCEPTED);
    p = put_code(p, mFont_CONT_CODE_SET_NEXT_MESSAGE_1);
    p = put_u16(p, MSG_REFUSED);
    p = put_code(p, mFont_CONT_CODE_SET_FORCE_NEXT);
    p = put_code(p, mFont_CONT_CODE_CONTINUE);

    return (int)(p - text);
}

int pc_skip_job_is_msg(int msg_no) {
    return msg_no == MSG_ACCEPTED || msg_no == MSG_REFUSED;
}

int pc_skip_job_load_msg(int msg_no, u8* dst, int max) {
    u8* p = dst;

    if (msg_no == MSG_ACCEPTED && s_rest_len > 0 && s_rest_len + 4 <= max) {
        p = put_code(p, mFont_CONT_CODE_SET_DEMO_ORDER_NPC0);
        *p++ = 0;
        p = put_u16(p, 0x15); /* the smile that comes with "Splendid!" */
        memcpy(p, s_rest, s_rest_len);
        s_refused = FALSE;
        return (int)(p - dst) + s_rest_len;
    }

    if (msg_no == MSG_REFUSED) {
        memcpy(p, text_refused, sizeof(text_refused) - 1);
        p = put_code(p + sizeof(text_refused) - 1, mFont_CONT_CODE_LAST);
        s_refused = TRUE;
        return (int)(p - dst);
    }

    return 0;
}

int pc_skip_job_load_choice(int str_no, u8* dst, int max) {
    const char* text;
    int len;

    if (str_no == STR_YES) {
        text = choice_yes;
    } else if (str_no == STR_NO) {
        text = choice_no;
    } else {
        return FALSE;
    }

    len = (int)strlen(text);
    memset(dst, CHAR_SPACE, max);
    memcpy(dst, text, len < max ? len : max);
    return TRUE;
}

int pc_skip_job_take(void) {
    int refused = s_refused;

    pc_skip_job_reset();
    return refused;
}
