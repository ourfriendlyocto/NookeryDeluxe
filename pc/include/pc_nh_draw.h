#ifndef PC_NH_DRAW_H
#define PC_NH_DRAW_H

#include "types.h"
#include "graph.h"
#include "libforest/gbi_extensions.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Smooth flat shapes for menus: filled outlines with soft edges, drawn at whatever size the window has rather than
 * from a small picture. Everything is in the game's screen pixels, 320 by 240 with 0,0 at the top left.
 */

typedef struct {
    f32 x;
    f32 y;
} NhPoint;

typedef struct {
    u8 r, g, b, a;
} NhColor;

typedef struct {
    GRAPH* graph;
    Gfx* gfx;
    int font_mode; /* mFont_MODE_* */
    f32 edge;      /* width of the soft edge, one real pixel */
    f32 alpha;     /* on top of the colors' own */
    /* turned and scaled around a point */
    f32 pivot_x, pivot_y;
    f32 cos_a, sin_a;
    f32 scale;
} NhPen;

#define NH_MAX_POINTS 96

/* Starts drawing where text of this mode goes. Text can't be drawn until nh_end. */
/* Starts over with the room for shapes, once a frame */
void nh_new_frame(void);

void nh_begin(NhPen* pen, GRAPH* graph, int font_mode);
void nh_end(NhPen* pen);
/* From now on, everything is scaled and turned (clockwise, in degrees) around this point */
void nh_transform(NhPen* pen, f32 pivot_x, f32 pivot_y, f32 scale, f32 degrees);

/* Any outline that can be seen whole from its middle, in either direction */
void nh_shape(NhPen* pen, const NhPoint* points, int count, NhColor color);
/* The same with a color of its own for the top and the bottom */
void nh_shape_shaded(NhPen* pen, const NhPoint* points, int count, NhColor top, NhColor bottom);
/* A smooth closed curve through these points, which are -1 to 1 around the middle */
void nh_curve(NhPen* pen, const NhPoint* points, int count, f32 x, f32 y, f32 half_w, f32 half_h, NhColor color);
void nh_box(NhPen* pen, f32 x, f32 y, f32 w, f32 h, f32 radius, NhColor color);
void nh_oval(NhPen* pen, f32 x, f32 y, f32 radius_x, f32 radius_y, NhColor color);
/* A thick line with round ends */
void nh_line(NhPen* pen, f32 x0, f32 y0, f32 x1, f32 y1, f32 width, NhColor color);
void nh_triangle(NhPen* pen, f32 x0, f32 y0, f32 x1, f32 y1, f32 x2, f32 y2, NhColor color);

static inline NhColor nh_rgb(int rgb) {
    NhColor c;

    c.r = (u8)(rgb >> 16);
    c.g = (u8)(rgb >> 8);
    c.b = (u8)rgb;
    c.a = 255;
    return c;
}

static inline NhColor nh_rgba(int rgb, int a) {
    NhColor c = nh_rgb(rgb);

    c.a = (u8)a;
    return c;
}

#ifdef __cplusplus
}
#endif

#endif /* PC_NH_DRAW_H */
