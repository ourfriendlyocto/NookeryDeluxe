/* pc_stargaze.c - The night sky through Celeste's telescope. See pc_stargaze.h.
 *
 * From ac-plus by BwahFox (https://github.com/BwahFox/ac-plus, MIT). */
#include "pc_stargaze.h"

#include "pc_cf_files.h"
#include "pc_cf_gx.h"
#include "pc_constellation.h"
#include "pc_platform.h"

#include <SDL3/SDL.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static PCSkyGaze s_gaze;
static PCGXHTex s_tex_cloud, s_tex_star, s_tex_moon;
static int s_inited;

#define SKY_PI 3.14159265f
#define SKY_COL_W (2.0f * SKY_PI / (float)PC_CONST_COLS)
#define SKY_ROW_H PC_CONST_CELL

/* Uncompressed 32-bit .tga as written by pc_cf_convert.cpp; not ready if missing. red_alpha: the red
 * channel goes into alpha too (the clouds' cover is cut from it, in the TEV) */
static void sky_load_tga(PCGXHTex* t, const char* path, int repeat, int red_alpha) {
    unsigned char hdr[18];
    unsigned char* px;
    FILE* f = pc_cf_open(path);
    int w, h, y, x;

    memset(t, 0, sizeof(*t));
    if (f == NULL) {
        return;
    }
    if (fread(hdr, 1, sizeof(hdr), f) != sizeof(hdr) || hdr[2] != 2 || hdr[16] != 32) {
        fclose(f);
        return;
    }
    w = hdr[12] | (hdr[13] << 8);
    h = hdr[14] | (hdr[15] << 8);
    fseek(f, 18 + hdr[0], SEEK_SET);
    px = malloc((size_t)w * h * 4);
    if (px == NULL || fread(px, 4, (size_t)w * h, f) != (size_t)w * h) {
        free(px);
        fclose(f);
        return;
    }
    fclose(f);

    for (y = 0; y < h; y++) { /* BGRA -> RGBA */
        for (x = 0; x < w; x++) {
            unsigned char* p = px + ((size_t)y * w + x) * 4;
            unsigned char tmp = p[0];
            p[0] = p[2];
            p[2] = tmp;
            if (red_alpha) {
                p[3] = p[0];
            }
        }
    }
    if (!(hdr[17] & 0x20)) { /* bottom-up: flip so row 0 is the top */
        for (y = 0; y < h / 2; y++) {
            for (x = 0; x < w * 4; x++) {
                unsigned char tmp = px[(size_t)y * w * 4 + x];
                px[(size_t)y * w * 4 + x] = px[(size_t)(h - 1 - y) * w * 4 + x];
                px[(size_t)(h - 1 - y) * w * 4 + x] = tmp;
            }
        }
    }
    pc_gxh_tex_init(t, px, w, h, repeat, repeat, 1);
    free(px);
}

static void sky_init(void) {
    if (s_inited) {
        return;
    }
    s_inited = 1;
    sky_load_tga(&s_tex_cloud, "cloud.tga", 1, 1);
    sky_load_tga(&s_tex_star, "star.tga", 0, 0);
    sky_load_tga(&s_tex_moon, "moon.tga", 0, 0);
}

/* view: world -> eye, rows are the eye axes in world space plus translation */
typedef struct {
    float proj[4]; /* 1/P00, 1/P11, P02, P12 */
    float eye_to_world[9];
    float dip;
    float heading;
    float zenith[3];
    float horizon[3];
    float night, overcast, turn;
    int line_num;
    int edit_num; /* the first edit_num lines are the one being edited */
    const float (*lines)[4];
    float alpha;  /* < 1 blends over what's drawn */
    int ground;   /* dark ground below the horizon (the stargazing view) */
    float hl[4];  /* stars to ring: cursor az, up; picked az, up */
    int hl_on;    /* 1 cursor, 2 picked */
} SkyParams;

/* --- drawing: a grid of vertex colours (the gradient) with the rest drawn over it as
 * geometry (stars, lines, moon, rainbow, clouds), all in screen space ---------------------------------------------- */

#define SKY_GRID_W 40
#define SKY_GRID_H 30

static float sky_smoothstep(float e0, float e1, float x) {
    float t = (x - e0) / (e1 - e0);

    t = t < 0.0f ? 0.0f : t > 1.0f ? 1.0f : t;
    return t * t * (3.0f - 2.0f * t);
}

