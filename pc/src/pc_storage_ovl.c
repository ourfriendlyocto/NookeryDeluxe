#include "pc_storage_ovl.h"

#include "m_common_data.h"
#include "m_editor_ovl.h"
#include "m_font.h"
#include "m_hand_ovl.h"
#include "m_inventory_ovl.h"
#include "m_submenu_ovl.h"
#include "m_tag_ovl.h"
#include "pc_storage.h"
#include "sys_matrix.h"

/* This follows m_cpmail_ovl.c closely, so that both windows look and move alike. */

static u8 s_page_order[PC_STORAGE_PAGE_NUM];
static u8 s_next_page;
static s16 s_page_move_timer;
static f32 s_page_move_accum;

int mST_page(void) {
    return s_page_order[0];
}

int mST_change_page(int page) {
    if (page == s_page_order[0] || page < 0 || page >= PC_STORAGE_PAGE_NUM) {
        return FALSE;
    }

    s_next_page = (u8)page;
    s_page_move_timer = 40;
    s_page_move_accum = 0.0f;
    return TRUE;
}

typedef struct {
    Gfx* tag_gfx;
    Gfx* color_gfx;
    u16* pal_p;
    u8* tex_p;
    rgba_t title_color;
} mST_disp_data_c;

extern Gfx ctl_win1_color_mode[];
extern Gfx ctl_win1_tagu1T_model[];
extern Gfx ctl_win1_tagu2T_model[];
extern Gfx ctl_win1_tagu3T_model[];
extern Gfx ctl_win1_tagu4T_model[];
extern Gfx ctl_win1_tagu5T_model[];
extern Gfx ctl_win1_tagu6T_model[];
extern Gfx ctl_win1_tagu7T_model[];
extern Gfx ctl_win1_tagu8T_model[];
extern Gfx ctl_win2_color_mode[];
extern Gfx ctl_win3_color_mode[];
extern Gfx ctl_win4_color_mode[];
extern Gfx ctl_win5_color_mode[];
extern Gfx ctl_win6_color_mode[];
extern Gfx ctl_win7_color_mode[];
extern Gfx ctl_win8_color_mode[];
extern u8 ctl_win_nuno1_tex_rgb_ci4[];
extern u16 ctl_win_nuno1_tex_rgb_ci4_pal[];
extern u8 ctl_win_nuno2_tex_rgb_ci4[];
extern u16 ctl_win_nuno2_tex_rgb_ci4_pal[];
extern u8 ctl_win_nuno3_tex_rgb_ci4[];
extern u16 ctl_win_nuno3_tex_rgb_ci4_pal[];
extern u8 ctl_win_nuno4_tex_rgb_ci4[];
extern u16 ctl_win_nuno4_tex_rgb_ci4_pal[];
extern u8 ctl_win_nuno5_tex_rgb_ci4[];
extern u16 ctl_win_nuno5_tex_rgb_ci4_pal[];
extern u8 ctl_win_nuno6_tex_rgb_ci4[];
extern u16 ctl_win_nuno6_tex_rgb_ci4_pal[];
extern u8 ctl_win_nuno7_tex_rgb_ci4[];
extern u16 ctl_win_nuno7_tex_rgb_ci4_pal[];
extern u8 ctl_win_nuno8_tex_rgb_ci4[];
extern u16 ctl_win_nuno8_tex_rgb_ci4_pal[];

