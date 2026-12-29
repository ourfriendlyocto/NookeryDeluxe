#include <stdarg.h>
#include "pc_online.h"

#include "ac_t_umbrella.h"
#include "ac_tools.h"
#include "c_keyframe.h"
#include "graph.h"
#include "libforest/gbi_extensions.h"
#include "libultra/libultra.h"
#include "m_actor_shadow.h"
#include "m_common_data.h"
#include "m_event.h"
#include "m_field_info.h"
#include "m_font.h"
#include "m_name_table.h"
#include "m_needlework.h"
#include "m_play.h"
#include "m_player.h"
#include "m_player_lib.h"
#include "m_private.h"
#include "m_rcp.h"
#include "m_skin_matrix.h"
#include "sys_matrix.h"

#include <math.h>
#include <string.h>

_Static_assert(PC_ONLINE_JOINT_NUM == mPlayer_JOINT_NUM + 1, "joint count changed");
_Static_assert(PC_ONLINE_NAME_LEN == PLAYER_NAME_LEN, "name length changed");
_Static_assert(PC_ONLINE_DESIGN_SIZE == mNW_DESIGN_TEX_SIZE, "design size changed");
_Static_assert(PC_ONLINE_PALETTE_NUM * sizeof(u16) == mNW_PALETTE_SIZE, "palette size changed");
_Static_assert(sizeof(pc_online_state) == 4 + 4 * 2 + 20 * 4 + (5 + PC_ONLINE_JOINT_NUM + PC_ONLINE_ITEM_JOINT_NUM - 1) * 6 + 2 + 20,
               "the state must have no gaps");

/* Shown this far in the past, so that there is nearly always a newer moment to move towards. */
#define DELAY_MS 100
#define HISTORY_NUM 16
/* Further than this between two moments is a door, not a step. */
#define JUMP_DISTANCE 120.0f

#define FACE_TEX_SIZE 0xE00
#define PLAYER_MODEL_NUM 13
#define ITEM_MODEL_NUM 8

extern cKF_Skeleton_R_c cKF_bs_r_boy_1;
extern cKF_Skeleton_R_c cKF_bs_r_grl_1;
extern ACTOR_PROFILE T_Umbrella_Profile;

static pc_online_state s_history[HISTORY_NUM];
static int s_history_num;
static s32 s_clock_offset;
static int s_clock_known;

/* Two of each: the last frame may still be drawing with the old one when a new one is loaded. */
ATTRIBUTE_ALIGN(32) static u8 s_cloth_tex[2][mNW_DESIGN_TEX_SIZE];
ATTRIBUTE_ALIGN(32) static u16 s_cloth_pal[2][16];
ATTRIBUTE_ALIGN(32) static u8 s_face_tex[2][FACE_TEX_SIZE];
ATTRIBUTE_ALIGN(32) static u16 s_face_pal[2][16];
static int s_cloth_idx;
static int s_face_idx;
static int s_cloth_loaded = -1;
static int s_face_loaded = -1;

static pc_online_design s_design;
static int s_design_known;

/* Stands in for the other player where the game's own code wants an actor. It is in no actor list. */
static ACTOR s_actor;
static UMBRELLA_ACTOR s_umbrella;

static void copy_name(u8* out, int size, const u8* name, int len) {
    int i;

    for (i = 0; i < size; i++) {
        out[i] = i < len ? name[i] : CHAR_SPACE;
    }
}

void pc_online_local_name(u8* name, int size) {
    copy_name(name, size, Now_Private != NULL ? Now_Private->player_ID.player_name : NULL,
              Now_Private != NULL ? PLAYER_NAME_LEN : 0);
}

void pc_online_town_name(u8* name, int size) {
    copy_name(name, size, Save_Get(land_info).name, LAND_NAME_SIZE);
}

void pc_online_peer_reset(void) {
    s_history_num = 0;
    s_clock_known = FALSE;
    s_cloth_loaded = -1;
    s_face_loaded = -1;
    s_design_known = FALSE;
}

/* --- What arrives. All of it comes from another computer, so nothing is used unchecked. --- */

