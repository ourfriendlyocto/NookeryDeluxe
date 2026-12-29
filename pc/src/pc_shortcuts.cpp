/* pc_shortcuts.cpp - See pc_shortcuts.h. The game asks for a shortcut where it also looks at the matching button. */
#include "pc_shortcuts.h"

#include "acgc/settings.hpp"

#include <SDL3/SDL_scancode.h>

#include <array>

namespace {

/* A press waits this long for the player to be able to act on it, for example while turning around. */
constexpr int kFrames = 6;

std::array<int, PC_SHORTCUT_NUM> s_waiting{};

} // namespace

extern "C" int pc_shortcut_pressed(pc_shortcut shortcut) {
    return s_waiting[shortcut] > 0;
}

extern "C" int pc_shortcut_take(pc_shortcut shortcut) {
    const int pressed = s_waiting[shortcut] > 0;

    s_waiting[shortcut] = 0;
    return pressed;
}

extern "C" void pc_shortcuts_new_frame(void) {
    for (int& frames : s_waiting) {
        if (frames > 0) {
            --frames;
        }
    }
}

extern "C" void pc_shortcuts_key_down(int scancode) {
    const auto& input = acgc::settings().input;

    if (!input.shortcuts.get() || scancode == SDL_SCANCODE_UNKNOWN) {
        return;
    }
    for (int i = 0; i < PC_SHORTCUT_NUM; i++) {
        if (input.shortcutKeys[i].get() == scancode) {
            s_waiting[i] = kFrames;
        }
    }
}
