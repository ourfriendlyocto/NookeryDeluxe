/* pc_scene_music.c - A scene's own music from a file. See pc_scene_music.h.
 *
 * After pc_music.c of ac-plus by BwahFox (https://github.com/BwahFox/ac-plus, MIT). */
#include "pc_scene_music.h"

#include "pc_cf_files.h"
#include "pc_platform.h"
#include "jaudio_NES/audiostruct.h"
#include "jaudio_NES/audiowork.h"

#include <SDL3/SDL.h>
#include <string.h>

/* How long to wait for a song that was started, as it is loaded first: three seconds */
#define START_WAIT (32000 * 3)
#define NOBODY -1

/* There is only one such file, 32 kHz in stereo as the game's own sound is. It is read once and kept. */
static struct {
    char name[64];
    s16* pcm;
    u32 frames;
    u32 loop_start;
} s_file;

static SDL_Mutex* s_lock;
static SDL_AtomicInt s_group; /* which one the file plays in place of */
static int s_seq;             /* and which song */
static int s_seen;            /* that song has been running */
static int s_wait;
static u32 s_pos;
static f32 s_gain;

static u32 read32(const u8* p) {
    return (u32)p[0] | (u32)p[1] << 8 | (u32)p[2] << 16 | (u32)p[3] << 24;
}

static int load_file(const char* name) {
    char loop_name[80];
    u8 header[44];
    FILE* f;

    if (strcmp(s_file.name, name) == 0) {
        return s_file.pcm != NULL;
    }
    free(s_file.pcm);
    memset(&s_file, 0, sizeof(s_file));
    snprintf(s_file.name, sizeof(s_file.name), "%s", name);

    f = pc_cf_open(name);
    if (f == NULL) {
        return FALSE;
    }
    if (fread(header, 1, sizeof(header), f) == sizeof(header) && memcmp(header, "RIFF", 4) == 0 &&
        memcmp(header + 36, "data", 4) == 0) {
        u32 size = read32(header + 40) & ~3u;

        if (size > 0 && size < 64u * 1024 * 1024 && (s_file.pcm = (s16*)malloc(size)) != NULL) {
            s_file.frames = (u32)fread(s_file.pcm, 4, size / 4, f);
        }
    }
    fclose(f);
    if (s_file.frames == 0) {
        free(s_file.pcm);
        s_file.pcm = NULL;
        return FALSE;
    }

    snprintf(loop_name, sizeof(loop_name), "%s.loop", name);
    f = pc_cf_open(loop_name);
    if (f != NULL) {
        unsigned int start = 0;

        if (fscanf(f, "%u", &start) == 1 && start < s_file.frames) {
            s_file.loop_start = start;
        }
        fclose(f);
    }
    return TRUE;
}

static int is_bgm_group(int g) {
    return g == NA_GROUP1 || g == NA_GROUP3; /* BGM0_GROUP and BGM1_GROUP in game64.c_inc */
}

static void attach(int g, int seq_id, int seen) {
    s_seq = seq_id;
    s_seen = seen;
    s_wait = START_WAIT;
    s_pos = 0;
    s_gain = 0.0f;
    SDL_SetAtomicInt(&s_group, g + 1);
}

static int current_group(void) {
    return SDL_GetAtomicInt(&s_group) - 1;
}

static void detach(void) {
    SDL_SetAtomicInt(&s_group, NOBODY + 1);
}

static char s_wanted[64];

void pc_scene_music_set(const char* name) {
    int g;

    if (name == NULL) {
        name = "";
    }
    if (strcmp(name, s_wanted) == 0) {
        return;
    }
    if (s_lock == NULL) {
        s_lock = SDL_CreateMutex();
    }

    SDL_LockMutex(s_lock);
    detach(); /* the game's own music went on all the time */
    snprintf(s_wanted, sizeof(s_wanted), "%s", name);
    if (s_wanted[0] != '\0' && load_file(name)) {
        for (g = 0; g < AUDIO_GROUP_MAX; g++) {
            const group* grp = &AG.groups[g];

            if (is_bgm_group(g) && grp->flags.enabled && grp->applied_fade_volume > 0.0f) {
                attach(g, grp->seq_id, TRUE);
            }
        }
    }
    SDL_UnlockMutex(s_lock);
}

void pc_scene_music_started(int group_id, int seq_id) {
    if (s_lock == NULL) {
        return;
    }
    SDL_LockMutex(s_lock);
    if (current_group() == group_id) {
        detach();
    }
    if (s_wanted[0] != '\0' && s_file.pcm != NULL && is_bgm_group(group_id)) {
        attach(group_id, seq_id, FALSE);
    }
    SDL_UnlockMutex(s_lock);
}

int pc_scene_music_silences(const struct group_* grp) {
    const int g = current_group();

    return g != NOBODY && grp == &AG.groups[g];
}

static f32 group_gain(const group* grp) {
    /* notes are scaled by the square of it, see __Nas_CallWaveProcess_Sub */
    f32 gain = grp->applied_fade_volume * grp->applied_fade_volume;

    if (grp->flags.muted) {
        if (grp->mute_flags & AUDIO_MUTE_FLAG_STOP_SAMPLES) {
            gain = 0.0f;
        } else if (grp->mute_flags & AUDIO_MUTE_FLAG_SOFTEN) {
            gain *= grp->mute_volume_scale;
        }
    }
    return gain;
}

static s16 add_sample(s16 a, f32 b) {
    int v = a + (int)b;

    return (s16)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
}

void pc_scene_music_mix(short* buf, unsigned int n_samples) {
    u32 frames = n_samples / 2;
    const group* grp;
    f32 target;
    f32 step;
    u32 i;

    if (frames == 0 || current_group() == NOBODY) {
        return;
    }
    SDL_LockMutex(s_lock);
    if (current_group() == NOBODY) {
        SDL_UnlockMutex(s_lock);
        return;
    }

    grp = &AG.groups[current_group()];
    if (!grp->flags.enabled || grp->seq_id != s_seq) {
        s_wait -= (int)frames;
        if (s_seen || s_wait <= 0) {
            detach(); /* it faded out, or another song came */
        }
        SDL_UnlockMutex(s_lock);
        return;
    }

    s_seen = TRUE;
    target = group_gain(grp);
    step = (target - s_gain) / (f32)frames;
    for (i = 0; i < frames; i++) {
        buf[i * 2] = add_sample(buf[i * 2], s_file.pcm[s_pos * 2] * s_gain);
        buf[i * 2 + 1] = add_sample(buf[i * 2 + 1], s_file.pcm[s_pos * 2 + 1] * s_gain);
        s_gain += step;
        if (++s_pos >= s_file.frames) {
            s_pos = s_file.loop_start;
        }
    }
    s_gain = target;
    SDL_UnlockMutex(s_lock);
}
