/* pc_nh_draw.c - Smooth flat shapes for menus. See pc_nh_draw.h. */
#include "pc_nh_draw.h"

#include "m_font.h"
#include "m_lib.h"
#include "sys_matrix.h"

#include <math.h>

extern int g_pc_window_h;

#define TURN 6.28318531f

/* The shapes of one frame. They get their own room, so that a full page of them never crowds out the game's lists. */
#define MAX_GFX 24576
#define MAX_VTX 49152

static Gfx frame_gfx[MAX_GFX];
static Vtx frame_vtx[MAX_VTX];
static int used_gfx;
static int used_vtx;

void nh_new_frame(void) {
    used_gfx = 0;
    used_vtx = 0;
}

static Gfx shape_mode[] = {
    gsDPPipeSync(),
    gsSPTexture(0, 0, 0, 0, G_OFF),
    gsSPClearGeometryMode(G_ZBUFFER | G_CULL_BOTH | G_FOG | G_LIGHTING | G_TEXTURE_GEN | G_TEXTURE_GEN_LINEAR | G_LOD),
    gsSPSetGeometryMode(G_SHADE | G_SHADING_SMOOTH),
    gsDPSetOtherMode(G_AD_DISABLE | G_CD_DISABLE | G_CK_NONE | G_TC_FILT | G_TF_BILERP | G_TT_NONE | G_TL_TILE |
                         G_TD_CLAMP | G_TP_PERSP | G_CYC_1CYCLE | G_PM_NPRIMITIVE,
                     G_AC_NONE | G_ZS_PRIM | G_RM_XLU_SURF | G_RM_XLU_SURF2),
    gsDPSetCombineMode(G_CC_SHADE, G_CC_SHADE),
    gsSPEndDisplayList(),
};

void nh_begin(NhPen* pen, GRAPH* graph, int font_mode) {
    pen->graph = graph;
    pen->font_mode = font_mode;
    pen->edge = g_pc_window_h > 240 ? 240.0f / (f32)g_pc_window_h : 1.0f;
    pen->alpha = 1.0f;
    nh_transform(pen, 0.0f, 0.0f, 1.0f, 0.0f);

    if (font_mode == mFont_MODE_FONT) {
        mFont_SetMatrix(graph, mFont_MODE_FONT);
    } else {
        Matrix_push();
        Matrix_translate(0.0f, 0.0f, 140.0f, MTX_LOAD);
    }

    OPEN_DISP(graph);
    pen->gfx = &frame_gfx[used_gfx];
    if (used_gfx < MAX_GFX - 8) {
        if (font_mode == mFont_MODE_FONT) {
            gSPDisplayList(NOW_FONT_DISP++, pen->gfx);
        } else {
            gSPDisplayList(NOW_POLY_OPA_DISP++, pen->gfx);
        }
    }
    CLOSE_DISP(graph);
    if (used_gfx >= MAX_GFX - 8) {
        pen->gfx = NULL;
        return;
    }

    gSPDisplayList(pen->gfx++, shape_mode);
    gSPMatrix(pen->gfx++, _Matrix_to_Mtx_new(graph), G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_MODELVIEW);
}

void nh_end(NhPen* pen) {
    GRAPH* graph = pen->graph;

    if (pen->gfx != NULL) {
        gDPPipeSync(pen->gfx++);
        gSPMatrix(pen->gfx++, &Mtx_clear, G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_MODELVIEW);
        gSPEndDisplayList(pen->gfx++);
        used_gfx = (int)(pen->gfx - frame_gfx);
    }

    if (pen->font_mode == mFont_MODE_FONT) {
        mFont_UnSetMatrix(graph, mFont_MODE_FONT);
    } else {
        Matrix_pull();
    }
    /* Text expects the state that text leaves behind */
    mFont_SetMode(graph, pen->font_mode);
}

void nh_transform(NhPen* pen, f32 pivot_x, f32 pivot_y, f32 scale, f32 degrees) {
    pen->pivot_x = pivot_x;
    pen->pivot_y = pivot_y;
    pen->scale = scale;
    pen->cos_a = cosf(degrees * (TURN / 360.0f));
    pen->sin_a = sinf(degrees * (TURN / 360.0f));
}

