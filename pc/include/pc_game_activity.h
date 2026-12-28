#ifndef PC_GAME_ACTIVITY_H
#define PC_GAME_ACTIVITY_H

#include "types.h"

#ifdef __cplusplus
extern "C" {
#endif

#define PC_GAME_ACTIVITY_TOWN_NAME_SIZE 8

typedef struct {
    const char* key; /* en.json key suffix, e.g. "museum" for "discord.activity.museum" */
    int in_town;     /* 1 when the town name is meaningful for this activity */
    int visiting;    /* 1 when the player is from another town */
    u8 town_name[PC_GAME_ACTIVITY_TOWN_NAME_SIZE]; /* game font codes, space padded; blank if unset */
} PCGameActivity;

/* Describes where the player is and what they are doing. Read-only. */
void pc_game_activity_get(PCGameActivity* activity);

#ifdef __cplusplus
}
#endif

#endif /* PC_GAME_ACTIVITY_H */
