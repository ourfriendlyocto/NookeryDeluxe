/* pc_nh_talk.c - Speech bubbles and answers in the style of New Horizons. See pc_nh_ui.h. */
#include "pc_nh_ui.h"

#include "graph.h"
#include "m_font.h"
#include "m_npc.h"
#include "m_private.h"
#include "sys_matrix.h"

#include <math.h>

int g_pc_ui_style = PC_UI_ORIGINAL;
int g_pc_nh_talking;

#define BUBBLE_HALF_W 124.0f
#define BUBBLE_HALF_H 45.0f
#define NAME_X 86.0f
#define NAME_Y 142.0f
#define NAME_TILT -4.0f

static f32 s_time;

/* Wide on top, with a waist, and a little narrower below. From the top, clockwise. */
static const NhPoint bubble[] = {
    { 0.0f, -1.0f },    { 0.45f, -0.985f }, { 0.80f, -0.93f }, { 0.955f, -0.77f }, { 1.0f, -0.42f },
    { 0.975f, -0.10f }, { 0.938f, 0.12f },  { 0.94f, 0.36f },  { 0.955f, 0.62f },  { 0.925f, 0.86f },
    { 0.80f, 0.95f },   { 0.42f, 0.99f },   { 0.0f, 1.0f },    { -0.42f, 0.99f },  { -0.80f, 0.95f },
    { -0.925f, 0.86f }, { -0.955f, 0.62f }, { -0.94f, 0.36f }, { -0.938f, 0.12f }, { -0.975f, -0.10f },
    { -1.0f, -0.42f },  { -0.955f, -0.77f }, { -0.80f, -0.93f }, { -0.45f, -0.985f },
};

/* A rounded slip, not quite even */
static const NhPoint slip[] = {
    { 0.0f, -1.0f }, { 0.72f, -0.93f }, { 0.97f, -0.62f }, { 1.0f, 0.05f },  { 0.95f, 0.68f },  { 0.70f, 0.97f },
    { 0.0f, 0.98f }, { -0.72f, 1.0f },  { -0.96f, 0.66f }, { -1.0f, -0.05f }, { -0.95f, -0.66f }, { -0.70f, -0.95f },
};

static const NhPoint cloud[] = {
    { 0.0f, -1.0f },   { 0.52f, -0.97f },  { 0.86f, -0.78f },  { 1.0f, -0.30f }, { 0.985f, 0.12f }, { 0.94f, 0.55f },
    { 0.76f, 0.88f },  { 0.40f, 0.99f },   { 0.0f, 1.0f },     { -0.45f, 0.98f }, { -0.82f, 0.86f }, { -0.97f, 0.45f },
    { -1.0f, 0.0f },   { -0.96f, -0.48f }, { -0.80f, -0.85f }, { -0.42f, -0.98f },
};

rgba_t* pc_nh_msg_text_color(void) {
    static rgba_t color = { NH_BROWN >> 16, (NH_BROWN >> 8) & 0xFF, NH_BROWN & 0xFF, 255 };

    return &color;
}

void pc_nh_msg_word_color(rgba_t* color) {
    NhColor c = nh_rgb(NH_TEAL);

    color->r = c.r;
    color->g = c.g;
    color->b = c.b;
}

static NhColor name_color(mMsg_Window_c* msg) {
    if (msg->client_actor_p != NULL) {
        switch (mNpc_GetNpcSex(msg->client_actor_p)) {
            case mPr_SEX_MALE:
                return nh_rgb(0x7CC8E4);
            case mPr_SEX_FEMALE:
                return nh_rgb(0xF5A3B7);
        }
    }

    return nh_rgb(0xE98F38);
}

static void draw_name(mMsg_Window_c* msg, GAME* game, f32 half_w, u8* name) {
    GRAPH* graph = game->graph;
    f32 scale = msg->window_scale;
    /* where the middle of the slip ends up while the bubble grows */
    f32 x = msg->center_x + (NAME_X + half_w - 26.0f - msg->center_x) * scale;
    f32 y = msg->center_y + (NAME_Y - msg->center_y) * scale;

    mFont_SetMatrix(graph, mFont_MODE_FONT);
    Matrix_translate((x - 160.0f) * 16.0f, (120.0f - y) * 16.0f, 0.0f, MTX_MULT);
    Matrix_RotateZ((s16)(-NAME_TILT * (65536.0f / 360.0f)), MTX_MULT);
    Matrix_scale(scale, scale, 1.0f, MTX_MULT);
    OPEN_DISP(graph);
    gSPMatrix(NOW_FONT_DISP++, _Matrix_to_Mtx_new(graph), G_MTX_MODELVIEW | G_MTX_LOAD | G_MTX_NOPUSH);
    CLOSE_DISP(graph);
    mFont_SetLineStrings(game, name, msg->client_name_len, 160.0f - half_w + 11.0f, 120.0f - 7.5f, 0x4A, 0x36, 0x28,
                         255, FALSE, TRUE, 0.9f, 0.9f, mFont_MODE_FONT);
    mFont_UnSetMatrix(graph, mFont_MODE_FONT);
}

