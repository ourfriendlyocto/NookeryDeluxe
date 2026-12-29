/* pc_nh_heads.c - The heads of villagers and of the player for the town map. See pc_nh_map.h. */
#include "pc_nh_map.h"

#include "ac_npc.h"
#include "c_keyframe.h"
#include "m_common_data.h"
#include "m_npc.h"
#include "m_play.h"
#include "m_player.h"
#include "m_player_lib.h"
#include "m_private.h"
#include "m_rcp.h"
#include "m_submenu_ovl.h"
#include "sys_matrix.h"

extern aNPC_draw_data_c npc_draw_data_tbl[];
extern aNPC_Animation_c cKF_ba_r_npc_1_wait1;

#define HEAD_VIEW 64
#define NECK_Y -1500.0f /* where the neck starts, so that the head is in the middle */

typedef struct {
    cKF_SkeletonInfo_R_c keyframe;
    s_xyz work[aNPC_JOINT_NUM + 1];
    s_xyz target[aNPC_JOINT_NUM + 1];
    mActor_name_t npc;
} Head;

typedef struct {
    int root;
    f32 scale;
} HeadOnly;

static Head heads[ANIMAL_NUM_MAX];

void pc_nh_heads_open(void) {
    int i;

    for (i = 0; i < ANIMAL_NUM_MAX; i++) {
        heads[i].npc = EMPTY_NO;
    }
}

static int head_before(GAME* game, cKF_SkeletonInfo_R_c* keyframe, int joint, Gfx** shape, u8* flags, void* arg,
                       s_xyz* rot, xyz_t* pos) {
    HeadOnly* only = (HeadOnly*)arg;

    /* the root of the head, and then the mouth's root, the mouth and the head */
    if (joint < only->root || joint > only->root + 3) {
        *shape = NULL;
        /* Necks reach down to the body. It is out of sight inside of the head. */
        if (joint < only->root) {
            Matrix_translate(0.0f, only->scale * NECK_Y, 0.0f, MTX_LOAD);
            Matrix_scale(0.0001f, 0.0001f, 0.0001f, MTX_MULT);
        }
    } else if (joint == only->root) {
        /* The head sits in the middle, wherever the body would have carried it, and looks ahead */
        Matrix_scale(only->scale, only->scale, only->scale, MTX_LOAD);
        Matrix_translate(0.0f, NECK_Y, 0.0f, MTX_MULT);
        Matrix_RotateZ(DEG2SHORT_ANGLE(90.0f), MTX_MULT);
        pos->x = pos->y = pos->z = 0.0f;
        rot->x = rot->y = rot->z = 0;
    }
    return TRUE;
}

static void view_begin(GRAPH* graph, f32 x, f32 y) {
    Matrix_push();
    mSM_change_view(graph, 100.0f, 0.0f, (x - 16.0f) * 4.0f, (y - 16.0f) * 4.0f, 0, HEAD_VIEW,
                    HEAD_VIEW);
}

