/* pc_nh_ground.c - Paints a picture of the town from the ground that its acres are made of. See pc_nh_ui.h. */
#include "pc_nh_map.h"

#include "m_collision_bg.h"
#include "m_common_data.h"
#include "m_field_make.h"
#include "m_random_field.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define PX 8 /* to a unit */
#define W NH_GROUND_UNITS_X
#define H NH_GROUND_UNITS_Z
#define PAD NH_GROUND_PAD

ATTRIBUTE_ALIGN(32) static u8 picture[W * PX * H * PX * 2];

/* What a unit is, from 0 to 1 for each of these */
enum {
    LAND,   /* not the sea */
    TOWN,   /* inside of the borders */
    LEVEL1, /* higher ground */
    LEVEL2,
    SLOPE,
    STONE,
    SAND,
    WATER,
    BRIDGE,

    FIELD_NUM
};

static f32 field[FIELD_NUM][H][W];
static f32 weight[PX][4];
static int weight_at[PX];

u8* pc_nh_ground_picture(void) {
    return picture;
}

static const mCoBG_Collision_u* acre_ground(int bx, int bz, int* height) {
    static mFM_bg_data_c* found[(mFM_BG_ID_MAX) + 1];
    const mFM_combination_c* combi = Save_GetPointer(combi_table[bz][bx]);
    mActor_name_t id = data_combi_table[combi->combination_type].bg_id;
    int i;

    if (id > mFM_BG_ID_MAX) {
        return NULL;
    }
    for (i = 0; found[id] == NULL && i < data_bgd_number; i++) {
        if (data_bgd[i].bg_id == id) {
            found[id] = &data_bgd[i];
        }
    }
    *height = combi->height * 12;
    return found[id] != NULL ? &found[id]->collision[0][0] : NULL;
}

/* Rivers run between banks of either level */
static void level_under_water(s8 level[H][W]) {
    static s8 next[H][W];
    int pass;
    int x;
    int z;

    for (pass = 0; pass < 12; pass++) {
        memcpy(next, level, sizeof(next));
        for (z = 0; z < H; z++) {
            for (x = 0; x < W; x++) {
                if (level[z][x] < 0) {
                    s8 best = -1;

                    best = MAX(best, z > 0 ? level[z - 1][x] : -1);
                    best = MAX(best, z < H - 1 ? level[z + 1][x] : -1);
                    best = MAX(best, x > 0 ? level[z][x - 1] : -1);
                    best = MAX(best, x < W - 1 ? level[z][x + 1] : -1);
                    next[z][x] = best;
                }
            }
        }
        memcpy(level, next, sizeof(next));
    }
}

