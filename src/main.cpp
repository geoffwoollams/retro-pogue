// retro-pogue: older consoles, each in a window of its own, for Pogue to run games with.
#include "common.h"
#include "game.h"
#include "games.h"
#include "graphics.h"
#include "input.h"
#include "settings.h"

#include "pogue_update.h"

#include <csignal>
#include <cstdio>
#include <cstring>

namespace pogue {

static constexpr char USAGE[] =
  "retro-pogue runs games for the NES, SNES, Nintendo 64, Game Boy, Game Boy Color, Game Boy Advance, Mega Drive and Master System.\n"
  "\n"
  "  retro-pogue info PATH                the games at PATH, as JSON\n"
  "  retro-pogue saves PATH               the files its saves are in, as JSON\n"
  "  retro-pogue settings                 what --set takes, as JSON\n"
  "  retro-pogue controllers              the controllers plugged in, as JSON\n"
  "  retro-pogue launch PATH [OPTION...]  runs a game until it is closed\n"
  "      --title NAME         the window's title\n"
  "      --player DEVICE=N    gives a controller's id, or keyboard, to player N; the rest are player 1's\n"
  "      --only-players       the rest are nobody's: this copy ignores them, the keyboard and mouse included\n"
  "      --windowed           starts in a window rather than full screen\n"
  "      --set NAME=VALUE     a setting\n"
  "      --bios PATH          the BIOS of a console you own, for the games that need one\n"
  "  retro-pogue version\n"
  "  retro-pogue update                   gets the newest release and puts it in this one's place\n";

static int Usage()
{
  std::fputs(USAGE, stderr);
  return 2;
}

static int Main(int argc, char** argv)
{
  if (argc < 2) return Usage();
  const std::string command = argv[1];
  Launch launch;
  std::vector<std::string> rest;
  std::string wrong;
  for (int i = 2; i < argc; ++i)
  {
    const std::string arg = argv[i];
    if (arg == "--windowed")
    {
      launch.windowed = true;
      continue;
    }
    if (arg == "--only-players")
    {
      OnlyPlayers();
      continue;
    }
    if (arg.compare(0, 2, "--") != 0)
    {
      rest.push_back(arg);
      continue;
    }
    if (++i == argc) return Usage();
    const std::string value = argv[i];
    if (arg == "--title") launch.title = value;
    else if (arg == "--bios") launch.bios = value;
    else if (arg == "--player")
    {
      if (!AddPlayer(value)) return Fail("bad-player", "--player takes DEVICE=N, with N from 1 to 8, not " + value);
    }
    else if (arg == "--set")
    {
      if (wrong.empty()) wrong = Set(value);
    }
    else return Usage();
  }
  if (command == "version" && rest.empty())
  {
    std::puts(RETRO_POGUE_VERSION);
    return 0;
  }
  if (command == "update" && argc == 2)
  {
    PogueUpdate update{};
    update.name = "retro-pogue";
    update.version = RETRO_POGUE_VERSION;
    return pogue_update(&update);
  }
  if (command == "info" && rest.size() == 1) return PrintGames(rest[0]);
  if (command == "saves" && rest.size() == 1) return PrintSaves(rest[0]);
  if (command == "settings" && rest.empty()) return PrintSettings();
  if (command == "controllers" && rest.empty()) return PrintControllers();
  if (command == "launch" && rest.size() == 1)
  {
    if (!wrong.empty()) return Fail("bad-setting", wrong);
    launch.path = rest[0];
    const int status = Play(launch);
    graphics::Works();
    return status;
  }
  return Usage();
}

} // namespace pogue

int main(int argc, char** argv)
{
  std::signal(SIGPIPE, SIG_IGN);
  return pogue::Main(argc, argv);
}
