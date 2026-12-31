/* pc_menu_util.c - Text over the sky of Celeste's telescope. See pc_menu_util.h. */
#include "pc_menu_util.h"

#include "graph.h"
#include "m_font.h"
#include "pc_nh_draw.h"

#include <string.h>

void pc_menu_dim_rect(GRAPH* graph, int alpha) {
    NhPen pen;

    nh_begin(&pen, graph, mFont_MODE_FONT);
    nh_box(&pen, -640.0f, -8.0f, 1600.0f, 256.0f, 0.0f, nh_rgba(0x000000, alpha)); /* over the sides of a wide screen */
    nh_end(&pen);
}

void pc_menu_row_colors(int selected, int* r, int* g, int* b, int* a) {
    *r = selected ? 255 : 200;
    *g = selected ? 235 : 200;
    *b = selected ? 120 : 200;
    *a = selected ? 255 : 200;
}

void pc_menu_draw_centered(struct game_s* game, const char* s, f32 y, int r, int g, int b, int a, f32 scale) {
    const int len = (int)strlen(s);
    const f32 x = 160.0f - (f32)mFont_GetStringWidth((u8*)s, len, TRUE) * scale * 0.5f;

    mFont_SetMatrix(game->graph, mFont_MODE_FONT);
    mFont_SetLineStrings(game, (u8*)s, len, x + 1.0f, y + 1.0f, 10, 15, 40, a, FALSE, TRUE, scale, scale,
                         mFont_MODE_FONT);
    mFont_SetLineStrings(game, (u8*)s, len, x, y, r, g, b, a, FALSE, TRUE, scale, scale, mFont_MODE_FONT);
    mFont_UnSetMatrix(game->graph, mFont_MODE_FONT);
}
