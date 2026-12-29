#pragma once

#include <borealis/app_info.hpp>

// Set by CMake; empty disables Discord Rich Presence.
#ifndef ACGC_DISCORD_APPLICATION_ID
#define ACGC_DISCORD_APPLICATION_ID ""
#endif

namespace acgc {

inline constexpr borealis::AppInfo AppInfo{
    .orgName = {},
    .appName = "Nookery",
    .githubOwner = "ourfriendlyocto",
    .githubRepo = "NookeryDeluxe",
    .discordApplicationId = ACGC_DISCORD_APPLICATION_ID,
};

} // namespace acgc
