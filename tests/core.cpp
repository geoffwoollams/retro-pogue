// Tests a console without a window: runs a game with given input, writes pictures, and looks whether a saved state puts all back.
// usage: core-test [--players N] [--code-room MB] [--other GAME]... [--save FILE] [--state-every N] GAME [COMMAND...]
//   run N               frames
//   hold/release P NAME a button of player P
//   press P NAME        six frames, and six without it
//   shot FILE           a PPM, of all consoles beside each other
//   twin                from here on a second copy runs along, both from the same state, and must stay the same to the last byte. With
//                       --state-every it saves and loads its state all the time, and must stay the same to the player
//   hash                prints one of the state and the picture
//   heads N SEED        so many copies of the game with a damaged header; none may end it
//   write FILE          what the battery keeps (of the first console)
#include "../src/games.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <random>
#include <sys/wait.h>
#include <unistd.h>

using namespace pogue;

namespace {

const std::map<std::string, int> BUTTONS = {
  {"south", SDL_GAMEPAD_BUTTON_SOUTH}, {"east", SDL_GAMEPAD_BUTTON_EAST}, {"west", SDL_GAMEPAD_BUTTON_WEST}, {"north", SDL_GAMEPAD_BUTTON_NORTH},
  {"back", SDL_GAMEPAD_BUTTON_BACK}, {"start", SDL_GAMEPAD_BUTTON_START}, {"l1", SDL_GAMEPAD_BUTTON_LEFT_SHOULDER},
  {"r1", SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER}, {"up", SDL_GAMEPAD_BUTTON_DPAD_UP}, {"down", SDL_GAMEPAD_BUTTON_DPAD_DOWN},
  {"left", SDL_GAMEPAD_BUTTON_DPAD_LEFT}, {"right", SDL_GAMEPAD_BUTTON_DPAD_RIGHT}, {"l2", 30}, {"r2", 31}};

uint64_t Hash(const std::vector<uint8_t>& data, uint64_t hash = 1469598103934665603u)
{
  for (const uint8_t byte : data) hash = (hash ^ byte) * 1099511628211u;
  return hash;
}

int Die(const std::string& why)
{
  std::fprintf(stderr, "core-test: %s\n", why.c_str());
  return 1;
}

struct Set // a console, or several copies of a cable's, one for each player
{
  std::vector<std::unique_ptr<Core>> cores;
  void Run(const Pads& pads)
  {
    std::vector<int16_t> sound;
    for (size_t i = 0; i < cores.size(); ++i)
    {
      Pads own = pads;
      if (apart) own.port[0] = pads.port[i];
      cores[i]->RunFrame(own), cores[i]->TakeSound(&sound), samples += sound.size() / 2;
      for (size_t n = 0; n < sound.size(); ++n) loudest[n % 2] = std::max(loudest[n % 2], std::abs(int(sound[n])));
    }
  }
  bool apart = false;
  size_t samples = 0;
  int loudest[2] = {}; // left and right
};

bool Shot(const Set& set, const char* path)
{
  int width = 0, height = 0;
  for (const auto& core : set.cores) width += core->Shown().width, height = std::max(height, core->Shown().height);
  std::vector<uint8_t> all(size_t(width * height) * 3);
  int left = 0;
  for (const auto& core : set.cores)
  {
    const Picture p = core->Shown();
    for (int y = 0; y < p.height; ++y)
      for (int x = 0; x < p.width; ++x)
        for (int c = 0; c < 3; ++c) all[size_t(y * width + left + x) * 3 + size_t(c)] = uint8_t(p.pixels[y * p.stride + x] >> (16 - 8 * c));
    left += p.width;
  }
  FILE* file = std::fopen(path, "wb");
  if (!file) return false;
  std::fprintf(file, "P6\n%d %d\n255\n", width, height);
  std::fwrite(all.data(), 1, all.size(), file);
  return !std::fclose(file);
}

} // namespace