static float sky_clamp01(float x) {
    return x < 0.0f ? 0.0f : x > 1.0f ? 1.0f : x;
}

static float sky_wrap(float a) {
    a = fmodf(a + SKY_PI, 2.0f * SKY_PI);
    if (a < 0.0f) {
        a += 2.0f * SKY_PI;
    }
    return a - SKY_PI;
}

static float sky_hash(int col, int row, u32 k) {
    u32 h = (u32)col * 0x8DA6B343u + (u32)row * 0xD8163841u + k * 0xCB1AB31Fu;

    h ^= h >> 13;
    h *= 0x5BD1E995u;
    h ^= h >> 15;
    return (float)(h & 0xFFFFFFu) / 16777216.0f;
}

/* colour for GXColor4u8 through the x2 TEV of pc_gxh_mesh_state */
static u8 sky_c(float v) {
    v *= 127.5f;
    return (u8)(v <= 0.0f ? 0 : v >= 255.0f ? 255 : v + 0.5f);
}

static u8 sky_a(float v) {
    v *= 255.0f;
    return (u8)(v <= 0.0f ? 0 : v >= 255.0f ? 255 : v + 0.5f);
}

/* screen (ndc) -> az and angle above the horizon */
static void sky_ndc_to_sky(const SkyParams* sp, float nx, float ny, float* az, float* above) {
    float e[3] = { (nx + sp->proj[2]) * sp->proj[0], (ny + sp->proj[3]) * sp->proj[1], -1.0f };
    float d[3], len;
    int k;

    for (k = 0; k < 3; k++) {
        d[k] = sp->eye_to_world[0 * 3 + k] * e[0] + sp->eye_to_world[1 * 3 + k] * e[1] +
               sp->eye_to_world[2 * 3 + k] * e[2];
    }
    len = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
    d[0] /= len, d[1] /= len, d[2] /= len;
    *above = asinf(d[1] < -1.0f ? -1.0f : d[1] > 1.0f ? 1.0f : d[1]) + sp->dip;
    *az = atan2f(d[0], -d[2]);
}

/* az and angle above the horizon -> screen (ndc); FALSE when behind the camera */
static int sky_to_ndc(const SkyParams* sp, float az, float above, float* nx, float* ny) {
    float el = above - sp->dip;
    float d[3] = { sinf(az) * cosf(el), sinf(el), -cosf(az) * cosf(el) };
    float e[3];
    int i;

    for (i = 0; i < 3; i++) {
        e[i] = sp->eye_to_world[i * 3 + 0] * d[0] + sp->eye_to_world[i * 3 + 1] * d[1] +
               sp->eye_to_world[i * 3 + 2] * d[2];
    }
    if (e[2] > -0.02f) {
        return FALSE;
    }
    *nx = e[0] / -e[2] / sp->proj[0] - sp->proj[2];
    *ny = e[1] / -e[2] / sp->proj[1] - sp->proj[3];
    return TRUE;
}

static void sky_vtx(float nx, float ny, u8 r, u8 g, u8 b, u8 a) {
    GXPosition3f32(nx, ny, 0.0f);
    GXColor4u8(r, g, b, a);
}

static void sky_vtx_uv(float nx, float ny, u8 r, u8 g, u8 b, u8 a, float u, float v) {
    GXPosition3f32(nx, ny, 0.0f);
    GXColor4u8(r, g, b, a);
    GXTexCoord2f32(u, v);
}

/* The view's sky: what range of angles the screen covers */
typedef struct {
    float az[SKY_GRID_H + 1][SKY_GRID_W + 1];
    float above[SKY_GRID_H + 1][SKY_GRID_W + 1];
    float daz_min, daz_max; /* around sp->heading */
    float above_min, above_max;
} SkyView;

static SkyView s_view;

static void sky_view(const SkyParams* sp) {
    int x, y;

    s_view.daz_min = 10.0f, s_view.daz_max = -10.0f;
    s_view.above_min = 10.0f, s_view.above_max = -10.0f;
    for (y = 0; y <= SKY_GRID_H; y++) {
        for (x = 0; x <= SKY_GRID_W; x++) {
            float az, above, daz;

            sky_ndc_to_sky(sp, -1.0f + 2.0f * x / SKY_GRID_W, -1.0f + 2.0f * y / SKY_GRID_H, &az, &above);
            s_view.az[y][x] = az;
            s_view.above[y][x] = above;
            daz = sky_wrap(az - sp->heading);
            if (daz < s_view.daz_min) s_view.daz_min = daz;
            if (daz > s_view.daz_max) s_view.daz_max = daz;
            if (above < s_view.above_min) s_view.above_min = above;
            if (above > s_view.above_max) s_view.above_max = above;
        }
    }
    if (s_view.above_max > 1.2f) { /* the zenith in view: all the way round */
        s_view.daz_min = -SKY_PI, s_view.daz_max = SKY_PI;
    }
}

