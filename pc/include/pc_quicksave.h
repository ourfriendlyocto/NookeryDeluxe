#ifndef PC_QUICKSAVE_H
#define PC_QUICKSAVE_H

#ifdef __cplusplus
extern "C" {
#endif

/* Z + START saves on the spot, outside in the player's own town. */
void pc_quicksave(void);
/* Shows how it went for a moment. */
void pc_quicksave_draw(void* game);

#ifdef __cplusplus
}
#endif

#endif /* PC_QUICKSAVE_H */