static mST_disp_data_c mST_disp_data[8] = {
    {ctl_win1_tagu1T_model, ctl_win1_color_mode, ctl_win_nuno1_tex_rgb_ci4_pal, ctl_win_nuno1_tex_rgb_ci4, { 0x46, 0x28, 0x14, 0xFF } },
    {ctl_win1_tagu2T_model, ctl_win2_color_mode, ctl_win_nuno2_tex_rgb_ci4_pal, ctl_win_nuno2_tex_rgb_ci4, { 0x14, 0x3C, 0x5A, 0xFF } },
    {ctl_win1_tagu3T_model, ctl_win3_color_mode, ctl_win_nuno3_tex_rgb_ci4_pal, ctl_win_nuno3_tex_rgb_ci4, { 0x3C, 0x1E, 0x46, 0xFF } },
    {ctl_win1_tagu4T_model, ctl_win4_color_mode, ctl_win_nuno4_tex_rgb_ci4_pal, ctl_win_nuno4_tex_rgb_ci4, { 0x0A, 0x46, 0x32, 0xFF } },
    {ctl_win1_tagu5T_model, ctl_win5_color_mode, ctl_win_nuno5_tex_rgb_ci4_pal, ctl_win_nuno5_tex_rgb_ci4, { 0x46, 0x32, 0x14, 0xFF } },
    {ctl_win1_tagu6T_model, ctl_win6_color_mode, ctl_win_nuno6_tex_rgb_ci4_pal, ctl_win_nuno6_tex_rgb_ci4, { 0x3C, 0x32, 0x46, 0xFF } },
    {ctl_win1_tagu7T_model, ctl_win7_color_mode, ctl_win_nuno7_tex_rgb_ci4_pal, ctl_win_nuno7_tex_rgb_ci4, { 0x46, 0x14, 0x1E, 0xFF } },
    {ctl_win1_tagu8T_model, ctl_win8_color_mode, ctl_win_nuno8_tex_rgb_ci4_pal, ctl_win_nuno8_tex_rgb_ci4, { 0x32, 0x46, 0x0A, 0xFF } },
};

static f32 mST_page_pos_y(f32 timer) {
    return 100.0f * sinf_table(timer * DEG2RAD(4.5f));
}

static void mST_bring_page_to_front(int page) {
    int i;

    for (i = 0; i < PC_STORAGE_PAGE_NUM - 1 && s_page_order[i] != page; i++) {}
    for (; i > 0; i--) {
        s_page_order[i] = s_page_order[i - 1];
    }
    s_page_order[0] = (u8)page;
}

static void mST_move_Move(Submenu* submenu, mSM_MenuInfo_c* menu_info) {
    submenu->overlay->move_Move_proc(submenu, menu_info);
}

static void mST_move_Play(Submenu* submenu, mSM_MenuInfo_c* menu_info) {
    if (menu_info->open_flag == FALSE) {
        submenu->overlay->tag_ovl->chg_tag_func_proc(submenu, mTG_TABLE_STORAGE, mTG_TYPE_NONE, 0, 0.0f, 0.0f);
        menu_info->open_flag = TRUE;
    } else if (s_page_move_timer != 0) {
        int old_timer = s_page_move_timer;

        s_page_move_timer -= graph_dt_60hz_ticks(gamePT, &s_page_move_accum);
        if (s_page_move_timer < 0) {
            s_page_move_timer = 0;
        }

        menu_info->position[1] = mST_page_pos_y((f32)s_page_move_timer);
        if (old_timer > 20 && s_page_move_timer <= 20) {
            mST_bring_page_to_front(s_next_page);
        }
        if (s_page_move_timer == 0) {
            menu_info->position[1] = 0.0f;
            submenu->overlay->hand_ovl->set_hand_func(submenu);
            submenu->overlay->tag_ovl->init_tag_data_item_win_proc(submenu);
        }
    } else {
        submenu->overlay->menu_control.tag_move_func(submenu, menu_info);
    }
}

/* Waiting for the page name to be typed. */
static void mST_move_Wait(Submenu* submenu, mSM_MenuInfo_c* menu_info) {
    mSM_MenuInfo_c* next_menu_info = &submenu->overlay->menu_info[menu_info->next_menu_type];

    if (next_menu_info->proc_status == mSM_OVL_PROC_MOVE && next_menu_info->next_proc_status == mSM_OVL_PROC_END) {
        menu_info->proc_status = mSM_OVL_PROC_PLAY;
        menu_info->next_proc_status = mSM_OVL_PROC_PLAY;
    }
}

static void mST_move_End(Submenu* submenu, mSM_MenuInfo_c* menu_info) {
    submenu->overlay->move_End_proc(submenu, menu_info);
}

static void mST_storage_ovl_move(Submenu* submenu) {
    static mSM_MOVE_PROC move_proc[] = {
        mST_move_Move, mST_move_Play, mST_move_Wait, (mSM_MOVE_PROC)none_proc1, mST_move_End,
    };

    Submenu_Overlay_c* ovl = submenu->overlay;
    mSM_MenuInfo_c* menu_info = &ovl->menu_info[mSM_OVL_STORAGE];

    menu_info->pre_move_func(submenu);
    (*move_proc[menu_info->proc_status])(submenu, menu_info);
    ovl->menu_control.animation_flag = menu_info->proc_status == mSM_OVL_PROC_PLAY;
}