static void read_town(void) {
    static s8 level[H][W];
    int top_level = 0;
    int x;
    int z;

    memset(field, 0, sizeof(field));

    for (z = 0; z < H; z++) {
        for (x = 0; x < W; x++) {
            /* The rim around the town takes after the unit that it is next to */
            int ux = MIN(MAX(x - PAD, 0), 16 * 5 - 1);
            int uz = MIN(MAX(z - PAD, 0), 16 * 6 - 1);
            int inside = ux == x - PAD && uz == z - PAD;
            int base = 0;
            const mCoBG_Collision_u* ground = acre_ground(1 + ux / 16, 1 + uz / 16, &base);
            int attribute;
            int height;
            int step;

            level[z][x] = 0;
            if (ground == NULL) {
                field[LAND][z][x] = 1.0f;
                continue;
            }

            ground += (uz % 16) * 16 + ux % 16;
            attribute = ground->data.unit_attribute;
            height = base + (int)ground->data.center - 4;
            step = height > 0 ? height % 12 : 0;

            field[LAND][z][x] = attribute == mCoBG_ATTRIBUTE_SEA ? 0.0f : 1.0f;
            field[TOWN][z][x] = inside ? 1.0f : 0.0f;
            switch (attribute) {
                case mCoBG_ATTRIBUTE_WAVE:
                case mCoBG_ATTRIBUTE_36:
                case mCoBG_ATTRIBUTE_37:
                case mCoBG_ATTRIBUTE_38:
                case mCoBG_ATTRIBUTE_25:
                case mCoBG_ATTRIBUTE_26:
                    field[LAND][z][x] = 0.45f;
                    field[SAND][z][x] = 1.0f;
                    break;
                case mCoBG_ATTRIBUTE_SAND:
                    field[SAND][z][x] = 1.0f;
                    break;
                case mCoBG_ATTRIBUTE_STONE:
                    field[STONE][z][x] = 1.0f;
                    break;
            }

            if (attribute >= mCoBG_ATTRIBUTE_WATER && attribute <= mCoBG_ATTRIBUTE_RIVER_NE) {
                field[WATER][z][x] = 1.0f;
                level[z][x] = -1;
                continue;
            }
            if (attribute >= mCoBG_ATTRIBUTE_27 && attribute <= mCoBG_ATTRIBUTE_35 && uz != 4) {
                field[BRIDGE][z][x] = 1.0f;
                field[WATER][z][x] = 0.6f;
                level[z][x] = -1;
                continue;
            }
            if ((attribute >= mCoBG_ATTRIBUTE_39 && attribute <= mCoBG_ATTRIBUTE_46) ||
                (attribute >= mCoBG_ATTRIBUTE_59 && attribute <= mCoBG_ATTRIBUTE_62)) {
                field[WATER][z][x] = 0.38f;
            }

            /* roofs and the platform aren't higher ground */
            level[z][x] = (s8)((height + 1) / 12);
            if (attribute <= mCoBG_ATTRIBUTE_GRASS3 && step <= 1) {
                top_level = MAX(top_level, level[z][x]);
            }
            if (attribute <= mCoBG_ATTRIBUTE_SOIL1 && step >= 2 && step <= 10) {
                field[SLOPE][z][x] = 1.0f;
            }
        }
    }

    level_under_water(level);
    for (z = 0; z < H; z++) {
        for (x = 0; x < W; x++) {
            int l = MIN(level[z][x], top_level);

            field[LEVEL1][z][x] = l >= 1 ? 1.0f : 0.0f;
            field[LEVEL2][z][x] = l >= 2 ? 1.0f : 0.0f;
            /* slopes only go up to ground that is there */
            if (level[z][x] >= top_level) {
                field[SLOPE][z][x] = 0.0f;
            }
        }
    }
}

/* Smooth curves through the units, instead of squares */
static void prepare_weights(void) {
    int i;

    for (i = 0; i < PX; i++) {
        f32 t = ((f32)i + 0.5f) / (f32)PX - 0.5f;

        weight_at[i] = t < 0.0f ? -2 : -1;
        t -= floorf(t);
        weight[i][0] = (1.0f - t) * (1.0f - t) * (1.0f - t) / 6.0f;
        weight[i][1] = (3.0f * t * t * t - 6.0f * t * t + 4.0f) / 6.0f;
        weight[i][2] = (-3.0f * t * t * t + 3.0f * t * t + 3.0f * t + 1.0f) / 6.0f;
        weight[i][3] = t * t * t / 6.0f;
    }
}

static void read_row(int which, int py, f32* out) {
    f32 column[W];
    int z = py / PX + weight_at[py % PX];
    int x;
    int px;
    int k;

    for (x = 0; x < W; x++) {
        column[x] = 0.0f;
        for (k = 0; k < 4; k++) {
            column[x] += weight[py % PX][k] * field[which][MIN(MAX(z + k, 0), H - 1)][x];
        }
    }
    for (px = 0; px < W * PX; px++) {
        x = px / PX + weight_at[px % PX];
        out[px] = 0.0f;
        for (k = 0; k < 4; k++) {
            out[px] += weight[px % PX][k] * column[MIN(MAX(x + k, 0), W - 1)];
        }
    }
}

typedef struct {
    f32 r, g, b;
} Color;

static f32 inside_of(f32 value, f32 edge) {
    f32 a = (value - edge) * 9.0f + 0.5f;

    return a < 0.0f ? 0.0f : a > 1.0f ? 1.0f : a;
}

static void paint(Color* c, u32 rgb, f32 a) {
    c->r += ((f32)((rgb >> 16) & 0xFF) - c->r) * a;
    c->g += ((f32)((rgb >> 8) & 0xFF) - c->g) * a;
    c->b += ((f32)(rgb & 0xFF) - c->b) * a;
}

/* How far the shore is from the border of the town at this place */
static f32 rim_width(f32 along) {
    return 1.7f + 0.8f * sinf(along * 0.33f) + 0.55f * sinf(along * 0.81f + 1.3f);
}

