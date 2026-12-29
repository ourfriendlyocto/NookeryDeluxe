#include "pc_skip_nook_job.h"

#include "dolphin/os.h"
#include "m_font.h"
#include "m_msg.h"
#include "m_msg_data.h"

#include <string.h>

/* Numbers past the end of the disc's own tables. */
enum { MSG_CONFIRM = 0x7E00, MSG_SKIPPED };
enum { STR_YES = 0x7E00, STR_BACK };

/* In a script this means that the message doesn't lead to another. */
#define NO_NEXT_MSG 0xFFFF

#define CODE "\x7F"
#define NL "\xCD"
/* Wait for a button, then clear the window. */
#define PAGE CODE "\x04" CODE "\x02"

_Static_assert(CHAR_CONTROL_CODE == 0x7F && CHAR_NEW_LINE == 0xCD, "text codes changed");
_Static_assert(mFont_CONT_CODE_BUTTON == 4 && mFont_CONT_CODE_CLEAR == 2, "text codes changed");
_Static_assert(MSG_CONFIRM >= MSG_MAX && STR_YES >= mChoice_SELECT_STR_NUM, "numbers overlap the disc's");

static const char text_confirm[] =
    "Hm? You'd like to skip work?" NL
    "Well, well! And here I had" NL
    "a uniform all picked out..." PAGE
    "But I'm a busy raccoon, yes," NL
    "yes. Shall we just say that" NL
    "the work is all done, hm?";

static const char text_skipped[] =
    "Splendid, splendid! Then" NL
    "you'll be needing this map of" NL
    "the town, yes? Keep it handy!" PAGE
    "Ah, but the home loan! That" NL
    "I can't let you skip, no, no!" NL
    "You still owe 17,400 Bells." PAGE
    "Pay me back bit by bit at the" NL
    "post office, yes? Now then," NL
    "I have a shop to run!";

static const char text_skipped_unpaid[] =
    "Splendid, splendid! I'll" NL
    "see that you get a map of" NL
    "the town, yes?" PAGE
    "Ah, but the home loan! That" NL
    "I can't let you skip, no, no!" NL
    "You'll owe 17,400 Bells." PAGE
    "Pay me back bit by bit at the" NL
    "post office, yes? Now then," NL
    "back to business!";

static const char choice_skip[] = "Can I skip it?";
static const char choice_yes[] = "All done!";
static const char choice_back[] = "Hmm, wait...";

static int s_in_talk;
static int s_paid;
static int s_window_has_skip;
static int s_go_confirm;
static int s_confirmed;
static int s_question_msg;
static int s_yes_msg;
static mChoice_Data_c s_question_choices;

void pc_skip_job_reset(void) {
    s_in_talk = FALSE;
    s_paid = FALSE;
    s_window_has_skip = FALSE;
    s_go_confirm = FALSE;
    s_confirmed = FALSE;
    s_question_msg = 0;
    s_yes_msg = NO_NEXT_MSG;
}

void pc_skip_job_talk(void) {
    pc_skip_job_reset();
    s_in_talk = TRUE;
}

void pc_skip_job_paid(void) {
    s_paid = TRUE;
}

/* Compares the letters alone, in case the disc has other spaces or punctuation than it seems. */
static int has_letters(const u8* text, int len, const char* letters) {
    int start;

    for (start = 0; start < len; start++) {
        const char* want = letters;
        int i;

        for (i = start; i < len && *want != '\0'; i++) {
            int c = text[i];

            if (c >= 'A' && c <= 'Z') {
                c += 'a' - 'A';
            }
            if (c < 'a' || c > 'z') {
                if (i == start) {
                    break;
                }
                continue;
            }
            if (c != *want) {
                break;
            }
            want++;
        }

        if (*want == '\0') {
            return TRUE;
        }
    }

    return FALSE;
}

