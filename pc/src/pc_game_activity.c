/* pc_game_activity.c - Summarizes the current game state for Discord Rich Presence */
#include "pc_game_activity.h"

#include "m_common_data.h"
#include "m_event.h"
#include "m_field_info.h"
#include "m_house.h"
#include "m_land.h"
#include "m_scene_table.h"

#include <string.h>

typedef char pc_town_name_size_check[PC_GAME_ACTIVITY_TOWN_NAME_SIZE == LAND_NAME_SIZE ? 1 : -1];

extern int g_pc_nes_active;

static const char* player_house_key(void) {
    mActor_name_t field = mFI_GetFieldId();
    int player = Common_Get(player_no);

    if (mFI_IS_PLAYER_ROOM(field) && player < PLAYER_NUM &&
        mFI_GET_PLAYER_ROOM_NO(field) == mHS_get_arrange_idx(player)) {
        return "home";
    }
    return "player_house";
}

/* Scenes that take place in a town; NULL for everything else. */
static const char* town_scene_key(int scene) {
    if (mSc_IS_SCENE_PLAYER_HOUSE_ROOM(scene)) {
        return player_house_key();
    }

    switch (scene) {
        case SCENE_FG:
            return mFI_CheckInIsland() ? "island" : "outdoors";
        case SCENE_COTTAGE_MY:
        case SCENE_COTTAGE_NPC:
            return "island";
        case SCENE_NPC_HOUSE:
            return "villager_house";
        case SCENE_SHOP0:
            return "nooks_cranny";
        case SCENE_CONVENI:
            return "nook_n_go";
        case SCENE_SUPER:
            return "nookway";
        case SCENE_DEPART:
        case SCENE_DEPART_2:
            return "nookingtons";
        case SCENE_BROKER_SHOP:
            return "redd";
        case SCENE_BUGGY:
            return "katrina";
        case SCENE_NEEDLEWORK:
            return "able_sisters";
        case SCENE_POST_OFFICE:
            return "post_office";
        case SCENE_POLICE_BOX:
            return "police_station";
        case SCENE_MUSEUM_ENTRANCE:
        case SCENE_MUSEUM_OBSERVATORY:
        case SCENE_MUSEUM_CAFE:
        case SCENE_MUSEUM_ROOM_PAINTING:
        case SCENE_MUSEUM_ROOM_FOSSIL:
        case SCENE_MUSEUM_ROOM_INSECT:
        case SCENE_MUSEUM_ROOM_FISH:
            return "museum";
        case SCENE_KAMAKURA:
            return "igloo";
        case SCENE_TENT:
            return "tent";
        case SCENE_LIGHTHOUSE:
            return "lighthouse";
        default:
            return NULL;
    }
}

static const char* other_scene_key(int scene) {
    switch (scene) {
        case SCENE_TITLE_DEMO:
            return "title";
        case SCENE_PLAYERSELECT:
        case SCENE_PLAYERSELECT_2:
        case SCENE_PLAYERSELECT_3:
        case SCENE_PLAYERSELECT_SAVE:
            return "player_select";
        case SCENE_START_DEMO:
        case SCENE_START_DEMO2:
        case SCENE_START_DEMO3:
            return "train";
        default:
            return "playing";
    }
}

void pc_game_activity_get(PCGameActivity* activity) {
    int scene = Save_Get(scene_no);
    int demo = mEv_CheckTitleDemo();

    activity->in_town = FALSE;
    activity->visiting = FALSE;
    memset(activity->town_name, ' ', sizeof(activity->town_name));

    if (g_pc_nes_active) {
        activity->key = "nes";
        return;
    }
    if (demo != mEv_TITLEDEMO_NONE && demo != mEv_TITLEDEMO_STAFFROLL) {
        activity->key = "title";
        return;
    }

    /* The staff roll plays during K.K. Slider's concert. */
    activity->key = demo == mEv_TITLEDEMO_STAFFROLL ? "concert" : town_scene_key(scene);
    if (activity->key == NULL) {
        activity->key = other_scene_key(scene);
        return;
    }

    activity->in_town = TRUE;
    activity->visiting = mLd_PlayerManKindCheck();
    if (!mLd_NullCheckLandName(mLd_GetLandName())) {
        memcpy(activity->town_name, mLd_GetLandName(), sizeof(activity->town_name));
    }
}