/* the gradient, with the gaze view's dark ground below the horizon */
static void sky_draw_gradient(const SkyParams* sp) {
    int x, y;

    pc_gxh_mesh_state(NULL, sp->alpha < 1.0f ? 1 : 0, FALSE, 0, GX_CULL_NONE);
    for (y = 0; y < SKY_GRID_H; y++) {
        GXBegin(GX_TRIANGLESTRIP, PC_GXH_VTXFMT, (SKY_GRID_W + 1) * 2);
        for (x = 0; x <= SKY_GRID_W; x++) {
            int r;

            for (r = 1; r >= 0; r--) {
                float above = s_view.above[y + r][x];
                float t = sky_smoothstep(-0.01f, 0.16f, above);
                float col[3];
                int k;

                for (k = 0; k < 3; k++) {
                    col[k] = sp->horizon[k] + (sp->zenith[k] - sp->horizon[k]) * t;
                }
                if (sp->ground) {
                    static const float dark[3] = { 0.04f, 0.07f, 0.10f };
                    float g = 1.0f - sky_smoothstep(-0.003f, 0.003f, above);

                    for (k = 0; k < 3; k++) {
                        col[k] += (dark[k] - col[k]) * g;
                    }
                }
                sky_vtx(-1.0f + 2.0f * x / SKY_GRID_W, -1.0f + 2.0f * (y + r) / SKY_GRID_H, sky_c(col[0]),
                        sky_c(col[1]), sky_c(col[2]), sky_a(sp->alpha));
            }
        }
        GXEnd();
    }
}

static float sky_star_vis(const SkyParams* sp, float above) {
    return sp->night * (1.0f - sp->overcast) * sky_smoothstep(0.0f, 0.02f, above);
}

/* A quad in sky space (saz, above): centre, half sizes; FALSE if not drawable */
static int sky_quad(const SkyParams* sp, float saz, float above, float hw, float hh, float q[4][2]) {
    float az = saz + sp->turn;

    return sky_to_ndc(sp, az - hw, above + hh, &q[0][0], &q[0][1]) &&
           sky_to_ndc(sp, az + hw, above + hh, &q[1][0], &q[1][1]) &&
           sky_to_ndc(sp, az + hw, above - hh, &q[2][0], &q[2][1]) &&
           sky_to_ndc(sp, az - hw, above - hh, &q[3][0], &q[3][1]);
}

static void sky_draw_stars(const SkyParams* sp, float secs) {
    int row, row_max;
    float saz0, saz1, c;

    if (!s_tex_star.ready || sp->night <= 0.0f || sp->overcast >= 1.0f) {
        return;
    }
    row_max = (int)(s_view.above_max / SKY_ROW_H) + 1;
    if (row_max > (int)(SKY_PI * 0.5f / SKY_ROW_H) + 1) {
        row_max = (int)(SKY_PI * 0.5f / SKY_ROW_H) + 1;
    }
    saz0 = sp->heading + s_view.daz_min - sp->turn - SKY_COL_W;
    saz1 = sp->heading + s_view.daz_max - sp->turn + SKY_COL_W;
    pc_gxh_mesh_state(&s_tex_star, 3, FALSE, 0, GX_CULL_NONE);
    GXBegin(GX_QUADS, PC_GXH_VTXFMT, GX_AUTO);
    for (row = s_view.above_min > 0.0f ? (int)(s_view.above_min / SKY_ROW_H) : 0; row < row_max; row++) {
        for (c = floorf(saz0 / SKY_COL_W); c <= saz1 / SKY_COL_W; c += 1.0f) {
            int col = ((int)c % PC_CONST_COLS + PC_CONST_COLS) % PC_CONST_COLS;
            float cx, cy, above, saz, h, twinkle, i;
            float q[4][2];
            u8 v;

            if (sky_hash(col, row, 0) <= 0.84f) {
                continue;
            }
            cx = 0.35f + 0.3f * sky_hash(col, row, 1);
            cy = 0.35f + 0.3f * sky_hash(col, row, 2);
            saz = (c + cx) * SKY_COL_W;
            above = (row + cy) * SKY_ROW_H;
            h = sky_hash(col, row, 3);
            twinkle = 0.6f + 0.4f * sinf(secs * (1.5f + 3.0f * h) + h * 40.0f);
            i = twinkle * sky_star_vis(sp, above) * sp->alpha;
            /* the star image spans 0.009 rad of the cell (its uv runs 0-1 there) */
            if (i <= 0.0f || !sky_quad(sp, saz, above, 0.375f * SKY_COL_W, 0.0045f, q)) {
                continue;
            }
            v = sky_c(i);
            sky_vtx_uv(q[0][0], q[0][1], v, v, v, 255, 0.0f, 0.0f);
            sky_vtx_uv(q[1][0], q[1][1], v, v, v, 255, 1.0f, 0.0f);
            sky_vtx_uv(q[2][0], q[2][1], v, v, v, 255, 1.0f, 1.0f);
            sky_vtx_uv(q[3][0], q[3][1], v, v, v, 255, 0.0f, 1.0f);
        }
    }
    GXEnd(); /* (GX_AUTO: nothing written draws nothing) */
}

