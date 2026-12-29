/* pc_nh_pockets.c - The pockets, item names and option lists in the style of New Horizons. See pc_nh_ui.h. */
#include "pc_nh_ui.h"

#include "m_font.h"
#include "m_common_data.h"
#include "m_inventory_ovl.h"
#include "m_mail.h"
#include "m_private.h"
#include "m_submenu_ovl.h"
#include "pc_storage_ovl.h"
#include "m_tag_ovl.h"
#include "sys_matrix.h"

#include <string.h>

#define SLOT_COLOR 0xEFE3C3
#define SLOT_HOVER 0xFBDF7C
#define LETTER_COLOR 0xF3D8C4

/* A big page with soft corners, not quite even */
static const NhPoint page_shape[] = {
    { 0.0f, -1.0f },     { 0.50f, -0.995f }, { 0.80f, -0.965f }, { 0.94f, -0.85f }, { 0.99f, -0.58f },
    { 1.0f, 0.0f },      { 0.985f, 0.56f },  { 0.935f, 0.86f },  { 0.79f, 0.97f },  { 0.48f, 1.0f },
    { 0.0f, 0.99f },     { -0.50f, 1.0f },   { -0.80f, 0.965f }, { -0.94f, 0.85f }, { -0.99f, 0.58f },
    { -1.0f, 0.0f },     { -0.985f, -0.56f }, { -0.935f, -0.86f }, { -0.79f, -0.97f }, { -0.48f, -0.985f },
};

static const NhPoint slip[] = {
    { 0.0f, -1.0f }, { 0.72f, -0.93f }, { 0.97f, -0.62f }, { 1.0f, 0.05f },  { 0.95f, 0.68f },  { 0.70f, 0.97f },
    { 0.0f, 0.98f }, { -0.72f, 1.0f },  { -0.96f, 0.66f }, { -1.0f, -0.05f }, { -0.95f, -0.66f }, { -0.70f, -0.95f },
};

/* ---- Item pictures without the blue disc behind them ---- */

#define DISC_ITEM 0xB19F
#define DISC_COLLECTED 0xDDB8
#define DISC_LETTER 0xFF7B
#define DISC_LETTER_TO_SEND 0xE35F

#define PALETTE_NUM 512

u16* pc_nh_icon_palette(u16* pal) {
    ATTRIBUTE_ALIGN(32) static u16 copies[PALETTE_NUM][16];
    static u16* from[PALETTE_NUM];
    int i;
    int k;

    for (i = 0; i < PALETTE_NUM && from[i] != NULL; i++) {
        if (from[i] == pal) {
            return copies[i];
        }
    }
    if (i == PALETTE_NUM) {
        return pal;
    }

    for (k = 0; k < 16; k++) {
        u16 c = pal[k];

        copies[i][k] = c == DISC_ITEM || c == DISC_COLLECTED || c == DISC_LETTER || c == DISC_LETTER_TO_SEND ? 0 : c;
    }
    from[i] = pal;
    return copies[i];
}

/* ---- Pages ---- */

static NhColor page_color(int page) {
    return nh_rgb(page == mIV_PAGE_INVENTORY ? NH_CREAM : page == mIV_PAGE_FISH_COLLECTION ? 0xBFE6EC : 0xD5EBB4);
}

static NhColor page_dark_color(int page) {
    return nh_rgb(page == mIV_PAGE_INVENTORY ? NH_BROWN : page == mIV_PAGE_FISH_COLLECTION ? 0x2E8FA3 : 0x5D9140);
}