static int floats_ok(const f32* values, int num, f32 limit) {
    int i;

    for (i = 0; i < num; i++) {
        if (!isfinite(values[i]) || fabsf(values[i]) > limit) {
            return FALSE;
        }
    }

    return TRUE;
}

static int item_ok(const pc_online_state* state) {
    int type;

    switch (state->item_kind) {
        case PC_ONLINE_ITEM_NONE:
            return TRUE;
        case PC_ONLINE_ITEM_UMBRELLA:
            return state->item_shape < TOOL_ORG_UMBRELLA0;
        case PC_ONLINE_ITEM_MODEL:
        case PC_ONLINE_ITEM_NET:
        case PC_ONLINE_ITEM_ROD:
        case PC_ONLINE_ITEM_BALLOON:
        case PC_ONLINE_ITEM_WINDMILL:
            if (!mPlayer_ITEM_DATA_VALID(state->item_shape)) {
                return FALSE;
            }
            type = mPlib_Get_Item_DataPointerType(state->item_shape);
            if (state->item_kind == PC_ONLINE_ITEM_MODEL) {
                return type == mPlayer_ITEM_DATA_TYPE_GFX;
            }
            return type == mPlayer_ITEM_DATA_TYPE_SKELETON &&
                   ((cKF_Skeleton_R_c*)mPlib_Get_Item_DataPointer(state->item_shape))->num_joints <
                       PC_ONLINE_ITEM_JOINT_NUM;
        default:
            return FALSE;
    }
}

void pc_online_peer_state(const pc_online_state* state) {
    pc_online_state in = *state;
    s32 offset = (s32)(pc_online_clock() - in.time);
    int i;

    if (!floats_ok(in.pos, 3, 100000.0f) || !floats_ok(in.scale, 3, 1.0f) || !floats_ok(&in.ofs_y, 1, 10000.0f) ||
        !floats_ok(in.base_trans, 3, 100000.0f) || !floats_ok(&in.item_scale, 1, 10.0f) ||
        !floats_ok(in.item_trans, 3, 100000.0f) || !floats_ok(in.umbrella_scale[0], 6, 10.0f)) {
        return;
    }
    if (in.gender >= mPr_SEX_NUM || in.face >= mPr_FACE_TYPE_NUM || in.sunburn > mPr_SUNBURN_RANK8 ||
        in.eye >= mPlayer_EYE_TEX_NUM || in.mouth >= mPlayer_MOUTH_TEX_NUM || in.cloth > CLOTH_NUM) {
        return;
    }
    if (!item_ok(&in)) {
        in.item_kind = PC_ONLINE_ITEM_NONE;
    }
    for (i = 0; i < PC_ONLINE_NAME_LEN; i++) {
        if (in.name[i] == CHAR_CONTROL_CODE || in.name[i] == CHAR_NEW_LINE) {
            in.name[i] = CHAR_SPACE;
        }
    }

    /* The quickest message so far tells the two clocks apart best. Creep back, in case the clocks drift. */
    if (!s_clock_known || offset < s_clock_offset || offset > s_clock_offset + 2000) {
        s_clock_offset = offset;
        s_clock_known = TRUE;
    } else if (offset > s_clock_offset) {
        s_clock_offset += (offset - s_clock_offset + 63) / 64;
    }

    if (s_history_num > 0 && (s32)(in.time - s_history[s_history_num - 1].time) <= 0) {
        s_history_num = 0;
    }
    if (s_history_num == HISTORY_NUM) {
        memmove(&s_history[0], &s_history[1], sizeof(s_history[0]) * (HISTORY_NUM - 1));
        s_history_num--;
    }
    s_history[s_history_num++] = in;
}

void pc_online_peer_design(const pc_online_design* design) {
    s_design = *design;
    s_design_known = TRUE;
    s_cloth_loaded = -1;
}

/* --- The moment to show --- */

static f32 mix_f(f32 a, f32 b, f32 t) {
    return a + (b - a) * t;
}

static void mix_floats(f32* out, const f32* a, const f32* b, int num, f32 t) {
    while (num-- > 0) {
        *out++ = mix_f(*a++, *b++, t);
    }
}

