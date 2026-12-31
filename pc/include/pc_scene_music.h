#ifndef PC_SCENE_MUSIC_H
#define PC_SCENE_MUSIC_H

/*
 * A scene's own music from a file, in place of what the game plays there. The game's music goes on without being
 * heard, and the file follows its volume, so fading out through a door or for a jingle works as always.
 */

#ifdef __cplusplus
extern "C" {
#endif

struct group_;

/* The file in the City Folk folder that plays in this scene, or NULL. Call it every frame. */
void pc_scene_music_set(const char* name);
/* The game starts a song in this group (game64.c_inc) */
void pc_scene_music_started(int group_id, int seq_id);

/* On the audio thread: the notes of this group must not be heard */
int pc_scene_music_silences(const struct group_* grp);
/* and this adds the music to the sound that is about to be played. */
void pc_scene_music_mix(short* buf, unsigned int n_samples);

#ifdef __cplusplus
}
#endif

#endif /* PC_SCENE_MUSIC_H */
