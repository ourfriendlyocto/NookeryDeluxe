#ifndef PC_STATUE_ASK_H
#define PC_STATUE_ASK_H

#ifdef __cplusplus
extern "C" {
#endif

enum {
    PC_STATUE_NONE,    /* not asked */
    PC_STATUE_PENDING, /* the window is open */
    PC_STATUE_YES,
    PC_STATUE_LATER,
    PC_STATUE_NEVER
};

/* Tom Nook asks before he builds the statue for a paid off house. */
void pc_statue_open(void);
int pc_statue_answer(void);
void pc_statue_reset(void);

#ifdef __cplusplus
}
#endif

#endif /* PC_STATUE_ASK_H */
