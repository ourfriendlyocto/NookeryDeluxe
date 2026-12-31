#ifndef PC_MENU_UTIL_H
#define PC_MENU_UTIL_H

#include "types.h"
#include "game.h"

/* Plain rows of text over the game (pc_constellation_edit.c) */

#ifdef __cplusplus
extern "C" {
#endif

#define PC_MENU_SCALE_SELECTED 1.15f

void pc_menu_dim_rect(GRAPH* graph, int alpha);
void pc_menu_row_colors(int selected, int* r, int* g, int* b, int* a);
void pc_menu_draw_centered(struct game_s* game, const char* s, f32 y, int r, int g, int b, int a, f32 scale);

#ifdef __cplusplus
}
#endif

#endif /* PC_MENU_UTIL_H */
