// What this program adds to the menu, in every language the menu has.
#pragma once

#include <string>

namespace pogue::texts {

enum Text { PLAY_TOGETHER, LOOKING, CONNECTED, COUNT };

// The menu's language, or empty: the desktop's
void Choose(const std::string& language);
const char* Say(Text text);

} // namespace pogue::texts
