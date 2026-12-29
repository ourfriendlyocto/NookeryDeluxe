#ifndef PC_ONLINE_H
#define PC_ONLINE_H

/*
 * Visiting a friend's town over the network.
 *
 * Porter starts it: one player opens their gate, the other gives their address and code. The visitor gets a copy
 * of the town and takes the ordinary train there. From then on each game sends how its own player looks and
 * stands, and draws the other one. Nothing else is shared: villagers, items and the ground are each game's own,
 * and what a visitor changes stays in their copy.
 *
 * acgc_online.cpp has the connection, ui/station.cpp Porter's windows and pc_online_player.c the drawing.
 */

#include "types.h"

#ifdef __cplusplus
extern "C" {
#endif

#define PC_ONLINE_JOINT_NUM 27 /* mPlayer_JOINT_NUM + 1 */
#define PC_ONLINE_ITEM_JOINT_NUM 8
#define PC_ONLINE_NAME_LEN 8
#define PC_ONLINE_NOTICE_LEN 64
#define PC_ONLINE_NOTICE_NUM 4
#define PC_ONLINE_DESIGN_SIZE 0x200
#define PC_ONLINE_PALETTE_NUM 16

enum {
    PC_ONLINE_ITEM_NONE,
    PC_ONLINE_ITEM_MODEL, /* axes, shovels, fans */
    PC_ONLINE_ITEM_NET,
    PC_ONLINE_ITEM_ROD,
    PC_ONLINE_ITEM_BALLOON,
    PC_ONLINE_ITEM_WINDMILL,
    PC_ONLINE_ITEM_UMBRELLA,

    PC_ONLINE_ITEM_NUM
};

#define PC_ONLINE_FLAG_VISIBLE (1 << 0)
#define PC_ONLINE_FLAG_SWELL (1 << 1)  /* bee sting */
#define PC_ONLINE_FLAG_DECOY (1 << 2)  /* gyroid face */
#define PC_ONLINE_FLAG_DESIGN (1 << 3) /* wears one of their own designs, sent separately */

/* One moment of a player. Sent as it is, little endian and without gaps. */
typedef struct {
    u32 time; /* sender's clock, in ms */

    /* Where they are. Players see each other when all four match. */
    u16 land_id;
    u16 scene_no;
    u16 field_id;
    u16 house_owner;

    f32 pos[3];
    f32 scale[3];
    f32 ofs_y;
    f32 base_trans[3];
    f32 item_scale;
    f32 item_trans[3];
    f32 umbrella_scale[2][3];

    s16 rot[3];
    s16 head_rot[3];
    s16 base_rot[3];
    s16 joints[PC_ONLINE_JOINT_NUM][3];
    s16 item_joints[PC_ONLINE_ITEM_JOINT_NUM][3];
    s16 item_rot[3];

    u16 cloth;
    u8 gender;
    u8 face;
    u8 sunburn;
    u8 eye;
    u8 mouth;
    u8 flags;
    u8 anim_flags;
    u8 item_kind;  /* PC_ONLINE_ITEM_* */
    u8 item_shape; /* mPlib_Get_Item_DataPointer index, or the umbrella */
    u8 item_anim_flags;
    u8 name[PC_ONLINE_NAME_LEN];
    u8 pad[2];
} pc_online_state;

typedef struct {
    u8 image[PC_ONLINE_DESIGN_SIZE];
    u16 palette[PC_ONLINE_PALETTE_NUM];
} pc_online_design;

/* --- acgc_online.cpp --- */

int pc_online_connected(void);
/* The local player, every frame. The design is only read when the state says that they wear one. */
void pc_online_publish(const pc_online_state* state, const pc_online_design* design);
u32 pc_online_clock(void);
/* Lines to show, oldest first, in the game's own characters. */
int pc_online_notice(int index, const u8** text, int* length);

/* --- pc_online_player.c --- */

/* The local player's name and their town's, both size letters long and padded with spaces. */
void pc_online_local_name(u8* name, int size);
void pc_online_town_name(u8* name, int size);
void pc_online_peer_reset(void);
void pc_online_peer_state(const pc_online_state* state);
void pc_online_peer_design(const pc_online_design* design);
/* Draws the other player and the notices. Called once all actors are drawn. */
void pc_online_draw(void* play);

/* --- pc_m_card.c --- */

/* Writes the town being played to path, without the players' mail and diaries. FALSE while there is none. */
int pc_card_export_town(const char* path);
/* The land id of the player's own town while they are in it, else 0. */
int pc_card_home_land_id(void);
/* Makes the next train go to this file. FALSE if it isn't a usable town, or is the current one. */
int pc_card_b_select_path(const char* path);

/* --- ui/station.cpp --- */

enum {
    PC_STATION_PENDING,
    PC_STATION_LOCAL, /* carry on with the ordinary train */
    PC_STATION_RIDE,  /* a friend's town is selected */
    PC_STATION_CANCELLED,
};

/* Opens Porter's window. FALSE if the ordinary talk should go on instead. */
int pc_station_open(void);
int pc_station_poll(void);

#ifdef __cplusplus
}
#endif

#endif
