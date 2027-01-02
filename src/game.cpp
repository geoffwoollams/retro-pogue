#include "game.h"

#include "audio.h"
#include "battery.h"
#include "games.h"
#include "graphics.h"
#include "input.h"
#include "link.h"
#include "script.h"
#include "settings.h"
#include "states.h"
#include "texts.h"
#include "video.h"
#include "watch.h"

#include <pogue_overlay_gl.h>
#include <pogue_overlay_sdl3.h>

#include <dlfcn.h>
#include <execinfo.h>
#include <ucontext.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cmath>
#include <csignal>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <map>
#include <memory>

namespace pogue {

namespace {

constexpr uint64_t SECOND = 1'000'000'000;
constexpr int TOGETHER = 1;           // the menu's item
constexpr uint64_t MOUSE_IDLE = 3000; // milliseconds
constexpr uint64_t PAUSED_FRAME = 8'000'000; // nanoseconds: the least between two pictures of the menu
constexpr uint64_t PRECISELY = 2'000'000; // nanoseconds: the end of a wait that has to be right

std::string s_hang; // for tests: where the main thread gets stuck, as by a mistake in the core or a driver
int s_hang_seconds; // 0: for ever

struct Runner
{
  PogueOverlay* overlay = nullptr;
  PogueOverlaySDL3* helper = nullptr;
  PogueOverlayGL* gl = nullptr;
  std::string name; // for screenshots
  Game game;
  std::unique_ptr<Core> core;
  bool running = true, paused = false;
  bool wants_pause = false; // the menu does
  bool menu = true; // there is one
  bool fast = false; // as fast as it goes, without sound: for tests
  uint64_t mouse_at = 0;
  bool mouse_hidden = false;

