#include "pc_quicksave.h"

#include "audio.h"
#include "game.h"
#include "m_card.h"
#include "m_common_data.h"
#include "m_event.h"
#include "m_field_info.h"
#include "m_font.h"
#include "m_home.h"
#include "m_house.h"
#include "m_land.h"
#include "m_npc.h"
#include "m_private.h"

#include "m_actor.h"
#include "m_play.h"

#include <string.h>

#define MESSAGE_FRAMES 120.0f

static const char* s_message;
static f32 s_message_frames;

static void show(const char* message) {
    s_message = message;
    s_message_frames = MESSAGE_FRAMES;
}

void pc_quicksave_message(const char* message) {
    show(message);
}

static int s_running;

int pc_quicksave_is_running(void) {
    return s_running;
}

static mFM_fg_c s_map[FG_BLOCK_Z_NUM][FG_BLOCK_X_NUM];
static u16 s_deposit[ARRAY_COUNT(Save_Get(deposit))];

void pc_town_map_for_save_begin(void) {
    extern int g_mFI_keep_structure_collision;

    memcpy(s_map, Save_Get(fg), sizeof(s_map));
    memcpy(s_deposit, Save_Get(deposit), sizeof(s_deposit));
    if (Common_Get(field_type) != mFI_FIELDTYPE2_FG || gamePT == NULL) {
        return; /* indoors the map is already complete */
    }

    /* The same steps as before a save at the gyroid, in the same order. */
    g_mFI_keep_structure_collision = TRUE;
    mEv_erase_FG_all_in_common_place();
    g_mFI_keep_structure_collision = FALSE;
    restore_fgdata_all((GAME_PLAY*)gamePT);
}

void pc_town_map_for_save_end(void) {
    memcpy(Save_Get(fg), s_map, sizeof(s_map));
    memcpy(Save_Get(deposit), s_deposit, sizeof(s_deposit));
    mFI_SetFGUpData();
}

void pc_quicksave(void) {
    u32 reset_code;
    int chan;
    int result;

    /* Houses only write their furniture back when the player leaves, and a visitor's own town is not the one
     * that is loaded, so both would save something half done. */
    if (Common_Get(field_type) != mFI_FIELDTYPE2_FG || mFI_CheckInIsland() || mLd_PlayerManKindCheck() ||
        mEv_IsTitleDemo() || Now_Private == NULL) {
        show("You can only save outside in your own town.");
        sAdo_SysTrgStart(NA_SE_MENU_EXIT);
        return;
    }

    /* During Nook's job the gyroid by the house wants the player to meet someone before the first save too. */
    if (mEv_CheckFirstJob() && !Save_Get(homes[mHS_get_arrange_idx(Common_Get(player_no))]).flags.has_saved &&
        mNpc_GetFriendAnimalNum(&Now_Private->player_ID) == 0) {
        show("Say hello to a neighbor first, then you can save.");
        sAdo_SysTrgStart(NA_SE_MENU_EXIT);
        return;
    }

    /* Mode 1 is the save made at a door. It keeps spirits and the money rock, unlike saving and quitting. The
     * saved file says the game was closed properly, so quitting after this does not wake up Resetti. */
    reset_code = Now_Private->reset_code;
    Now_Private->reset_code = 0;
    pc_town_map_for_save_begin();
    s_running = TRUE;
    result = mCD_SaveHome_bg(1, &chan);
    s_running = FALSE;
    pc_town_map_for_save_end();
    Now_Private->reset_code = reset_code;

    if (result == mCD_TRANS_ERR_NONE) {
        show("Saved!");
        sAdo_SysTrgStart(NA_SE_PAGE_OKURI);
    } else {
        show("Your town could not be saved.");
        sAdo_SysTrgStart(NA_SE_MENU_EXIT);
    }
}

void pc_quicksave_draw(void* game_p) {
    GAME* game = (GAME*)game_p;
    int len;
    f32 x;

    if (s_message == NULL) {
        return;
    }

    s_message_frames -= (f32)game->graph->dt_num_60fps_frames;
    if (s_message_frames <= 0.0f) {
        s_message = NULL;
        return;
    }

    len = (int)strlen(s_message);
    x = 160.0f - (f32)mFont_GetStringWidth((u8*)s_message, len, TRUE) * 0.75f * 0.5f;

    mFont_SetMatrix(game->graph, mFont_MODE_FONT);
    mFont_SetLineStrings(game, (u8*)s_message, len, x + 1.0f, 25.0f, 40, 30, 20, 255, FALSE, TRUE, 0.75f, 0.75f,
                         mFont_MODE_FONT);
    mFont_SetLineStrings(game, (u8*)s_message, len, x, 24.0f, 255, 250, 225, 255, FALSE, TRUE, 0.75f, 0.75f,
                         mFont_MODE_FONT);
    mFont_UnSetMatrix(game->graph, mFont_MODE_FONT);
}
