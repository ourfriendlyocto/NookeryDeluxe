#include "pc_town_layout.h"

#include "audio.h"
#include "graph.h"
#include "libforest/gbi_extensions.h"
#include "m_choice.h"
#include "m_common_data.h"
#include "m_demo.h"
#include "m_font.h"
#include "m_map_ovl.h"
#include "m_msg.h"
#include "m_random_field.h"
#include "m_start_data_init.h"
#include "libultra/libultra.h"
#include "m_lib.h"
#include "sys_matrix.h"

#include <string.h>

#define CODE "\x7F"
#define NL "\xCD"
/* Wait for a button, then clear the window. */
#define PAGE CODE "\x04" CODE "\x02"
#define TOWN CODE "\x2F"

_Static_assert(CHAR_CONTROL_CODE == 0x7F && CHAR_NEW_LINE == 0xCD, "text codes changed");
_Static_assert(mFont_CONT_CODE_BUTTON == 4 && mFont_CONT_CODE_CLEAR == 2, "text codes changed");
_Static_assert(mFont_CONT_CODE_PUT_STRING_COUNTRY_NAME == 0x2F, "text codes changed");

/* Rover's own "is that right?" line. Only used to open the window, its text is replaced before any of it shows. */
#define OPENING_MSG 0x2AE4

static const char text_intro[] =
    "Oh! Hold on just a second!" NL
    "I've got a few maps in my bag" NL
    "that all say \"" TOWN "\"..." PAGE
    "They can't all be right! But" NL
    "you'd know your own town if" NL
    "you saw it, wouldn't you?" PAGE;

static const char* const text_maps[PC_TOWN_LAYOUT_NUM] = {
    "Let's see... How about this" NL
    "one? Does it look like" NL
    TOWN " to you?",

    "Not that one? Then maybe it's" NL
    "this one! What do you think?",

    "Hmm... Well, here's another!" NL
    "It looks like a nice place" NL
    "to take a walk!",

    "This is the last one I have." NL
    "So this has to be it... Right?",
};

static const char text_again[] =
    "That was all of them, so" NL
    "we're back to the first one!" NL
    "Does it look better now?";

static const char text_done[] =
    "So that's " TOWN "!" NL
    "I'm glad we cleared that up." PAGE
    "Now, where was I? Oh, right!" NL
    "My phone call! I'll be back" NL
    "before you know it!";

static char choice_pick[] = "That's the one!";
static char choice_next[] = "Show me another";

enum {
    STATE_IDLE,
    STATE_REQUEST,
    STATE_OPENING,
    STATE_INTRO,
    STATE_MAPS,
    STATE_CLOSING,
    STATE_DONE,
};

int g_pc_town_layout_choice = TRUE;

static int s_state;
static int s_index;
static int s_picked;
static int s_taking;
static f32 s_scale;
static mFM_combination_c s_layouts[PC_TOWN_LAYOUT_NUM][BLOCK_TOTAL_NUM];

void pc_town_layout_reset(void) {
    s_state = STATE_IDLE;
    s_index = 0;
    s_picked = 0;
    s_taking = FALSE;
    s_scale = 0.0f;
}

/* The town proper, without the border, the sea and the island. */
static u8 acre_type(const mFM_combination_c* layout, int idx) {
    int acre = BLOCKXZ_2_BLOCKIDX(idx % FG_BLOCK_X_NUM + 1, idx / FG_BLOCK_X_NUM + 1);

    return data_combi_table[layout[acre].combination_type].type;
}

static int looks_same(const mFM_combination_c* a, const mFM_combination_c* b) {
    int i;

    for (i = 0; i < FG_BLOCK_TOTAL_NUM; i++) {
        if (acre_type(a, i) != acre_type(b, i)) {
            return FALSE;
        }
    }

    return TRUE;
}

static void make_layouts(void) {
    int i;
    int j;

    memcpy(s_layouts[0], Save_Get(combi_table), sizeof(s_layouts[0]));
    for (i = 1; i < PC_TOWN_LAYOUT_NUM; i++) {
        do {
            mRF_MakeRandomField(s_layouts[i], data_combi_table, data_combi_table_number, NULL);
            for (j = 0; j < i && !looks_same(s_layouts[i], s_layouts[j]); j++) {}
        } while (j < i);
    }
}

