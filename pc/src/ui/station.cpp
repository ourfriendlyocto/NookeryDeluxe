#include <borealis/ui/modal.hpp>
#include <borealis/ui/string_button.hpp>
#include "acgc/online.hpp"
#include "acgc/settings.hpp"
#include "acgc/ui/localization.hpp"
#include "acgc/ui/scrolling_background.hpp"
#include "acgc/ui/ui.hpp"

#include "game_editor.h"
#include "pc_online.h"

#include <memory>
#include <string>
#include <utility>
#include <vector>

extern "C" GameEditorState acgc_editor_state();

namespace acgc::ui {
using namespace borealis::ui;

namespace {

class StationModal;

int sResult = PC_STATION_CANCELLED;
StationModal* sActive = nullptr;

/* One of Porter's windows. Only one is open at a time, and the talk waits until the last one gives a result. */
class StationModal : public Modal {
  public:
    explicit StationModal(Props props) : Modal(decorate(std::move(props))) {
        mRoot->SetClass("station", true);
        sActive = this;
        sResult = PC_STATION_PENDING;
    }

    ~StationModal() override {
        if (sActive == this) {
            sActive = nullptr;
            sResult = PC_STATION_CANCELLED;
        }
    }

    static void finish(Modal& modal, int result) {
        if (sActive == &modal) {
            sActive = nullptr;
            sResult = result;
        }
        modal.pop();
    }

  private:
    static Props decorate(Props props) {
        props.variant = "light";
        props.icon = "train";
        props.styleSheets = { "res/rml/station.rcss", "res/rml/scrolling_background.rcss" };
        props.background = scrolling_background;
        if (!props.onDismiss) {
            props.onDismiss = [](Modal& modal) { finish(modal, PC_STATION_CANCELLED); };
        }
        return props;
    }
};

void show(std::unique_ptr<StationModal> modal) {
    push_document(std::move(modal));
    if (auto* document = top_document()) {
        document->focus();
    }
}

/* Swaps one window for the next, without a result in between. */
template <typename Open>
void go_to(Modal& modal, Open&& open) {
    if (sActive == &modal) {
        sActive = nullptr;
    }
    modal.pop();
    open();
}

ModalAction action(const char* key, std::function<void(Modal&)> onPressed, std::function<bool()> isDisabled = {}) {
    return { .label = localization::get(key), .onPressed = std::move(onPressed), .isDisabled = std::move(isDisabled) };
}

ModalAction cancel_action(const char* key = "common.cancel") {
    return action(key, [](Modal& modal) { StationModal::finish(modal, PC_STATION_CANCELLED); });
}

Rml::String gate_body() {
    const std::string address = online::local_address();
    Rml::String body = escape(localization::get("online.gate.open"));

    body += "<br/><br/><b>" + escape(localization::format("online.gate.code", online::gate_code())) + "</b><br/><b>" +
            escape(localization::format("online.gate.address",
                                        address.empty() ? localization::get("common.unknown") : Rml::String(address))) +
            "</b><br/><br/>" + escape(localization::format("online.gate.help", static_cast<int>(online::kPort)));
    return body;
}

void show_gate() {
    const bool open = online::phase() == online::Phase::GateOpen || online::phase() == online::Phase::Hosting ||
                      online::open_gate();
    Modal::Props props;

    props.title = localization::get("online.gate.title");
    if (open) {
        props.bodyRml = gate_body();
        props.actions.push_back(action("online.gate.close", [](Modal& modal) {
            online::close();
            StationModal::finish(modal, PC_STATION_CANCELLED);
        }));
    } else {
        props.bodyRml = escape(localization::format(online::error_key(), static_cast<int>(online::kPort)));
    }
    props.actions.push_back(cancel_action("common.ok"));
    show(std::make_unique<StationModal>(std::move(props)));
}

class JoinModal final : public StationModal {
  public:
    JoinModal() : StationModal(make_props()) {
        auto& pane = content_pane();
        auto& address = settings().backend.onlineAddress;

        pane.add_child<StringButton>(StringButton::Props{
            .key = localization::get("online.join.address"),
            .getValue = [&address] { return Rml::String(address.get()); },
            .setValue = [&address](Rml::String value) { address.set(value); },
            .isDisabled = [] { return online::phase() == online::Phase::Joining; },
            .isModified = [] { return false; },
            .maxLength = 128,
            .setOnChange = true,
        });
        pane.add_child<StringButton>(StringButton::Props{
            .key = localization::get("online.join.code"),
            .getValue = [] { return Rml::String(sCode); },
            .setValue = [](Rml::String value) { sCode = value; },
            .isDisabled = [] { return online::phase() == online::Phase::Joining; },
            .isModified = [] { return false; },
            .maxLength = 12,
            .setOnChange = true,
        });
    }

