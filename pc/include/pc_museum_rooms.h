#ifndef PC_MUSEUM_ROOMS_H
#define PC_MUSEUM_ROOMS_H

/*
 * The museum's two floors from Animal Crossing: City Folk: the observatory with Celeste upstairs, and the Roost with
 * Brewster downstairs. Everything they are made of comes from the player's own disc of that game (pc_cf_convert.hpp),
 * and without it the museum is as it always was.
 */

#include "types.h"
#include "m_scene.h"
#include "m_play.h"
#include "m_scene_table.h"

#ifdef __cplusplus
extern "C" {
#endif

int pc_museum_rooms_available(void);
/* The scene that is loaded, which is not the one in the save during the title screen's demo */
void pc_museum_rooms_scene_set(int scene);
int pc_museum_rooms_scene(void);

void pc_museum_rooms_field_made(void);
Door_data_c* pc_museum_rooms_door_data(int scene, Door_data_c* doors, int* num);
void pc_museum_rooms_move(GAME_PLAY* play);
void pc_museum_rooms_draw(GAME_PLAY* play);
/* FALSE outside of the two rooms */
int pc_museum_rooms_camera_base(xyz_t* pos);

/* The stairs in the hall's walls, or the walls as they were (rom_museum1.c) */
void pc_rom_museum1_set_stairs(int on);

#ifdef __cplusplus
}
#endif

#endif /* PC_MUSEUM_ROOMS_H */
