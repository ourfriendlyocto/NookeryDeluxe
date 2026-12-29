#include "pc_food_stack.h"

#include "m_common_data.h"
#include "m_private.h"

#include "pc_food_icons.inc"

mActor_name_t pc_food_stack_make(mActor_name_t base, int count) {
    if (count <= 0) {
        return EMPTY_NO;
    }

    return count == 1 ? base : (mActor_name_t)(PC_FOOD_STACK_FIRST + ((base - ITM_FOOD_START) << 4) + (count - 2));
}

int pc_food_stack_fits(mActor_name_t a, mActor_name_t b) {
    return PC_FOOD_COUNT(a) > 0 && PC_FOOD_COUNT(b) > 0 && PC_FOOD_BASE(a) == PC_FOOD_BASE(b) &&
           PC_FOOD_COUNT(a) + PC_FOOD_COUNT(b) <= PC_FOOD_STACK_MAX;
}

int pc_food_stack_find_pocket(mActor_name_t item, mActor_name_t* stacked) {
    int i;

    for (i = 0; i < mPr_POCKETS_SLOT_COUNT; i++) {
        mActor_name_t pocket = Now_Private->inventory.pockets[i];

        if (pc_food_stack_fits(item, pocket) &&
            mPr_GET_ITEM_COND(Now_Private->inventory.item_conditions, i) == mPr_ITEM_COND_NORMAL) {
            *stacked = pc_food_stack_make(PC_FOOD_BASE(item), PC_FOOD_COUNT(item) + PC_FOOD_COUNT(pocket));
            return i;
        }
    }

    return -1;
}

int pc_food_stack_split_one(int idx) {
    mActor_name_t item = Now_Private->inventory.pockets[idx];
    int free_idx;

    if (!PC_FOOD_IS_STACK(item)) {
        return TRUE;
    }

    free_idx = mPr_GetPossessionItemIdx(Now_Private, EMPTY_NO);
    if (free_idx == -1) {
        return FALSE;
    }

    mPr_SetPossessionItem(Now_Private, free_idx, pc_food_stack_make(PC_FOOD_BASE(item), PC_FOOD_COUNT(item) - 1),
                          mPr_ITEM_COND_NORMAL);
    Now_Private->inventory.pockets[idx] = PC_FOOD_BASE(item);
    return TRUE;
}

void pc_food_icon_get(int which, u16** pal, u8** tex) {
    if (which == PC_FOOD_ICON_BACK) {
        *pal = basket_back_pal;
        *tex = basket_back_tex;
    } else if (which == PC_FOOD_ICON_FRONT) {
        *pal = basket_front_pal;
        *tex = basket_front_tex;
    } else if (which == PC_FOOD_ICON_DONATED) {
        *pal = donated_pal;
        *tex = donated_tex;
    } else {
        *pal = number_pal;
        *tex = number_tex[which < PC_FOOD_STACK_MAX ? which - 2 : PC_FOOD_STACK_MAX - 2];
    }
}
