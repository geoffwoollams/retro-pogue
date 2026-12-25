// NES (and its disk system), SNES and Master System
#include "core.h"

#include "NES/NesConsole.h"
#include "NES/NesControlManager.h"
#include "NES/NesDefaultVideoFilter.h"
#include "NES/BaseNesPpu.h"
#include "NES/BaseMapper.h"
#include "SMS/SmsConsole.h"
#include "SMS/SmsVdp.h"
#include "SNES/BaseCartridge.h"
#include "SNES/SnesConsole.h"
#include "SNES/SnesControlManager.h"
#include "SNES/SnesPpu.h"
#include "Shared/BaseControlManager.h"
#include "Shared/ColorUtilities.h"
#include "Shared/Emulator.h"
#include "Shared/FirmwareHelper.h"
#include "Shared/KeyManager.h"
#include "Shared/SaveStateManager.h"
#include "Utilities/Serializer.h"
#include "Utilities/VirtualFile.h"

#include <algorithm>
#include <cstring>
#include <sstream>

// The colours of the usual NES (NesDefaultVideoFilter.cpp has them)
extern const uint32_t (&NesColours)[64];

namespace pogue {
namespace {

constexpr int STEER = 16000;

template<typename T> void Put(std::vector<uint8_t>* to, const T& value)
{
  const auto* bytes = reinterpret_cast<const uint8_t*>(&value);
  to->insert(to->end(), bytes, bytes + sizeof value);
}

class Nintendo : public Core
{
public:
  explicit Nintendo(const CoreSetup& setup) : system_(setup.system) {}

  bool Start(const CoreSetup& setup, std::string* why)
  {
    const bool disk = setup.system == System::Nes && setup.game->size() > 16 &&
                      (!std::memcmp(setup.game->data(), "FDS\x1A", 4) || !std::memcmp(setup.game->data(), "\1*NINTENDO-HVC*", 15));
    FirmwareHelper::Fds = setup.bios;
    if (disk && setup.bios.size() != 0x2000)
    {
      *why = "the disk system's program is missing";
      return false;
    }
    Choose(setup, disk);
    emulator_.GetBatteryManager()->All = UnpackSaves(setup.battery, Main());
    SetTime(setup.time, setup.time_offset);
    const char* const name = disk ? "game.fds" : system_ == System::Nes ? "game.nes" : system_ == System::Snes ? "game.sfc" : "game.sms";
    VirtualFile game(setup.game->data(), setup.game->size(), name);
    if (!emulator_.LoadRom(game, system_ == System::Nes ? ConsoleType::Nes : system_ == System::Snes ? ConsoleType::Snes : ConsoleType::Sms))
    {
      *why = "the game can't be read";
      return false;
    }
    SetTime(setup.time, setup.time_offset);
    rate_ = system_ == System::Snes ? 32040 : 96000;
    emulator_.GetSoundMixer()->Samples.clear();
    if (system_ == System::Nes)
    {
      const NesConfig& nes = emulator_.GetSettings()->GetNesConfig();
      NesDefaultVideoFilter::GetFullPalette(colours_, emulator_.GetSettings()->GetNesConfig(), Console<NesConsole>()->GetPpu()->GetPpuModel());
      gun_ = nes.Port1.Type == ControllerType::NesZapper || nes.Port2.Type == ControllerType::NesZapper || nes.ExpPort.Type == ControllerType::FamicomZapper;
    }
    shown_.assign(256 * 224, 0xFF000000);
    return true;
  }

  void RunFrame(const Pads& pads) override
  {
    // For more than two players the console needs something between: from the first time one of them presses something, as some
    // games don't work with it. Everyone who shares the console sees that in the same frame
    if (!adapter_)
      for (int i = 2; i < Pads::PORTS; ++i)
        if (pads.port[i].buttons) { Adapter(true); break; }
    Hold(pads);
    emulator_.RunFrame();
    rumble_ = {KeyManager::Strong, KeyManager::Weak};
    Draw();
  }

  Picture Shown() override
  {
    Picture picture;
    picture.pixels = shown_.data(), picture.width = width_, picture.height = height_, picture.stride = width_;
    picture.pixel = (Pal() ? 1.3862 : 8.0 / 7.0) * 256 / width_;
    picture.lines = height_ > 300 ? height_ / 2 : height_;
    if (height_ > 300) picture.pixel *= 2;
    return picture;
  }