/* A band along the sky-space segment a-b: full colour within core of it, fading out by edge */
static void sky_band(const SkyParams* sp, const float a[2], const float b[2], float core, float edge,
                     const float col[3], float alpha, int with_stars) {
    float dx = b[0] - a[0], dy = b[1] - a[1];
    float len = sqrtf(dx * dx + dy * dy), px, py;
    int steps, i, j;

    if (len < 1e-6f) {
        return;
    }
    px = -dy / len, py = dx / len;
    steps = 2 + (int)(len / 0.01f);
    if (steps > 24) {
        steps = 24;
    }
    for (j = 0; j < 3; j++) { /* the three strips across: fade in, core, fade out */
        GXBegin(GX_TRIANGLESTRIP, PC_GXH_VTXFMT, (u16)((steps + 1) * 2));
        for (i = 0; i <= steps; i++) {
            float t = (float)i / steps;
            float sx = a[0] + dx * t, sy = a[1] + dy * t;
            int r;

            for (r = 0; r < 2; r++) {
                int k = j + r;
                float off = k == 0 ? -edge : k == 1 ? -core : k == 2 ? core : edge;
                float vs = sx + px * off, va = sy + py * off;
                float al = (k == 1 || k == 2) ? alpha * (with_stars ? sky_star_vis(sp, va) : 1.0f) : 0.0f;
                float nx = 0.0f, ny = 0.0f;

                if (!sky_to_ndc(sp, vs + sp->turn, va, &nx, &ny)) {
                    nx = ny = 2.0f, al = 0.0f;
                }
                sky_vtx(nx, ny, sky_c(col[0]), sky_c(col[1]), sky_c(col[2]), sky_a(al));
            }
        }
        GXEnd();
    }
}

static void sky_draw_lines(const SkyParams* sp, float secs) {
    static const float glow[3] = { 0.72f, 0.84f, 1.0f };
    static const float edit[3] = { 1.0f, 0.86f, 0.45f };
    int i;

    if (sp->night <= 0.0f || (sp->line_num <= 0 && sp->hl_on == 0)) {
        return;
    }
    pc_gxh_mesh_state(NULL, 1, FALSE, 0, GX_CULL_NONE);
    for (i = 0; i < sp->line_num; i++) {
        const float* l = sp->lines[i];
        float a[2] = { l[0], l[1] }, b[2] = { l[2], l[3] };
        int ed = i < sp->edit_num;

        sky_band(sp, a, b, 0.0008f, 0.0028f, ed ? edit : glow, (ed ? 0.85f : 0.55f) * sp->alpha, TRUE);
    }
    /* rings around the cursor star and the picked one */
    for (i = 0; i < 2; i++) {
        static const float white[3] = { 1.0f, 1.0f, 1.0f };
        static const float gold[3] = { 1.0f, 0.8f, 0.3f };
        const float* col = i == 0 ? white : gold;
        float al = (0.6f + 0.3f * sinf(secs * 6.0f)) * sp->alpha;
        int seg;

        if ((sp->hl_on & (1 << i)) == 0) {
            continue;
        }
        for (seg = 0; seg < 32; seg++) {
            float t0 = seg * 2.0f * SKY_PI / 32.0f, t1 = (seg + 1) * 2.0f * SKY_PI / 32.0f;
            float a[2] = { sp->hl[i * 2] + 0.0085f * cosf(t0), sp->hl[i * 2 + 1] + 0.0085f * sinf(t0) };
            float b[2] = { sp->hl[i * 2] + 0.0085f * cosf(t1), sp->hl[i * 2 + 1] + 0.0085f * sinf(t1) };

            sky_band(sp, a, b, 0.0006f, 0.0016f, col, al, FALSE);
        }
    }
}

