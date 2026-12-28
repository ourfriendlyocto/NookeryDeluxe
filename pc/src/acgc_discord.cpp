#include "acgc/discord.hpp"

#include "acgc/app_info.hpp"
#include "acgc/game_text.hpp"
#include "acgc/settings.hpp"
#include "acgc/ui/localization.hpp"

#include "pc_game_activity.h"

#include <borealis/discord.hpp>
#include <borealis/log.hpp>

#include <chrono>
#include <cstdint>
#include <string>
#include <string_view>

namespace acgc::discord {
namespace {

constexpr borealis::Log Log{ "acgc::discord" };

// Name of the image uploaded under Rich Presence > Art Assets in the Discord Developer Portal.
constexpr std::string_view kLargeImageKey = "logo";

// Discord accepts about five activity updates per 20 seconds. Sampling the game at
// this rate stays below that while running in and out of buildings.
constexpr auto kSampleInterval = std::chrono::seconds(4);

bool s_running = false;
bool s_showTownName = false;
Phase s_phase = Phase::Prelaunch;
std::chrono::steady_clock::time_point s_nextSample{};

std::string decode_town_name(const PCGameActivity& activity) {
    std::string result;
    for (const u8 code : activity.town_name) {
        result += text::encode(code);
    }
    result.erase(result.find_last_not_of(' ') + 1);
    return result;
}

borealis::discord::Presence make_presence(Phase phase, bool showTownName) {
    // Keep the elapsed time counting from launch when presence is toggled.
    static const int64_t s_startTime =
        std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();

    borealis::discord::Presence presence{
        .startTimestamp = s_startTime,
        .largeImageKey = std::string(kLargeImageKey),
        .largeImageText = std::string(AppInfo.appName),
    };
    if (phase == Phase::Prelaunch) {
        presence.details = ui::localization::get("discord.activity.menu");
        return presence;
    }

    PCGameActivity activity;
    pc_game_activity_get(&activity);
    presence.details = ui::localization::get(std::string("discord.activity.") + activity.key);
    if (activity.in_town && showTownName) {
        if (const std::string town = decode_town_name(activity); !town.empty()) {
            presence.state =
                ui::localization::format(activity.visiting ? "discord.town.visiting" : "discord.town.resident", town);
        }
    }
    return presence;
}

bool start() {
    return borealis::discord::initialize(
        AppInfo, {
                     .ready = [](const borealis::discord::User&) { Log.info("Connected to Discord"); },
                     .disconnected =
                         [](int code, std::string_view message) {
                             Log.info("Disconnected from Discord ({}): {}", code, message);
                         },
                     .error = [](int code,
                                 std::string_view message) { Log.warn("Discord error ({}): {}", code, message); },
                 });
}

} // namespace

bool supported() noexcept {
    return borealis::discord::available() && !AppInfo.discordApplicationId.empty();
}

void update(Phase phase) {
    if (!supported()) {
        return;
    }

    const auto& current = settings().discord;
    if (!current.richPresence.get()) {
        shutdown();
        return;
    }
    if (!s_running) {
        s_running = start();
        if (!s_running) {
            return;
        }
        s_nextSample = {};
    }

    borealis::discord::run_callbacks();

    const bool showTownName = current.showTownName.get();
    const auto now = std::chrono::steady_clock::now();
    if (now < s_nextSample && phase == s_phase && showTownName == s_showTownName) {
        return;
    }
    s_nextSample = now + kSampleInterval;
    s_phase = phase;
    s_showTownName = showTownName;
    borealis::discord::update_presence(make_presence(phase, showTownName));
}

void shutdown() {
    if (s_running) {
        borealis::discord::shutdown();
        s_running = false;
    }
}

} // namespace acgc::discord