  void TakeSound(std::vector<int16_t>* to) override
  {
    std::vector<int16_t>& samples = emulator_.GetSoundMixer()->Samples;
    to->swap(samples);
    samples.clear();
  }
  int SoundRate() const override { return rate_; }
  double Rate() const override { return emulator_.GetConsole()->GetFps(); }
  Rumble Shaking(int port) override { return port ? Rumble() : rumble_; }

  struct Header
  {
    uint32_t mark = 0x3153454D, console = 0, width = 0, height = 0;
    int32_t aim[2] = {};
    uint64_t time = 0;
    uint32_t rumble = 0, adapter = 0;
  };

  bool SaveState(std::vector<uint8_t>* state) override
  {
    std::shared_ptr<IConsole> console = emulator_.GetConsole();
    Serializer s(SaveStateManager::FileFormatVersion, true);
    s.Stream(console, "");
    std::ostringstream out;
    s.SaveTo(out, 0);
    const std::string all = std::move(out).str();
    Header header;
    header.console = uint32_t(all.size()), header.width = uint32_t(width_), header.height = uint32_t(height_);
    header.aim[0] = aim_[0], header.aim[1] = aim_[1];
    header.time = emulator_.GetTime();
    header.rumble = uint32_t(rumble_.strong) << 16 | rumble_.weak;
    header.adapter = adapter_;
    state->clear();
    Put(state, header);
    state->insert(state->end(), all.begin(), all.end());
    const auto* picture = reinterpret_cast<const uint8_t*>(shown_.data());
    state->insert(state->end(), picture, picture + shown_.size() * 4);
    return true;
  }

  bool LoadState(const std::vector<uint8_t>& state) override
  {
    Header header;
    if (state.size() < sizeof header) return false;
    std::memcpy(&header, state.data(), sizeof header);
    if (header.mark != Header().mark || !header.width || !header.height || header.width > 512 || header.height > 480) return false;
    const size_t pixels = size_t(header.width) * header.height;
    if (uint64_t(sizeof header) + header.console + pixels * 4 != state.size()) return false;
    std::vector<uint8_t> before;
    if (!restoring_) SaveState(&before);
    // It has what is plugged in, so that has to be there first
    if (bool(header.adapter) != adapter_) Adapter(header.adapter);
    std::istringstream in(std::string(reinterpret_cast<const char*>(state.data()) + sizeof header, header.console));
    Serializer s(SaveStateManager::FileFormatVersion, false);
    std::shared_ptr<IConsole> console = emulator_.GetConsole();
    bool good = s.LoadFrom(in);
    if (good) s.Stream(console, "");
    if (!good || s.HasError())
    {
      if (!restoring_) restoring_ = true, LoadState(before), restoring_ = false;
      return false;
    }
    width_ = int(header.width), height_ = int(header.height);
    shown_.resize(pixels);
    std::memcpy(shown_.data(), state.data() + sizeof header + header.console, pixels * 4);
    aim_[0] = std::clamp(header.aim[0], 0, 255), aim_[1] = std::clamp(header.aim[1], 0, 239);
    rumble_ = {uint16_t(header.rumble >> 16), uint16_t(header.rumble)};
    emulator_.SetTime(header.time);
    emulator_.GetSoundMixer()->Samples.clear();
    return true;
  }

  std::vector<uint8_t> Battery() override
  {
    emulator_.SaveBattery();
    return PackSaves(emulator_.GetBatteryManager()->All, Main());
  }

  void SetTime(int64_t seconds, int offset) override { emulator_.SetTime(uint64_t(std::max<int64_t>(seconds + offset, 0))); }

private:
  enum Key { A, B, X, Y, L, R, SELECT, START, UP, DOWN, LEFT, RIGHT, FIRE, SECOND };

  template<typename T> T* Console() const { return static_cast<T*>(emulator_.GetConsole().get()); }
  bool Pal() const { return emulator_.GetConsole()->GetRegion() == ConsoleRegion::Pal || emulator_.GetConsole()->GetRegion() == ConsoleRegion::Dendy; }
  const char* Main() const { return system_ == System::Snes ? ".srm" : ".sav"; }

  static KeyMappingSet Keys(int port)
  {
    const auto key = [&](int button) { return KeyManager::Key(port, button); };
    KeyMappingSet set;
    KeyMapping& keys = set.Mapping1;
    keys.A = key(A), keys.B = key(B), keys.X = key(X), keys.Y = key(Y), keys.L = key(L), keys.R = key(R);
    keys.Up = key(UP), keys.Down = key(DOWN), keys.Left = key(LEFT), keys.Right = key(RIGHT), keys.Start = key(START), keys.Select = key(SELECT);
    // What light guns have
    keys.CustomKeys[0] = key(FIRE), keys.CustomKeys[1] = key(SECOND);
    return set;
  }