/* Puts our own text in the open window, from its first letter. */
static void set_text(mMsg_Window_c* msg, const char* text, int select, int last) {
    u8* start = msg->msg_data->text_buf.data;
    u8* p = start;
    size_t len = strlen(text);

    *p++ = CHAR_CONTROL_CODE;
    *p++ = mFont_CONT_CODE_CLEAR;
    memcpy(p, text, len);
    p += len;

    if (select) {
        mChoice_Set_choice_data(&msg->choice_window, (u8*)choice_pick, sizeof(choice_pick) - 1, (u8*)choice_next,
                                sizeof(choice_next) - 1, NULL, 0, NULL, 0, NULL, 0, NULL, 0);
        /* B picks the last line, so it only ever leafs through the maps. */
        mChoice_no_b_set(&msg->choice_window);
        *p++ = CHAR_CONTROL_CODE;
        *p++ = mFont_CONT_CODE_SET_SELECT_WINDOW;
    }
    mChoice_Clear_ChoseNum(&msg->choice_window);

    *p++ = CHAR_CONTROL_CODE;
    *p++ = last ? mFont_CONT_CODE_LAST : mFont_CONT_CODE_CONTINUE;

    msg->msg_data->msg_len = (int)(p - start);
    msg->start_text_cursor_idx = 0;
    msg->end_text_cursor_idx = 0;
    msg->status_flags &= ~mMsg_STATUS_FLAG_CURSOL_JUST;
    /* Nothing follows by itself. The window waits at the end of the text for us. */
    mMsg_Set_continue_msg_num(msg, -1);
    mMsg_Unset_CancelNormalContinue(msg);
}

static void next_text(mMsg_Window_c* msg, const char* text, int select, int last) {
    set_text(msg, text, select, last);
    mMsg_Set_ForceNext(msg);
}

static void set_talk_info(ACTOR* rover) {
    mDemo_Set_msg_num(OPENING_MSG);
    mDemo_Set_camera(CAMERA2_PROCESS_NUM);
    mDemo_Set_talk_change_player(FALSE);
    mDemo_Set_use_zoom_sound(TRUE);
}

int pc_town_layout_talk(ACTOR* rover, GAME* game) {
    mMsg_Window_c* msg = mMsg_Get_base_window_p();
    int speaking = mDemo_Check(mDemo_TYPE_SPEAK, rover) == TRUE;

    switch (s_state) {
        case STATE_IDLE:
            /* The talk about the town's name has to finish first. */
            if (speaking) {
                break;
            }
            if (!g_pc_town_layout_choice) {
                s_state = STATE_DONE;
                break;
            }
            make_layouts();
            s_state = STATE_REQUEST;
            /* fallthrough */
        case STATE_REQUEST:
            if (!speaking) {
                mDemo_Request(mDemo_TYPE_SPEAK, rover, &set_talk_info);
                break;
            }
            if (mDemo_Check_ListenAble() == FALSE) {
                mDemo_Set_ListenAble();
            }
            s_state = STATE_OPENING;
            break;
        case STATE_OPENING:
            if (mMsg_Check_main_index(msg, mMsg_INDEX_APPEAR) == TRUE && msg->data_loaded) {
                set_text(msg, text_intro, FALSE, FALSE);
                s_state = STATE_INTRO;
            }
            break;
        case STATE_INTRO:
            if (mMsg_Check_MainNormalContinue(msg) == TRUE) {
                s_index = 0;
                next_text(msg, text_maps[0], TRUE, FALSE);
                sAdo_SysTrgStart(0x17C);
                s_state = STATE_MAPS;
            }
            break;
        case STATE_MAPS:
            /* The text is at its end while the lines are still up, so wait for a pick and for them to close. */
            if (mMsg_Check_MainNormalContinue(msg) == FALSE ||
                mChoice_check_main_index(&msg->choice_window) != mChoice_MAIN_HIDE) {
                break;
            }
            if (mChoice_Get_ChoseNum(&msg->choice_window) == mChoice_CHOICE0) {
                s_picked = s_index;
                next_text(msg, text_done, FALSE, TRUE);
                sAdo_SysTrgStart(0x17D);
                s_state = STATE_CLOSING;
            } else if (mChoice_Get_ChoseNum(&msg->choice_window) == mChoice_CHOICE1) {
                s_index = (s_index + 1) % PC_TOWN_LAYOUT_NUM;
                next_text(msg, s_index == 0 ? text_again : text_maps[s_index], TRUE, FALSE);
                /* A small bounce, so it is clear that the map changed. */
                s_scale = 0.8f;
            }
            break;
        case STATE_CLOSING:
            if (!speaking) {
                s_state = STATE_DONE;
            }
            break;
    }

    /* The window went away some other way: carry on with the ride. */
    if (!speaking && s_state >= STATE_OPENING && s_state < STATE_CLOSING) {
        s_state = STATE_DONE;
    }

    chase_f(&s_scale, s_state == STATE_MAPS ? 1.0f : 0.0f, 0.1f * (f32)game->graph->dt_num_60fps_frames);
    return s_state != STATE_DONE;
}