static void put_pixel(int px, int py, const Color* c, f32 alpha) {
    u8* p = &picture[((py / 4) * (W * PX / 4) + px / 4) * 32 + ((py % 4) * 4 + px % 4) * 2];
    int r = (int)(c->r + 0.5f);
    int g = (int)(c->g + 0.5f);
    int b = (int)(c->b + 0.5f);
    int a = (int)(alpha * 7.0f + 0.5f);
    u16 v = a >= 7 ? (u16)(0x8000 | (r >> 3) << 10 | (g >> 3) << 5 | b >> 3)
                   : (u16)(a << 12 | (r >> 4) << 8 | (g >> 4) << 4 | b >> 4);

    p[0] = (u8)(v >> 8);
    p[1] = (u8)v;
}

void pc_nh_ground_paint(void) {
    static f32 row[FIELD_NUM][W * PX];
    static mFM_combination_c painted[BLOCK_Z_NUM][BLOCK_X_NUM];
    static int done;
    int px;
    int py;
    int i;

    if (done && memcmp(painted, Save_GetPointer(combi_table[0][0]), sizeof(painted)) == 0) {
        return;
    }
    memcpy(painted, Save_GetPointer(combi_table[0][0]), sizeof(painted));
    done = TRUE;

    prepare_weights();
    read_town();

    for (py = 0; py < H * PX; py++) {
        f32 z = ((f32)py + 0.5f) / (f32)PX - (f32)PAD;

        for (i = 0; i < FIELD_NUM; i++) {
            read_row(i, py, row[i]);
        }

        for (px = 0; px < W * PX; px++) {
            f32 x = ((f32)px + 0.5f) / (f32)PX - (f32)PAD;
            /* how far inside of the shore, with round corners */
            f32 dx = MIN(x + rim_width(z), 80.0f - x + rim_width(z + 40.0f));
            f32 dz = MIN(z + rim_width(x + 17.0f), 96.0f - z + 3.5f);
            f32 in = dx < 5.0f && dz < 5.0f ? 5.0f - sqrtf((5.0f - dx) * (5.0f - dx) + (5.0f - dz) * (5.0f - dz))
                                            : MIN(dx, dz);
            f32 shore = MIN(0.5f + 0.5f * in, row[LAND][px]);
            f32 land = inside_of(shore, 0.5f);
            f32 shallow = inside_of(shore, 0.16f);
            f32 rock = 1.0f - inside_of(row[TOWN][px], 0.62f);
            Color c = { 0xA6, 0xE8, 0xDC };

            if (shallow <= 0.0f) {
                put_pixel(px, py, &c, 0.0f);
                continue;
            }

            paint(&c, 0x4BA05A, land);
            paint(&c, 0x37804A, land * inside_of(row[LEVEL1][px], 0.30f));
            paint(&c, 0x6BC05A, land * inside_of(row[LEVEL1][px], 0.5f));
            paint(&c, 0x4FA24A, land * inside_of(row[LEVEL2][px], 0.30f));
            paint(&c, 0x9BD962, land * inside_of(row[LEVEL2][px], 0.5f));
            paint(&c, 0xC5DF8A, land * inside_of(row[SLOPE][px], 0.45f));
            paint(&c, 0xDAC693, land * inside_of(row[STONE][px], 0.5f));
            paint(&c, 0xF7EBBE, land * inside_of(row[SAND][px], 0.42f));
            if (z < 95.0f) {
                paint(&c, 0x7C8A80, land * rock);
                paint(&c, 0x9AA79A, land * rock * inside_of(shore, 0.85f));
            }
            paint(&c, 0x79D3CB, inside_of(row[WATER][px], 0.46f) * inside_of(shore, 0.3f));
            paint(&c, 0xB88853, inside_of(row[BRIDGE][px], 0.45f));

            /* the lines between acres */
            if (land > 0.5f && x > 0.0f && x < 80.0f && z > 0.0f && z < 96.0f) {
                f32 ax = fabsf(x - 16.0f * floorf(x / 16.0f + 0.5f));
                f32 az = fabsf(z - 16.0f * floorf(z / 16.0f + 0.5f));
                int dash_x = (int)floorf(x + 0.5f) % 2;
                int dash_z = (int)floorf(z + 0.5f) % 2;

                if ((ax < 0.16f && x > 1.0f && x < 79.0f && dash_z) || (az < 0.16f && z > 1.0f && z < 95.0f && dash_x)) {
                    paint(&c, 0xFFFFFF, 0.38f);
                }
            }

            put_pixel(px, py, &c, shallow);
        }
    }
}
