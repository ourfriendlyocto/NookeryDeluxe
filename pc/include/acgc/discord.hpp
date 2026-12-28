#pragma once

namespace acgc::discord {

enum class Phase {
    Prelaunch,
    Game,
};

// False on platforms without Discord IPC and in builds without an application ID.
[[nodiscard]] bool supported() noexcept;

// Call once per frame on the main thread. Follows the user's settings, so
// Rich Presence can be switched on and off while the game is running.
void update(Phase phase);
void shutdown();

} // namespace acgc::discord