static void draw_tab(NhPen* pen, int page, f32 ox, f32 oy) {
    static const f32 tab_y[] = { 84.0f, 120.0f, 158.0f };
    f32 x = ox + 269.5f;
    f32 y = oy + tab_y[page];
    NhColor ink = page_dark_color(page);
    NhColor paper = page_color(page);

    nh_box(pen, ox + 236.0f, y - 14.5f, 46.0f, 30.0f, 12.0f, nh_rgba(0x6B5436, 40));
    nh_box(pen, ox + 236.0f, y - 14.5f, 45.0f, 29.0f, 12.0f, paper);

    switch (page) {
        case mIV_PAGE_FISH_COLLECTION:
            nh_oval(pen, x - 1.5f, y, 6.5f, 4.2f, ink);
            nh_triangle(pen, x + 3.0f, y, x + 8.0f, y - 4.2f, x + 8.0f, y + 4.2f, ink);
            nh_oval(pen, x - 4.4f, y - 0.9f, 0.9f, 0.9f, paper);
            break;
        case mIV_PAGE_INVENTORY:
            nh_oval(pen, x, y, 7.0f, 7.0f, ink);
            nh_oval(pen, x - 2.5f, y - 1.6f, 1.0f, 1.4f, paper);
            nh_oval(pen, x + 2.5f, y - 1.6f, 1.0f, 1.4f, paper);
            nh_line(pen, x - 2.8f, y + 2.2f, x, y + 3.6f, 1.1f, paper);
            nh_line(pen, x, y + 3.6f, x + 2.8f, y + 2.2f, 1.1f, paper);
            break;
        default:
            nh_oval(pen, x - 4.0f, y - 2.6f, 3.9f, 3.6f, ink);
            nh_oval(pen, x + 4.0f, y - 2.6f, 3.9f, 3.6f, ink);
            nh_oval(pen, x - 3.0f, y + 3.3f, 2.8f, 2.8f, ink);
            nh_oval(pen, x + 3.0f, y + 3.3f, 2.8f, 2.8f, ink);
            nh_line(pen, x, y - 4.6f, x, y + 5.2f, 1.6f, paper);
            break;
    }
}

static void draw_page(NhPen* pen, int page, f32 ox, f32 oy) {
    nh_curve(pen, page_shape, ARRAY_COUNT(page_shape), ox + 158.0f, oy + 121.0f, 104.0f, 90.0f, nh_rgba(0x6B5436, 40));
    nh_curve(pen, page_shape, ARRAY_COUNT(page_shape), ox + 158.0f, oy + 120.0f, 103.0f, 89.0f, page_color(page));
}

/* Which place the hand is over, or -1 */
static int hovered(Submenu* submenu, int table) {
    mTG_Ovl_c* tag_ovl = submenu->overlay->tag_ovl;

    return tag_ovl->tags[0].table == table ? tag_ovl->get_table_idx_proc(&tag_ovl->tags[0]) : -1;
}

static void draw_slots(NhPen* pen, Submenu* submenu, int table, int count, f32 pos_x, f32 pos_y, NhColor color) {
    int hover = hovered(submenu, table);
    f32 pos[2];
    int i;

    for (i = 0; i < count; i++) {
        submenu->overlay->tag_ovl->set_hand_pos_proc(submenu, pos, table, i);
        /* pictures of items are drawn a little closer to the middle */
        nh_oval(pen, 160.0f + (pos_x + pos[0]) * 0.975f, 120.0f - pos_y - pos[1], 10.6f, 10.6f, color);
        if (i == hover) {
            nh_oval(pen, 160.0f + (pos_x + pos[0]) * 0.975f, 120.0f - pos_y - pos[1], 12.4f, 12.4f,
                    nh_rgb(SLOT_HOVER));
        }
    }
}

void pc_nh_pockets_collection(Submenu* submenu, GAME* game, int page, int opened, f32 pos_x, f32 pos_y) {
    static u8 fish[] = "Fish";
    static u8 insects[] = "Insects";
    u8* title = page == mIV_PAGE_FISH_COLLECTION ? fish : insects;
    int len = (int)strlen((char*)title);
    NhPen pen;

    nh_begin(&pen, game->graph, mFont_MODE_POLY);
    draw_tab(&pen, page, pos_x, -pos_y);
    if (opened) {
        NhColor dark = page_dark_color(page);

        draw_page(&pen, page, pos_x, -pos_y);
        nh_transform(&pen, 160.0f + pos_x, 53.0f - pos_y, 1.0f, -2.0f);
        nh_curve(&pen, slip, ARRAY_COUNT(slip), 160.0f + pos_x, 53.0f - pos_y, 38.0f, 10.5f, dark);
        nh_transform(&pen, 0.0f, 0.0f, 1.0f, 0.0f);
        dark.a = 60;
        draw_slots(&pen, submenu, mTG_TABLE_COLLECT, mIV_COLLECT_NUM, pos_x, pos_y, dark);
    }
    nh_end(&pen);

    if (opened) {
        submenu->overlay->set_char_matrix_proc(game->graph);
        mFont_SetLineStrings(game, title, len, 160.0f + pos_x - 0.5f * (f32)mFont_GetStringWidth(title, len, TRUE),
                             45.0f - pos_y, 255, 255, 255, 255, FALSE, TRUE, 1.0f, 1.0f, mFont_MODE_POLY);
    }
}

