#ifndef PC_MUSEUM_SAVE_H
#define PC_MUSEUM_SAVE_H

#include "types.h"
#include "pc_constellation.h"

/*
 * The town's constellations and everyone's cups of coffee. They are in the space that the town file has left at its
 * end, behind the wardrobe storage, so they are saved and copied with the town, and other versions of the game leave
 * them alone.
 */

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    u16 year;
    u8 month, day; /* of the last cup */
    u16 cups;      /* days they have had one */
} pc_museum_cup_c;

typedef struct {
    pc_constellation_c constellation[PC_CONST_MAX];
    u8 celeste[2]; /* a bit for each player: met her, heard how to make one */
    pc_museum_cup_c cup[4];
} pc_museum_save_c;

/* This town's. After changing something in it, call pc_museum_save_changed. */
pc_museum_save_c* pc_museum_save(void);
void pc_museum_save_changed(void);

#ifdef __cplusplus
}
#endif

#endif /* PC_MUSEUM_SAVE_H */