int main(int argc, char** argv)
{
  int players = 1, every = 0, apart = 0, at = 1, code_room = CoreSetup().code_room;
  std::vector<std::string> paths(1);
  std::vector<std::vector<uint8_t>> saves;
  for (; at + 1 < argc && !std::strncmp(argv[at], "--", 2); at += 2)
  {
    const std::string option = argv[at], value = argv[at + 1];
    if (option == "--players") players = std::atoi(value.c_str());
    else if (option == "--code-room") code_room = std::atoi(value.c_str());
    else if (option == "--other") paths.push_back(value);
    else if (option == "--save") saves.push_back(ReadFile(value, 1 << 20).value_or(std::vector<uint8_t>()));
    else if (option == "--apart") apart = std::atoi(value.c_str());
    else if (option == "--state-every") every = std::atoi(value.c_str());
    else return Die("no option " + option);
  }
  if (at >= argc) return Die("no game");
  paths[0] = argv[at++];
  std::vector<CoreSetup> setups;
  for (int i = 0; i < players; ++i)
  {
    Problem problem;
    Game game = ReadGame(paths[size_t(i) % paths.size()], &problem);
    if (game.system == System::None) return Die(problem.code + ": " + problem.message);
    if (!i) std::printf("%s, %s, %s, %s\n", game.id.c_str(), game.name.c_str(), SystemName(game.system), game.region.c_str());
    CoreSetup setup;
    setup.system = game.system, setup.game = AsContents(std::move(game.contents)), setup.region = game.region, setup.look = "color", setup.time = 1'700'000'000;
    setup.code_room = code_room;
    if (size_t(i) < saves.size()) setup.battery = saves[size_t(i)];
    setups.push_back(setup);
  }
  bool joined = !apart;
  const auto make = [&](Set* set) {
    std::string why;
    for (int i = 0; i < players; ++i)
    {
      std::unique_ptr<Core> core;
      if (players > 1 && joined && MostOnCable(setups[0].system)) core = MakeCable(setups, i, &why);
      else core = MakeCore(setups[size_t(i)], &why);
      if (!core) return Log("%s", why.c_str()), false;
      set->cores.push_back(std::move(core));
      if (joined && !MostOnCable(setups[0].system)) break;
    }
    return true;
  };
  Set one, two;
  if (!make(&one)) return 1;
  one.apart = apart;
  Pads pads;
  int frame = 0;
  std::vector<uint8_t> a, b;
  // Some cores are there once, and copies of them wake and sleep in turns: each does a stretch of frames before the next
  const bool turns = setups[0].system == System::MegaDrive || setups[0].system == System::Nintendo64;
  const auto stretch = [&](int count) {
    std::vector<std::vector<uint8_t>> seen[2];
    for (Set* set : {&one, &two})
    {
      auto& mine = seen[set == &two];
      for (int i = 0; i < count; ++i)
      {
        set->Run(pads);
        const Picture p = set->cores[0]->Shown();
        const auto* pixels = reinterpret_cast<const uint8_t*>(p.pixels);
        mine.emplace_back(pixels, pixels + size_t(p.stride) * size_t(p.height) * 4);
        if (every && set == &two && (frame + i) % every == 0)
        {
          set->cores[0]->SaveState(&a);
          if (!set->cores[0]->LoadState(a)) return Log("a state can't be loaded at frame %d", frame + i), false;
        }
      }
    }
    for (int i = 0; i < count; ++i)
    {
      const auto &p = seen[0][size_t(i)], &q = seen[1][size_t(i)];
      if (p == q) continue;
      size_t where = 0;
      while (where < std::min(p.size(), q.size()) && p[where] == q[where]) ++where;
      const Picture shown = one.cores[0]->Shown();
      return Log("the pictures differ at frame %d, first at %d in line %d", frame + i, int(where / 4) % shown.stride, int(where / 4) / shown.stride), false;
    }
    frame += count;
    if (every) return true;
    one.cores[0]->SaveState(&a), two.cores[0]->SaveState(&b);
    if (a != b)
    {
      size_t where = 0, many = 0;
      for (size_t i = std::min(a.size(), b.size()); i-- > 0;)
        if (a[i] != b[i]) where = i, ++many;
      return Log("the copies differ at frame %d, first at byte %d of %d, in %d of them", frame, int(where), int(a.size()), int(many)), false;
    }
    return one.cores[0]->Battery() == two.cores[0]->Battery() || (Log("the batteries differ at frame %d", frame), false);
  };
  const auto run = [&](int count) {
    if (turns && !two.cores.empty())
    {
      for (; count > 0; count -= 60)
        if (!stretch(std::min(count, 60))) return false;
      return true;
    }
    for (; count > 0; --count, ++frame)
    {
      one.Run(pads);
      if (two.cores.empty()) continue;
      two.Run(pads);
      if (every && frame % every == 0)
        for (const auto& core : two.cores)
        {
          core->SaveState(&a);
          if (!core->LoadState(a)) return Log("a state can't be loaded at frame %d", frame), false;
        }
      for (size_t i = 0; i < one.cores.size(); ++i)
      {
        const Picture p = one.cores[i]->Shown(), q = two.cores[i]->Shown();
        for (int y = 0; y < p.height; ++y)
          if (p.width != q.width || p.height != q.height || std::memcmp(p.pixels + y * p.stride, q.pixels + y * q.stride, size_t(p.width) * 4))
            return Log("the pictures differ at frame %d, console %d, line %d", frame, int(i), y), false;
        if (one.cores[i]->Battery() != two.cores[i]->Battery()) return Log("the batteries differ at frame %d", frame), false;
        if (every) continue;
        one.cores[i]->SaveState(&a), two.cores[i]->SaveState(&b);
        if (a == b) continue;
        size_t where = 0;
        while (where < std::min(a.size(), b.size()) && a[where] == b[where]) ++where;
        return Log("the copies differ at frame %d, console %d, byte %d of %d and %d", frame, int(i), int(where), int(a.size()), int(b.size())), false;
      }
    }
    return true;
  };
  for (; at < argc; ++at)
  {
    const std::string what = argv[at];
    const auto next = [&] { return ++at < argc ? std::string(argv[at]) : std::string("0"); };
    if (what == "run")
    {
      if (!run(std::atoi(next().c_str()))) return 1;
    }
    else if (what == "hold" || what == "release" || what == "press")
    {
      auto& port = pads.port[std::clamp(std::atoi(next().c_str()), 1, int(Pads::PORTS)) - 1];
      const std::string name = next();
      if (!BUTTONS.count(name)) return Die("no button " + name);
      const uint32_t bit = 1u << BUTTONS.at(name);
      if (what == "release") port.buttons &= ~bit;
      else port.buttons |= bit;
      if (what != "press") continue;
      if (!run(6)) return 1;
      port.buttons &= ~bit;
      if (!run(6)) return 1;
    }
    else if (what == "shot")
    {
      if (!Shot(one, next().c_str())) return Die("no picture written");
    }
    else if (what == "join")
    {
      // As consoles that were alone come to one cable
      std::vector<std::vector<uint8_t>> states;
      states.resize(size_t(players));
      for (int i = 0; i < players; ++i) one.cores[size_t(i)]->SaveState(&states[size_t(i)]);
      Set set;
      joined = true;
      if (!make(&set)) return 1;
      auto& first = static_cast<Cable&>(*set.cores[0]);
      for (int i = 0; i < players; ++i)
        if (!first.LoadOne(i, states[size_t(i)])) return Die("a console can't be joined");
      first.SaveState(&a);
      for (const auto& core : set.cores)
        if (!core->LoadState(a)) return Die("the joined consoles can't be loaded");
      one = std::move(set);
    }
    else if (what == "twin")
    {
      Set fresh;
      if (!make(&two) || !make(&fresh)) return 1;
      for (size_t i = 0; i < one.cores.size(); ++i)
      {
        one.cores[i]->SaveState(&a);
        if (!two.cores[i]->LoadState(a) || !fresh.cores[i]->LoadState(a)) return Die("a state can't be loaded");
        // To the last byte only copies that began the same way can be
        if (!every) one.cores[i].swap(fresh.cores[i]);
      }
    }
    else if (what == "hash")
    {
      for (const auto& core : one.cores)
      {
        core->SaveState(&a);
        const Picture p = core->Shown();
        std::vector<uint8_t> picture;
        for (int y = 0; y < p.height; ++y)
          picture.insert(picture.end(), reinterpret_cast<const uint8_t*>(p.pixels + y * p.stride), reinterpret_cast<const uint8_t*>(p.pixels + y * p.stride + p.width));
        std::printf("frame %d state %016llx picture %016llx battery %d sound %d wants %d loudest %d %d\n", frame, static_cast<unsigned long long>(Hash(a)),
                    static_cast<unsigned long long>(Hash(picture)), int(core->Battery().size()), int(one.samples), core->WantsCable(), one.loudest[0], one.loudest[1]);
      }
    }
    else if (what == "keep") // the state, for a later run to go on from
    {
      one.cores[0]->SaveState(&a);
      FILE* file = std::fopen(next().c_str(), "wb");
      if (!file || std::fwrite(a.data(), 1, a.size(), file) != a.size() || std::fclose(file)) return Die("not written");
    }
    else if (what == "from")
    {
      const auto state = ReadFile(next(), 64 << 20);
      for (const auto& core : one.cores)
        if (!state || !core->LoadState(*state)) return Die("the state can't be loaded");
    }
    else if (what == "damage") // so many states with a few wrong bytes each, as a stranger could send them, from this seed on; none may end it
    {
      const int count = std::atoi(next().c_str());
      const unsigned seed = unsigned(std::atoi(next().c_str()));
      one.cores[0]->SaveState(&a);
      int loaded = 0, ended = 0;
      for (int i = 0; i < count; ++i)
      {
        // One that draws with a graphics card can't be doubled: there the first that ends it is the last
        const bool alone = setups[0].system == System::Nintendo64;
        if (alone) std::printf("seed %u\n", seed + unsigned(i));
        std::fflush(stdout);
        const pid_t child = alone ? 0 : fork();
        if (!child)
        {
          alarm(20);
          std::mt19937 random(seed + unsigned(i));
          std::vector<uint8_t> bad = a;
          for (int n = 1 << random() % 7; n > 0; --n)
          {
            // most of it is memory: what is around it is hit more often than its share
            const size_t near = random() % std::min<size_t>(bad.size(), 32768), kind = random() % 4;
            bad[kind == 0 ? near : kind == 1 ? bad.size() - 1 - near : random() % bad.size()] = random() % 3 ? uint8_t(random()) : 0xFF;
          }
          if (random() % 8 == 0) bad.resize(random() % bad.size());
          const bool taken = one.cores[0]->LoadState(bad);
          for (int n = 0; n < 5 && taken; ++n) one.cores[0]->RunFrame(Pads{});
          if (!alone) _exit(taken ? 0 : 1);
          loaded += taken;
          continue;
        }
        int status = 0;
        waitpid(child, &status, 0);
        loaded += WIFEXITED(status) && !WEXITSTATUS(status);
        if (WIFSIGNALED(status)) ++ended, std::printf("seed %u: signal %d\n", seed + unsigned(i), WTERMSIG(status));
      }
      std::printf("damaged states: %d of %d were taken, %d ended it\n", loaded, count, ended);
    }
    else if (what == "heads")
    {
      const std::map<System, std::pair<size_t, size_t>> where = {{System::Nes, {4, 16}}, {System::Snes, {0x7FB0, 0x7FE0}}, {System::GameBoy, {0x134, 0x150}},
        {System::GameBoyColor, {0x134, 0x150}}, {System::GameBoyAdvance, {0xA0, 0xC0}}, {System::MegaDrive, {0x100, 0x200}}, {System::MasterSystem, {0x7FF0, 0x8000}}};
      const int count = std::atoi(next().c_str());
      const unsigned seed = unsigned(std::atoi(next().c_str()));
      if (!where.count(setups[0].system)) return Die("not for this console");
      const auto [first, last] = where.at(setups[0].system);
      int started = 0, ended = 0;
      for (int i = 0; i < count; ++i)
      {
        std::fflush(stdout);
        const pid_t child = fork();
        if (!child)
        {
          alarm(20);
          std::mt19937 random(seed + unsigned(i));
          std::vector<uint8_t> bad = *setups[0].game;
          for (int n = 1 << random() % 5; n > 0; --n) bad[first + random() % (last - first)] = random() % 3 ? uint8_t(random()) : 0xFF;
          // Every kind of cartridge, with sizes that are right for each
          if (setups[0].system == System::Nes && random() % 2) bad[4] = 2, bad[5] = 1, bad[7] = uint8_t((bad[7] & 0xF0) | 8), bad[8] &= 0xF3, bad[9] = 0;
          if (random() % 4 == 0) bad.resize(1024 + random() % (bad.size() - 1024));
          // As a file first, whether or not it is still taken for a game
          const std::string file = (fs::temp_directory_path() / ("heads-" + std::to_string(getpid()) + fs::path(paths[0]).extension().string())).string();
          Problem problem;
          if (WriteFile(file, bad.data(), bad.size())) ReadGame(file, &problem);
          std::remove(file.c_str());
          CoreSetup setup = setups[0];
          setup.game = AsContents(std::move(bad));
          std::string why;
          one.cores.clear();
          const auto core = MakeCore(setup, &why);
          for (int n = 0; n < 5 && core; ++n) core->RunFrame(Pads{});
          std::vector<uint8_t> state;
          if (core) core->SaveState(&state), core->Battery();
          _exit(core ? 0 : 1);
        }
        int status = 0;
        waitpid(child, &status, 0);
        started += WIFEXITED(status) && !WEXITSTATUS(status);
        if (WIFSIGNALED(status) || WEXITSTATUS(status) > 1) ++ended, std::printf("seed %u: status %d\n", seed + unsigned(i), status);
      }
      std::printf("damaged headers: %d of %d started, %d ended it\n", started, count, ended);
    }
    else if (what == "write")
    {
      const auto battery = one.cores[0]->Battery();
      FILE* file = std::fopen(next().c_str(), "wb");
      if (!file || std::fwrite(battery.data(), 1, battery.size(), file) != battery.size() || std::fclose(file)) return Die("not written");
    }
    else return Die("no command " + what);
  }
  std::printf("%d frames, %.2f a second, sound %d\n", frame, one.cores[0]->Rate(), one.cores[0]->SoundRate());
  return 0;
}