extern Gfx inv_item_mode[];

static void mST_set_items(Submenu* submenu, GRAPH* graph, f32 pos_x, f32 pos_y, int page) {
    int i;

    OPEN_POLY_OPA_DISP(graph);
    gSPDisplayList(POLY_OPA_DISP++, inv_item_mode);
    CLOSE_POLY_OPA_DISP(graph);

    for (i = 0; i < PC_STORAGE_PAGE_SIZE; i++) {
        mActor_name_t item = pc_storage_get(page, i);

        if (item != EMPTY_NO) {
            f32 pos[2];

            submenu->overlay->tag_ovl->set_hand_pos_proc(submenu, pos, mTG_TABLE_STORAGE, i);
            submenu->overlay->draw_item_proc(graph, pos_x + pos[0], pos_y + pos[1], 1.0f, item, FALSE, TRUE, 0, FALSE,
                                             FALSE);
        }
    }
}

static f32 mST_get_page_posY(mSM_MenuInfo_c* menu_info, int page) {
    return s_page_move_timer == 0 || page == s_next_page ? menu_info->position[1] : -menu_info->position[1];
}

extern Gfx ctl_tag_mode[];
extern Gfx ctl_win_mode[];
extern Gfx ctl_win_model[];
extern Gfx ctl_win1_kageT_model[];
extern Gfx ctl_sentaku_taguT_model[];

static void mST_set_page_dl(Submenu* submenu, mSM_MenuInfo_c* menu_info, GAME* game, GRAPH* graph, int page_num, int flag) {
    mST_disp_data_c* disp_data_p = &mST_disp_data[page_num];
    float pos_x = menu_info->position[0] + mST_WINDOW_OFS_X;
    float pos_y = mST_get_page_posY(menu_info, page_num);
    u8* name = pc_storage_page_name(page_num);
    int tex_x;
    int tex_y;

    Matrix_scale(16.0f, 16.0f, 1.0f, MTX_LOAD);
    Matrix_translate(pos_x, pos_y, 140.0f, MTX_MULT);

    OPEN_POLY_OPA_DISP(graph);

    gSPMatrix(POLY_OPA_DISP++, _Matrix_to_Mtx_new(graph), G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_MODELVIEW);
    gSPSegment(POLY_OPA_DISP++, ANIME_1_TXT_SEG, disp_data_p->color_gfx);

    if (flag) {
        gSPDisplayList(POLY_OPA_DISP++, ctl_win_mode);
        gDPLoadTLUT_Dolphin(POLY_OPA_DISP++, 14, 16, 1, disp_data_p->pal_p);
        gDPLoadTextureBlock_4b_Dolphin(POLY_OPA_DISP++, disp_data_p->tex_p, G_IM_FMT_CI, 32, 32, 14, GX_REPEAT, GX_REPEAT, 0, 0);
        gDPTileSync(POLY_OPA_DISP++);

        tex_x = -submenu->overlay->menu_control.texture_pos[0] * 4.0f;
        tex_y = -submenu->overlay->menu_control.texture_pos[1] * 4.0f;
        gDPSetTileSize_Dolphin(POLY_OPA_DISP++, G_TX_RENDERTILE, (u8)tex_x, (u8)tex_y, 32, 32);
        gSPDisplayList(POLY_OPA_DISP++, ctl_win_model);
    } else {
        gSPDisplayList(POLY_OPA_DISP++, ctl_tag_mode);
    }

    gSPDisplayList(POLY_OPA_DISP++, disp_data_p->tag_gfx);

    if (flag) {
        gSPDisplayList(POLY_OPA_DISP++, ctl_win1_kageT_model);
    }

    if (s_next_page == page_num) {
        Matrix_translate(97.0f, 51.0f - 15.0f * page_num, 0.0f, MTX_MULT);
        gSPMatrix(POLY_OPA_DISP++, _Matrix_to_Mtx_new(graph), G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_MODELVIEW);
        gSPDisplayList(POLY_OPA_DISP++, ctl_sentaku_taguT_model);
    }

    CLOSE_POLY_OPA_DISP(graph);

    if (flag) {
        float str_x;
        float str_y;
        int len;

        mST_set_items(submenu, graph, menu_info->position[0], pos_y, page_num);
        submenu->overlay->set_char_matrix_proc(graph);

        str_x = 160.0f + pos_x + 24.0f;

        if (menu_info->proc_status == mSM_OVL_PROC_WAIT && menu_info->next_menu_type == mSM_OVL_EDITOR) {
            mED_Ovl_c* editor_ovl = submenu->overlay->editor_ovl;

            len = PC_STORAGE_NAME_LEN;
            if (editor_ovl != NULL) {
                str_x -= editor_ovl->line_width * 0.5f;
            }
        } else {
            len = mMl_strlen(name, PC_STORAGE_NAME_LEN, CHAR_SPACE);
            str_x -= mFont_GetStringWidth(name, len, TRUE) * 0.5f;
        }

        str_y = 120.0f - ((pos_y + 84.0f) - 5.0f);
        mFont_SetLineStrings(
            // clang-format off
            game,
            name, len,
            str_x, str_y,
            disp_data_p->title_color.r, disp_data_p->title_color.g, disp_data_p->title_color.b, 255,
            FALSE, TRUE,
            1.0f, 1.0f,
            mFont_MODE_POLY
            // clang-format on
        );

        if (menu_info->proc_status == mSM_OVL_PROC_WAIT && menu_info->next_menu_type == mSM_OVL_EDITOR) {
            mED_Ovl_c* editor_ovl = submenu->overlay->editor_ovl;

            if (editor_ovl != NULL) {
                editor_ovl->cursol_draw(submenu, game, str_x + editor_ovl->_26 + -6.0f, str_y);
            }
        }
    }
}