void pc_town_layout_apply(void) {
    if (s_picked != 0) {
        s_taking = TRUE;
        mSDI_ChangeTownLayout();
        s_taking = FALSE;
        s_picked = 0;
    }
}

int pc_town_layout_take(mFM_combination_c* combi_table) {
    if (!s_taking) {
        return FALSE;
    }

    memcpy(combi_table, s_layouts[s_picked], sizeof(s_layouts[0]));
    return TRUE;
}

/* Screen pixels, for the map's sheet of paper. It fits above the text window, left of Rover. */
#define ACRE_SCALE 0.76f
#define ACRE_SIZE (mMP_BLOCK_SIZE_F * ACRE_SCALE)
#define SHEET_W 96
#define SHEET_H 120
#define SHEET_X 62.0f
#define SHEET_Y 66.0f
#define SHEET_CUT 5
#define HEADER_H 14.0f

/* A rectangle with its corners cut off. */
#define SHEET_VTX(x, y) { { { (x), (y), 0 }, 0, { 0, 0 }, { 255, 255, 255, 255 } } }
#define SHEET_SHAPE(w, h, c)                                                                         \
    {                                                                                                \
        SHEET_VTX((w) - (c), (h)), SHEET_VTX((c) - (w), (h)), SHEET_VTX(-(w), (h) - (c)),            \
            SHEET_VTX(-(w), (c) - (h)), SHEET_VTX((c) - (w), -(h)), SHEET_VTX((w) - (c), -(h)),      \
            SHEET_VTX((w), (c) - (h)), SHEET_VTX((w), (h) - (c)),                                    \
    }

static Vtx edge_vtx[] = SHEET_SHAPE(SHEET_W / 2, SHEET_H / 2, SHEET_CUT);
static Vtx paper_vtx[] = SHEET_SHAPE(SHEET_W / 2 - 2, SHEET_H / 2 - 2, SHEET_CUT - 1);

static Gfx sheet_mode[] = {
    gsDPPipeSync(),
    gsSPClearGeometryMode(G_ZBUFFER | G_SHADE | G_CULL_BOTH | G_FOG | G_LIGHTING | G_TEXTURE_GEN |
                          G_TEXTURE_GEN_LINEAR | G_LOD | G_SHADING_SMOOTH),
    gsDPSetOtherMode(G_AD_DISABLE | G_CD_DISABLE | G_CK_NONE | G_TC_FILT | G_TF_BILERP | G_TT_NONE | G_TL_TILE |
                         G_TD_CLAMP | G_TP_PERSP | G_CYC_1CYCLE | G_PM_NPRIMITIVE,
                     G_AC_NONE | G_ZS_PRIM | G_RM_XLU_SURF | G_RM_XLU_SURF2),
    gsDPSetCombineMode(G_CC_PRIMITIVE, G_CC_PRIMITIVE),
    gsSPEndDisplayList(),
};

extern Gfx kan_tizu_mode[];
extern Gfx kan_tizu_model[];