/* Angles go the short way around. */
static void mix_angles(s16* out, const s16* a, const s16* b, int num, f32 t) {
    while (num-- > 0) {
        s16 diff = (s16)(*b - *a);

        *out++ = (s16)(*a + (s32)((f32)diff * t));
        a++;
        b++;
    }
}

static int same_place(const pc_online_state* a, const pc_online_state* b) {
    return a->land_id == b->land_id && a->scene_no == b->scene_no && a->field_id == b->field_id &&
           a->house_owner == b->house_owner;
}

static int get_moment(pc_online_state* out) {
    const pc_online_state* a;
    const pc_online_state* b;
    u32 when;
    f32 t;
    int i;

    if (s_history_num == 0) {
        return FALSE;
    }

    when = pc_online_clock() - (u32)s_clock_offset - DELAY_MS;
    for (i = s_history_num - 1; i > 0; i--) {
        if ((s32)(when - s_history[i].time) >= 0) {
            break;
        }
    }

    a = &s_history[i];
    *out = *a;
    if (i == s_history_num - 1 || (s32)(when - a->time) <= 0) {
        return TRUE;
    }

    b = &s_history[i + 1];
    if (!same_place(a, b) || fabsf(a->pos[0] - b->pos[0]) > JUMP_DISTANCE ||
        fabsf(a->pos[2] - b->pos[2]) > JUMP_DISTANCE) {
        return TRUE;
    }

    t = (f32)(when - a->time) / (f32)(b->time - a->time);
    mix_floats(out->pos, a->pos, b->pos, 3, t);
    mix_floats(out->scale, a->scale, b->scale, 3, t);
    mix_floats(out->base_trans, a->base_trans, b->base_trans, 3, t);
    mix_angles(out->rot, a->rot, b->rot, 3, t);
    mix_angles(out->head_rot, a->head_rot, b->head_rot, 3, t);
    mix_angles(out->base_rot, a->base_rot, b->base_rot, 3, t);
    /* The first joint entry is a position rather than angles, but one far too small to wrap. */
    mix_angles(out->joints[0], a->joints[0], b->joints[0], PC_ONLINE_JOINT_NUM * 3, t);
    if (a->item_kind == b->item_kind && a->item_shape == b->item_shape) {
        out->item_scale = mix_f(a->item_scale, b->item_scale, t);
        mix_floats(out->item_trans, a->item_trans, b->item_trans, 3, t);
        mix_floats(out->umbrella_scale[0], a->umbrella_scale[0], b->umbrella_scale[0], 6, t);
        mix_angles(out->item_joints[0], a->item_joints[0], b->item_joints[0], PC_ONLINE_ITEM_JOINT_NUM * 3, t);
        mix_angles(out->item_rot, a->item_rot, b->item_rot, 3, t);
    }

    return TRUE;
}

/* --- The local player --- */

static void get_place(pc_online_state* state) {
    state->land_id = Save_Get(land_info).id;
    state->scene_no = (u16)Save_Get(scene_no);
    state->field_id = mFI_GetFieldId();
    state->house_owner = Common_Get(house_owner_name);
}

static void get_vec(f32* out, const xyz_t* in) {
    out[0] = in->x;
    out[1] = in->y;
    out[2] = in->z;
}

static void get_rot(s16* out, const s_xyz* in) {
    out[0] = in->x;
    out[1] = in->y;
    out[2] = in->z;
}

