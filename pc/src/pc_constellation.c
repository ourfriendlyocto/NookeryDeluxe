/* pc_constellation.c - player-made constellations. See pc_constellation.h.
 *
 * From ac-plus by BwahFox (https://github.com/BwahFox/ac-plus, MIT). */
#include "pc_constellation.h"

#include "m_common_data.h"
#include "m_msg.h"
#include "m_font.h"
#include "sys_math.h"
#include "m_private.h"
#include "pc_museum_save.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PC_CONST_PI 3.14159265f
#define PC_CONST_COL_W (2.0f * PC_CONST_PI / PC_CONST_COLS)


/* Same as pc_sky.c's shader: a cell holds a star when hash 0 is above PC_CONST_STAR_ODDS */
#define PC_CONST_STAR_ODDS 0.84f

static f32 pc_const_hash(int col, int row, u32 k) {
    u32 h = (u32)col * 0x8DA6B343u + (u32)row * 0xD8163841u + k * 0xCB1AB31Fu;

    h ^= h >> 13;
    h *= 0x5BD1E995u;
    h ^= h >> 15;
    return (f32)(h & 0xFFFFFFu) / 16777216.0f;
}

int pc_const_star(int col, int row, f32* az, f32* up) {
    col = ((col % PC_CONST_COLS) + PC_CONST_COLS) % PC_CONST_COLS;
    if (row < 0 || pc_const_hash(col, row, 0) <= PC_CONST_STAR_ODDS) {
        return FALSE;
    }
    if (az != NULL) {
        *az = (col + 0.35f + 0.3f * pc_const_hash(col, row, 1)) * PC_CONST_COL_W;
    }
    if (up != NULL) {
        *up = (row + 0.35f + 0.3f * pc_const_hash(col, row, 2)) * PC_CONST_CELL;
    }
    return TRUE;
}

f32 pc_const_sky_turn(void) {
    static const u16 month_start[] = { 0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334 };
    const lbRTC_time_c* rtc = &Common_Get(time.rtc_time);
    int month = rtc->month >= 1 && rtc->month <= 12 ? rtc->month : 1;
    f32 day = month_start[month - 1] + rtc->day - 1;
    f32 hour = rtc->hour + rtc->min / 60.0f + rtc->sec / 3600.0f;
    f32 turns = hour / 24.0f + day / 365.25f;

    return (turns - floorf(turns)) * 2.0f * PC_CONST_PI;
}

pc_constellation_c* pc_const_get(int i) {
    return i >= 0 && i < PC_CONST_MAX ? &pc_museum_save()->constellation[i] : NULL;
}

int pc_const_count(void) {
    int i, n = 0;

    for (i = 0; i < PC_CONST_MAX; i++) {
        n += pc_const_get(i)->used != 0;
    }
    return n;
}

/* a - b around the circle, in -pi .. pi */
static f32 pc_const_wrap(f32 a) {
    a = fmodf(a + PC_CONST_PI, 2.0f * PC_CONST_PI);
    return (a < 0.0f ? a + 2.0f * PC_CONST_PI : a) - PC_CONST_PI;
}

int pc_const_sky_lines(f32 heading_sky, f32 range, f32 (*out)[4], int max) {
    int i, j, n = 0;

    for (i = 0; i < PC_CONST_MAX; i++) {
        const pc_constellation_c* c = pc_const_get(i);

        if (!c->used) {
            continue;
        }
        for (j = 0; j < c->link_num && j < PC_CONST_LINKS && n < max; j++) {
            f32 az0, up0, az1, up1;

            if (!pc_const_star(c->link[j][0].col, c->link[j][0].row, &az0, &up0) ||
                !pc_const_star(c->link[j][1].col, c->link[j][1].row, &az1, &up1) ||
                fabsf(pc_const_wrap(az0 - heading_sky)) > range) {
                continue;
            }
            /* keep both ends on the same side of the wrap */
            az1 = az0 + pc_const_wrap(az1 - az0);
            out[n][0] = az0;
            out[n][1] = up0;
            out[n][2] = az1;
            out[n][3] = up1;
            n++;
        }
    }
    return n;
}