static NhPoint place(const NhPen* pen, f32 x, f32 y) {
    NhPoint p;

    x = (x - pen->pivot_x) * pen->scale;
    y = (y - pen->pivot_y) * pen->scale;
    p.x = pen->pivot_x + x * pen->cos_a - y * pen->sin_a;
    p.y = pen->pivot_y + x * pen->sin_a + y * pen->cos_a;
    return p;
}

static void put(Vtx* v, NhPoint p, NhColor c, int a) {
    /* The matrix has 16 steps to a pixel */
    v->v.ob[0] = (s16)lrintf((p.x - 160.0f) * 16.0f);
    v->v.ob[1] = (s16)lrintf((120.0f - p.y) * 16.0f);
    v->v.ob[2] = 0;
    v->v.flag = 0;
    v->v.tc[0] = 0;
    v->v.tc[1] = 0;
    v->v.cn[0] = c.r;
    v->v.cn[1] = c.g;
    v->v.cn[2] = c.b;
    v->v.cn[3] = (u8)a;
}

void nh_shape_shaded(NhPen* pen, const NhPoint* points, int count, NhColor top, NhColor bottom) {
    NhPoint in[NH_MAX_POINTS];
    NhPoint out[NH_MAX_POINTS];
    NhColor col[NH_MAX_POINTS];
    NhPoint placed[NH_MAX_POINTS];
    NhPoint mid = { 0.0f, 0.0f };
    NhColor mid_col;
    f32 y0 = 1e6f;
    f32 y1 = -1e6f;
    f32 area = 0.0f;
    f32 side;
    int alpha = (int)((f32)top.a * pen->alpha + 0.5f);
    int n;
    int i;
    int k;
    Vtx* v;

    if (count > NH_MAX_POINTS) {
        count = NH_MAX_POINTS;
    }
    if (pen->gfx == NULL || count < 3 || alpha <= 0 || pen->scale < 0.01f) {
        return;
    }

    for (i = 0; i < count; i++) {
        placed[i] = place(pen, points[i].x, points[i].y);
        mid.x += placed[i].x / (f32)count;
        mid.y += placed[i].y / (f32)count;
        y0 = MIN(y0, points[i].y);
        y1 = MAX(y1, points[i].y);
    }
    for (i = 0; i < count; i++) {
        const NhPoint* a = &placed[i];
        const NhPoint* b = &placed[(i + 1) % count];

        area += a->x * b->y - b->x * a->y;
    }
    side = area > 0.0f ? 0.5f * pen->edge : -0.5f * pen->edge;

    for (i = 0; i < count; i++) {
        const NhPoint* a = &placed[(i + count - 1) % count];
        const NhPoint* b = &placed[(i + 1) % count];
        f32 dx = b->x - a->x;
        f32 dy = b->y - a->y;
        f32 len = sqrtf(dx * dx + dy * dy);
        f32 t = y1 > y0 ? (points[i].y - y0) / (y1 - y0) : 0.0f;

        if (len < 0.0001f) {
            len = 1.0f;
        }
        dx *= side / len;
        dy *= side / len;
        out[i].x = placed[i].x + dy;
        out[i].y = placed[i].y - dx;
        in[i].x = placed[i].x - dy;
        in[i].y = placed[i].y + dx;
        col[i].r = (u8)(top.r + (bottom.r - top.r) * t);
        col[i].g = (u8)(top.g + (bottom.g - top.g) * t);
        col[i].b = (u8)(top.b + (bottom.b - top.b) * t);
    }
    mid_col.r = (u8)((top.r + bottom.r) / 2);
    mid_col.g = (u8)((top.g + bottom.g) / 2);
    mid_col.b = (u8)((top.b + bottom.b) / 2);

    /* Fans of up to 14 edges: the middle, then a point inside and one outside the soft rim for each corner */
    for (i = 0; i < count; i += n) {
        Gfx* gfx = pen->gfx;

        n = MIN(count - i, 14);
        if (used_vtx + 2 * n + 3 > MAX_VTX || gfx + 2 * n + 8 > &frame_gfx[MAX_GFX]) {
            return;
        }
        v = &frame_vtx[used_vtx];
        used_vtx += 2 * n + 3;

        put(&v[0], mid, mid_col, alpha);
        for (k = 0; k <= n; k++) {
            int j = (i + k) % count;

            put(&v[1 + 2 * k], in[j], col[j], alpha);
            put(&v[2 + 2 * k], out[j], col[j], 0);
        }
        gSPVertex(gfx++, v, 2 * n + 3, 0);
        for (k = 0; k < n; k++) {
            int a = 1 + 2 * k;

            gSP1Triangle(gfx++, 0, a, a + 2, 0);
            gSP2Triangles(gfx++, a, a + 1, a + 3, 0, a, a + 3, a + 2, 0);
        }
        pen->gfx = gfx;
    }
}

