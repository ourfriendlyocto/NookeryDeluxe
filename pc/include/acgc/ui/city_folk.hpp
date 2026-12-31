#pragma once

#include <string>

namespace borealis::ui {
class Document;
}

namespace acgc::ui {

/*
 * The start screen's way to the museum's upper and lower floor: the player picks their disc image of City Folk, and
 * what the game needs of it is made in the background (pc_cf_convert.hpp).
 */

/* What to do with a press of the button */
void open_city_folk(borealis::ui::Document& host, const std::string& gameDisc);
/* Every frame while the start screen is on top. Shows how it went, once it is done. */
void update_city_folk(borealis::ui::Document& host);
std::string city_folk_button_text();
bool city_folk_is_busy() noexcept;

} // namespace acgc::ui