static void get_item(pc_online_state* state, PLAYER_ACTOR* player) {
    const cKF_SkeletonInfo_R_c* keyframe = &player->item_keyframe;
    int main_index = player->now_item_main_index;
    int shape = player->item_shape_type[player->item_bank_idx];

    state->item_kind = PC_ONLINE_ITEM_NONE;
    state->item_scale = player->item_scale;

    switch (main_index) {
        case mPlayer_ITEM_MAIN_AXE_NORMAL:
        case mPlayer_ITEM_MAIN_SCOOP_NORMAL:
        case mPlayer_ITEM_MAIN_FAN_NORMAL:
            state->item_kind = PC_ONLINE_ITEM_MODEL;
            break;
        case mPlayer_ITEM_MAIN_BALLOON_NORMAL:
            state->item_kind = PC_ONLINE_ITEM_BALLOON;
            state->item_rot[0] = DEG2SHORT_ANGLE2(-90.0f) + player->balloon_lean_angle + player->balloon_angle.x +
                                 player->ballon_add_rot_x;
            state->item_rot[1] = player->actor_class.shape_info.rotation.y;
            state->item_rot[2] = player->balloon_angle.z;
            break;
        case mPlayer_ITEM_MAIN_WINDMILL_NORMAL:
            state->item_kind = PC_ONLINE_ITEM_WINDMILL;
            state->item_rot[1] = (s16)(-0.5f * player->actor_class.shape_info.rotation.x);
            break;
        case mPlayer_ITEM_MAIN_UMBRELLA_NORMAL: {
            UMBRELLA_ACTOR* umbrella = (UMBRELLA_ACTOR*)player->umbrella_actor;

            if (umbrella != NULL && umbrella->tools_class.actor_class.skip_drawing == FALSE) {
                state->item_kind = PC_ONLINE_ITEM_UMBRELLA;
                /* Their own designs aren't sent for umbrellas, so those show as a plain one. */
                shape = umbrella->tools_class.tool_name < TOOL_ORG_UMBRELLA0 ? umbrella->tools_class.tool_name : 0;
                get_vec(state->umbrella_scale[0], &umbrella->scale_e);
                get_vec(state->umbrella_scale[1], &umbrella->scale_kasa);
            }
            break;
        }
        default:
            if (main_index >= mPlayer_ITEM_MAIN_NET_NORMAL && main_index < mPlayer_ITEM_MAIN_UMBRELLA_NORMAL) {
                state->item_kind = PC_ONLINE_ITEM_NET;
                get_rot(state->item_rot, &player->net_angle);
            } else if (main_index >= mPlayer_ITEM_MAIN_ROD_NORMAL && main_index < mPlayer_ITEM_MAIN_SCOOP_NORMAL) {
                state->item_kind = PC_ONLINE_ITEM_ROD;
                state->item_rot[2] = player->item_rod_angle_z;
            }
            break;
    }

    if (state->item_kind == PC_ONLINE_ITEM_NONE || shape < 0 || shape > 0xFF) {
        state->item_kind = PC_ONLINE_ITEM_NONE;
        return;
    }

    state->item_shape = (u8)shape;
    if (state->item_kind != PC_ONLINE_ITEM_MODEL && state->item_kind != PC_ONLINE_ITEM_UMBRELLA) {
        state->item_anim_flags = (u8)keyframe->animation_enabled;
        get_vec(state->item_trans, &keyframe->base_model_translation);
        memcpy(state->item_joints, player->item_joint_data, sizeof(state->item_joints));
    }
}

static void publish(GAME_PLAY* play) {
    PLAYER_ACTOR* player = GET_PLAYER_ACTOR(play);
    Private_c* priv = Now_Private;
    const cKF_SkeletonInfo_R_c* keyframe;
    pc_online_state state;
    pc_online_design design;

    if (player == NULL || priv == NULL || player->keyframe0.skeleton == NULL || mEv_IsTitleDemo()) {
        return;
    }

    memset(&state, 0, sizeof(state));
    keyframe = &player->keyframe0;
    get_place(&state);
    get_vec(state.pos, &player->actor_class.world.position);
    get_vec(state.scale, &player->actor_class.scale);
    get_vec(state.base_trans, &keyframe->base_model_translation);
    get_rot(state.rot, &player->actor_class.shape_info.rotation);
    get_rot(state.head_rot, &player->head_angle);
    state.ofs_y = player->actor_class.shape_info.ofs_y;
    state.base_rot[0] = keyframe->base_model_rotation.x;
    state.base_rot[1] = keyframe->updated_base_model_rotation.y;
    state.base_rot[2] = keyframe->updated_base_model_rotation.z;
    memcpy(state.joints, player->joint_data, sizeof(state.joints));
    state.anim_flags = (u8)keyframe->animation_enabled;
    get_item(&state, player);

    state.gender = priv->gender;
    state.face = priv->face;
    state.sunburn = priv->sunburn.rank;
    state.eye = (u8)player->eye_tex_idx;
    state.mouth = (u8)player->mouth_tex_idx;
    memcpy(state.name, priv->player_ID.player_name, sizeof(state.name));

    if ((player->actor_class.state_bitfield & ACTOR_STATE_INVISIBLE) == 0 &&
        player->actor_class.skip_drawing == FALSE) {
        state.flags |= PC_ONLINE_FLAG_VISIBLE;
    }
    if (Common_Get(player_bee_swell_flag)) {
        state.flags |= PC_ONLINE_FLAG_SWELL;
    }
    if (Common_Get(player_decoy_flag)) {
        state.flags |= PC_ONLINE_FLAG_DECOY;
    }

    if (mPlib_Check_PlayerClothInAram(priv->cloth.idx)) {
        state.cloth = priv->cloth.idx;
    } else {
        state.flags |= PC_ONLINE_FLAG_DESIGN;
        mPlib_Load_PlayerTexAndPallet(design.image, design.palette, priv->cloth.idx);
    }

    pc_online_publish(&state, (state.flags & PC_ONLINE_FLAG_DESIGN) ? &design : NULL);
}