  void Choose(const CoreSetup& setup, bool disk)
  {
    EmuSettings& settings = *emulator_.GetSettings();
    NesConfig& nes = settings.GetNesConfig();
    nes.RamPowerOnState = RamState::AllZeros;
    nes.EnableHdPacks = false;
    nes.FdsAutoInsertDisk = true;
    nes.LightDetectionRadius = 3;
    nes.ConsoleType = disk ? NesConsoleType::Hvc001 : NesConsoleType::Nes001;
    std::fill(std::begin(nes.ChannelVolumes), std::end(nes.ChannelVolumes), 100u);
    std::fill(std::begin(nes.ChannelPanning), std::end(nes.ChannelPanning), 0u); // the middle
    std::copy(std::begin(NesColours), std::end(NesColours), nes.UserPalette);
    nes.Port1.Type = nes.Port2.Type = ControllerType::NesController;
    nes.Port1.Keys = Keys(0), nes.Port2.Keys = Keys(1), nes.ExpPort.Keys = Keys(2);
    for (int i = 0; i < 4; ++i) nes.Port1SubPorts[i].Keys = Keys(i), nes.ExpPortSubPorts[i].Keys = Keys(i + 2);
    nes.MapperInput.Keys = Keys(0);

    SnesConfig& snes = settings.GetSnesConfig();
    snes.RamPowerOnState = RamState::AllZeros;
    snes.DisableFrameSkipping = true;
    snes.Port1.Type = ControllerType::SnesController;
    snes.Port2.Type = ControllerType::SnesController;
    snes.Port1.Keys = Keys(0), snes.Port2.Keys = Keys(1);
    for (int i = 0; i < 4; ++i) snes.Port2SubPorts[i].Type = ControllerType::SnesController, snes.Port2SubPorts[i].Keys = Keys(i + 1);

    SmsConfig& sms = settings.GetSmsConfig();
    sms.RamPowerOnState = RamState::AllZeros;
    // A cartridge doesn't say it
    sms.Region = setup.region == "Europe" ? ConsoleRegion::Pal : setup.region == "Japan" ? ConsoleRegion::NtscJapan : ConsoleRegion::Ntsc;
    std::fill(std::begin(sms.ChannelVolumes), std::end(sms.ChannelVolumes), 100u);
    sms.Port1.Type = sms.Port2.Type = ControllerType::SmsController;
    sms.Port1.Keys = Keys(0), sms.Port2.Keys = Keys(1);
  }

  void Adapter(bool on)
  {
    EmuSettings& settings = *emulator_.GetSettings();
    if (system_ == System::Snes)
    {
      snes_two_ = on ? settings.GetSnesConfig().Port2.Type : snes_two_;
      settings.GetSnesConfig().Port2.Type = on ? ControllerType::Multitap : snes_two_;
    }
    else if (system_ == System::Nes)
    {
      // Unless the list of games has already put something else there
      NesConfig& nes = settings.GetNesConfig();
      const ControllerType from = on ? ControllerType::NesController : ControllerType::FourScore, to = on ? ControllerType::FourScore : ControllerType::NesController;
      if (nes.Port1.Type == from && nes.Port2.Type == from && nes.ExpPort.Type == ControllerType::None) nes.Port1.Type = nes.Port2.Type = to;
    }
    adapter_ = on;
    if (system_ == System::Snes) Console<SnesConsole>()->GetControlManager()->UpdateControlDevices();
    else if (system_ == System::Nes) Console<NesConsole>()->GetControlManager()->UpdateControlDevices();
  }