void pc_skip_job_add_choice(mChoice_c* choice, int msg_no, const u8* text, int text_len) {
    mChoice_Data_c* data = &choice->data;
    int is_question;

    s_window_has_skip = FALSE;
    if (!s_in_talk || s_confirmed || pc_skip_job_is_msg(msg_no) || data->choice_num != 2) {
        return;
    }

    /* The question itself, or once he is paid, its two answers */
    is_question = has_letters(text, text_len, "parttimejob") ||
                  (s_paid && has_letters(data->strings[0], data->string_lens[0], "surething") &&
                   has_letters(data->strings[1], data->string_lens[1], "nothanks"));
    OSReport("[PC] Nook's talk: window in message %04X, \"%.*s\" / \"%.*s\", paid %d, job question %d", msg_no,
             data->string_lens[0], (const char*)data->strings[0], data->string_lens[1],
             (const char*)data->strings[1], s_paid, is_question);
    if (!is_question) {
        return;
    }

    s_question_choices = *data;

    /* The refusal stays last, because that is the line the B button picks. */
    memcpy(data->strings[2], data->strings[1], mChoice_CHOICE_STRING_LEN);
    data->string_lens[2] = data->string_lens[1];
    memset(data->strings[1], CHAR_SPACE, mChoice_CHOICE_STRING_LEN);
    memcpy(data->strings[1], choice_skip, sizeof(choice_skip) - 1);
    data->string_lens[1] = sizeof(choice_skip) - 1;
    data->choice_num = 3;

    s_window_has_skip = TRUE;
    s_question_msg = msg_no;
}

int pc_skip_job_picked(int idx) {
    if (!s_window_has_skip) {
        return idx;
    }

    s_window_has_skip = FALSE;
    if (idx == 1) {
        /* The script goes on as if it was a yes, which shows where that leads. */
        s_go_confirm = TRUE;
        return 0;
    }

    return idx == 2 ? 1 : idx;
}

int pc_skip_job_pending(void) {
    return s_go_confirm;
}

int pc_skip_job_next_msg(int msg_no) {
    if (s_go_confirm) {
        s_go_confirm = FALSE;
        s_yes_msg = msg_no;
        return MSG_CONFIRM;
    }

    if (s_question_msg != 0 && msg_no == s_question_msg) {
        /* Back from "Hmm, wait...". The answers may come from an earlier message than the question. */
        mChoice_Get_base_window_p()->data = s_question_choices;
    }

    return msg_no;
}

int pc_skip_job_is_msg(int msg_no) {
    return msg_no == MSG_CONFIRM || msg_no == MSG_SKIPPED;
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

int pc_skip_job_load_msg(int msg_no, u8* dst, int max) {
    const char* text;
    int len;
    u8* p;

    if (!pc_skip_job_is_msg(msg_no)) {
        return 0;
    }

    text = msg_no == MSG_CONFIRM ? text_confirm : (s_paid ? text_skipped : text_skipped_unpaid);
    len = (int)strlen(text);
    if (len + 32 > max) {
        return 0;
    }

    p = dst;
    if (msg_no == MSG_CONFIRM) {
        p = put_code(p, mFont_CONT_CODE_SET_SELECT_STRING_2);
        p = put_u16(p, STR_YES);
        p = put_u16(p, STR_BACK);
        p = put_code(p, mFont_CONT_CODE_SELECT_NO_B);
    }

    memcpy(p, text, len);
    p += len;

    if (msg_no == MSG_CONFIRM) {
        p = put_code(p, mFont_CONT_CODE_SET_SELECT_WINDOW);
        p = put_code(p, mFont_CONT_CODE_SET_NEXT_MESSAGE_0);
        p = put_u16(p, MSG_SKIPPED);
        p = put_code(p, mFont_CONT_CODE_SET_NEXT_MESSAGE_1);
        p = put_u16(p, s_question_msg);
        p = put_code(p, mFont_CONT_CODE_SET_FORCE_NEXT);
        p = put_code(p, mFont_CONT_CODE_CONTINUE);
    } else {
        s_confirmed = TRUE;
        if (s_paid) {
            p = put_code(p, mFont_CONT_CODE_LAST);
        } else {
            p = put_code(p, mFont_CONT_CODE_SET_NEXT_MESSAGE_F);
            p = put_u16(p, s_yes_msg);
            p = put_code(p, mFont_CONT_CODE_CONTINUE);
        }
    }

    return (int)(p - dst);
}

int pc_skip_job_load_choice(int str_no, u8* dst, int max) {
    const char* text;
    int len;

    if (str_no == STR_YES) {
        text = choice_yes;
    } else if (str_no == STR_BACK) {
        text = choice_back;
    } else {
        return FALSE;
    }

    len = (int)strlen(text);
    memset(dst, CHAR_SPACE, max);
    memcpy(dst, text, len < max ? len : max);
    return TRUE;
}

int pc_skip_job_take(void) {
    int confirmed = s_confirmed;

    pc_skip_job_reset();
    return confirmed;
}
