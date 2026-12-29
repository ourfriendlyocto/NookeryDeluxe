#include <borealis/ui/modal.hpp>
#include "acgc/ui/localization.hpp"
#include "acgc/ui/scrolling_background.hpp"
#include "acgc/ui/ui.hpp"

#include "pc_statue_ask.h"

#include <memory>
#include <utility>

namespace acgc::ui {
using namespace borealis::ui;

namespace {

int sAnswer = PC_STATUE_NONE;

void answer(Modal& modal, int value) {
    sAnswer = value;
    modal.pop();
}

ModalAction action(const char* key, int value) {
    return { .label = localization::get(key), .onPressed = [value](Modal& modal) { answer(modal, value); } };
}

} // namespace
} // namespace acgc::ui

extern "C" void pc_statue_open(void) {
    using namespace acgc::ui;

    if (!initialized()) {
        sAnswer = PC_STATUE_YES;
        return;
    }

    Modal::Props props;
    props.title = localization::get("statue.title");
    props.bodyText = localization::get("statue.prompt");
    props.actions.push_back(action("statue.yes", PC_STATUE_YES));
    props.actions.push_back(action("statue.later", PC_STATUE_LATER));
    props.actions.push_back(action("statue.never", PC_STATUE_NEVER));
    props.onDismiss = [](Modal& modal) { answer(modal, PC_STATUE_LATER); };
    props.variant = "light";
    props.styleSheets = { "res/rml/scrolling_background.rcss" };
    props.background = scrolling_background;

    sAnswer = PC_STATUE_PENDING;
    push_document(std::make_unique<Modal>(std::move(props)));
    if (auto* document = top_document()) {
        document->focus();
    }
}

extern "C" int pc_statue_answer(void) {
    return acgc::ui::sAnswer;
}

extern "C" void pc_statue_reset(void) {
    acgc::ui::sAnswer = PC_STATUE_NONE;
}
