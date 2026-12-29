#include "libforest/gbi_extensions.h"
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

/* ---- The basket on the ground ---- */

#define BASKET_MODE(pal, tex)                                                                                          \
    gsSPTexture(0, 0, 0, G_TX_RENDERTILE, G_ON), gsDPSetRenderMode(G_RM_FOG_SHADE_A, G_RM_AA_ZB_TEX_EDGE2),            \
        gsDPSetCombineLERP(TEXEL0, 0, SHADE, 0, 0, 0, 0, TEXEL0, PRIMITIVE, 0, COMBINED, 0, 0, 0, 0, COMBINED),        \
        gsDPLoadTLUT_Dolphin(15, 16, 1, pal),                                                                          \
        gsDPSetTextureImage_Dolphin(G_IM_FMT_CI, G_IM_SIZ_4b, PC_FOOD_ICON_SIZE, PC_FOOD_ICON_SIZE, tex),              \
        gsDPSetTile_Dolphin(G_DOLPHIN_TLUT_DEFAULT_MODE, 0, 15, GX_CLAMP, GX_CLAMP, 0, 0),                             \
        gsDPSetPrimColor(0, 128, 255, 255, 255, 255),                                                                  \
        gsSPLoadGeometryMode(G_ZBUFFER | G_SHADE | G_CULL_BACK | G_FOG | G_LIGHTING | G_SHADING_SMOOTH |               \
                             G_DECAL_LEQUAL),                                                                          \
        gsSPEndDisplayList()

/* A picture that leans back like those of the food itself: how far right, up and in front, and the size of its texture */
#define CORNER(u, v, n, s, t, nx, ny, nz)                                                                              \
    { { { (s16)(u), (s16)(0.7071f * ((v) + (n))), (s16)(750.0f + 0.7071f * ((n) - (v))) }, 0, { (s), (t) }, { (u8)(nx), ny, nz, 255 } } }
#define PICTURE(u, v, n, half, size)                                                                                   \
    CORNER((u) - (half), (v) + (half), n, 0, 0, -28, 100, 60), CORNER((u) - (half), (v) - (half), n, 0, (size) * 32, -28, 60, 100), \
        CORNER((u) + (half), (v) - (half), n, (size) * 32, (size) * 32, 28, 60, 100),                                  \
        CORNER((u) + (half), (v) + (half), n, (size) * 32, 0, 28, 100, 60)

static Vtx basket_v[] = {
    PICTURE(0.0f, 1500.0f, 0.0f, 1700.0f, PC_FOOD_ICON_SIZE),
    PICTURE(-560.0f, 1780.0f, 60.0f, 935.0f, 32),
    PICTURE(560.0f, 1780.0f, 120.0f, 935.0f, 32),
    PICTURE(0.0f, 1500.0f, 180.0f, 1700.0f, PC_FOOD_ICON_SIZE),
};

static Gfx basket_back_mode[] = { BASKET_MODE(basket_back_pal, basket_back_tex) };
static Gfx basket_front_mode[] = { BASKET_MODE(basket_front_pal, basket_front_tex) };

extern Gfx apple_DL_mode[], nuts_DL_mode[], pear_DL_mode[], peach_DL_mode[], orange_DL_mode[], matutake_DL_mode[];
extern Gfx obj_shop_candy_mat_modelT[], obj_item_cocoT_mat_model[], chestnut_DL_mode[];

Gfx pc_food_basket_mode[] = { gsDPPipeSync(), gsSPEndDisplayList() };

#define BASKET(food)                                                                                                   \
    {                                                                                                                  \
        gsSPDisplayList(basket_back_mode), gsSPVertex(basket_v, 16, 0), gsSP2Triangles(0, 1, 2, 0, 0, 2, 3, 0),        \
            gsSPDisplayList(food), gsSP2Triangles(4, 5, 6, 0, 4, 6, 7, 0), gsSP2Triangles(8, 9, 10, 0, 8, 10, 11, 0),  \
            gsSPDisplayList(basket_front_mode), gsSP2Triangles(12, 13, 14, 0, 12, 14, 15, 0), gsSPEndDisplayList(),    \
    }

/* In the order of the items */
Gfx pc_food_basket_vtx[][12] = {
    BASKET(apple_DL_mode),  BASKET(nuts_DL_mode),     BASKET(pear_DL_mode),
    BASKET(peach_DL_mode),  BASKET(orange_DL_mode),   BASKET(matutake_DL_mode),
    BASKET(obj_shop_candy_mat_modelT), BASKET(obj_item_cocoT_mat_model), BASKET(chestnut_DL_mode),
};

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