void pc_nh_msg_draw_window(mMsg_Window_c* msg, GAME* game) {
    NhPen pen;
    u8 name[ANIMAL_NAME_LEN];
    f32 name_half_w = 0.0f;
    f32 x = msg->center_x;
    f32 y = msg->center_y;

    s_time += (f32)game->graph->dt_num_60fps_frames;
    if (s_time > 3600.0f) {
        s_time -= 3600.0f;
    }

    if (msg->show_actor_name) {
        mNpc_GetNpcWorldName(name, msg->client_actor_p);
        name_half_w = 11.0f + 0.45f * (f32)mFont_GetStringWidth(name, msg->client_name_len, TRUE);
    }

    nh_begin(&pen, game->graph, mFont_MODE_FONT);
    nh_transform(&pen, x, y, msg->window_scale, 0.0f);
    nh_curve(&pen, bubble, ARRAY_COUNT(bubble), x, y + 1.0f, BUBBLE_HALF_W + 1.0f, BUBBLE_HALF_H + 1.0f,
             nh_rgba(0x6B5436, 40));
    nh_curve(&pen, bubble, ARRAY_COUNT(bubble), x, y, BUBBLE_HALF_W, BUBBLE_HALF_H, nh_rgba(NH_CREAM, 250));

    if (msg->show_continue_button && !msg->lock_continue) {
        f32 bob = 1.3f * sinf(s_time * 0.16f);
        f32 ay = y + BUBBLE_HALF_H - 4.0f + bob;
        static const NhPoint arrow[] = { { 0.0f, 1.0f },    { -0.35f, 0.62f }, { -0.95f, -0.45f }, { -0.72f, -0.98f },
                                         { 0.0f, -1.0f }, { 0.72f, -0.98f }, { 0.95f, -0.45f },  { 0.35f, 0.62f } };

        nh_curve(&pen, arrow, ARRAY_COUNT(arrow), x, ay, 5.2f, 4.0f, nh_rgb(0xF6B21B));
    }

    if (msg->show_actor_name) {
        f32 nx = NAME_X + name_half_w - 26.0f;

        /* turned around its own middle, which moves with the bubble */
        nh_transform(&pen, x + (nx - x) * msg->window_scale, y + (NAME_Y - y) * msg->window_scale, msg->window_scale,
                     NAME_TILT);
        nh_curve(&pen, slip, ARRAY_COUNT(slip), pen.pivot_x, pen.pivot_y, name_half_w, 10.5f, name_color(msg));
    }
    nh_end(&pen);

    if (msg->show_actor_name && msg->window_scale > 0.05f) {
        draw_name(msg, game, name_half_w, name);
    }
}

void pc_nh_draw_hand(NhPen* pen, f32 x, f32 y, f32 size) {
    int pass;

    /* the outline is the same glove, a bit bigger */
    for (pass = 0; pass < 2; pass++) {
        f32 s = size;
        f32 o = pass == 0 ? 0.9f : 0.0f;
        NhColor c = pass == 0 ? nh_rgb(NH_BROWN_DARK) : nh_rgb(0xFFFFFF);

        nh_line(pen, x - 7.5f * s, y, x - 1.9f * s, y, 3.8f * s + 2.0f * o, c);                 /* finger */
        nh_oval(pen, x - 10.0f * s, y + 1.6f * s, 4.8f * s + o, 4.4f * s + o, c);              /* palm */
        nh_line(pen, x - 9.0f * s, y - 2.2f * s, x - 6.6f * s, y - 4.0f * s, 3.2f * s + 2.0f * o, c); /* thumb */
        nh_box(pen, x - 16.6f * s - o, y - 2.0f * s - o, 3.6f * s + 2.0f * o, 7.2f * s + 2.0f * o, 1.4f * s, c); /* cuff */
    }
    nh_line(pen, x - 6.4f * size, y + 2.6f * size, x - 8.4f * size, y + 2.6f * size, 0.7f, nh_rgb(0xB9AC98));
    nh_line(pen, x - 6.8f * size, y + 4.4f * size, x - 8.6f * size, y + 4.4f * size, 0.7f, nh_rgb(0xB9AC98));
}

/* ---- Answers ---- */

#define CHOICE_RIGHT 306.0f
#define CHOICE_BOTTOM 143.0f

static f32 choice_half_w(int text_width) {
    return 0.5f * (f32)text_width + 28.0f;
}

static f32 choice_half_h(const mChoice_c* choice) {
    return 8.0f * (f32)choice->data.choice_num + 9.0f;
}