/* --- The other player --- */

static void load_look(const pc_online_state* state) {
    int design = (state->flags & PC_ONLINE_FLAG_DESIGN) != 0 && s_design_known;
    int cloth = design ? 0x10000 : state->cloth;
    int face = state->gender | (state->face << 4) | (state->sunburn << 8) |
               ((state->flags & (PC_ONLINE_FLAG_SWELL | PC_ONLINE_FLAG_DECOY)) << 16);

    if (cloth != s_cloth_loaded) {
        s_cloth_idx ^= 1;
        if (design) {
            memcpy(s_cloth_tex[s_cloth_idx], s_design.image, sizeof(s_cloth_tex[0]));
            memcpy(s_cloth_pal[s_cloth_idx], s_design.palette, sizeof(s_cloth_pal[0]));
            DCStoreRangeNoSync(s_cloth_tex[s_cloth_idx], sizeof(s_cloth_tex[0]));
            DCStoreRangeNoSync(s_cloth_pal[s_cloth_idx], sizeof(s_cloth_pal[0]));
        } else {
            mPlib_Load_PlayerTexAndPallet(s_cloth_tex[s_cloth_idx], s_cloth_pal[s_cloth_idx], state->cloth);
        }
        s_cloth_loaded = cloth;
    }

    if (face != s_face_loaded) {
        s_face_idx ^= 1;
        mPlib_Load_PlayerFace(s_face_tex[s_face_idx], s_face_pal[s_face_idx], state->gender, state->face,
                              (state->flags & PC_ONLINE_FLAG_SWELL) != 0, (state->flags & PC_ONLINE_FLAG_DECOY) != 0,
                              state->sunburn);
        s_face_loaded = face;
    }
}

typedef struct {
    const pc_online_state* state;
    MtxF hand;
} draw_work;

static int draw_player_before(GAME* game, cKF_SkeletonInfo_R_c* keyframe, int joint, Gfx** gfx, u8* flags, void* arg,
                              s_xyz* rot, xyz_t* pos) {
    const s16* head = ((draw_work*)arg)->state->head_rot;

    /* As Player_actor_draw_Before_head does. */
    if (joint == mPlayer_JOINT_HEAD && (head[0] != 0 || head[1] != 0 || head[2] != 0)) {
        Matrix_push();
        Matrix_mult(&MtxF_clear, MTX_LOAD);
        Matrix_softcv3_mult(&ZeroVec, rot);
        Matrix_RotateX(head[0], MTX_MULT);
        Matrix_RotateY(head[1], MTX_MULT);
        Matrix_to_rotate2_new(get_Matrix_now(), rot, MTX_LOAD);
        Matrix_pull();
    }

    return TRUE;
}

