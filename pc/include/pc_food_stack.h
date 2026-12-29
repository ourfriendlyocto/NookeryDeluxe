#ifndef PC_FOOD_STACK_H
#define PC_FOOD_STACK_H

#include "types.h"
#include "m_name_table.h"
#include "PR/gbi.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Up to ten of the same fruit, mushroom or candy share a pocket. Like raffle tickets, a pile has an item number of its
 * own that holds the kind and the count: 0x2810 for two apples up to 0x2888 for ten coconuts. */
#define PC_FOOD_STACK_MAX 10
#define PC_FOOD_STACK_FIRST (ITM_FOOD_START + 0x10)
#define PC_FOOD_STACK_KIND(item) (((item) - PC_FOOD_STACK_FIRST) >> 4)
#define PC_FOOD_IS_SINGLE(item) ((item) >= ITM_FOOD_START && (item) < ITM_FOOD_START + FRUIT_NUM)
#define PC_FOOD_IS_STACK(item)                                                                                    \
    ((item) >= PC_FOOD_STACK_FIRST && (item) < PC_FOOD_STACK_FIRST + FRUIT_NUM * 0x10 &&                           \
     (((item) - PC_FOOD_STACK_FIRST) & 0xF) <= PC_FOOD_STACK_MAX - 2)

/* The single item that a pile is made of. Any other item is returned as it is. */
#define PC_FOOD_BASE(item) \
    ((mActor_name_t)(PC_FOOD_IS_STACK(item) ? ITM_FOOD_START + PC_FOOD_STACK_KIND(item) : (item)))
/* 0 for things that do not stack */
#define PC_FOOD_COUNT(item)                                                       \
    (PC_FOOD_IS_STACK(item) ? (int)(((item) - PC_FOOD_STACK_FIRST) & 0xF) + 2 \
                            : (PC_FOOD_IS_SINGLE(item) ? 1 : 0))

mActor_name_t pc_food_stack_make(mActor_name_t base, int count);
/* The two fit into one pocket */
int pc_food_stack_fits(mActor_name_t a, mActor_name_t b);
/* A pocket with the same kind and room for this one, or -1. Gives the pile it becomes. */
int pc_food_stack_find_pocket(mActor_name_t item, mActor_name_t* stacked);
/* Leaves one in this pocket and moves the rest to a free one. FALSE when there is none. */
int pc_food_stack_split_one(int idx);

/* The pictures for a pile in the pockets, square and with 16 colors: the basket's two halves, or the number for this
 * count */
#define PC_FOOD_ICON_SIZE 64
#define PC_FOOD_ICON_BACK 0
#define PC_FOOD_ICON_FRONT 1
#define PC_FOOD_ICON_DONATED -1 /* and the mark for things the museum has already */
void pc_food_icon_get(int which, u16** pal, u8** tex);

/* The basket as a thing in the world. The first list sets nothing up on its own; the second one for each kind of food
 * draws it all. */
#define PC_FOOD_BASKETS(X) X(0) X(1) X(2) X(3) X(4) X(5) X(6) X(7) X(8)
#define PC_FOOD_BASKET_MODE(n) pc_food_basket_mode,
#define PC_FOOD_BASKET_VTX(n) pc_food_basket_vtx[n],
extern Gfx pc_food_basket_mode[];
extern Gfx pc_food_basket_vtx[][12];

#ifdef __cplusplus
}
#endif

#endif /* PC_FOOD_STACK_H */
