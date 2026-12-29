#ifndef PC_OUTDOOR_FTR_H
#define PC_OUTDOOR_FTR_H

/*
 * Outdoor furniture placement.
 *
 * A placed piece is an ordinary item in the town's item grid, plus a record here saying that it is standing
 * up. The town save is unchanged, so other versions of the game show it as a dropped leaf. Things that are only
 * furniture indoors, such as shirts, fish or tools, stay what they are in the grid.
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
/* Something solid: a tile that a shown piece stands on, its first or any other. */
int pc_outdoor_ftr_is_solid(const mActor_name_t* fg_p);
/* How high it is, for a solid tile. */
f32 pc_outdoor_ftr_height(const mActor_name_t* fg_p);
/* Larger pieces belong to one tile and only reserve the others. The tile the piece on this tile belongs to and the
 * middle of it, or NULL. */
const mActor_name_t* pc_outdoor_ftr_main_tile(const mActor_name_t* fg_p, xyz_t* center);

/* The tile's item as villagers should see it: blocked when furniture stands there. */
mActor_name_t pc_outdoor_ftr_npc_item(const mActor_name_t* fg_p);

/* The current player may place, turn and pick up furniture here and now. */
int pc_outdoor_ftr_can_edit(void);
/* The item is a kind of furniture that can stand outside. */
int pc_outdoor_ftr_can_place_item(mActor_name_t item);
/* The tile is not one that has to stay clear (doors, station, bridges). */
int pc_outdoor_ftr_can_place_at(const xyz_t* pos);
/* Stands the item up with one of its tiles on the given one, facing the player if it can. */
int pc_outdoor_ftr_place(mActor_name_t item, const xyz_t* pos, const xyz_t* face_pos);
/* The player is taking the piece on this tile. FALSE if none stands there. The item is still in the grid. */
int pc_outdoor_ftr_pick_up(const xyz_t* pos);

/* A building or a visitor needs this tile. Whatever stands on it goes to the lost and found at the police station, as
 * things lying there do, with all of its tiles. Works without a field too. FALSE if nothing stands there. */
int pc_outdoor_ftr_make_room(const mActor_name_t* fg_p);

/* Holding on to a piece with A, as indoors. What the player should do, as aMR_Clip_c.judge_player_action_proc. */
int pc_outdoor_ftr_judge_player(xyz_t* pos0, xyz_t* pos1);

/* Forgets the record. Called whenever the game writes to a tile. */
void pc_outdoor_ftr_on_fg_write(const mActor_name_t* fg_p);

/* Outdoor scene hooks. */
void pc_outdoor_ftr_scene_init(void);
void pc_outdoor_ftr_move(struct game_play_s* play, const int (*blocks)[2], int block_count);
void pc_outdoor_ftr_draw(struct game_play_s* play, int bx, int bz);
void pc_outdoor_ftr_draw_leaving(struct game_play_s* play);

/* Save hooks, keyed by the town in memory. */
void pc_outdoor_ftr_load(void);
int pc_outdoor_ftr_save(void);
/* In between, the item grid is as another version of the game would want it. */
void pc_outdoor_ftr_grid_for_save_begin(void);
void pc_outdoor_ftr_grid_for_save_end(void);

#ifdef __cplusplus
}
#endif

#endif /* PC_OUTDOOR_FTR_H */