void nh_shape(NhPen* pen, const NhPoint* points, int count, NhColor color) {
    nh_shape_shaded(pen, points, count, color, color);
}

void nh_curve(NhPen* pen, const NhPoint* points, int count, f32 x, f32 y, f32 half_w, f32 half_h, NhColor color) {
    NhPoint out[NH_MAX_POINTS];
    int steps = MAX(1, NH_MAX_POINTS / count);
    int n = 0;
    int i;
    int k;

    for (i = 0; i < count; i++) {
        NhPoint a = points[(i + count - 1) % count];
        NhPoint b = points[i];
        NhPoint c = points[(i + 1) % count];
        NhPoint d = points[(i + 2) % count];

        for (k = 0; k < steps && n < NH_MAX_POINTS; k++, n++) {
            f32 t = (f32)k / (f32)steps;
            f32 w0 = ((-0.5f * t + 1.0f) * t - 0.5f) * t;
            f32 w1 = (1.5f * t - 2.5f) * t * t + 1.0f;
            f32 w2 = ((-1.5f * t + 2.0f) * t + 0.5f) * t;
            f32 w3 = (0.5f * t - 0.5f) * t * t;

            out[n].x = x + half_w * (w0 * a.x + w1 * b.x + w2 * c.x + w3 * d.x);
            out[n].y = y + half_h * (w0 * a.y + w1 * b.y + w2 * c.y + w3 * d.y);
        }
    }
    nh_shape(pen, out, n, color);
}

void nh_box(NhPen* pen, f32 x, f32 y, f32 w, f32 h, f32 radius, NhColor color) {
    static const f32 dir[4][2] = { { 1, 1 }, { 0, 1 }, { 0, 0 }, { 1, 0 } };
    NhPoint out[4 * 9];
    int corner;
    int i;
    int n = 0;

    radius = MIN(radius, 0.5f * MIN(w, h));
    for (corner = 0; corner < 4; corner++) {
        f32 cx = dir[corner][0] ? x + w - radius : x + radius;
        f32 cy = dir[corner][1] ? y + h - radius : y + radius;

        for (i = 0; i < 9; i++, n++) {
            f32 a = ((f32)corner + (f32)i / 8.0f) * (TURN / 4.0f);

            out[n].x = cx + radius * cosf(a);
            out[n].y = cy + radius * sinf(a);
        }
    }
    nh_shape(pen, out, n, color);
}

void nh_oval(NhPen* pen, f32 x, f32 y, f32 radius_x, f32 radius_y, NhColor color) {
    NhPoint out[40];
    f32 big = MAX(radius_x, radius_y) * pen->scale / pen->edge;
    int n = big < 6.0f ? 12 : big < 24.0f ? 24 : 40;
    int i;

    for (i = 0; i < n; i++) {
        f32 a = (f32)i * (TURN / (f32)n);

        out[i].x = x + radius_x * cosf(a);
        out[i].y = y + radius_y * sinf(a);
    }
    nh_shape(pen, out, n, color);
}

void nh_line(NhPen* pen, f32 x0, f32 y0, f32 x1, f32 y1, f32 width, NhColor color) {
    NhPoint out[14];
    f32 a = atan2f(y1 - y0, x1 - x0);
    int i;

    for (i = 0; i < 14; i++) {
        int end = i < 7;
        f32 b = a + TURN * (end ? -0.25f + (f32)i / 12.0f : 0.25f + (f32)(i - 7) / 12.0f);

        out[i].x = (end ? x1 : x0) + 0.5f * width * cosf(b);
        out[i].y = (end ? y1 : y0) + 0.5f * width * sinf(b);
    }
    nh_shape(pen, out, 14, color);
}

void nh_triangle(NhPen* pen, f32 x0, f32 y0, f32 x1, f32 y1, f32 x2, f32 y2, NhColor color) {
    NhPoint p[3];

    p[0].x = x0;
    p[0].y = y0;
    p[1].x = x1;
    p[1].y = y1;
    p[2].x = x2;
    p[2].y = y2;
    nh_shape(pen, p, 3, color);
}
