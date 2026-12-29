#ifndef PC_TOWN_LAYOUT_H
#define PC_TOWN_LAYOUT_H

/*
 * Lets the player pick the layout of a new town during Rover's train ride.
 *
 * The game has already made one random town by then. Once the town has a name, Rover shows its map and those of
 * a few more random layouts, one at a time, going back to the first after the last. Keeping the first changes
 * nothing. Any other is set up when the train arrives (see mSDI_ChangeTownLayout).
 */

#include "types.h"
#include "m_actor.h"
#include "m_field_make.h"
#include "game_h.h"

#ifdef __cplusplus
extern "C" {
#endif

#define PC_TOWN_LAYOUT_NUM 4

/* The "Town Layout Choice" setting. Lives here because PCSettings is filled in by position. */
extern int g_pc_town_layout_choice;

/* A new train ride started: forget the last one's layouts. */
void pc_town_layout_reset(void);
/* Runs Rover's extra talk. Call every frame after the town is named. Returns FALSE once he is done. */
int pc_town_layout_talk(ACTOR* rover, GAME* game);
void pc_town_layout_draw(GAME* game);
/* Rebuilds the town if the player picked another layout. Call before the first arrival is set up. */
void pc_town_layout_apply(void);

/* Used while the town is being built: copies the picked layout and returns TRUE, or returns FALSE for a random one. */
int pc_town_layout_take(mFM_combination_c* combi_table);

#ifdef __cplusplus
}
#endif

#endif