    void update() override {
        const online::Phase phase = online::phase();

        if (phase != mShown) {
            mShown = phase;
            switch (phase) {
                case online::Phase::Joining:
                    set_body_text(localization::get("online.join.connecting"));
                    break;
                case online::Phase::Failed:
                    set_body_text(localization::format(online::error_key(), static_cast<int>(online::kPort)));
                    break;
                case online::Phase::TownReady:
                    save_settings();
                    finish(*this, PC_STATION_RIDE);
                    return;
                default:
                    break;
            }
        }
        StationModal::update();
    }

  private:
    static void leave(Modal& modal) {
        online::close();
        finish(modal, PC_STATION_CANCELLED);
    }

    static Props make_props() {
        Props props;

        props.title = localization::get("online.join.title");
        props.bodyText = localization::get("online.join.prompt");
        props.actions.push_back(action(
            "online.join.go", [](Modal&) { online::join(settings().backend.onlineAddress.get(), sCode); },
            [] {
                return online::phase() == online::Phase::Joining || sCode.empty() ||
                       settings().backend.onlineAddress.get().empty();
            }));
        props.actions.push_back(action("common.cancel", leave));
        props.onDismiss = leave;
        return props;
    }

    inline static std::string sCode;
    online::Phase mShown = online::Phase::Off;
};

void show_station() {
    const online::Phase phase = online::phase();
    const bool hosting = phase == online::Phase::GateOpen || phase == online::Phase::Hosting;
    Modal::Props props;

    props.title = localization::get("town_select.title");
    props.bodyText = localization::get(hosting ? "online.station.prompt_open" : "online.station.prompt");
    props.isVertical = true;
    if (!hosting) {
        props.actions.push_back(action("online.station.friend", [](Modal& modal) {
            go_to(modal, [] {
                online::close();
                show(std::make_unique<JoinModal>());
            });
        }));
    }
    props.actions.push_back(action(hosting ? "online.station.gate_info" : "online.station.gate",
                                   [](Modal& modal) { go_to(modal, show_gate); }));
    props.actions.push_back(action("online.station.train", [](Modal& modal) {
        /* Leaving town closes the gate, and drops a friend's town that was never visited. */
        online::close();
        StationModal::finish(modal, PC_STATION_LOCAL);
    }));
    props.actions.push_back(cancel_action());
    show(std::make_unique<StationModal>(std::move(props)));
}

class ChatModal final : public Modal {
  public:
    ChatModal() : Modal(make_props()) {
        mInput = &content_pane().add_child<StringButton>(StringButton::Props{
            .key = localization::get("online.chat.message"),
            .getValue = [this] { return mText; },
            .setValue = [this](Rml::String value) { mText = std::move(value); mEntered = true; },
            .isModified = [] { return false; },
            .maxLength = 56,
        });
    }

    void update() override {
        if (!mStarted) {
            mStarted = true;
            mInput->start_editing();
        }
        Modal::update();
        /* Enter sends right away. Clicking elsewhere does too, as the text would be lost otherwise. */
        if (mEntered) {
            mEntered = false;
            online::send_chat(mText);
            pop();
        }
    }

  private:
    static Props make_props() {
        const auto dismiss = [](Modal& modal) { modal.pop(); };
        Props props;

        props.title = localization::format("online.chat.title", online::peer_name());
        props.bodyText = localization::get("online.chat.prompt");
        props.actions.push_back(action("common.cancel", dismiss));
        props.onDismiss = dismiss;
        props.variant = "light";
        return props;
    }

    StringButton* mInput = nullptr;
    Rml::String mText;
    bool mStarted = false;
    bool mEntered = false;
};

} // namespace

void online_event(const SDL_Event& event) noexcept {
    if (event.type != SDL_EVENT_KEY_DOWN || event.key.repeat || event.key.scancode != SDL_SCANCODE_T ||
        !pc_online_connected() || !initialized() || any_document_visible() ||
        acgc_editor_state() != GAME_EDITOR_OFF) {
        return;
    }
    push_document(std::make_unique<ChatModal>());
}

} // namespace acgc::ui

extern "C" int pc_station_open(void) {
    using namespace acgc::ui;
    if (sActive != nullptr || !initialized() || pc_card_home_land_id() == 0) {
        return 0;
    }
    show_station();
    return 1;
}

extern "C" int pc_station_poll(void) {
    return acgc::ui::sResult;
}