  void Hold(const Pads& pads)
  {
    for (int i = 0; i < Pads::PORTS; ++i)
    {
      const Pads::Port& pad = pads.port[i];
      const auto held = [&](SDL_GamepadButton button) { return bool(pad.buttons >> button & 1); };
      uint32_t keys = 0;
      const auto put = [&](int key, bool on) { keys |= uint32_t(on) << key; };
      const bool south = held(SDL_GAMEPAD_BUTTON_SOUTH), east = held(SDL_GAMEPAD_BUTTON_EAST);
      const bool west = held(SDL_GAMEPAD_BUTTON_WEST), north = held(SDL_GAMEPAD_BUTTON_NORTH);
      switch (system_)
      {
        case System::Snes: put(B, south), put(A, east), put(Y, west), put(X, north); break;
        // One and two of the Master System are called B and A here, as they lie on an NES controller: two is on the right
        case System::MasterSystem:
        default: put(B, south || west), put(A, east || north); break;
      }
      put(L, held(SDL_GAMEPAD_BUTTON_LEFT_SHOULDER) || pad.buttons & Pads::LEFT_TRIGGER);
      put(R, held(SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER) || pad.buttons & Pads::RIGHT_TRIGGER);
      put(SELECT, held(SDL_GAMEPAD_BUTTON_BACK));
      put(START, held(SDL_GAMEPAD_BUTTON_START));
      put(UP, held(SDL_GAMEPAD_BUTTON_DPAD_UP) || pad.axes[1] < -STEER);
      put(DOWN, held(SDL_GAMEPAD_BUTTON_DPAD_DOWN) || pad.axes[1] > STEER);
      put(LEFT, held(SDL_GAMEPAD_BUTTON_DPAD_LEFT) || pad.axes[0] < -STEER);
      put(RIGHT, held(SDL_GAMEPAD_BUTTON_DPAD_RIGHT) || pad.axes[0] > STEER);
      put(FIRE, gun_ && (pad.buttons & Pads::RIGHT_TRIGGER || held(SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER)));
      KeyManager::Held[i] = keys;
    }
    KeyManager::Strong = KeyManager::Weak = 0;
    if (!gun_) return;
    // A light gun is aimed with the right stick of either of the first two controllers, and fired by both
    for (int i = 0; i < 2; ++i)
      for (int axis = 0; axis < 2; ++axis)
      {
        const int by = pads.port[i].axes[2 + axis];
        if (std::abs(by) < 4000) continue;
        aim_[axis] = std::clamp(aim_[axis] + by * 6 / 32768 + (by > 0 ? 1 : -1), 0, axis ? 239 : 255);
      }
    const uint32_t fire = (KeyManager::Held[0] | KeyManager::Held[1]) & 1u << FIRE;
    for (int i = 0; i < 3; ++i) KeyManager::Held[i] |= fire;
    KeyManager::Position = {int16_t(aim_[0]), int16_t(aim_[1])};
  }

  void Draw()
  {
    const VideoDecoder& video = *emulator_.GetVideoDecoder();
    if (video.Pixels.empty()) return;
    const int scale = video.Height > 300 ? 2 : 1;
    int top = 0, lines = int(video.Height) / scale;
    if (system_ == System::Nes)
    {
      // The first and last rows were behind the edge of the television, and games leave dirt there
      top = 8, lines = 224;
    }
    else if (system_ == System::Snes)
    {
      if (!Console<SnesConsole>()->GetPpu()->GetState().OverscanMode) top = 7, lines = 224;
    }
    else lines = std::clamp<int>(Console<SmsConsole>()->GetVdp()->GetState().VisibleScanlineCount, 192, 240);
    width_ = int(video.Width), height_ = std::min(lines * scale, int(video.Height) - top * scale);
    shown_.resize(size_t(width_) * size_t(height_));
    const uint16_t* from = video.Pixels.data() + size_t(top * scale) * video.Width;
    if (system_ == System::Nes)
      for (uint32_t& pixel : shown_) pixel = colours_[*from++ & 0x1FF];
    else
      for (uint32_t& pixel : shown_) pixel = ColorUtilities::Rgb555ToArgb(*from++);
    if (gun_) Cross(aim_[0], aim_[1] - top);
  }

  void Cross(int x, int y)
  {
    for (int i = -5; i <= 5; ++i)
    {
      if (std::abs(i) < 2) continue;
      for (const auto& [at, row] : {std::pair(x + i, y), std::pair(x, y + i)})
        if (at >= 0 && at < width_ && row >= 0 && row < height_) shown_[size_t(row * width_ + at)] ^= 0xFFFFFF;
    }
  }

  System system_;
  mutable Emulator emulator_;
  bool gun_ = false, restoring_ = false, adapter_ = false;
  ControllerType snes_two_ = ControllerType::SnesController;
  int aim_[2] = {128, 120};
  int rate_ = 96000, width_ = 256, height_ = 224;
  uint32_t colours_[512] = {};
  std::vector<uint32_t> shown_;
  Rumble rumble_;
};

} // namespace

std::unique_ptr<Core> MakeNintendo(const CoreSetup& setup, std::string* why)
{
  auto core = std::make_unique<Nintendo>(setup);
  if (!core->Start(setup, why)) return nullptr;
  return core;
}

} // namespace pogue