static int draw_player_after(GAME* game, cKF_SkeletonInfo_R_c* keyframe, int joint, Gfx** gfx, u8* flags, void* arg,
                             s_xyz* rot, xyz_t* pos) {
    if (joint == mPlayer_JOINT_HAND) {
        Matrix_get(&((draw_work*)arg)->hand);
    }

    return TRUE;
}

static int draw_net_after(GAME* game, cKF_SkeletonInfo_R_c* keyframe, int joint, Gfx** gfx, u8* flags, void* arg,
                          s_xyz* rot, xyz_t* pos) {
    if (joint == 3) {
        const s16* angle = ((draw_work*)arg)->state->item_rot;

        Matrix_rotateXYZ(angle[0], angle[1], angle[2], MTX_MULT);
    }

    return TRUE;
}

static void set_skeleton(cKF_SkeletonInfo_R_c* keyframe, cKF_Skeleton_R_c* skeleton, s_xyz* joints, int anim_flags,
                         const f32* trans) {
    memset(keyframe, 0, sizeof(*keyframe));
    keyframe->skeleton = skeleton;
    keyframe->current_joint = joints;
    keyframe->animation_enabled = anim_flags;
    keyframe->base_model_translation.x = trans[0];
    keyframe->base_model_translation.y = trans[1];
    keyframe->base_model_translation.z = trans[2];
}

static void set_matrix(GRAPH* graph) {
    OPEN_DISP(graph);
    gSPMatrix(NEXT_POLY_OPA_DISP, _Matrix_to_Mtx_new(graph), G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_MODELVIEW);
    CLOSE_DISP(graph);
}

static void draw_umbrella(const pc_online_state* state, draw_work* work, GAME* game) {
    TOOLS_ACTOR* tool = &s_umbrella.tools_class;

    memset(&s_umbrella, 0, sizeof(s_umbrella));
    tool->actor_class.parent_actor = &s_actor;
    tool->tool_name = state->item_shape;
    tool->matrix_work = work->hand;
    tool->init_matrix = TRUE;
    s_umbrella.scale_e.x = state->umbrella_scale[0][0];
    s_umbrella.scale_e.y = state->umbrella_scale[0][1];
    s_umbrella.scale_e.z = state->umbrella_scale[0][2];
    s_umbrella.scale_kasa.x = state->umbrella_scale[1][0];
    s_umbrella.scale_kasa.y = state->umbrella_scale[1][1];
    s_umbrella.scale_kasa.z = state->umbrella_scale[1][2];
    (*T_Umbrella_Profile.dw_proc)(&tool->actor_class, game);
}

static void draw_item(const pc_online_state* state, draw_work* work, GAME* game) {
    GRAPH* graph = game->graph;
    f32 scale = state->item_scale;
    cKF_SkeletonInfo_R_c keyframe;
    s_xyz joints[PC_ONLINE_ITEM_JOINT_NUM + 1];
    N64Mtx* mtx;

    if (state->item_kind == PC_ONLINE_ITEM_NONE) {
        return;
    }

    Matrix_push();
    if (state->item_kind == PC_ONLINE_ITEM_UMBRELLA) {
        draw_umbrella(state, work, game);
        Matrix_pull();
        return;
    }

    if (state->item_kind == PC_ONLINE_ITEM_BALLOON) {
        /* Hangs from the hand, but doesn't turn with it. */
        xyz_t pos;

        Matrix_put(&work->hand);
        Matrix_Position_Zero(&pos);
        Matrix_translate(pos.x, pos.y, pos.z, MTX_LOAD);
        Matrix_RotateY(state->item_rot[1], MTX_MULT);
        Matrix_RotateX(state->item_rot[0], MTX_MULT);
        Matrix_RotateZ(0x4000, MTX_MULT);
        Matrix_RotateX(state->item_rot[2], MTX_MULT);
        Matrix_scale(state->scale[0] * scale, state->scale[1] * scale, state->scale[2] * scale, MTX_MULT);
        Setpos_HiliteReflect_init(&pos, (GAME_PLAY*)game);
    } else {
        Matrix_put(&work->hand);
        Matrix_scale(scale, scale, scale, MTX_MULT);
        if (state->item_kind == PC_ONLINE_ITEM_ROD) {
            Matrix_RotateZ(state->item_rot[2], MTX_MULT);
        } else if (state->item_kind == PC_ONLINE_ITEM_WINDMILL) {
            Matrix_RotateY(state->item_rot[1], MTX_MULT);
        }
    }

    _texture_z_light_fog_prim(graph);
    set_matrix(graph);

    if (state->item_kind == PC_ONLINE_ITEM_MODEL) {
        OPEN_DISP(graph);
        gSPDisplayList(NEXT_POLY_OPA_DISP, mPlib_Get_Item_DataPointer(state->item_shape));
        CLOSE_DISP(graph);
    } else {
        mtx = GRAPH_ALLOC_TYPE(graph, N64Mtx, ITEM_MODEL_NUM);
        if (mtx != NULL) {
            memset(joints, 0, sizeof(joints));
            memcpy(joints, state->item_joints, sizeof(state->item_joints));
            set_skeleton(&keyframe, mPlib_Get_Item_DataPointer(state->item_shape), joints, state->item_anim_flags,
                         state->item_trans);
            cKF_Si3_draw_R_SV(game, &keyframe, mtx, NULL,
                              state->item_kind == PC_ONLINE_ITEM_NET ? &draw_net_after : NULL, work);
        }
    }

    Matrix_pull();
}