static Gfx* draw_sheet(Gfx* gfx, Vtx* vtx, int r, int g, int b) {
    gDPPipeSync(gfx++);
    gDPSetPrimColor(gfx++, 0, 255, r, g, b, 255);
    gSPVertex(gfx++, vtx, 8, 0);
    gSP2Triangles(gfx++, 0, 1, 2, 0, 0, 2, 3, 0);
    gSP2Triangles(gfx++, 0, 3, 4, 0, 0, 4, 5, 0);
    gSP2Triangles(gfx++, 0, 5, 6, 0, 0, 6, 7, 0);
    return gfx;
}

void pc_town_layout_draw(GAME* game) {
    GRAPH* graph = game->graph;
    const mFM_combination_c* layout = s_layouts[s_index];
    Gfx* gfx;
    int i;

    if (s_scale <= 0.01f) {
        return;
    }

    mFont_SetMatrix(graph, mFont_MODE_FONT);
    Matrix_scale(16.0f, 16.0f, 1.0f, MTX_MULT);
    Matrix_translate(SHEET_X - 160.0f, 120.0f - SHEET_Y, 0.0f, MTX_MULT);
    Matrix_scale(s_scale, s_scale, 1.0f, MTX_MULT);

    OPEN_DISP(graph);

    gfx = NOW_FONT_DISP;
    gSPDisplayList(gfx++, sheet_mode);
    gSPMatrix(gfx++, _Matrix_to_Mtx_new(graph), G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_MODELVIEW);
    gfx = draw_sheet(gfx, edge_vtx, 140, 110, 75);
    gfx = draw_sheet(gfx, paper_vtx, 250, 240, 205);

    /* The same tiles as the town map in the pause menu. */
    gDPPipeSync(gfx++);
    gDPSetTextureAdjustMode(gfx++, G_TA_DOLPHIN);
    gSPDisplayList(gfx++, kan_tizu_mode);
    for (i = 0; i < FG_BLOCK_TOTAL_NUM; i++) {
        f32 x = ((f32)(i % FG_BLOCK_X_NUM) - (FG_BLOCK_X_NUM - 1) * 0.5f) * ACRE_SIZE;
        f32 y = ((FG_BLOCK_Z_NUM - 1) * 0.5f - (f32)(i / FG_BLOCK_X_NUM)) * ACRE_SIZE - HEADER_H * 0.5f + 2.0f;
        u8* texture;
        u16* palette;

        mMP_GetAcreImage(acre_type(layout, i), &texture, &palette);
        Matrix_push();
        Matrix_translate(x, y, 0.0f, MTX_MULT);
        Matrix_scale(ACRE_SCALE, ACRE_SCALE, 1.0f, MTX_MULT);
        gSPSegment(gfx++, ANIME_1_TXT_SEG, texture);
        gSPSegment(gfx++, ANIME_2_TXT_SEG, palette);
        gSPMatrix(gfx++, _Matrix_to_Mtx_new(graph), G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_MODELVIEW);
        gSPDisplayList(gfx++, kan_tizu_model);
        Matrix_pull();
    }
    gDPSetTextureAdjustMode(gfx++, G_TA_N64);

    SET_FONT_DISP(gfx);
    CLOSE_DISP(graph);

    mFont_UnSetMatrix(graph, mFont_MODE_FONT);
    /* The text window is drawn next, and expects the state that text leaves behind rather than the map's. */
    mFont_SetMode(graph, mFont_MODE_FONT);

    if (s_scale >= 1.0f) {
        u8 header[] = "Map 1 of 4";
        int len = sizeof(header) - 1;
        f32 width;

        header[4] = (u8)('1' + s_index);
        header[9] = (u8)('0' + PC_TOWN_LAYOUT_NUM);
        width = (f32)mFont_GetStringWidth(header, len, TRUE) * 0.75f;
        mFont_SetMatrix(graph, mFont_MODE_FONT);
        mFont_SetLineStrings(game, header, len, SHEET_X - width * 0.5f, SHEET_Y - SHEET_H * 0.5f + 3.0f, 90, 65, 40,
                             255, FALSE, TRUE, 0.75f, 0.75f, mFont_MODE_FONT);
        mFont_UnSetMatrix(graph, mFont_MODE_FONT);
    }
}
