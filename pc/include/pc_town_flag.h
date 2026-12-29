#ifndef PC_TOWN_FLAG_H
#define PC_TOWN_FLAG_H

/*
 * The town's flagpole, beside the station steps.
 *
 * It is the island's flagpole standing in the town, with a design of its own that is kept in the town save's
 * spare space. White until someone who lives there picks one of their patterns.
 */

#include "types.h"
#include "m_actor_type.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Puts the pole up when the town loads, if it isn't there yet. */
void pc_town_flag_scene_init(void);
/* This pole is the town's, not the island's. */
int pc_town_flag_is_town(const ACTOR* actor);
/* The current player may change this flag. */
int pc_town_flag_can_change(const ACTOR* actor);
/* The town flag's pattern, or NULL while it is white. */
u8* pc_town_flag_get(int* palette);
void pc_town_flag_set(const u8* texture, int palette);

#ifdef __cplusplus
}
#endif

#endif /* PC_TOWN_FLAG_H */
