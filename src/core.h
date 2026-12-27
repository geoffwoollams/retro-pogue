// One console, whatever emulates it. A core is used from one thread, and does everything by itself: it opens no files, reads no
// clock but the one it is given, and does the same each time for the same input, so that copies of it stay alike.
#pragma once

#include "common.h"

#include <SDL3/SDL_gamepad.h>

#include <map>
#include <memory>

namespace pogue {

enum class System { None, GameBoy, GameBoyColor, GameBoyAdvance, Nes, Snes, Nintendo64, MegaDrive, MasterSystem };

// What is held on all controllers in one frame. Buttons are SDL's, 1 << SDL_GAMEPAD_BUTTON_*, by their place, and these
struct Pads
{
  static constexpr int PORTS = 8;
  static constexpr uint32_t LEFT_TRIGGER = 1u << 30, RIGHT_TRIGGER = 1u << 31;
  struct Port
  {
    uint32_t buttons = 0;
    int16_t axes[4] = {}; // left x, y, right x, y; right and down are more than 0
    bool operator==(const Port& other) const
    {
      return buttons == other.buttons && axes[0] == other.axes[0] && axes[1] == other.axes[1] && axes[2] == other.axes[2] && axes[3] == other.axes[3];
    }
  } port[PORTS];
};

struct Picture
{
  const uint32_t* pixels = nullptr; // 0xXXRRGGBB, top row first
  int width = 0, height = 0, stride = 0; // stride in pixels
  double pixel = 1;    // a pixel's width to its height, as the console's screen showed it
  double lines = 0;    // of the console: a picture can have several rows for each
};

struct Rumble
{
  uint16_t strong = 0, weak = 0;
};

class Core
{
public:
  virtual ~Core() = default;
  Core() = default;
  Core(const Core&) = delete;
  Core& operator=(const Core&) = delete;

  virtual void RunFrame(const Pads& pads) = 0;
  virtual Picture Shown() = 0;
  // Two channels, what was made since the last time. Rate is the same as long as the core lives
  virtual void TakeSound(std::vector<int16_t>* to) = 0;
  virtual int SoundRate() const = 0;
  virtual double Rate() const = 0; // frames a second
  virtual Rumble Shaking(int port) { return {}; }

  virtual bool SaveState(std::vector<uint8_t>* state) = 0;
  // False leaves it as it was, or as good as that
  virtual bool LoadState(const std::vector<uint8_t>& state) = 0;
  // The same for the player's own console alone, without those it is joined with: what a player saves
  virtual bool SaveOwn(std::vector<uint8_t>* state) { return SaveState(state); }
  virtual bool LoadOwn(const std::vector<uint8_t>& state) { return LoadState(state); }

  // What a battery in the cartridge, or a memory card, keeps; empty: this game has none, or nothing yet
  virtual std::vector<uint8_t> Battery() = 0;
  // Its time, in seconds since 1970, and how far ahead the player's clocks are. It goes on by itself, frame by frame
  virtual void SetTime(int64_t seconds, int offset) {}

  // Handheld consoles that can be joined with a cable: whether the game wants another one now
  virtual bool WantsCable() { return false; }
};

// A game's contents, up to 64 MB: there once, however many consoles and setups have it
using Contents = std::shared_ptr<const std::vector<uint8_t>>;
inline Contents AsContents(std::vector<uint8_t>&& contents) { return std::make_shared<const std::vector<uint8_t>>(std::move(contents)); }

struct CoreSetup
{
  System system = System::None;
  Contents game;
  std::vector<uint8_t> battery; // empty: a new one
  std::vector<uint8_t> bios;    // empty: none
  std::string region;           // Europe, America, Japan, or empty
  std::string look;             // colours for the Game Boy: color, gray, green
  int64_t time = 0;
  int time_offset = 0;
  int code_room = 64;           // MB for the console's program once it is compiled: the Nintendo 64's alone
  std::string card;             // the graphics card to draw with, for a console that needs one: its PCI address, or empty
};

// Null if it can't be started, with the reason in English
std::unique_ptr<Core> MakeHandheld(const CoreSetup& setup, std::string* why);
std::unique_ptr<Core> MakeNintendo(const CoreSetup& setup, std::string* why); // Nes, Snes, MasterSystem
std::unique_ptr<Core> MakeAres(const CoreSetup& setup, std::string* why); // MegaDrive, Nintendo64
std::unique_ptr<Core> MakeCore(const CoreSetup& setup, std::string* why);
int MostPlayers(System system); // on one console

// Several handheld consoles with a cable between them. `mine` is the one that is seen and heard; its state can be put back into a
// console of its own
class Cable : public Core
{
public:
  virtual int Consoles() const = 0;
  virtual int Own() const = 0; // which of them is `mine`
  virtual bool SaveOne(int console, std::vector<uint8_t>* state) = 0;
  virtual bool LoadOne(int console, const std::vector<uint8_t>& state) = 0;
  virtual void Unplug(int console) = 0;
};
constexpr int CABLE_CONSOLES = 4;
int MostOnCable(System system);
std::unique_ptr<Cable> MakeCable(const std::vector<CoreSetup>& consoles, int mine, std::string* why);

// A save's file: its main part first, as other programs have it by itself; anything else after it, each with its kind and size
std::vector<uint8_t> PackSaves(const std::map<std::string, std::vector<uint8_t>>& parts, const std::string& main);
std::map<std::string, std::vector<uint8_t>> UnpackSaves(const std::vector<uint8_t>& file, const std::string& main);

} // namespace pogue
