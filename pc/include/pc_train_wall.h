#ifndef PC_TRAIN_WALL_H
#define PC_TRAIN_WALL_H

#include "graph.h"

#ifdef __cplusplus
extern "C" {
#endif

/* On a wide screen, carries on the left wall of the train that Rover is on. See rom_train_in.c. Call right after
 * the train itself was drawn. */
void pc_train_wall_draw(GRAPH* graph);
void pc_train_glass_draw(GRAPH* graph);

#ifdef __cplusplus
}
#endif

#endif
