#ifndef PC_OUTDOOR_FTR_H
#define PC_OUTDOOR_FTR_H

/*
 * Outdoor furniture placement.
 *
 * A placed piece is an ordinary furniture item in the town's item grid, plus a record here saying that
 * it is standing up. The town save is unchanged, so other versions of the game show it as a dropped leaf.
 *
 * Every query takes a pointer into the town's item grid (Save_t.fg). Pointers into rooms or the island
 * are accepted and are never placed furniture.
 */

#include "m_actor_type.h"
#include "types.h"
#include "libu64/u64types.h"

#ifdef __cplusplus
extern "C" {
#endif

struct game_s;
struct game_play_s;

/* A record exists for this tile, whether or not it is currently hidden. */
int pc_outdoor_ftr_is_placed(const mActor_name_t* fg_p);
/* Placed and hidden: must not be drawn, touched or picked up. */
int pc_outdoor_ftr_is_hidden(const mActor_name_t* fg_p);
/* Placed and shown: drawn, solid. */
int pc_outdoor_ftr_is_solid(const mActor_name_t* fg_p);

/* The tile's item as villagers should see it: blocked when furniture stands there. */
mActor_name_t pc_outdoor_ftr_npc_item(const mActor_name_t* fg_p);

/* The current player may place, turn and pick up furniture here and now. */
int pc_outdoor_ftr_can_edit(void);
/* The item is a kind of furniture that can stand outside. */
int pc_outdoor_ftr_can_place_item(mActor_name_t item);
/* The tile is not one that has to stay clear (doors, station, bridges). */
int pc_outdoor_ftr_can_place_at(const xyz_t* pos);
/* Stands the item up on an empty tile, facing the given position. */
int pc_outdoor_ftr_place(mActor_name_t item, const xyz_t* pos, const xyz_t* face_pos);

/* Forgets the record. Called whenever the game writes to a tile. */
void pc_outdoor_ftr_on_fg_write(const mActor_name_t* fg_p);

/* Outdoor scene hooks. */
void pc_outdoor_ftr_scene_init(void);
void pc_outdoor_ftr_move(struct game_play_s* play, const int (*blocks)[2], int block_count);
void pc_outdoor_ftr_draw(struct game_play_s* play, int bx, int bz);

/* Save hooks, keyed by the town in memory. */
void pc_outdoor_ftr_load(void);
int pc_outdoor_ftr_save(void);

#ifdef __cplusplus
}
#endif

#endif /* PC_OUTDOOR_FTR_H */
