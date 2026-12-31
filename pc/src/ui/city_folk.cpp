#include "acgc/ui/city_folk.hpp"

#include "acgc/ui/localization.hpp"
#include "acgc/ui/ui.hpp"
#include "pc_cf_convert.hpp"
#include "pc_cf_files.h"
#include "pc_cf_files.hpp"

#include "extern/aurora/lib/window.hpp"
#include <borealis/file_select.hpp>
#include <borealis/log.hpp>
#include <borealis/ui/modal.hpp>

#include <atomic>
#include <memory>
#include <thread>
#include <utility>
#include <vector>

namespace acgc::ui {
using namespace borealis::ui;

namespace {

constexpr borealis::Log Log{ "acgc::cityfolk" };

struct Task {
    Task(std::string cityFolkDisc, std::string gameDisc)
        : worker([this, cityFolkDisc = std::move(cityFolkDisc), gameDisc = std::move(gameDisc)] {
              result = cityfolk::convert(cityFolkDisc, gameDisc, cityfolk::files_dir(), progress, message);
              done.store(true, std::memory_order_release);
          }) {
    }
    ~Task() {
        progress.cancelRequested = true;
        if (worker.joinable()) {
            worker.join();
        }
    }

    cityfolk::Progress progress;
    cityfolk::Result result = cityfolk::Result::Damaged;
    std::string message;
    std::atomic<bool> done{ false };
    std::thread worker; /* last, as it uses the rest */
};

std::unique_ptr<Task> sTask;
std::string sGameDisc;
std::string sNotice; /* a line to show, by its name in the language file */

void show_notice(Document& host, const char* key, const char* icon) {
    host.push(std::make_unique<Modal>(Modal::Props{
        .title = escape(localization::get("city_folk.title")),
        .bodyRml = escape(localization::get(key)),
        .actions = { { localization::get("common.ok"), [](Modal& modal) { modal.pop(); } } },
        .onDismiss = [](Modal& modal) { modal.pop(); },
        .icon = icon,
    }));
}

void pick_disc() {
    borealis::file_select::open_file(
        {
            .parentWindow = aurora::window::get_sdl_window(),
            .filters = { { localization::get("prelaunch.file_filter.disc_images"), "iso;wbfs;rvz;wia;gcz;ciso;nfs" },
                         { localization::get("prelaunch.file_filter.all_files"), "*" } },
        },
        [](borealis::file_select::Result result) {
            if (result.status == borealis::file_select::Status::Selected && !result.locations.empty()) {
                sTask = std::make_unique<Task>(result.locations.front(), sGameDisc);
            } else if (result.status == borealis::file_select::Status::Failed ||
                       result.status == borealis::file_select::Status::Unsupported) {
                Log.warn("File selection failed: {}", result.message);
                sNotice = "prelaunch.file_picker_unavailable";
            }
        });
}

const char* notice_for(cityfolk::Result result) {
    switch (result) {
        case cityfolk::Result::Success: return "city_folk.success";
        case cityfolk::Result::CannotOpen: return "city_folk.error.cannot_open";
        case cityfolk::Result::WrongGame: return "city_folk.error.wrong_game";
        case cityfolk::Result::NeedsGameDisc: return "city_folk.error.game_disc";
        case cityfolk::Result::CannotWrite: return "city_folk.error.cannot_write";
        case cityfolk::Result::Canceled: return "";
        case cityfolk::Result::Damaged: break;
    }
    return "city_folk.error.damaged";
}

} // namespace

bool city_folk_is_busy() noexcept {
    return sTask != nullptr;
}

void open_city_folk(Document& host, const std::string& gameDisc) {
    if (sTask != nullptr) {
        return;
    }
    if (gameDisc.empty()) {
        show_notice(host, "city_folk.error.game_disc", "error");
        return;
    }
    sGameDisc = gameDisc;
    host.push(std::make_unique<Modal>(Modal::Props{
        .title = escape(localization::get("city_folk.title")),
        .bodyRml = escape(localization::get(pc_cf_files_ready() ? "city_folk.prompt.again" : "city_folk.prompt")),
        .actions = { { localization::get("common.cancel"), [](Modal& modal) { modal.pop(); } },
                     { localization::get("city_folk.choose"),
                       [](Modal& modal) {
                           modal.pop();
                           pick_disc();
                       } } },
        .onDismiss = [](Modal& modal) { modal.pop(); },
    }));
}

void update_city_folk(Document& host) {
    if (sTask != nullptr && sTask->done.load(std::memory_order_acquire)) {
        const auto result = sTask->result;
        if (result != cityfolk::Result::Success) {
            Log.warn("City Folk disc: {} ({})", sTask->message, static_cast<int>(result));
        }
        sTask.reset();
        pc_cf_files_changed();
        sNotice = notice_for(result);
        if (result == cityfolk::Result::Success) {
            const std::string key = std::exchange(sNotice, {});
            show_notice(host, key.c_str(), "");
            return;
        }
    }
    if (!sNotice.empty()) {
        const std::string key = std::exchange(sNotice, {});
        show_notice(host, key.c_str(), "error");
    }
}

std::string city_folk_button_text() {
    if (sTask != nullptr) {
        return localization::format("city_folk.working", sTask->progress.percent.load());
    }
    return localization::get("city_folk.button");
}

} // namespace acgc::ui
