#include "settings.h"

#include <algorithm>
#include <cstdlib>
#include <map>

namespace pogue {

namespace {

struct Setting
{
  const char* name;
  const char* fallback;
  std::vector<const char*> values; // empty: a number from `least` to `most`, or any text if those are both 0
  int least, most;
  const char* about;
};

const std::vector<const char*> SWITCH = {"on", "off"};

#if defined(__x86_64__)
constexpr const char* CODE_ROOM = "192";
constexpr int MOST_CODE_ROOM = 512;
#else // no further than its short jumps reach
constexpr const char* CODE_ROOM = "64";
constexpr int MOST_CODE_ROOM = 64;
#endif

const Setting SETTINGS[] = {
  {"screen", "sharp", {"sharp", "smooth", "scanlines", "handheld"}, 0, 0,
   "How the picture is made larger; scanlines look like an old television, handheld like a Game Boy's screen, with its colours for the "
   "Game Boy Advance"},
  {"size", "auto", {"auto", "whole", "fill"}, 0, 0,
   "whole: each of the console's pixels is a whole number of the display's, so that all are alike; fill: as large as fits; auto: whole where "
   "that isn't much smaller"},
  {"game_boy_colors", "color", {"color", "gray", "green"}, 0, 0, "Games for the first Game Boy: in the colours a Game Boy Color gives them, gray or green"},
  {"rumble", "on", SWITCH, 0, 0, "The controller shakes"},
  {"link_cable", "on", SWITCH, 0, 0, "Handheld games that want a link cable find each other on the local network and over a VPN"},
  {"play_together", "menu", {"menu", "on", "off"}, 0, 0,
   "Several computers play the same console game, each with a controller of the one console. menu: once the players choose it in the menu; "
   "on: from the start; off: never, and it isn't in the menu"},
  {"lan_peers", "", {}, 0, 0, "Other computers to look for that aren't found by themselves: addresses or names, with commas between"},
  {"show_fps", "off", SWITCH, 0, 0, "Frames a second in a corner of the picture"},
  {"volume", "last", {}, 0, 100, "0 to 100; without it, as it was last time"},
  {"nintendo_64_cache", CODE_ROOM, {}, 32, MOST_CODE_ROOM,
   "MB of memory for what is compiled of a Nintendo 64 game. With less, more of it is compiled again, and the game can stop for a moment each time"},
  {"graphics_card", "auto", {"auto", "fast", "saving"}, 0, 0, "With two of them: the fast one, or the one that saves power; auto: the one that saves power, which is fast enough"},
};

std::map<std::string, std::string> g_set;

const Setting* Find(const std::string& name)
{
  for (const Setting& setting : SETTINGS)
    if (name == setting.name) return &setting;
  return nullptr;
}

} // namespace

std::string Set(const std::string& text)
{
  const size_t equals = text.find('=');
  if (equals == text.npos) return "--set takes NAME=VALUE, not " + text;
  const std::string name = text.substr(0, equals), value = text.substr(equals + 1);
  const Setting* setting = Find(name);
  if (!setting) return "there is no setting " + name;
  if (!setting->values.empty())
  {
    if (std::none_of(setting->values.begin(), setting->values.end(), [&](const char* v) { return value == v; }))
      return name + " can't be " + value;
  }
  else if (!setting->most)
  {
    if (value.size() > 2000 || std::any_of(value.begin(), value.end(), [](unsigned char c) { return c < ' ' || c > '~'; })) return name + " can't be that";
  }
  else if (value.empty() || value.size() > 3 || value.find_first_not_of("0123456789") != value.npos ||
           std::atoi(value.c_str()) < setting->least || std::atoi(value.c_str()) > setting->most)
    return name + " can't be " + value;
  g_set[name] = value;
  return {};
}

const std::string& Get(const char* name)
{
  const auto it = g_set.find(name);
  if (it == g_set.end()) return g_set[name] = Find(name)->fallback;
  return it->second;
}

bool On(const char* name) { return Get(name) == "on"; }

int PrintSettings()
{
  Json json;
  json.Open('[');
  for (const Setting& setting : SETTINGS)
  {
    json.Open('{').Key("name").Text(setting.name).Key("default").Text(setting.fallback);
    if (setting.values.empty() && !setting.most) json.Key("text").Bool(true);
    else if (setting.values.empty()) json.Key("least").Number(setting.least).Key("most").Number(setting.most);
    else
    {
      json.Key("values").Open('[');
      for (const char* value : setting.values) json.Text(value);
      json.Close(']');
    }
    json.Key("about").Text(setting.about).Close('}');
  }
  // Not for --set: a program that lists it takes this option of launch
  json.Open('{').Key("name").Text("--only-players").Key("default").Text("off").Key("option").Bool(true);
  json.Key("about").Text("Devices that --player doesn't name are ignored, the keyboard and mouse included").Close('}');
  json.Close(']').Print();
  return 0;
}

} // namespace pogue