void pc_nh_choice_place(mChoice_c* choice, int text_width) {
    f32 half_w = choice_half_w(text_width);
    f32 half_h = choice_half_h(choice);

    /* Above the bubble on the right. The text's own place is measured from the middle of the screen. */
    choice->center_x_target = CHOICE_RIGHT - half_w;
    choice->center_y_target = CHOICE_BOTTOM - half_h;
    choice->center_x = choice->center_x_begin = choice->center_x_target + 8.0f;
    choice->center_y = choice->center_y_begin = choice->center_y_target + 14.0f;
    choice->text_x = 160.0f - 0.5f * (f32)text_width + 3.0f;
    choice->text_y = 120.0f - 8.0f * (f32)choice->data.choice_num;
    choice->scale_x = 1.0f;
    choice->scale_y = 1.0f;
}

void pc_nh_choice_draw(mChoice_c* choice, GAME* game, int font_mode) {
    GRAPH* graph = game->graph;
    int width = 0;
    int i;
    int selected = choice->selected_choice_idx;
    f32 half_w;
    f32 half_h;
    f32 cx = choice->center_x;
    f32 cy = choice->center_y;
    NhPen pen;

    if (choice->scale < 0.02f) {
        return;
    }

    for (i = 0; i < choice->data.choice_num; i++) {
        width = MAX(width, mFont_GetStringWidth(choice->data.strings[i], choice->data.string_lens[i], TRUE));
    }
    half_w = choice_half_w(width);
    half_h = choice_half_h(choice);

    nh_begin(&pen, graph, font_mode);
    nh_transform(&pen, cx, cy, choice->scale, 0.0f);
    nh_curve(&pen, cloud, ARRAY_COUNT(cloud), cx, cy + 1.0f, half_w + 1.0f, half_h + 1.0f, nh_rgba(0x6B5436, 40));
    nh_curve(&pen, cloud, ARRAY_COUNT(cloud), cx, cy, half_w, half_h, nh_rgba(NH_YELLOW, 252));

    if (selected >= 0 && selected < choice->data.choice_num) {
        f32 x0 = cx + choice->text_x - 160.0f;
        f32 row = cy + choice->text_y - 120.0f + 16.0f * (f32)selected + 8.0f;
        f32 w = (f32)mFont_GetStringWidth(choice->data.strings[selected], choice->data.string_lens[selected], TRUE);
        f32 x1 = x0 + w;
        f32 nudge = 0.9f * sinf(s_time * 0.14f);
        NhColor gold = nh_rgb(NH_GOLD);

        /* like a marker pen, with a few short strokes flying off its end */
        nh_line(&pen, x0 - 1.0f, row + 3.2f, x1 + 1.0f, row + 2.6f, 8.5f, gold);
        nh_line(&pen, x1 + 6.5f, row - 3.5f, x1 + 9.0f, row - 6.0f, 1.5f, gold);
        nh_line(&pen, x1 + 8.0f, row + 1.0f, x1 + 11.0f, row + 0.8f, 1.5f, gold);
        nh_line(&pen, x1 + 6.8f, row + 5.4f, x1 + 9.0f, row + 7.4f, 1.5f, gold);
        pc_nh_draw_hand(&pen, x0 - 4.0f + nudge, row + 0.5f, 1.0f);
    }
    nh_end(&pen);

    if (choice->scale > 0.05f) {
        if (font_mode == mFont_MODE_FONT) {
            mFont_SetMatrix(graph, font_mode);
        } else {
            Matrix_push();
            Matrix_scale(1.0f, 1.0f, 1.0f, MTX_LOAD);
        }
        Matrix_translate((cx - 160.0f) * 16.0f, (120.0f - cy) * 16.0f, 0.0f, MTX_MULT);
        Matrix_scale(choice->scale, choice->scale, 1.0f, MTX_MULT);
        OPEN_DISP(graph);
        if (font_mode == mFont_MODE_FONT) {
            gSPMatrix(NOW_FONT_DISP++, _Matrix_to_Mtx_new(graph), G_MTX_MODELVIEW | G_MTX_LOAD | G_MTX_NOPUSH);
        } else {
            gSPMatrix(NOW_POLY_OPA_DISP++, _Matrix_to_Mtx_new(graph), G_MTX_MODELVIEW | G_MTX_LOAD | G_MTX_NOPUSH);
        }
        CLOSE_DISP(graph);

        for (i = 0; i < choice->data.choice_num; i++) {
            NhColor c = nh_rgb(i == selected ? NH_BROWN_DARK : 0x85704F);

            mFont_SetLineStrings_AndSpace(game, choice->data.strings[i], choice->data.string_lens[i], choice->text_x,
                                          choice->text_y + 16.0f * (f32)i, c.r, c.g, c.b, 255, FALSE, TRUE, 0, 1.0f,
                                          1.0f, font_mode);
        }

        if (font_mode == mFont_MODE_FONT) {
            mFont_UnSetMatrix(graph, font_mode);
        } else {
            Matrix_pull();
        }
    }
}
