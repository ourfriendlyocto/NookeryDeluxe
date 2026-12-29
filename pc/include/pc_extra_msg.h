#ifndef PC_EXTRA_MSG_H
#define PC_EXTRA_MSG_H

#include "types.h"
#include "m_actor.h"
#include "m_name_table.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Lines that characters say on top of what is on the disc. The disc's message stays as it is and gets a page added, so
 * this works for every version of it. Each line is asked for right before its message opens and is used once.
 */

/* Something was caught that this player has never caught before */
void pc_extra_msg_new_catch(int msg_no);

/* An item in the shop that this player's catalog doesn't have. Does nothing if it has it or it can't be in there. */
void pc_extra_msg_shop_item(int msg_no, mActor_name_t item, int is_nook);

/* Blathers looks at fossils himself once this many are in the museum */
#define PC_BLATHERS_FOSSILS 15
int pc_blathers_can_identify(void);
/* Turns the unidentified fossil in this pocket into a real one, and has him say which. Returns the fossil. */
mActor_name_t pc_blathers_identify(int pocket);

/* Adds the pages. Call when a message was loaded from the disc. Returns its new size. */
int pc_extra_msg_edit(int msg_no, u8* text, int len, int max);
/* Messages past the end of the disc's table: Nook's answers to whether you know how to use the tool you bought.
 * Loading returns 0 when there is nothing to say. */
int pc_extra_msg_is_msg(int msg_no);
int pc_extra_msg_load_msg(int msg_no, u8* dst, int max);
/* Choices past the end of the disc's table */
int pc_extra_msg_load_choice(int str_no, u8* dst, int max);

/* The gyroids' nicknames, one for each house. They are kept in the town file. */
#define PC_GYROID_NAME_LEN 8
/* TRUE when "Your nickname..." is in the gyroid's menu, as its third choice */
int pc_gyroid_menu_has_nickname(void);
/* Where the name entry puts what was typed */
u8* pc_gyroid_name_buffer(void);
void pc_gyroid_name_save(int house_idx);
/* FALSE when this isn't a gyroid with a nickname */
int pc_gyroid_name_get(u8* dst, mActor_name_t npc_id);

#ifdef __cplusplus
}
#endif

#endif /* PC_EXTRA_MSG_H */
