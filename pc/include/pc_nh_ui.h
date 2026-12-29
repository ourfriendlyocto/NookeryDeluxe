#ifndef PC_NH_UI_H
#define PC_NH_UI_H

#include "types.h"
#include "game_h.h"
#include "m_msg.h"
#include "m_choice.h"
#include "m_submenu.h"
#include "pc_nh_draw.h"
#include "pc_ui_style.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The colors that these menus share */
#define NH_CREAM 0xFDF8E3
#define NH_CREAM_DARK 0xEDE4C6
#define NH_BROWN 0x74634A
#define NH_BROWN_DARK 0x574635
#define NH_TEAL 0x10A3BE
#define NH_YELLOW 0xFBEA9C
#define NH_GOLD 0xFBCE2B

/* Talking */
void pc_nh_msg_draw_window(mMsg_Window_c* msg, GAME* game);
/* The colors of what is said: the normal one, and the one for words that stand out */
rgba_t* pc_nh_msg_text_color(void);
void pc_nh_msg_word_color(rgba_t* color);
/* TRUE while the text in a bubble is drawn */
extern int g_pc_nh_talking;

/* Answers */
void pc_nh_choice_place(mChoice_c* choice, int text_width);
void pc_nh_choice_draw(mChoice_c* choice, GAME* game, int font_mode);

/* A white glove that points right, with the tip of its finger here */
void pc_nh_draw_hand(NhPen* pen, f32 x, f32 y, f32 size);

/* The pockets */
void pc_nh_draw_bells(NhPen* pen, f32 x, f32 y);
u16* pc_nh_icon_palette(u16* pal);
void pc_nh_pockets_collection(Submenu* submenu, GAME* game, int page, int opened, f32 pos_x, f32 pos_y);
void pc_nh_pockets_page(Submenu* submenu, GAME* game, int opened_for, f32 pos_x, f32 pos_y);
void pc_nh_pockets_text(Submenu* submenu, GAME* game, f32 pos_x, f32 pos_y);

/* A bubble with the name of an item or a list of options, and the option that the hand is on */
void pc_nh_tag_bubble(GRAPH* graph, f32 x, f32 y, f32 half_w, f32 half_h, int arrow, f32 tip_x, f32 tip_y,
                      NhColor color);
void pc_nh_tag_row(GRAPH* graph, f32 x, f32 y, f32 width, f32 scale);

#ifdef __cplusplus
}
#endif

#endif /* PC_NH_UI_H */