/* An olive slip with a bag on it. Its right end is here, and it is 68 by 18. */
void pc_nh_draw_bells(NhPen* pen, f32 x, f32 y) {
    NhColor white = nh_rgb(0xFFFFFF);
    NhColor bag = nh_rgb(0xE9BE62);

    nh_box(pen, x - 68.0f, y, 68.0f, 18.0f, 9.0f, white);
    nh_box(pen, x - 66.5f, y + 1.5f, 65.0f, 15.0f, 7.5f, nh_rgb(0x8D8A5B));
    nh_oval(pen, x - 62.0f, y + 10.5f, 7.6f, 6.9f, white);
    nh_box(pen, x - 66.4f, y - 1.0f, 8.8f, 6.4f, 2.0f, white);
    nh_oval(pen, x - 62.0f, y + 10.5f, 6.3f, 5.6f, bag);
    nh_box(pen, x - 65.2f, y + 0.2f, 6.4f, 4.4f, 1.4f, bag);
    nh_line(pen, x - 65.0f, y + 5.4f, x - 59.0f, y + 5.4f, 1.4f, nh_rgb(0xB9702F));
}

void pc_nh_pockets_page(Submenu* submenu, GAME* game, int opened_for, f32 pos_x, f32 pos_y) {
    /* Beside another window, some of the slots' own places have that already in them */
    f32 item_x = opened_for == mSM_IV_OPEN_STORAGE ? pos_x - mST_POCKETS_OFS_X : pos_x;
    f32 mail_x = opened_for == mSM_IV_OPEN_CPMAIL ? pos_x + 155.0f : pos_x;
    f32 ox = pos_x;
    f32 oy = -pos_y;
    NhPen pen;
    NhColor ink = nh_rgb(0xFFFFFF);

    nh_begin(&pen, game->graph, mFont_MODE_POLY);
    draw_tab(&pen, mIV_PAGE_INVENTORY, ox, oy);

    /* the tab for designs */
    nh_box(&pen, ox + 36.0f, oy + 106.5f, 50.0f, 30.0f, 12.0f, nh_rgba(0x6B5436, 40));
    nh_box(&pen, ox + 37.0f, oy + 106.5f, 49.0f, 29.0f, 12.0f, nh_rgb(0xF2A65A));
    nh_line(&pen, ox + 44.5f, oy + 125.0f, ox + 49.5f, oy + 117.0f, 4.2f, ink);
    nh_triangle(&pen, ox + 42.4f, oy + 124.2f, ox + 46.4f, oy + 126.6f, ox + 41.6f, oy + 128.8f, ink);

    draw_page(&pen, mIV_PAGE_INVENTORY, ox, oy);

    /* behind the player, who isn't there when that is off to the side */
    if (pos_x > -148.0f) {
        nh_oval(&pen, ox + 84.0f, oy + 73.0f, 24.0f, 25.0f, nh_rgb(0xBDE5DC));
    }

    /* the player's name */
    nh_transform(&pen, ox + 152.0f, oy + 57.0f, 1.0f, -3.0f);
    nh_curve(&pen, slip, ARRAY_COUNT(slip), ox + 152.0f, oy + 57.0f, 39.0f, 10.5f, nh_rgb(0xF2A65A));
    nh_transform(&pen, 0.0f, 0.0f, 1.0f, 0.0f);

    pc_nh_draw_bells(&pen, ox + 184.0f, oy + 96.0f);

    draw_slots(&pen, submenu, mTG_TABLE_ITEM, mPr_POCKETS_SLOT_COUNT, item_x, pos_y, nh_rgb(SLOT_COLOR));
    if (opened_for != mSM_IV_OPEN_STORAGE) {
        draw_slots(&pen, submenu, mTG_TABLE_MAIL, mPr_INVENTORY_MAIL_COUNT, mail_x, pos_y, nh_rgb(LETTER_COLOR));
    }
    nh_end(&pen);
}

