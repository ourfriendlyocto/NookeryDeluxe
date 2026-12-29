#ifndef PC_SKIP_NOOK_JOB_H
#define PC_SKIP_NOOK_JOB_H

/*
 * Lets a new player turn down Tom Nook's part-time job.
 *
 * On the disc he doesn't ask: once he is paid outside the house, he says that the player can work at his shop and that
 * they are all set. This splits that message in two and puts his question in between. "Sure thing!" goes on with the
 * rest of it. After "No, thanks..." he hands over the town map and leaves, and the job is over (see
 * ac_intro_demo_move.c_inc).
 */

#include "types.h"

#ifdef __cplusplus
extern "C" {
#endif

/* What is left to pay without the 1,400 Bells that the job is worth */
#define PC_SKIP_JOB_LOAN 18800

/* The intro (re)started: forget anything chosen earlier. */
void pc_skip_job_reset(void);

/* Adds the question to Nook's message, if this is the one. Call when a message was loaded. Returns its size. */
int pc_skip_job_edit_msg(int msg_no, u8* text, int len, int max);

/* Text for message and choice numbers past the end of the disc's tables. Returns 0 if not one of ours. */
int pc_skip_job_is_msg(int msg_no);
int pc_skip_job_load_msg(int msg_no, u8* dst, int max);
int pc_skip_job_load_choice(int str_no, u8* dst, int max);

/* TRUE once if the player turned the job down. */
int pc_skip_job_take(void);

#ifdef __cplusplus
}
#endif

#endif