static void sky_draw_moon(const SkyParams* sp) {
    float q[4][2];
    float vis = sp->night * (1.0f - 0.8f * sp->overcast) * sp->alpha;
    float az = sp->heading + 0.16f;
    u8 a = sky_a(vis);
    u8 w = sky_c(1.0f);

    if (!s_tex_moon.ready || vis <= 0.0f) {
        return;
    }
    if (!sky_to_ndc(sp, az - 0.016f, 0.034f + 0.016f, &q[0][0], &q[0][1]) ||
        !sky_to_ndc(sp, az + 0.016f, 0.034f + 0.016f, &q[1][0], &q[1][1]) ||
        !sky_to_ndc(sp, az + 0.016f, 0.034f - 0.016f, &q[2][0], &q[2][1]) ||
        !sky_to_ndc(sp, az - 0.016f, 0.034f - 0.016f, &q[3][0], &q[3][1])) {
        return;
    }
    pc_gxh_mesh_state(&s_tex_moon, 1, FALSE, 0, GX_CULL_NONE);
    GXBegin(GX_QUADS, PC_GXH_VTXFMT, 4);
    sky_vtx_uv(q[0][0], q[0][1], w, w, w, a, 0.0f, 0.0f);
    sky_vtx_uv(q[1][0], q[1][1], w, w, w, a, 1.0f, 0.0f);
    sky_vtx_uv(q[2][0], q[2][1], w, w, w, a, 1.0f, 1.0f);
    sky_vtx_uv(q[3][0], q[3][1], w, w, w, a, 0.0f, 1.0f);
    GXEnd();
}

