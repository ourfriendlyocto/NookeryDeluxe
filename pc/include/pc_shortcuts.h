#ifndef PC_SHORTCUTS_H
#define PC_SHORTCUTS_H

/*
 * Keyboard shortcuts: one key for one action, next to the keys that stand for controller buttons.
 * Every key can be changed in the settings.
 */

/* name in the settings file, default key (SDL scancode) */
#define PC_SHORTCUTS(X)                                              \
    X(PC_SHORTCUT_POCKETS, pockets, SDL_SCANCODE_I)                  \
    X(PC_SHORTCUT_MAP, map, SDL_SCANCODE_M)                          \
    X(PC_SHORTCUT_PICK_UP, pickUp, SDL_SCANCODE_F)                   \
    X(PC_SHORTCUT_FILL_HOLE, fillHole, SDL_SCANCODE_H)               \
    X(PC_SHORTCUT_TURN_FURNITURE, turnFurniture, SDL_SCANCODE_R)     \
    X(PC_SHORTCUT_SHOVEL, shovel, SDL_SCANCODE_1)                    \
    X(PC_SHORTCUT_NET, net, SDL_SCANCODE_2)                          \
    X(PC_SHORTCUT_ROD, rod, SDL_SCANCODE_3)                          \
    X(PC_SHORTCUT_AXE, axe, SDL_SCANCODE_4)                          \
    X(PC_SHORTCUT_UMBRELLA, umbrella, SDL_SCANCODE_5)                \
    X(PC_SHORTCUT_PUT_AWAY, putAway, SDL_SCANCODE_0)                 \
    X(PC_SHORTCUT_SAVE, save, SDL_SCANCODE_F5)

typedef enum {
#define X(id, name, key) id,
    PC_SHORTCUTS(X)
#undef X
    PC_SHORTCUT_NUM
} pc_shortcut;

#ifdef __cplusplus
extern "C" {
#endif

/* The key was pressed just now and nothing has used it yet. */
int pc_shortcut_pressed(pc_shortcut shortcut);
/* As above, and nothing else will see this press. */
int pc_shortcut_take(pc_shortcut shortcut);

/* Called by the window code: at the start of a frame, and for every key that goes down. */
void pc_shortcuts_new_frame(void);
void pc_shortcuts_key_down(int scancode);

#ifdef __cplusplus
}
#endif

#endif /* PC_SHORTCUTS_H */