u8* pc_const_celeste_flags(void) {
    return pc_museum_save()->celeste;
}

int pc_const_rtc_month(void) {
    return Common_Get(time.rtc_time).month;
}

int pc_const_rtc_day(void) {
    return Common_Get(time.rtc_time).day;
}

/* {xx} is a byte in hex, | a new line */
static int hexval(char c) {
    return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
}

static int pc_msg_text(const char* t, u8* buf, int buf_size) {
    int i = 0;

    while (*t != '\0' && i < buf_size) {
        if (t[0] == '{' && t[1] != '\0' && t[2] != '\0' && t[3] == '}' && hexval(t[1]) >= 0 && hexval(t[2]) >= 0) {
            buf[i++] = (u8)(hexval(t[1]) << 4 | hexval(t[2]));
            t += 4;
        } else if (*t == '|') {
            buf[i++] = CHAR_NEW_LINE;
            t++;
        } else {
            buf[i++] = (u8)*t++;
        }
    }
    return i;
}

/* --- villagers on constellations: now and then, a villager's everyday line is one about a constellation in the
 * town's sky (ac_quest_talk_normal_init.c asks with the line it chose; the message loader then shows ours) --- */
static int l_vt_msg = -1;        /* the line to replace, while one is coming */
static u8 l_vt_name[PC_CONST_NAME_LEN];
static int l_vt_owner;

static const char* const l_vt_text[] = {
    /* {7f}{2c} free string 8: the constellation, {7f}{2d} free string 9: who drew it, {7f}{1c} the catchphrase */
    "Have you seen {7f}{2c}|up in the night sky, {7f}{1c}?{7f}{03}{0c} Celeste|says {7f}{2d} made it!|{7f}{00}",
    "I spotted {7f}{2c} last|night, {7f}{1c}!{7f}{03}{0c} Looking up at it|makes me feel kinda small.|{7f}{00}",
    "Do you ever stay up to look at|{7f}{2c}, {7f}{1c}?{7f}{03}{0c}|I heard {7f}{2d} drew it.|{7f}{00}",
};

int pc_const_villager_talk(int msg_no) {
    int n = 0, pick, i;

    for (i = 0; i < PC_CONST_MAX; i++) {
        n += pc_const_get(i) != NULL && pc_const_get(i)->used;
    }
    /* about as often as any one of the game's own small talk lines: the plainest group is 49% of small talk over 10
     * lines, so one in twenty */
    if (n == 0 || RANDOM(20) != 0) {
        return FALSE; /* the GameCube's line */
    }
    pick = RANDOM(n);
    for (i = 0; i < PC_CONST_MAX; i++) {
        pc_constellation_c* c = pc_const_get(i);

        if (c != NULL && c->used && pick-- == 0) {
            memcpy(l_vt_name, c->name, PC_CONST_NAME_LEN);
            l_vt_owner = c->owner;
            break;
        }
    }
    l_vt_msg = msg_no;
    return TRUE;
}

int pc_const_villager_msg(int index, u8* buf, int buf_size, int* len) {
    mMsg_Window_c* win = mMsg_Get_base_window_p();
    int owner = l_vt_owner;
    int n;

    if (l_vt_msg < 0 || index != l_vt_msg) {
        return FALSE;
    }
    l_vt_msg = -1;
    for (n = PC_CONST_NAME_LEN; n > 0 && l_vt_name[n - 1] == CHAR_SPACE; n--) {
    }
    mMsg_Set_free_str(win, mMsg_FREE_STR8, l_vt_name, n);
    if (owner >= 0 && owner < PLAYER_NUM) {
        mMsg_Set_free_str(win, mMsg_FREE_STR9, Save_Get(private_data[owner]).player_ID.player_name, PLAYER_NAME_LEN);
    }
    *len = pc_msg_text(l_vt_text[RANDOM(3)], buf, buf_size);
    return TRUE;
}