static void mST_storage_ovl_draw(Submenu* submenu, GAME* game) {
    mSM_MenuInfo_c* menu_info = &submenu->overlay->menu_info[mSM_OVL_STORAGE];
    f32 pos_y = menu_info->position[1];
    int i;

    menu_info->pre_draw_func(submenu, game);
    if (s_page_move_timer != 0 && s_page_move_accum > 0.0f) {
        f32 timer = (f32)s_page_move_timer - s_page_move_accum;

        menu_info->position[1] = mST_page_pos_y(timer > 0.0f ? timer : 0.0f);
    }

    /* Back to front. Pages that are hidden behind another only show their tab. */
    for (i = PC_STORAGE_PAGE_NUM - 1; i >= 0; i--) {
        int page = s_page_order[i];
        int whole = i == 0 || page == s_next_page || (i == 1 && s_page_order[0] == s_next_page);

        mST_set_page_dl(submenu, menu_info, game, game->graph, page, whole);
    }

    if (s_page_move_timer == 0) {
        submenu->overlay->menu_control.tag_draw_func(submenu, game, mSM_OVL_STORAGE);
    }
    menu_info->position[1] = pos_y;
}

void mST_storage_ovl_set_proc(Submenu* submenu) {
    Submenu_Overlay_c* ovl = submenu->overlay;

    ovl->menu_control.menu_move_func = mST_storage_ovl_move;
    ovl->menu_control.menu_draw_func = mST_storage_ovl_draw;
    if (ovl->hand_ovl != NULL && ovl->menu_info[mSM_OVL_STORAGE].next_proc_status != mSM_OVL_PROC_END) {
        ovl->hand_ovl->set_hand_func(submenu);
    }
}

void mST_storage_ovl_construct(Submenu* submenu) {
    int i;

    for (i = 0; i < PC_STORAGE_PAGE_NUM; i++) {
        s_page_order[i] = (u8)i;
    }
    s_next_page = 0;
    s_page_move_timer = 0;
    s_page_move_accum = 0.0f;

    submenu->overlay->move_chg_base_proc(&submenu->overlay->menu_info[mSM_OVL_STORAGE], mSM_MOVE_IN_RIGHT);
    mST_storage_ovl_set_proc(submenu);
}

void mST_storage_ovl_destruct(Submenu* submenu) {
}