static int on_screen(GAME_PLAY* play, xyz_t* pos, f32* x, f32* y) {
    xyz_t camera;
    f32 w;

    Skin_Matrix_PrjMulVector(&play->projection_matrix, pos, &camera, &w);
    if (w < 1.0f) {
        return FALSE;
    }

    /* Screen pixels of the 4:3 picture. A wide window shows some more to each side. */
    *x = 160.0f + camera.x / w * 160.0f;
    *y = 120.0f - camera.y / w * 120.0f;
    return TRUE;
}

static void draw_player(GAME_PLAY* play, const pc_online_state* state) {
    GAME* game = &play->game;
    GRAPH* graph = game->graph;
    LightsN* lights;
    cKF_SkeletonInfo_R_c keyframe;
    s_xyz joints[PC_ONLINE_JOINT_NUM];
    draw_work work;
    N64Mtx* mtx = GRAPH_ALLOC_TYPE(graph, N64Mtx, PLAYER_MODEL_NUM);

    if (mtx == NULL) {
        return;
    }

    load_look(state);

    s_actor.world.position.x = state->pos[0];
    s_actor.world.position.y = state->pos[1];
    s_actor.world.position.z = state->pos[2];
    s_actor.shape_info.rotation.x = state->rot[0];
    s_actor.shape_info.rotation.y = state->rot[1];
    s_actor.shape_info.rotation.z = state->rot[2];
    s_actor.scale.x = state->scale[0];
    s_actor.scale.y = state->scale[1];
    s_actor.scale.z = state->scale[2];
    s_actor.part = ACTOR_PART_NPC;
    s_actor.drawn = TRUE;

    /* From here on as Actor_draw and Player_actor_draw_Normal do for the local player. */
    lights = Global_light_read(&play->global_light, graph);
    LightsN_list_check(lights, play->global_light.list, &s_actor.world.position);
    LightsN_disp(lights, graph);
    LightsN_disp_BG(lights, graph);

    Matrix_push();
    Matrix_softcv3_load(&s_actor.shape_info.rotation, state->pos[0], state->pos[1] + state->ofs_y * state->scale[1],
                        state->pos[2]);
    Matrix_scale(state->scale[0], state->scale[1], state->scale[2], MTX_MULT);

    _texture_z_light_fog_prim(graph);

    OPEN_DISP(graph);
    gSPSegment(NEXT_POLY_OPA_DISP, ANIME_1_TXT_SEG, s_face_tex[s_face_idx] + state->eye * 0x100);
    gSPSegment(NEXT_POLY_OPA_DISP, ANIME_2_TXT_SEG,
               s_face_tex[s_face_idx] + (mPlayer_EYE_TEX_NUM + state->mouth) * 0x100);
    gSPSegment(NEXT_POLY_OPA_DISP, ANIME_3_TXT_SEG, s_cloth_tex[s_cloth_idx]);
    gSPSegment(NEXT_POLY_OPA_DISP, ANIME_4_TXT_SEG, s_cloth_pal[s_cloth_idx]);
    gSPSegment(NEXT_POLY_OPA_DISP, ANIME_5_TXT_SEG, s_face_pal[s_face_idx]);
    CLOSE_DISP(graph);

    memcpy(joints, state->joints, sizeof(joints));
    set_skeleton(&keyframe, state->gender == mPr_SEX_MALE ? &cKF_bs_r_boy_1 : &cKF_bs_r_grl_1, joints,
                 state->anim_flags, state->base_trans);
    keyframe.base_model_rotation.x = state->base_rot[0];
    keyframe.updated_base_model_rotation.y = state->base_rot[1];
    keyframe.updated_base_model_rotation.z = state->base_rot[2];

    work.state = state;
    Matrix_get(&work.hand);
    cKF_Si3_draw_R_SV(game, &keyframe, mtx, &draw_player_before, &draw_player_after, &work);
    draw_item(state, &work, game);
    Matrix_pull();

    if (s_actor.shape_info.shadow_proc == NULL) {
        s_actor.shape_info.shadow_proc = &mAc_ActorShadowCircle;
        s_actor.shape_info.shadow_size_x = 18.0f;
        s_actor.shape_info.shadow_size_z = 18.0f;
        s_actor.shape_info.draw_shadow = TRUE;
        s_actor.shape_info.shadow_size_change_rate = 1.0f;
        s_actor.shape_info.shadow_alpha_change_rate = 1.0f;
    }
    s_actor.shape_info.shadow_position = &s_actor.world.position;
    mAc_ActorShadowCircle(&s_actor, lights, play);
}