/* the clouds along the horizon; their cover is cut from the texture in the TEV (alpha = (red - cover) x 4) */
static void sky_draw_clouds(const SkyParams* sp, float secs) {
    const int ROWS = 6;
    float az0 = sp->heading + s_view.daz_min - 0.05f, az1 = sp->heading + s_view.daz_max + 0.05f;
    int cols = (int)((az1 - az0) / 0.03f) + 1, x, y;
    float cover = 0.62f + (0.25f - 0.62f) * sp->overcast;
    float cloud[3];
    int k;
    GXColor kc = { 0, 0, 0, 0 };

    if (!s_tex_cloud.ready || s_view.above_min > 0.10f) {
        return;
    }
    if (cols > 400) {
        cols = 400;
    }
    for (k = 0; k < 3; k++) {
        cloud[k] = (sp->horizon[k] + (1.0f - sp->horizon[k]) * 0.8f) * (1.0f - 0.55f * sp->night);
    }
    pc_gxh_mesh_state(&s_tex_cloud, 1, FALSE, 0, GX_CULL_NONE);
    kc.a = sky_a(cover);
    GXSetTevKColor(GX_KCOLOR0, kc);
    GXSetTevKAlphaSel(GX_TEVSTAGE0, GX_TEV_KASEL_K0_A);
    GXSetNumTevStages(2);
    GXSetTevColorIn(GX_TEVSTAGE0, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO, GX_CC_RASC);
    GXSetTevAlphaIn(GX_TEVSTAGE0, GX_CA_KONST, GX_CA_ZERO, GX_CA_ZERO, GX_CA_TEXA);
    GXSetTevAlphaOp(GX_TEVSTAGE0, GX_TEV_SUB, GX_TB_ZERO, GX_CS_SCALE_4, GX_TRUE, GX_TEVPREV);
    GXSetTevDirect(GX_TEVSTAGE1);
    GXSetTevSwapMode(GX_TEVSTAGE1, GX_TEV_SWAP0, GX_TEV_SWAP0);
    GXSetTevOrder(GX_TEVSTAGE1, GX_TEXCOORD_NULL, GX_TEXMAP_NULL, GX_COLOR0A0);
    GXSetTevColorIn(GX_TEVSTAGE1, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO, GX_CC_CPREV);
    GXSetTevAlphaIn(GX_TEVSTAGE1, GX_CA_ZERO, GX_CA_APREV, GX_CA_RASA, GX_CA_ZERO);
    GXSetTevColorOp(GX_TEVSTAGE1, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
    GXSetTevAlphaOp(GX_TEVSTAGE1, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);

    for (y = 0; y < ROWS; y++) {
        GXBegin(GX_TRIANGLESTRIP, PC_GXH_VTXFMT, (u16)((cols + 1) * 2));
        for (x = 0; x <= cols; x++) {
            float az = az0 + (az1 - az0) * x / cols;
            int r;

            for (r = 1; r >= 0; r--) {
                /* (the gaze view's ground hides what's below the horizon) */
                float above0 = sp->ground ? 0.0f : -0.01f;
                float above = above0 + (0.10f - above0) * (float)(y + r) / ROWS;
                float v = above / 0.10f;
                float fade = sky_clamp01(1.0f - v) * 0.9f * sp->alpha;
                float nx = 2.0f, ny = 2.0f;

                if (!sky_to_ndc(sp, az, above, &nx, &ny)) {
                    fade = 0.0f;
                }
                sky_vtx_uv(nx, ny, sky_c(cloud[0]), sky_c(cloud[1]), sky_c(cloud[2]), sky_a(fade),
                           az / (2.0f * SKY_PI) * 10.0f + secs * 0.012f, v * 0.6f);
            }
        }
        GXEnd();
    }
}

static void sky_render(const SkyParams* sp) {
    float secs = (float)SDL_GetTicks() / 1000.0f;

    pc_gxh_screen();
    sky_view(sp);
    sky_draw_gradient(sp);
    sky_draw_stars(sp, secs);
    sky_draw_lines(sp, secs);
    sky_draw_moon(sp);
    sky_draw_clouds(sp, secs);
    pc_gxh_screen_end();
}

/* The stargazing view: looking up at heading/pitch with fov_y, over the whole screen */
static void sky_draw_gaze(void) {
    SkyParams sp;
    float ch = cosf(s_gaze.heading), sh = sinf(s_gaze.heading);
    float cp = cosf(s_gaze.pitch), spi = sinf(s_gaze.pitch);
    float fwd[3] = { sh * cp, spi, -ch * cp };
    float right[3] = { ch, 0.0f, sh };
    float up[3] = { right[1] * fwd[2] - right[2] * fwd[1], right[2] * fwd[0] - right[0] * fwd[2],
                    right[0] * fwd[1] - right[1] * fwd[0] };
    float t = tanf(s_gaze.fov_y * 0.5f);
    int i;

    sky_init();
    memset(&sp, 0, sizeof(sp));
    sp.proj[0] = t * (float)g_pc_window_w / (float)(g_pc_window_h > 0 ? g_pc_window_h : 1);
    sp.proj[1] = t;
    for (i = 0; i < 3; i++) { /* columns: right, up, back */
        sp.eye_to_world[i] = right[i];
        sp.eye_to_world[3 + i] = up[i];
        sp.eye_to_world[6 + i] = -fwd[i];
    }
    sp.heading = s_gaze.heading;
    memcpy(sp.zenith, s_gaze.zenith, sizeof(sp.zenith));
    memcpy(sp.horizon, s_gaze.horizon, sizeof(sp.horizon));
    sp.night = s_gaze.night;
    sp.overcast = s_gaze.overcast;
    sp.turn = s_gaze.turn;
    sp.line_num = s_gaze.line_num;
    sp.edit_num = s_gaze.edit_num;
    sp.lines = (const float(*)[4])s_gaze.lines;
    sp.alpha = s_gaze.alpha;
    sp.ground = 1;
    memcpy(sp.hl, s_gaze.hl, sizeof(sp.hl));
    sp.hl_on = s_gaze.hl_on;
    sky_render(&sp);
}

void pc_sky_set_gaze(const PCSkyGaze* gaze) {
    s_gaze = *gaze;
    if (s_gaze.line_num > PC_SKY_LINE_MAX) {
        s_gaze.line_num = PC_SKY_LINE_MAX;
    }
}

void pc_stargaze_noop(unsigned int tag) {
    if (tag == PC_NOOP_STARGAZE && s_gaze.alpha > 0.0f) {
        sky_draw_gaze();
    }
}
