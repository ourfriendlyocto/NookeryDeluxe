#ifndef PC_NH_MAP_H
#define PC_NH_MAP_H

#include "types.h"
#include "game_h.h"
#include "m_submenu.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The town map in the style of New Horizons: residents on the left, buildings on the right. */

void pc_nh_map_open(Submenu* submenu);
void pc_nh_map_move(Submenu* submenu, int trigger);
void pc_nh_map_mouse(Submenu* submenu, f32 x, f32 y);
void pc_nh_map_draw(Submenu* submenu, GAME* game, f32 pos_y);

/* The picture of the town: 8 pixels to a unit in RGB5A3, with a rim around the 5x6 acres. The sea is see-through. */
#define NH_GROUND_PAD 4
#define NH_GROUND_UNITS_X (16 * 5 + 2 * NH_GROUND_PAD)
#define NH_GROUND_UNITS_Z (16 * 6 + 2 * NH_GROUND_PAD)
void pc_nh_ground_paint(void);
u8* pc_nh_ground_picture(void);

/* The head of a villager or of the player in 3D, about as big as this in pixels */
void pc_nh_heads_open(void);
void pc_nh_head_draw(GAME* game, int animal_idx, f32 x, f32 y, f32 size);

#ifdef __cplusplus
}
#endif

#endif /* PC_NH_MAP_H */