void pc_nh_pockets_text(Submenu* submenu, GAME* game, f32 pos_x, f32 pos_y) {
    static u8 letters[] = "Letters";
    static u8 items[] = "Items";
    f32 ox = pos_x;
    f32 oy = -pos_y;
    NhColor brown = nh_rgb(NH_BROWN);
    u8* name = Now_Private->player_ID.player_name;
    u8* land = Now_Private->player_ID.land_name;
    int name_len = mMl_strlen(name, PLAYER_NAME_LEN, CHAR_SPACE);
    int land_len = mMl_strlen(land, LAND_NAME_SIZE, CHAR_SPACE);
    u8 money[7];
    f32 w;

    submenu->overlay->set_char_matrix_proc(game->graph);

    w = (f32)mFont_GetStringWidth(name, name_len, TRUE);
    mFont_SetLineStrings(game, name, name_len, ox + 152.0f - 0.5f * w, oy + 49.0f, 0x4A, 0x36, 0x28, 255, FALSE, TRUE,
                         1.0f, 1.0f, mFont_MODE_POLY);

    w = 0.875f * (f32)mFont_GetStringWidth(land, land_len, TRUE);
    mFont_SetLineStrings(game, land, land_len, ox + 152.0f - 0.5f * w, oy + 73.0f, brown.r, brown.g, brown.b, 255, FALSE,
                         TRUE, 0.875f, 0.875f, mFont_MODE_POLY);

    mFont_SetLineStrings(game, items, sizeof(items) - 1, ox + 78.0f, oy + 103.0f, brown.r, brown.g, brown.b, 255, FALSE,
                         TRUE, 0.8f, 0.8f, mFont_MODE_POLY);
    mFont_SetLineStrings(game, letters, sizeof(letters) - 1, ox + 204.0f, oy + 55.0f, brown.r, brown.g, brown.b, 255,
                         FALSE, TRUE, 0.8f, 0.8f, mFont_MODE_POLY);

    mFont_UnintToString(money, sizeof(money) - 1, submenu->overlay->inventory_ovl->disp_money, sizeof(money) - 2, FALSE,
                        FALSE, TRUE);
    w = 0.875f * (f32)mFont_GetStringWidth(money, sizeof(money) - 1, TRUE);
    mFont_SetLineStrings(game, money, sizeof(money) - 1, ox + 177.0f - w, oy + 98.0f, 255, 252, 236, 255, FALSE, TRUE,
                         0.875f, 0.875f, mFont_MODE_POLY);
}

/* ---- Item names and option lists ---- */

void pc_nh_tag_bubble(GRAPH* graph, f32 x, f32 y, f32 half_w, f32 half_h, int arrow, f32 tip_x, f32 tip_y,
                      NhColor color) {
    NhPen pen;

    if (half_w < 1.0f || half_h < 1.0f) {
        return;
    }

    nh_begin(&pen, graph, mFont_MODE_POLY);
    nh_curve(&pen, slip, ARRAY_COUNT(slip), x + 0.6f, y + 1.4f, half_w + 0.6f, half_h + 0.6f, nh_rgba(0x4A3A24, 70));
    if (arrow) {
        nh_triangle(&pen, tip_x, tip_y, x + (tip_x < x ? -0.55f : 0.55f) * half_w, y, x + (tip_x < x ? -0.1f : 0.1f) * half_w,
                    y, color);
    }
    nh_curve(&pen, slip, ARRAY_COUNT(slip), x, y, half_w, half_h, color);
    nh_end(&pen);
}

void pc_nh_tag_row(GRAPH* graph, f32 x, f32 y, f32 width, f32 scale) {
    NhPen pen;

    nh_begin(&pen, graph, mFont_MODE_POLY);
    nh_line(&pen, x - 1.0f, y + 2.8f * scale, x + width + 1.0f, y + 2.3f * scale, 8.0f * scale, nh_rgb(NH_GOLD));
    pc_nh_draw_hand(&pen, x - 3.0f, y + 0.5f, 0.85f * scale);
    nh_end(&pen);
}
