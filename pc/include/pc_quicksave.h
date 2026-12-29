#ifndef PC_QUICKSAVE_H
#define PC_QUICKSAVE_H

#ifdef __cplusplus
extern "C" {
#endif

/* Z + START saves on the spot, outside in the player's own town. */
void pc_quicksave(void);
/* Quitting after this kind of save is not a reset. */
int pc_quicksave_is_running(void);
/* Saving while the town is in use. In between, the map holds the buildings themselves instead of the placeholders for
 * the ones that stand near the player. */
void pc_town_map_for_save_begin(void);
void pc_town_map_for_save_end(void);
/* Shows a line of text for a moment. The text is not copied. */
void pc_quicksave_message(const char* message);
/* Shows how it went for a moment. */
void pc_quicksave_draw(void* game);

#ifdef __cplusplus
}
#endif

#endif /* PC_QUICKSAVE_H */