  // How the game keeps to the console's own speed
  uint64_t due = 0;
  bool vsync = false, vsync_failed = false;
  uint64_t measured_at = 0;
  int measured = 0;
  double fps = 0;
  bool longest_reset = true;
  uint64_t longest = 0;
  int off = 0; // seconds in a row that weren't at the display's rate
};
Runner r;

// For a crash's lines in log.txt. Only what a signal handler may do: no printf
char* Put(char* at, const char* text, size_t most = 60)
{
  while (*text && most--) *at++ = *text++;
  return at;
}

char* PutNumber(char* at, uint64_t number, unsigned base = 16)
{
  if (base == 16) at = Put(at, "0x");
  char digits[24];
  int count = 0;
  do digits[count++] = "0123456789abcdef"[number % base]; while (number /= base);
  while (count) *at++ = digits[--count];
  return at;
}

// The signal, where it happened, and each caller's file and place in it, to be looked up in the program as it was built
void WriteCrash(int number, const siginfo_t* info, const void* context)
{
  const char* const name = number == SIGSEGV ? " SIGSEGV" : number == SIGBUS ? " SIGBUS" : number == SIGILL ? " SIGILL"
                           : number == SIGFPE ? " SIGFPE" : " SIGABRT";
  const mcontext_t& registers = static_cast<const ucontext_t*>(context)->uc_mcontext;
#ifdef __aarch64__
  const uint64_t counter = registers.pc;
#else
  const uint64_t counter = registers.gregs[REG_RIP];
#endif
  char line[200];
  char* end = Put(PutNumber(Put(line, "error crashed: signal "), number, 10), name);
  end = PutNumber(Put(end, " at "), counter);
  // (a signal that was sent, as by abort, has no address)
  if (info->si_code > 0) end = PutNumber(Put(end, ", for the address "), reinterpret_cast<uintptr_t>(info->si_addr));
  *end++ = '\n';
  [[maybe_unused]] ssize_t wrote = write(LogFile(), line, size_t(end - line));
  void* callers[40];
  const int count = backtrace(callers, 40);
  for (int i = 0; i < count; ++i)
  {
    Dl_info where{};
    const bool known = dladdr(callers[i], &where) && where.dli_fname;
    const char* file = known ? where.dli_fname : "?";
    for (const char* c = file; *c; ++c)
      if (*c == '/') file = c + 1;
    end = Put(Put(line, "  "), file);
    *end++ = '+';
    end = PutNumber(end, reinterpret_cast<uintptr_t>(callers[i]) - (known ? reinterpret_cast<uintptr_t>(where.dli_fbase) : 0));
    *end++ = ' ';
    end = Put(end, known && where.dli_sname ? where.dli_sname : "", 90);
    *end++ = '\n';
    wrote = write(LogFile(), line, size_t(end - line));
  }
}

void Crashed(int number, siginfo_t* info, void* context)
{
  // A crash while the lines about one are written ends the program at once
  static thread_local volatile std::sig_atomic_t writing;
  if (writing)
  {
    std::signal(number, SIG_DFL);
    raise(number);
    return;
  }
  if (!watch::Ending()) graphics::TryAnother("its driver crashed");
  battery::Ending();
  battery::WriteInCrash();
  static const char log[] = "error crashed: the game's program stopped by mistake\n";
  static const char json[] = "{\"error\": {\"code\": \"crashed\", \"message\": \"the emulator stopped by mistake\"}}\n";
  [[maybe_unused]] ssize_t wrote = write(LogFile(), log, sizeof log - 1);
  wrote = write(STDOUT_FILENO, json, sizeof json - 1);
  static std::atomic<bool> written;
  if (!written.exchange(true))
  {
    writing = 1;
    // Finding the callers takes the loader's lock: should the crash have left that held, the program still ends
    std::signal(SIGALRM, SIG_DFL);
    alarm(5);
    WriteCrash(number, info, context);
  }
  std::signal(number, SIG_DFL);
  raise(number);
}

void HandleSignals()
{
  struct sigaction end{};
  end.sa_handler = [](int) { watch::End(); };
  for (const int number : {SIGTERM, SIGINT, SIGHUP}) sigaction(number, &end, nullptr);
  struct sigaction late{};
  late.sa_handler = [](int) { if (!watch::Ending()) graphics::TryAnother("its driver doesn't answer"); };
  sigaction(SIGALRM, &late, nullptr);
  // The unwinder is loaded at its first use: that is now, not in the handler
  void* first[1];
  backtrace(first, 1);
  static uint8_t stack[1 << 16];
  const stack_t alternate{stack, 0, sizeof stack};
  sigaltstack(&alternate, nullptr);
  // The core puts one of its own before that for SIGSEGV, and passes on what isn't its
  struct sigaction crash{};
  crash.sa_sigaction = Crashed;
  crash.sa_flags = SA_ONSTACK | SA_NODEFER | SA_SIGINFO;
  for (const int number : {SIGSEGV, SIGBUS, SIGABRT, SIGFPE, SIGILL}) sigaction(number, &crash, nullptr);
}

std::string FullPath(const std::string& path)
{
  std::error_code error;
  return fs::absolute(path, error).lexically_normal().string();
}

bool ChooseGame(const std::string& path, Problem* problem)
{
  std::error_code error;
  fs::path one = path;
  if (fs::is_directory(one, error))
  {
    const std::vector<Game> games = FindGames(one, problem);
    if (games.empty()) return false;
    if (games.size() > 1)
    {
      *problem = {"several-games", "there are several games in " + FullPath(path) + ": info gives the path of each"};
      return false;
    }
    one = games[0].path;
  }
  r.game = ReadGame(FullPath(one.string()), problem);
  return r.game.system != System::None;
}

int StoredVolume()
{
  const std::string& chosen = Get("volume");
  if (chosen != "last") return std::atoi(chosen.c_str());
  const auto text = ReadFile(DataFolder() / "volume", 8);
  return text && !text->empty() ? std::clamp(std::atoi(std::string(text->begin(), text->end()).c_str()), 0, 100) : 100;
}

void SetVolume(int percent)
{
  audio::SetVolume(percent);
  if (Get("volume") != "last") return;
  const std::string text = std::to_string(percent);
  WriteFile(DataFolder() / "volume", text.data(), text.size());
}

// What the console's own clock shows is what the player's does
void SetClock()
{
  const std::time_t now = std::time(nullptr);
  std::tm local{};
  localtime_r(&now, &local);
  r.core->SetTime(int64_t(now), int(local.tm_gmtoff));
}

// Others have left, and the console is the player's own again
void Alone()
{
  r.due = 0;
  SetClock();
}

void ShowSlot(int slot) { pogue_overlay_set_slot(r.overlay, slot, states::Time(slot)); }

bool SaveState(int slot)
{
  const uint64_t start = SDL_GetTicks();
  const bool worked = states::Save(*r.core, slot);
  r.measured_at = 0, r.off = 0; // the second in which this held the game up says nothing about the display's rhythm
  Log("state %d: %s in %d ms", slot + 1, worked ? "saved" : "error not saved", int(SDL_GetTicks() - start));
  ShowSlot(slot);
  return worked;
}

bool LoadState(int slot)
{
  if (link::Linked())
  {
    Log("state %d: not loaded while others play along", slot + 1);
    return false;
  }
  const uint64_t start = SDL_GetTicks();
  const bool worked = states::Load(*r.core, slot);
  Log("state %d: %s in %d ms", slot + 1, worked ? "loaded" : "error not loaded", int(SDL_GetTicks() - start));
  r.measured_at = 0, r.off = 0; // the second in which this held the game up says nothing about the display's rhythm
  if (worked) SetClock();
  return worked;
}

video::Rect PictureArea()
{
  video::Rect area{};
  pogue_overlay_picture_rect(r.overlay, &area.x, &area.y, &area.width, &area.height);
  return area;
}

bool Screenshot()
{
  const char* folder = SDL_GetUserFolder(SDL_FOLDER_SCREENSHOTS);
  if (!folder) folder = SDL_GetUserFolder(SDL_FOLDER_PICTURES);
  const fs::path in = folder ? fs::path(folder) : DataFolder() / "screenshots";
  std::error_code error;
  fs::create_directories(in, error);
  char time[32];
  const std::time_t now = std::time(nullptr);
  std::strftime(time, sizeof time, " %Y-%m-%d %H-%M-%S", std::localtime(&now));
  std::string name = r.name.substr(0, 200);
  while (!ValidUtf8(name)) name.pop_back();
  for (char& c : name)
    if (c == '/' || uint8_t(c) < ' ') c = '_';
  if (name.empty() || name[0] == '.') name = SystemName(r.game.system) + name;
  fs::path path = in / (name + time + ".png");
  for (int i = 2; fs::exists(path, error); ++i) path = in / (name + time + " " + std::to_string(i) + ".png");
  return video::SaveScreenshot(PictureArea(), path);
}

// Whether this console is for all who play the same game on other computers, and whether there is anyone
void ShowTogether()
{
  static int shown = -1;
  const int now = !link::CanShare() ? -1 : !link::Sharing() ? 0 : link::Linked() ? 2 : 1;
  if (now == shown) return;
  shown = now;
  char off[64] = "";
  pogue_overlay_text(r.overlay, "Off", 0, off, sizeof off);
  PogueOverlayItem item{};
  item.id = TOGETHER;
  item.text = texts::Say(texts::PLAY_TOGETHER);
  item.detail = now == 0 ? off : texts::Say(now == 1 ? texts::LOOKING : texts::CONNECTED);
  item.chosen = -1;
  pogue_overlay_set_item(r.overlay, &item);
}

void DoActions()
{
  PogueOverlayAction action;
  while (pogue_overlay_sdl3_next_action(r.helper, &action))
  {
    switch (action.type)
    {
      case POGUE_OVERLAY_MENU_OPENED:
        input::LetGo();
        battery::Flush(*r.core);
        break;
      case POGUE_OVERLAY_MENU_CLOSED: input::TakeUp(); break;
      case POGUE_OVERLAY_SET_PAUSED:
        r.wants_pause = action.a;
        break;
      case POGUE_OVERLAY_SAVE_STATE: pogue_overlay_state_result(r.overlay, SaveState(action.a)); break;
      case POGUE_OVERLAY_LOAD_STATE: pogue_overlay_state_result(r.overlay, LoadState(action.a)); break;
      case POGUE_OVERLAY_SET_VOLUME: SetVolume(action.a); break;
      case POGUE_OVERLAY_SCREENSHOT: pogue_overlay_screenshot_result(r.overlay, Screenshot()); break;
      case POGUE_OVERLAY_HOST_ITEM:
        if (action.a == TOGETHER) link::Share(!link::Sharing());
        break;
      case POGUE_OVERLAY_QUIT: r.running = false; break;
      default: break;
    }
  }
}

void DoEvent(const SDL_Event& event)
{
  // Controllers come and go whether or not the menu is open
  if (event.type == SDL_EVENT_GAMEPAD_ADDED || event.type == SDL_EVENT_GAMEPAD_REMOVED) input::Event(event);
  if (!input::Ours(event)) return;
  if (event.type == SDL_EVENT_MOUSE_MOTION)
  {
    r.mouse_at = SDL_GetTicks();
    if (r.mouse_hidden) SDL_ShowCursor(), r.mouse_hidden = false;
  }
  // Another display can have another rate
  if (event.type == SDL_EVENT_WINDOW_DISPLAY_CHANGED || event.type == SDL_EVENT_WINDOW_FOCUS_GAINED ||
      event.type == SDL_EVENT_WINDOW_ENTER_FULLSCREEN || event.type == SDL_EVENT_WINDOW_LEAVE_FULLSCREEN)
    r.vsync_failed = false, r.due = 0, r.measured_at = 0;
  if (event.type == SDL_EVENT_KEY_DOWN && (event.key.scancode == SDL_SCANCODE_F11 ||
                                           (event.key.scancode == SDL_SCANCODE_RETURN && event.key.mod & SDL_KMOD_ALT)))
  {
    if (!event.key.repeat && !video::Inside()) SDL_SetWindowFullscreen(video::Window(), !(SDL_GetWindowFlags(video::Window()) & SDL_WINDOW_FULLSCREEN));
    return;
  }
  if (pogue_overlay_sdl3_event(r.helper, &event)) return;
  if (event.type == SDL_EVENT_QUIT || event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) r.running = false;
  if (event.type != SDL_EVENT_GAMEPAD_ADDED && event.type != SDL_EVENT_GAMEPAD_REMOVED) input::Event(event);
}

void Draw()
{
  int width, height;
  SDL_GetWindowSizeInPixels(video::Window(), &width, &height);
  const video::Rect area = PictureArea();
  video::Draw(area);
  if (On("show_fps")) video::DrawNumber(area, int(std::lround(r.fps)));
  pogue_overlay_gl_draw(r.gl, r.overlay, width, height);
}

// The display's own rhythm is the smoothest, where it is the console's too
void ChooseVsync()
{
  static const bool x11 = std::string_view(SDL_GetCurrentVideoDriver()) == "x11";
  const double display = video::DisplayRate(), times = std::round(display / r.core->Rate());
  const bool same = times >= 1 && std::abs(display / times / r.core->Rate() - 1) < 0.007;
  r.vsync = same && !r.vsync_failed && !r.fast && !link::Linked();
  // Else the clock decides. X11 without a compositor would show parts of two pictures, and there a hidden window doesn't
  // wait, as it can on Wayland, which never shows parts
  video::SetVsync(r.vsync ? int(times) : x11 && !r.fast);
  Log("pace: %.3f frames a second, the display %.3f, %s", r.core->Rate(), display, r.vsync ? "with the display" : "by the clock");
}

void Pace()
{
  const uint64_t period = uint64_t(double(SECOND) / r.core->Rate()), now = SDL_GetTicksNS();
  if (!r.due)
  {
    ChooseVsync();
    r.due = now;
  }
  r.due += period + uint64_t(double(period) * link::Stretch());
  if (link::Waited() && r.due < now + period) r.due = now + period;
  if (r.fast) return;
  // Held up for long: go on from here rather than hurry after it
  if (now > r.due + 4 * period) r.due = now;
  if (r.vsync) return;
  link::Rest(r.due);
  // SDL's precise wait wakes up every millisecond, so only the end is left to it
  if (const uint64_t then = SDL_GetTicksNS(); then + PRECISELY < r.due) SDL_DelayNS(r.due - then - PRECISELY);
  if (const uint64_t then = SDL_GetTicksNS(); then < r.due) SDL_DelayPrecise(r.due - then);
}

void MeasurePace()
{
  const uint64_t now = SDL_GetTicksNS();
  static uint64_t last;
  if (!r.longest_reset) r.longest = std::max(r.longest, now - last);
  r.longest_reset = false;
  last = now;
  if (!r.measured_at) r.measured_at = now, r.measured = 0;
  else if (++r.measured, now - r.measured_at >= SECOND)
  {
    r.fps = double(r.measured) * SECOND / double(now - r.measured_at);
    // The display doesn't keep the rate it said, or a hidden window is held back. One second says nothing about it: the first
    // frames don't wait, and loading a state holds one up
    r.off = r.vsync && std::abs(r.fps / r.core->Rate() - 1) > 0.02 ? r.off + 1 : 0;
    if (r.off >= 2)
    {
      Log("warning pace: %.2f frames a second with the display", r.fps);
      r.vsync_failed = true;
      r.due = 0, r.off = 0;
    }
    r.measured_at = now, r.measured = 0;
  }
}

// What the frame made, to the screen, the speakers and the controllers
void Present()
{
  static std::vector<int16_t> sound;
  video::Refresh(r.core->Shown());
  r.core->TakeSound(&sound);
  audio::SetRate(r.core->SoundRate());
  if (!r.fast) audio::Add(sound.data(), sound.size() / 2);
  static const bool shakes = On("rumble");
  for (int port = 0; shakes && port < Pads::PORTS; ++port)
  {
    const Rumble rumble = r.core->Shaking(port);
    input::Rumble(port, rumble.strong, rumble.weak);
  }
}

void HangHere(const char* place)
{
  if (s_hang != place) return;
  s_hang.clear();
  Log("hang: %s", place);
  const uint64_t until = SDL_GetTicks() + uint64_t(s_hang_seconds) * 1000;
  while (SDL_GetTicks() < until || !s_hang_seconds) {}
}

// For tests: what the player does while the main thread is stuck, and so can't run the script
void DoLater(const std::string& what, double seconds)
{
  static std::string action;
  action = what;
  SDL_AddTimer(Uint32(seconds * 1000), [](void*, SDL_TimerID, Uint32) -> Uint32 {
    SDL_Event event{};
    const SDL_WindowID window = SDL_GetWindowID(video::Window());
    if (action == "close")
    {
      event.type = SDL_EVENT_WINDOW_CLOSE_REQUESTED;
      event.window.windowID = window;
      SDL_PushEvent(&event);
    }
    else if (action == "button")
    {
      int width, height;
      SDL_GetWindowSize(video::Window(), &width, &height);
      for (const bool down : {true, false})
      {
        event.type = down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
        event.button.windowID = window;
        event.button.button = SDL_BUTTON_LEFT;
        event.button.down = down;
        event.button.x = float(width - 10), event.button.y = 10;
        SDL_PushEvent(&event);
      }
    }
    else if (action == "keys")
      for (const SDL_Scancode code : {SDL_SCANCODE_LSHIFT, SDL_SCANCODE_ESCAPE})
      {
        event.type = SDL_EVENT_KEY_DOWN;
        event.key.windowID = window;
        event.key.scancode = code;
        event.key.mod = SDL_KMOD_LSHIFT;
        event.key.down = true;
        SDL_PushEvent(&event);
      }
    return 0;
  }, nullptr);
}

void DoScript(const std::vector<std::string>& words)
{
  const std::string &what = words[0], &value = words.size() > 1 ? words[1] : what;
  const int number = std::atoi(value.c_str());
  if (what == "quit") r.running = false;
  else if (what == "shot") video::SaveScreenshot(PictureArea(), value);
  else if (what == "window")
  {
    Draw();
    video::SaveWindow(value);
  }
  else if (what == "save") SaveState(number - 1);
  else if (what == "load") LoadState(number - 1);
  else if (what == "fast") r.fast = value == "on", r.due = 0;
  else if (what == "menu") pogue_overlay_open(r.overlay);
  else if (what == "crash") *static_cast<volatile int*>(nullptr) = 0;
  else if (what == "term") raise(SIGTERM);
  else if (what == "hang")
  {
    if (value == "sound") audio::Hang(), Log("hang: sound");
    else if (value == "disk") battery::Hang(), Log("hang: disk");
    else s_hang = value, s_hang_seconds = words.size() > 2 ? std::atoi(words[2].c_str()) : 0;
  }
  else if (what == "later" && words.size() > 2) DoLater(words[2], std::atof(value.c_str()));
  else if (what == "held")
  {
    const Pads pads = input::Now();
    Log("held: %x %x, %s%s", unsigned(pads.port[0].buttons), unsigned(pads.port[1].buttons), pogue_overlay_has_input(r.overlay) ? "menu" : "game",
        SDL_GetKeyboardFocus() ? "" : ", not in front");
  }
  else if (what == "shake") input::Rumble(number - 1, 0x8000, 0);
  else if (what == "report")
  {
    const audio::Report sound = audio::Measure();
    Log("report: %.2f frames a second, longest %.1f ms; sound waiting %.1f/%.1f/%.1f ms, ran out %d times", r.fps, double(r.longest) / 1e6,
        sound.lowest, sound.average, sound.highest, sound.ran_out);
    r.longest = 0;
    if (link::Linked()) link::Report();
  }
  else Log("error script: %s?", what.c_str());
}

// The main thread is stuck, and a second one looks at what the player does. All of it is dealt with as ever if the main
// thread comes back, so this only looks for the wish to end
bool WantsOut(uint64_t stuck)
{
  constexpr uint64_t FROZEN = 10'000; // no disk or driver takes that long, so the menu won't open any more
  constexpr uint64_t FOR_MENU = 2'500;
  constexpr float BAR = 32, BUTTON = 46; // the title bar's, before its scale
  static SDL_Event events[256];
  if (SDL_HasEvent(SDL_EVENT_QUIT) || SDL_HasEvent(SDL_EVENT_WINDOW_CLOSE_REQUESTED)) return true;
  const bool keyboard = input::HasKeyboard();
  int count = !keyboard ? 0 : SDL_PeepEvents(events, int(std::size(events)), SDL_PEEKEVENT, SDL_EVENT_MOUSE_BUTTON_UP, SDL_EVENT_MOUSE_BUTTON_UP);
  int width, height;
  SDL_GetWindowSizeInPixels(video::Window(), &width, &height);
  const float density = SDL_GetWindowPixelDensity(video::Window()), bar = float(pogue_overlay_bar_height(r.overlay));
  for (int i = 0; i < count; ++i)
  {
    const SDL_MouseButtonEvent& button = events[i].button;
    const float x = button.x * density, y = button.y * density;
    if (button.button == SDL_BUTTON_LEFT && x >= float(width) - bar * BUTTON / BAR &&
        pogue_overlay_spot(r.overlay, x, y) == POGUE_OVERLAY_SPOT_BUTTON)
      return true;
  }
  if (!r.menu || stuck < FROZEN) return false;
  // What opens the menu, where quitting is
  const uint64_t now = SDL_GetTicksNS();
  const auto waited = [now](uint64_t at) { return now >= at + FOR_MENU * 1'000'000; };
  count = !keyboard ? 0 : SDL_PeepEvents(events, int(std::size(events)), SDL_PEEKEVENT, SDL_EVENT_KEY_DOWN, SDL_EVENT_KEY_DOWN);
  for (int i = 0; i < count; ++i)
    if (events[i].key.scancode == SDL_SCANCODE_ESCAPE && events[i].key.mod & SDL_KMOD_SHIFT && waited(events[i].key.timestamp)) return true;
  count = SDL_PeepEvents(events, int(std::size(events)), SDL_PEEKEVENT, SDL_EVENT_GAMEPAD_BUTTON_DOWN, SDL_EVENT_GAMEPAD_BUTTON_UP);
  std::map<SDL_JoystickID, unsigned> held;
  for (int i = 0; i < count; ++i)
  {
    const SDL_GamepadButtonEvent& button = events[i].gbutton;
    const unsigned bit = button.button == SDL_GAMEPAD_BUTTON_BACK ? 1 : button.button == SDL_GAMEPAD_BUTTON_EAST ? 2 : 0;
    unsigned& now_held = held[button.which];
    now_held = button.down ? now_held | bit : now_held & ~bit;
    if (now_held == 3 && waited(button.timestamp)) return true;
  }
  return false;
}

// While nothing moves but the menu. A controller's stick or a mouse can have a thousand events a second, and each would be a picture;
// and with a controller SDL's own wait looks every millisecond
void WaitPaused(int milliseconds)
{
  static uint64_t shown;
  uint64_t now = SDL_GetTicksNS();
  if (now < shown + PAUSED_FRAME) SDL_DelayNS(shown + PAUSED_FRAME - now);
  SDL_Event event;
  bool found = false;
  if (!SDL_HasGamepad()) found = SDL_WaitEventTimeout(&event, milliseconds);
  else
    for (const uint64_t until = SDL_GetTicksNS() + uint64_t(milliseconds) * 1'000'000; !(found = SDL_PollEvent(&event)) && (now = SDL_GetTicksNS()) < until;)
      SDL_DelayNS(std::min(PAUSED_FRAME, until - now));
  if (found) DoEvent(event);
  shown = SDL_GetTicksNS();
}

void Loop()
{
  bool turn = true;
  while (r.running && !watch::Ending())
  {
    // A turn that only waited for the other computer isn't one
    if (turn) script::Run(DoScript);
    turn = true;
    if (!r.running) break;
    SDL_Event event;
    if (r.paused && !r.fast)
    {
      // Nothing moves but the menu
      const int32_t change = pogue_overlay_next_change(r.overlay);
      WaitPaused(script::Active() ? 15 : change < 0 ? 100 : std::clamp(change, 8, 100));
    }
    while (SDL_PollEvent(&event)) DoEvent(event);
    pogue_overlay_sdl3_update(r.helper);
    DoActions();
    if (!r.running) break;
    link::Update(!r.wants_pause);
    if (const bool pause = r.wants_pause && !link::Linked(); pause != r.paused)
    {
      r.paused = pause;
      audio::SetPaused(pause);
      if (!pause) SetClock();
    }
    ShowTogether();
    if (static bool was; was != link::Linked()) was = !was, r.due = 0;
    if (!r.mouse_hidden && !pogue_overlay_has_input(r.overlay) && SDL_GetTicks() - r.mouse_at > MOUSE_IDLE)
      SDL_HideCursor(), r.mouse_hidden = true;
    const bool runs = !r.paused && link::CanRun();
    if (runs)
    {
      {
        const watch::Away away;
        HangHere("frame");
        r.core->RunFrame(link::Next());
      }
      link::Done();
      Present();
      battery::Update(*r.core);
    }
    Draw();
    {
      const watch::Away away;
      HangHere("picture");
      video::Show();
    }
    graphics::Works();
    if (r.paused)
    {
      r.due = 0, r.measured_at = 0, r.longest_reset = true;
      continue;
    }
    if (!runs)
    {
      turn = false;
      continue;
    }
    MeasurePace();
    Pace();
  }
}

void MakeOverlay(const Launch& launch)
{
  PogueOverlaySettings settings;
  pogue_overlay_settings_init(&settings);
  if (!launch.title.empty() || !settings.title) settings.title = r.name.c_str();
  else r.name = settings.title;
  r.menu = settings.menu;
  texts::Choose(settings.language ? settings.language : "");
  if (video::Inside()) settings.bar = false;
  settings.log = [](void*, const char* line) { Log("menu: %s", line); };
  r.overlay = pogue_overlay_new(&settings);
}

// What the desktop knows the window by: POGUE_OVERLAY_APP_ID, the name of the game's own desktop entry, else "pogue-game".
// Not Pogue's own, as its entry's picture would then stand for every game
const char* AppId()
{
  const char* given = std::getenv("POGUE_OVERLAY_APP_ID");
  const size_t length = given ? std::strlen(given) : 0;
  const auto fine = [](unsigned char c) { return std::isalnum(c) || c == '.' || c == '-' || c == '_'; };
  const bool fits = length && length <= 200 && std::all_of(given, given + length, fine);
  return fits ? given : "pogue-game";
}

void SetIcon()
{
  const char* path = std::getenv("POGUE_OVERLAY_ICON");
  if (SDL_Surface* icon = path && *path ? SDL_LoadPNG(path) : nullptr)
  {
    SDL_SetWindowIcon(video::Window(), icon);
    SDL_DestroySurface(icon);
  }
}

int End(int status)
{
  watch::End(status);
  HangHere("end");
  input::Close();
  audio::Close();
  if (r.gl) pogue_overlay_gl_free(r.gl);
  r.core.reset();
  if (r.helper) pogue_overlay_sdl3_detach(r.helper);
  if (r.overlay) pogue_overlay_free(r.overlay);
  watch::OnlyDriver();
  video::Close();
  if (!video::Gone()) SDL_Quit();
  return status;
}

} // namespace

int Play(const Launch& launch)
{
  const uint64_t started = SDL_GetTicks();
  std::error_code error;
  const fs::path data = DataFolder();
  Problem problem;
  if (!ChooseGame(launch.path, &problem)) return Fail(problem.code.c_str(), problem.message);
  if (!script::Read()) return Fail("bad-script", "RETRO_POGUE_SCRIPT can't be read");
  if (!r.game.needs.empty() && (r.game.needs != "bios" || launch.bios.empty()))
    return r.game.needs == "bios" ? Fail("needs-bios", "this game needs the console's own BIOS: give it with --bios")
                                  : Fail("needs-chip", "this game needs the program of a chip in its cartridge, which isn't here: " + r.game.needs);
  const std::string& id = r.game.id;
  const fs::path states_folder = data / "states" / id, save_folder = data / "saves" / id;
  for (const fs::path& folder : {states_folder, save_folder}) fs::create_directories(folder, error);
  if (error || access(states_folder.c_str(), W_OK) || access(save_folder.c_str(), W_OK)) return Fail("data-folder", "can't write to " + data.string());
  const uint64_t asked = SDL_GetTicks();
  if (!battery::Lock(save_folder)) return Fail("already-running", "the game is running already");
  const int waited = int(SDL_GetTicks() - asked);
  StartLog(graphics::AnotherTry());
  Log("retro-pogue %s", RETRO_POGUE_VERSION);
  if (waited > 10) Log("the game was still ending: waited %d ms for it", waited);
  r.name = !launch.title.empty() ? launch.title : r.game.name;

  CoreSetup setup;
  setup.system = r.game.system;
  setup.game = AsContents(std::move(r.game.contents));
  setup.battery = battery::Read();
  setup.region = r.game.region;
  setup.look = Get("game_boy_colors");
  setup.code_room = std::atoi(Get("nintendo_64_cache").c_str());
  if (!launch.bios.empty())
  {
    auto bios = ReadFile(launch.bios, 1u << 20);
    if (!bios || bios->empty()) return Fail("bad-bios", "the BIOS can't be read: " + launch.bios);
    setup.bios = std::move(*bios);
  }

  watch::Start();
  HandleSignals();
  graphics::Choose();
  setup.card = graphics::Chosen();
  std::string why;
  {
    const watch::Away away;
    r.core = MakeCore(setup, &why);
  }
  if (!r.core)
  {
    const bool vulkan = why.compare(0, 6, "Vulkan") == 0;
    if (vulkan) graphics::TryAnother(why.c_str());
    graphics::Works();
    return Fail(vulkan ? "no-vulkan" : "core-failed", "the game can't be started: " + why);
  }
  battery::Open(r.core->Battery());
  SetClock();

  SDL_SetHint(SDL_HINT_NO_SIGNAL_HANDLERS, "1");
  SDL_SetAppMetadata(r.name.c_str(), nullptr, AppId());
  input::Prepare();
  if (!SDL_Init(SDL_INIT_VIDEO)) return Fail("no-window", std::string("no window can be shown: ") + SDL_GetError());
  MakeOverlay(launch);
  const bool handheld = MostOnCable(r.game.system) > 0;
  const double aspect = r.game.system == System::GameBoyAdvance ? 3.0 / 2 : handheld ? 10.0 / 9 : 4.0 / 3;
  if (!video::Open(r.name, launch.windowed, aspect, r.game.system == System::GameBoyAdvance, pogue_overlay_sdl3_window_flags(r.overlay)))
  {
    const std::string reason = SDL_GetError();
    graphics::TryAnother(reason.c_str());
    return Fail("no-window", "no window with OpenGL 3.3 can be shown: " + reason), End(1);
  }
  SetIcon();
  r.helper = pogue_overlay_sdl3_attach(r.overlay, video::Window());
  input::Share(r.helper);
  r.gl = pogue_overlay_gl_new(reinterpret_cast<PogueOverlayGLFunction (*)(const char*)>(SDL_GL_GetProcAddress));
  video::Show();
  graphics::Opened();
  if (!video::Accelerated()) graphics::TryAnother("the processor draws in its place");

  // After the menu, which opens all it finds as it starts, and from here on those it is told of
  if (!SDL_InitSubSystem(SDL_INIT_GAMEPAD)) Log("warning controllers: %s", SDL_GetError());
  script::Start();
  input::Open();
  Log("game: %s, %s, %s", id.c_str(), r.game.name.c_str(), SystemName(r.game.system));
  audio::Open(r.core->SoundRate());
  const int volume = StoredVolume();
  audio::SetVolume(volume);
  states::Open(states_folder);
  pogue_overlay_set_state_slots(r.overlay, states::SLOTS);
  for (int slot = 0; slot < states::SLOTS; ++slot) ShowSlot(slot);
  pogue_overlay_set_volume(r.overlay, volume);
  pogue_overlay_set_screenshot(r.overlay, true);
  r.mouse_at = SDL_GetTicks();
  Log("started in %d ms", int(SDL_GetTicks() - started));

  setup.battery.clear();
  link::Open({&r.core, std::move(setup), r.game.path, {r.game.hash[0], r.game.hash[1]}, input::Players(), Alone});

  watch::Look(WantsOut);
  Loop();
  Log(watch::Ending() ? "told to end" : "ended");
  watch::End();
  // The save first: a link takes its time to end. Only then has a guest its own console again
  battery::Flush(*r.core);
  link::Close();
  if (!battery::Flush(*r.core)) return Fail("save-not-written", "the game's save can't be written to " + save_folder.string()), End(1);
  return End(0);
}

} // namespace pogue