static void draw_villager(GAME* game, int animal_idx, f32 x, f32 y, f32 size) {
    GRAPH* graph = game->graph;
    mActor_name_t npc = Save_Get(animals[animal_idx]).id.npc_id;
    Head* head = &heads[animal_idx];
    aNPC_draw_data_c* data;
    aNPC_draw_tex_data_c* tex;
    HeadOnly only;
    N64Mtx* mtx;
    Gfx* gfx;

    if (ITEM_NAME_GET_TYPE(npc) != NAME_TYPE_NPC || npc - NPC_START >= NPC_NUM) {
        return;
    }

    data = &npc_draw_data_tbl[npc - NPC_START];
    tex = &data->tex_data;
    if (data->model_skeleton == NULL || tex->texture == NULL || tex->palette == NULL) {
        return;
    }
    if (head->npc != npc) {
        head->npc = npc;
        cKF_SkeletonInfo_R_ct(&head->keyframe, data->model_skeleton, &cKF_ba_r_npc_1_wait1.anim, head->work,
                              head->target);
        cKF_SkeletonInfo_R_init_standard_repeat(&head->keyframe, &cKF_ba_r_npc_1_wait1.anim, NULL);
        cKF_SkeletonInfo_R_play(&head->keyframe);
    }

    mtx = GRAPH_ALLOC_TYPE(graph, N64Mtx, data->model_skeleton->num_shown_joints);
    if (mtx == NULL) {
        return;
    }

    view_begin(graph, x, y);
    _texture_z_light_fog_prim_npc(graph);

    OPEN_DISP(graph);
    gfx = NOW_POLY_OPA_DISP;
    gDPSetTexEdgeAlpha(gfx++, 127);
    gDPSetTextureAdjustMode(gfx++, G_TA_DOLPHIN);
    if (tex->eye_texture[0] != NULL) {
        gSPSegment(gfx++, ANIME_1_TXT_SEG, tex->eye_texture[0]);
    }
    if (tex->mouth_texture[0] != NULL) {
        gSPSegment(gfx++, ANIME_2_TXT_SEG, tex->mouth_texture[0]);
    }
    gSPSegment(gfx++, ANIME_4_TXT_SEG, tex->texture);
    gDPLoadTLUT_Dolphin(gfx++, 15, 16, 1, tex->palette);
    SET_POLY_OPA_DISP(gfx);
    CLOSE_DISP(graph);

    only.root = aNPC_JOINT_HEAD_ROOT;
    only.scale = 0.01f * size;
    cKF_Si3_draw_R_SV(game, &head->keyframe, mtx, &head_before, NULL, &only);

    OPEN_DISP(graph);
    gfx = NOW_POLY_OPA_DISP;
    gDPSetTexEdgeAlpha(gfx++, 144);
    gDPSetTextureAdjustMode(gfx++, G_TA_N64);
    SET_POLY_OPA_DISP(gfx);
    CLOSE_DISP(graph);
    Matrix_pull();
}

static void draw_player(GAME* game, f32 x, f32 y, f32 size) {
    GRAPH* graph = game->graph;
    PLAYER_ACTOR* player = get_player_actor_withoutCheck((GAME_PLAY*)game);
    cKF_SkeletonInfo_R_c* keyframe;
    HeadOnly only;
    N64Mtx* mtx;

    if (player == NULL || player->keyframe0.skeleton == NULL) {
        return;
    }

    keyframe = &player->keyframe0;
    mtx = GRAPH_ALLOC_TYPE(graph, N64Mtx, keyframe->skeleton->num_shown_joints);
    if (mtx == NULL) {
        return;
    }

    view_begin(graph, x, y);
    OPEN_DISP(graph);
    gDPPipeSync(NEXT_POLY_OPA_DISP);
    _texture_z_light_fog_prim(graph);
    gSPSegment(NEXT_POLY_OPA_DISP, G_MWO_SEGMENT_8, mPlib_Get_eye_tex_p(0));
    gSPSegment(NEXT_POLY_OPA_DISP, G_MWO_SEGMENT_9, mPlib_Get_mouth_tex_p(0));
    gSPSegment(NEXT_POLY_OPA_DISP, G_MWO_SEGMENT_A, mPlib_get_player_tex_p(game));
    gSPSegment(NEXT_POLY_OPA_DISP, G_MWO_SEGMENT_B, mPlib_get_player_pallet_p(game));
    gSPSegment(NEXT_POLY_OPA_DISP, G_MWO_SEGMENT_C, mPlib_get_player_face_pallet_p(game));
    CLOSE_DISP(graph);

    only.root = mPlayer_JOINT_HEAD_BASE;
    only.scale = 0.01f * size;
    cKF_Si3_draw_R_SV(game, keyframe, mtx, &head_before, NULL, &only);
    Matrix_pull();
}

void pc_nh_head_draw(GAME* game, int animal_idx, f32 x, f32 y, f32 size) {
    if (animal_idx < 0) {
        draw_player(game, x, y, size);
    } else {
        draw_villager(game, animal_idx, x, y, size);
    }
}
