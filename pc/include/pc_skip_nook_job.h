#ifndef PC_SKIP_NOOK_JOB_H
#define PC_SKIP_NOOK_JOB_H

/*
 * Lets a new player turn down Tom Nook's part-time job.
 *
 * When Nook asks about the job outside the house, the game's own "Sure thing!" / "No, thanks..." window gets
 * a third line. Picking it leads to a short exchange stored here rather than on the disc. When Nook walks
 * off, the intro ends in the state the finished job would have left (see ac_intro_demo_move.c_inc).
 * The question can come before or after he takes the player's money. Before, the talk carries on as if the
 * player had said yes, so that he still gets paid.
 */

#include "types.h"
#include "m_choice.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The intro (re)started: forget anything chosen earlier. */
void pc_skip_job_reset(void);
/* Nook starts the talk about paying for the house. The job question is part of it. */
void pc_skip_job_talk(void);
/* Nook has the money. */
void pc_skip_job_paid(void);

/* Adds the extra line if this window is the job question. Call when it is about to open. */
void pc_skip_job_add_choice(mChoice_c* choice, int msg_no, const u8* text, int text_len);
/* The player just picked the extra line. */
int pc_skip_job_pending(void);
/* Maps the picked line back to what the disc's script expects. */
int pc_skip_job_picked(int idx);
/* The message to show next, given the one the script asked for. */
int pc_skip_job_next_msg(int msg_no);

/* Text for message and choice numbers past the end of the disc's tables. Returns 0 if not one of ours. */
int pc_skip_job_is_msg(int msg_no);
int pc_skip_job_load_msg(int msg_no, u8* dst, int max);
int pc_skip_job_load_choice(int str_no, u8* dst, int max);

/* TRUE once if the player confirmed skipping. */
int pc_skip_job_take(void);

#ifdef __cplusplus
}
#endif

#endif