/* --- Text --- */

static void draw_text(GAME* game, const u8* text, int len, f32 center_x, f32 y, f32 scale) {
    f32 x = center_x - (f32)mFont_GetStringWidth((u8*)text, len, TRUE) * scale * 0.5f;

    mFont_SetLineStrings(game, (u8*)text, len, x + 1.0f, y + 1.0f, 40, 30, 20, 255, FALSE, TRUE, scale, scale,
                         mFont_MODE_FONT);
    mFont_SetLineStrings(game, (u8*)text, len, x, y, 255, 250, 225, 255, FALSE, TRUE, scale, scale, mFont_MODE_FONT);
}

static void draw_texts(GAME_PLAY* play, const pc_online_state* state) {
    GAME* game = &play->game;
    const u8* text;
    int len;
    int i;

    if (state == NULL && !pc_online_notice(0, &text, &len)) {
        return;
    }

    mFont_SetMatrix(game->graph, mFont_MODE_FONT);

    if (state != NULL) {
        xyz_t pos;
        f32 x;
        f32 y;

        pos.x = state->pos[0];
        pos.y = state->pos[1] + 62.0f;
        pos.z = state->pos[2];
        len = PC_ONLINE_NAME_LEN;
        while (len > 0 && state->name[len - 1] == CHAR_SPACE) {
            len--;
        }
        if (len > 0 && on_screen(play, &pos, &x, &y) && x > -100.0f && x < 420.0f) {
            draw_text(game, state->name, len, x, y - 6.0f, 0.75f);
        }
    }

    for (i = 0; pc_online_notice(i, &text, &len); i++) {
        draw_text(game, text, len, 160.0f, 10.0f + (f32)i * 13.0f, 0.75f);
    }

    mFont_UnSetMatrix(game->graph, mFont_MODE_FONT);
}

void pc_online_draw(void* play_p) {
    GAME_PLAY* play = (GAME_PLAY*)play_p;
    pc_online_state here;
    pc_online_state state;
    int visible = FALSE;

    if (pc_online_connected()) {
        publish(play);
        get_place(&here);
        visible = get_moment(&state) && (state.flags & PC_ONLINE_FLAG_VISIBLE) && same_place(&state, &here) &&
                  !mEv_IsTitleDemo();
        if (visible) {
            draw_player(play, &state);
        }
    }

    draw_texts(play, visible ? &state : NULL);
}
