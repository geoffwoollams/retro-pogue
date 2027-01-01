// Game Boy, Game Boy Color and Game Boy Advance: mGBA's consoles, one alone or up to four with cables between them.
#include "core.h"

#include <mgba/core/config.h>
#include <mgba/core/core.h>
#include <mgba/core/log.h>
#include <mgba/core/timing.h>
#include <mgba/gb/core.h>
#include <mgba/gba/core.h>
#include <mgba/internal/gb/gb.h>
#include <mgba/internal/gb/io.h>
#include <mgba/internal/gba/gba.h>
#include <mgba/internal/gba/io.h>
#include <mgba/internal/sm83/sm83.h>
#include <mgba-util/audio-buffer.h>
#include <mgba-util/vfs.h>

#include <algorithm>
#include <cstring>

namespace pogue {

namespace {

constexpr int FRAMES_WANTED = 60; // how long a game has to use its port before it counts, and
constexpr int FRAMES_KEPT = 10800; // how long it can leave it alone: a trade is shown for more than a minute, and people read what a game says

void PutNumber(std::vector<uint8_t>* to, uint64_t number)
{
  for (int i = 0; i < 8; ++i) to->push_back(uint8_t(number >> (8 * i)));
}
uint64_t GetNumber(const std::vector<uint8_t>& from, size_t at)
{
  uint64_t number = 0;
  for (size_t i = 0; i < 8; ++i) number |= uint64_t(from[at + i]) << (8 * i);
  return number;
}

class Console;

// What the port of a console is joined to
class Port
{
public:
  virtual ~Port() = default;
  virtual int Joined(const Console& console) { return 0; } // other consoles
  virtual int Number(const Console& console) { return 0; } // 0: the first, which leads
  virtual void ModeChanged(Console& console) {}
  virtual void ControlWritten(Console& console, uint16_t* value) {} // Game Boy Advance's SIOCNT
  virtual void Started(Console& console) {}                         // Game Boy's own clock
};

struct Sizes
{
  int width, height;
};

void Quiet(mLogger*, int category, mLogLevel level, const char* format, va_list args)
{
  if (!(level & (mLOG_FATAL | mLOG_ERROR | mLOG_WARN))) return;
  char text[512];
  std::vsnprintf(text, sizeof text, format, args);
  // A game that has crashed can go on with these for ever
  static int count;
  if (++count <= 100) Log("error core: %s%s", text, count == 100 ? " (and no more of these)" : "");
}

class Console
{
public:
  explicit Console(const CoreSetup& setup) : system_(setup.system), game_(setup.game) {}

  ~Console()
  {
    if (!core_) return;
    mCoreConfigDeinit(&core_->config);
    core_->deinit(core_);
  }

  bool Start(const CoreSetup& setup, std::string* why)
  {
    static mLogger logger{Quiet, nullptr};
    mLogSetDefaultLogger(&logger);
    core_ = Advance() ? GBACoreCreate() : GBCoreCreate();
    if (!core_ || !core_->init(core_))
    {
      core_ = nullptr;
      *why = "no memory for the console";
      return false;
    }
    mCoreConfigInit(&core_->config, nullptr);
    mCoreOptions options{};
    options.skipBios = true;
    options.useBios = false;
    options.volume = 0x100;
    options.logLevel = mLOG_FATAL;
    mCoreConfigLoadDefaults(&core_->config, &options);
    mCoreConfigSetDefaultValue(&core_->config, "idleOptimization", "detect");
    if (!Advance())
    {
      const std::string& colours = setup.look;
      mCoreConfigSetDefaultIntValue(&core_->config, "gb.colors", colours == "color" ? GB_COLORS_CGB : GB_COLORS_NONE);
      // Games with colours of their own for the Super Game Boy show those. The second one keeps the Game Boy's time
      const char* const super = colours == "color" ? "SGB2" : "DMG";
      mCoreConfigSetDefaultValue(&core_->config, "gb.model", "DMG");
      mCoreConfigSetDefaultValue(&core_->config, "sgb.model", super);
      mCoreConfigSetDefaultValue(&core_->config, "cgb.model", "CGB");
      mCoreConfigSetDefaultValue(&core_->config, "cgb.hybridModel", "CGB");
      mCoreConfigSetDefaultValue(&core_->config, "cgb.sgbModel", "CGB");
      mCoreConfigSetDefaultIntValue(&core_->config, "sgb.borders", 0);
    }
    mCoreConfigMap(&core_->config, &core_->opts); // the volume is taken from there
    core_->loadConfig(core_, &core_->config);
    buffer_.assign(size_t(MOST_WIDE) * MOST_HIGH, 0);
    core_->setVideoBuffer(core_, buffer_.data(), MOST_WIDE);
    core_->setAudioBufferSize(core_, 8192);

    clock_.d = {};
    clock_.d.unixTime = [](mRTCSource* source) { return time_t(reinterpret_cast<Clock*>(source)->console->Now()); };
    clock_.console = this;
    core_->rtc.custom = &clock_.d;
    core_->rtc.override = RTC_CUSTOM_START;
    tilt_.d = {};
    tilt_.d.sample = [](mRotationSource*) {};
    tilt_.d.readTiltX = [](mRotationSource* source) { return reinterpret_cast<Tilt*>(source)->x; };
    tilt_.d.readTiltY = [](mRotationSource* source) { return reinterpret_cast<Tilt*>(source)->y; };
    tilt_.d.readGyroZ = [](mRotationSource* source) { return reinterpret_cast<Tilt*>(source)->turn; };
    core_->setPeripheral(core_, mPERIPH_ROTATION, &tilt_.d);
    mRumbleIntegratorInit(&rumble_.d);
    rumble_.d.setRumble = [](mRumbleIntegrator* rumble, float value) { reinterpret_cast<Shaker*>(rumble)->value = value; };
    core_->setPeripheral(core_, mPERIPH_RUMBLE, &rumble_.d.d);

    VFile* const game = VFileFromConstMemory(game_->data(), game_->size());
    if (!game || !core_->loadROM(core_, game))
    {
      if (game) game->close(game);
      *why = "the game can't be read";
      return false;
    }
    if (!Advance() && game_->size() > 0x147)
    {
      static const uint8_t with[] = {0x03, 0x06, 0x09, 0x0D, 0x0F, 0x10, 0x13, 0x1B, 0x1E, 0x22, 0xFC, 0xFD, 0xFE, 0xFF};
      keeps_ = std::find(std::begin(with), std::end(with), (*game_)[0x147]) != std::end(with);
    }
    battery_ = VFileMemChunk(setup.battery.empty() ? nullptr : setup.battery.data(), setup.battery.size());
    if (!battery_ || !core_->loadSave(core_, battery_))
    {
      *why = "the game's save can't be read";
      return false;
    }
    if (!Advance() && setup.look == "green") Green();
    if (!Advance())
    {
      gb_port_.d = {};
      gb_port_.console = this;
      gb_port_.d.writeSB = [](GBSIODriver*, uint8_t) {};
      gb_port_.d.writeSC = [](GBSIODriver* driver, uint8_t value) {
        reinterpret_cast<GbPort*>(driver)->console->ControlWritten(value);
        return value;
      };
      GBSIOSetDriver(&Gb()->sio, &gb_port_.d);
    }
    else
    {
      gba_port_.d = {};
      gba_port_.console = this;
      gba_port_.d.handlesMode = [](GBASIODriver* driver, GBASIOMode mode) {
        Console& console = *reinterpret_cast<GbaPort*>(driver)->console;
        return mode == GBA_SIO_MULTI || (console.port_ && (mode == GBA_SIO_NORMAL_8 || mode == GBA_SIO_NORMAL_32));
      };
      gba_port_.d.connectedDevices = [](GBASIODriver* driver) {
        Console& console = *reinterpret_cast<GbaPort*>(driver)->console;
        return console.port_ ? console.port_->Joined(console) : 0;
      };
      gba_port_.d.deviceId = [](GBASIODriver* driver) {
        Console& console = *reinterpret_cast<GbaPort*>(driver)->console;
        return console.port_ ? console.port_->Number(console) : 0;
      };
      gba_port_.d.setMode = [](GBASIODriver* driver, GBASIOMode) {
        Console& console = *reinterpret_cast<GbaPort*>(driver)->console;
        if (console.port_ && !console.loading_) console.port_->ModeChanged(console);
      };
      gba_port_.d.start = [](GBASIODriver* driver) {
        Console& console = *reinterpret_cast<GbaPort*>(driver)->console;
        if (console.loading_) return false;
        ++console.used_;
        // With a cable the end of a transfer is the port's to say
        if (console.port_ && console.port_->Joined(console)) return false;
        std::memset(console.incoming_, 0xFF, sizeof console.incoming_);
        return true;
      };
      gba_port_.d.writeSIOCNT = [](GBASIODriver* driver, uint16_t value) {
        Console& console = *reinterpret_cast<GbaPort*>(driver)->console;
        // Alone it is as with a cable whose other end is off. A game that heard "all ready" would settle there who leads, and
        // not notice who comes later
        if (!console.port_) return GBASIOMultiplayerFillSlave(GBASIOMultiplayerClearReady(value));
        if (!console.loading_) console.port_->ControlWritten(console, &value);
        return value;
      };
      gba_port_.d.finishMultiplayer = [](GBASIODriver* driver, uint16_t data[4]) {
        std::memcpy(data, reinterpret_cast<GbaPort*>(driver)->console->incoming_, 8);
      };
      gba_port_.d.finishNormal8 = [](GBASIODriver* driver) { return uint8_t(reinterpret_cast<GbaPort*>(driver)->console->Incoming32()); };
      gba_port_.d.finishNormal32 = [](GBASIODriver* driver) { return reinterpret_cast<GbaPort*>(driver)->console->Incoming32(); };
      GBASIOSetDriver(&Gba()->sio, &gba_port_.d);
    }
    core_->reset(core_);
    SetTotal(0);
    SetTime(setup.time, setup.time_offset);
    frame_ = core_->frameCounter(core_);
    unsigned width, height;
    core_->currentVideoSize(core_, &width, &height);
    size_ = {int(width), int(height)};
    shown_.assign(size_t(width) * height, 0xFFFFFFFF);
    return true;
  }

  bool Advance() const { return system_ == System::GameBoyAdvance; }
  ::GBA* Gba() const { return static_cast<::GBA*>(core_->board); }
  ::GB* Gb() const { return static_cast<::GB*>(core_->board); }
  mTiming* Timing() const { return core_->timing; }

  // In the clock that all consoles of a kind have in common
  int64_t Time() const { return time_past_ + int32_t(uint32_t(mTimingCurrentTime(core_->timing)) - counted_); }
  int64_t Second() const { return core_->timingFrequency(core_); }
  int64_t Frame() const { return core_->timingFrequency(core_) / core_->frequency(core_) * int64_t(core_->frameCycles(core_)); }
  double Rate() const { return double(core_->frequency(core_)) / core_->frameCycles(core_); }

  void Hold(const Pads::Port& pad)
  {
    const auto held = [&](SDL_GamepadButton button) { return pad.buttons >> button & 1; };
    uint32_t keys = 0;
    keys |= uint32_t(held(SDL_GAMEPAD_BUTTON_EAST) || held(SDL_GAMEPAD_BUTTON_NORTH)) << 0; // A
    keys |= uint32_t(held(SDL_GAMEPAD_BUTTON_SOUTH) || held(SDL_GAMEPAD_BUTTON_WEST)) << 1; // B
    keys |= held(SDL_GAMEPAD_BUTTON_BACK) << 2;
    keys |= held(SDL_GAMEPAD_BUTTON_START) << 3;
    keys |= uint32_t(held(SDL_GAMEPAD_BUTTON_DPAD_RIGHT) || pad.axes[0] > STEER) << 4;
    keys |= uint32_t(held(SDL_GAMEPAD_BUTTON_DPAD_LEFT) || pad.axes[0] < -STEER) << 5;
    keys |= uint32_t(held(SDL_GAMEPAD_BUTTON_DPAD_UP) || pad.axes[1] < -STEER) << 6;
    keys |= uint32_t(held(SDL_GAMEPAD_BUTTON_DPAD_DOWN) || pad.axes[1] > STEER) << 7;
    if (Advance())
    {
      keys |= uint32_t(held(SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER) || pad.buttons & Pads::RIGHT_TRIGGER) << 8;
      keys |= uint32_t(held(SDL_GAMEPAD_BUTTON_LEFT_SHOULDER) || pad.buttons & Pads::LEFT_TRIGGER) << 9;
    }
    core_->setKeys(core_, keys);
    // Games that are tilted or turned: the right stick
    tilt_.x = int32_t(pad.axes[2]) << 16;
    tilt_.y = int32_t(pad.axes[3]) << 16;
    tilt_.turn = int32_t(pad.axes[2]) << 15;
  }

  // Until something may have happened: a line of the screen at most
  void RunABit()
  {
    // Else a console that waits for an interrupt goes on until it comes
    (Advance() ? Gba()->earlyExit : Gb()->earlyExit) = true;
    core_->runLoop(core_);
    SetTotal(Time());
    if (const uint32_t frame = core_->frameCounter(core_); frame != frame_)
    {
      frame_ = frame;
      Finished();
    }
    if (mAudioBuffer* sound = core_->getAudioBuffer(core_); !heard_ && mAudioBufferAvailable(sound) > 4096) mAudioBufferClear(sound);
  }

  void Finished()
  {
    for (int y = 0; y < size_.height; ++y)
      for (int x = 0; x < size_.width; ++x)
      {
        const uint32_t c = buffer_[size_t(y) * MOST_WIDE + size_t(x)];
        shown_[size_t(y) * size_t(size_.width) + size_t(x)] = (c & 0xFF) << 16 | (c & 0xFF00) | (c >> 16 & 0xFF);
      }
    const bool ready = Advance() && Gba()->sio.mode == GBA_SIO_MULTI && GBASIOMultiplayerIsIrq(Gba()->sio.siocnt) &&
                       Gba()->memory.io[GBA_REG(IE)] & 1 << GBA_IRQ_SIO;
    const bool waits = !Advance() && (Gb()->memory.io[GB_REG_SC] & 0x81) == 0x80;
    if (used_ || ready || waits) busy_ = std::min(busy_ + 1, FRAMES_WANTED), idle_ = 0;
    else if (++idle_ > 30) busy_ = 0;
    used_ = 0;
    if (busy_ == FRAMES_WANTED) wants_ = FRAMES_KEPT;
    else if (wants_) --wants_;
  }
  bool Wants() const { return wants_; }

  void Listen(bool on) { heard_ = on; }
  Picture Shown() const { return {shown_.data(), size_.width, size_.height, size_.width, 1, double(size_.height)}; }
  int SoundRate() const { return int(core_->audioSampleRate(core_)); }
  void TakeSound(std::vector<int16_t>* to)
  {
    mAudioBuffer* const sound = core_->getAudioBuffer(core_);
    const size_t count = mAudioBufferAvailable(sound);
    to->resize(count * 2);
    if (count) mAudioBufferRead(sound, to->data(), count);
  }
  Rumble Shaking() const
  {
    const uint16_t strength = uint16_t(std::clamp(rumble_.value, 0.0f, 1.0f) * 0xFFFF);
    return {strength, strength};
  }

  void SetTime(int64_t seconds, int offset)
  {
    time_ = seconds + (Advance() ? offset : 0);
    time_at_ = Time();
  }
  int64_t Now() const { return time_ + (Time() - time_at_) / Second(); }

  std::vector<uint8_t> Battery() const
  {
    if (!keeps_) return {};
    std::vector<uint8_t> all(size_t(std::max<ssize_t>(battery_->size(battery_), 0)));
    battery_->seek(battery_, 0, SEEK_SET);
    if (!all.empty() && battery_->read(battery_, all.data(), all.size()) != ssize_t(all.size())) all.clear();
    return all;
  }

  // ---- states. The core's own has neither the battery's contents, nor what is under way at the port, nor the pictures

  struct Header
  {
    uint32_t mark = 0x31434D50, core = 0, battery = 0, frame = 0;
    int64_t time = 0, now = 0;
    int32_t transfer = -1; // until it ends; -1: there is none
    uint32_t bits = 0, waiting = 0, period = 0;
    uint16_t incoming[4] = {};
    uint16_t control = 0, lines = 0; // the port's, as a game reads them
    int32_t used = 0, busy = 0, idle = 0, wants = 0;
  };

  void Save(std::vector<uint8_t>* state)
  {
    Header header;
    if (!Advance()) Settle();
    const std::vector<uint8_t> battery = Battery();
    header.core = uint32_t(core_->stateSize(core_));
    header.battery = uint32_t(battery.size());
    header.frame = frame_;
    header.time = Time();
    header.now = time_ * Second() + (Time() - time_at_);
    mTimingEvent* const event = Transfer();
    if (mTimingIsScheduled(Timing(), event)) header.transfer = std::max(mTimingUntil(Timing(), event), 0);
    if (Advance()) header.control = Gba()->sio.siocnt, header.lines = Gba()->sio.rcnt;
    else header.bits = uint32_t(Gb()->sio.remainingBits), header.waiting = Gb()->sio.pendingSB, header.period = uint32_t(Gb()->sio.period);
    std::memcpy(header.incoming, incoming_, sizeof incoming_);
    header.used = used_, header.busy = busy_, header.idle = idle_, header.wants = wants_;
    const size_t at = state->size();
    state->resize(at + sizeof header + header.core + battery.size());
    std::memcpy(state->data() + at, &header, sizeof header);
    // (aligned, as the core writes whole numbers)
    std::vector<uint64_t> own((header.core + 7) / 8);
    core_->saveState(core_, own.data());
    std::memcpy(state->data() + at + sizeof header, own.data(), header.core);
    std::copy(battery.begin(), battery.end(), state->begin() + long(at + sizeof header + header.core));
    // The one that is shown, and the one that is being drawn
    const auto* shown = reinterpret_cast<const uint8_t*>(shown_.data());
    state->insert(state->end(), shown, shown + shown_.size() * 4);
    for (int y = 0; y < size_.height; ++y)
    {
      const auto* row = reinterpret_cast<const uint8_t*>(&buffer_[size_t(y) * MOST_WIDE]);
      state->insert(state->end(), row, row + size_.width * 4);
    }
  }

  // Reads one from `at` on, and moves that past it
  bool Load(const std::vector<uint8_t>& state, size_t* at)
  {
    Header header;
    if (state.size() < *at || state.size() - *at < sizeof header) return false;
    std::memcpy(&header, state.data() + *at, sizeof header);
    const uint64_t left = state.size() - *at - sizeof header;
    if (header.mark != Header().mark || header.core != core_->stateSize(core_) || header.battery > MOST_BATTERY ||
        uint64_t(header.core) + header.battery + shown_.size() * 8 > left)
      return false;
    std::vector<uint64_t> own((header.core + 7) / 8);
    std::memcpy(own.data(), state.data() + *at + sizeof header, header.core);
    const uint8_t* const battery = state.data() + *at + sizeof header + header.core;
    loading_ = true;
    bool good = core_->loadState(core_, own.data());
    if (good && header.battery)
    {
      if (ssize_t(header.battery) == battery_->size(battery_))
      {
        battery_->seek(battery_, 0, SEEK_SET);
        good = battery_->write(battery_, battery, header.battery) == ssize_t(header.battery);
      }
      else good = core_->savedataRestore(core_, battery, header.battery, true);
    }
    mTimingEvent* const event = Transfer();
    mTimingDeschedule(Timing(), event);
    if (header.transfer >= 0) mTimingSchedule(Timing(), event, std::min(header.transfer, 1 << 24));
    if (Advance()) Gba()->sio.siocnt = header.control, Gba()->sio.rcnt = header.lines;
    else
    {
      Gb()->sio.remainingBits = int(std::min<uint32_t>(header.bits, 8));
      Gb()->sio.pendingSB = uint8_t(header.waiting);
      Gb()->sio.period = int32_t(std::clamp<uint32_t>(header.period, 4, 4096));
    }
    loading_ = false;
    std::memcpy(incoming_, header.incoming, sizeof incoming_);
    used_ = header.used, busy_ = header.busy, idle_ = header.idle, wants_ = header.wants;
    SetTotal(header.time);
    time_ = header.now / Second(), time_at_ = Time() - header.now % Second();
    frame_ = core_->frameCounter(core_);
    *at += sizeof header + header.core + header.battery;
    std::memcpy(shown_.data(), state.data() + *at, shown_.size() * 4);
    *at += shown_.size() * 4;
    for (int y = 0; y < size_.height; ++y, *at += size_t(size_.width) * 4)
      std::memcpy(&buffer_[size_t(y) * MOST_WIDE], state.data() + *at, size_t(size_.width) * 4);
    return good;
  }

  // The clock at which consoles that are joined meet
  void SetClock(int64_t time)
  {
    time_at_ += time - Time();
    SetTotal(time);
  }

  // The event at which a transfer, or a bit of it, ends
  mTimingEvent* Transfer() const { return Advance() ? &Gba()->sio.completeEvent : &Gb()->sio.event; }

  void Join(Port* port) { port_ = port; }
  void Count() { ++used_; }
  uint16_t (&Incoming())[4] { return incoming_; }
  uint32_t Incoming32() const { return incoming_[0] | uint32_t(incoming_[1]) << 16; }

private:
  static constexpr int MOST_WIDE = 256, MOST_HIGH = 224, STEER = 16000;
  static constexpr uint32_t MOST_BATTERY = 1u << 20;

  // The core counts in 32 bits
  void SetTotal(int64_t time)
  {
    time_past_ = time;
    counted_ = uint32_t(mTimingCurrentTime(core_->timing));
  }

  // A Game Boy's state can only be taken between two instructions
  void Settle()
  {
    while (Gb()->cpu->executionState != SM83_CORE_FETCH) core_->step(core_);
  }

  void Green()
  {
    static const uint32_t shades[4] = {0xC4CFA1, 0x8B956D, 0x4D533C, 0x1F1F1F};
    for (int i = 0; i < 12; ++i)
    {
      char name[16];
      std::snprintf(name, sizeof name, "gb.pal[%d]", i);
      mCoreConfigSetDefaultUIntValue(&core_->config, name, shades[i % 4]);
    }
    core_->loadConfig(core_, &core_->config);
  }

  void ControlWritten(uint8_t value)
  {
    if (loading_ || (value & 0x81) != 0x81) return;
    ++used_;
    if (port_) port_->Started(*this);
  }

  struct Clock
  {
    mRTCSource d;
    Console* console;
  };
  struct Tilt
  {
    mRotationSource d;
    int32_t x = 0, y = 0, turn = 0;
  };
  struct Shaker
  {
    mRumbleIntegrator d;
    float value = 0;
  };
  struct GbPort
  {
    GBSIODriver d;
    Console* console;
  };
  struct GbaPort
  {
    GBASIODriver d;
    Console* console;
  };

  System system_;
  Contents game_;
  mCore* core_ = nullptr;
  VFile* battery_ = nullptr; // the core closes it
  bool keeps_ = true;        // the cartridge has one
  Clock clock_{};
  Tilt tilt_{};
  Shaker rumble_{};
  GbPort gb_port_{};
  GbaPort gba_port_{};
  Port* port_ = nullptr;
  std::vector<uint32_t> buffer_, shown_;
  Sizes size_{};
  uint32_t frame_ = 0;
  uint32_t counted_ = 0;
  int64_t time_past_ = 0, time_ = 0, time_at_ = 0;
  uint16_t incoming_[4] = {};
  int used_ = 0, busy_ = 0, idle_ = 0, wants_ = 0;
  bool loading_ = false, heard_ = true;
};

class Handheld : public Core
{
public:
  explicit Handheld(const CoreSetup& setup) : console_(setup) {}
  bool Start(const CoreSetup& setup, std::string* why)
  {
    if (!console_.Start(setup, why)) return false;
    until_ = console_.Time();
    return true;
  }

  void RunFrame(const Pads& pads) override
  {
    console_.Hold(pads.port[0]);
    // By time, not by the picture: a game can turn that off
    for (until_ += console_.Frame(); console_.Time() < until_;) console_.RunABit();
  }
  Picture Shown() override { return console_.Shown(); }
  void TakeSound(std::vector<int16_t>* to) override { console_.TakeSound(to); }
  int SoundRate() const override { return console_.SoundRate(); }
  double Rate() const override { return console_.Rate(); }
  Rumble Shaking(int port) override { return port ? Rumble() : console_.Shaking(); }
  bool SaveState(std::vector<uint8_t>* state) override
  {
    state->clear();
    console_.Save(state);
    PutNumber(state, uint64_t(until_));
    return true;
  }
  bool LoadState(const std::vector<uint8_t>& state) override
  {
    size_t at = 0;
    const bool good = console_.Load(state, &at) && state.size() - at >= 8;
    // Never far from where the console is, whatever the state says
    const int64_t time = console_.Time();
    until_ = good ? std::clamp(int64_t(GetNumber(state, at)), time - console_.Frame(), time + console_.Frame()) : time;
    return good;
  }
  std::vector<uint8_t> Battery() override { return console_.Battery(); }
  void SetTime(int64_t seconds, int offset) override { console_.SetTime(seconds, offset); }
  bool WantsCable() override { return console_.Wants(); }

private:
  Console console_;
  int64_t until_ = 0;
};

class CableOf : public Cable, private Port
{
public:
  bool Start(const std::vector<CoreSetup>& consoles, int mine, std::string* why)
  {
    mine_ = mine;
    for (const CoreSetup& setup : consoles)
    {
      consoles_.push_back(std::make_unique<Console>(setup));
      if (!consoles_.back()->Start(setup, why)) return false;
      consoles_.back()->Join(this);
      consoles_.back()->Listen(int(consoles_.size()) - 1 == mine);
    }
    Meet();
    return true;
  }

  void RunFrame(const Pads& pads) override
  {
    for (size_t i = 0; i < consoles_.size(); ++i)
      if (consoles_[i]) consoles_[i]->Hold(pads.port[i]);
    until_ += consoles_[size_t(mine_)]->Frame();
    // Always the one that is furthest behind, so that none is ever more than a line of the screen ahead of another
    for (;;)
    {
      Console* last = nullptr;
      for (const auto& each : consoles_)
        if (each && (!last || each->Time() < last->Time())) last = each.get();
      if (!last || last->Time() >= until_) break;
      last->RunABit();
    }
  }
  Picture Shown() override { return Mine().Shown(); }
  void TakeSound(std::vector<int16_t>* to) override { Mine().TakeSound(to); }
  int SoundRate() const override { return consoles_[size_t(mine_)]->SoundRate(); }
  double Rate() const override { return consoles_[size_t(mine_)]->Rate(); }
  Rumble Shaking(int port) override { return port ? Rumble() : Mine().Shaking(); }
  std::vector<uint8_t> Battery() override { return Mine().Battery(); }
  bool WantsCable() override
  {
    int here = 0, count = 0;
    for (const auto& each : consoles_) here += bool(each), count += each && each->Wants();
    // One that the others have left wants another like one that never had any
    return count > (here > 1 ? 1 : 0);
  }

  bool SaveState(std::vector<uint8_t>* state) override
  {
    state->clear();
    uint8_t here = 0;
    for (size_t i = 0; i < consoles_.size(); ++i) here = uint8_t(here | (consoles_[i] ? 1 << i : 0));
    state->push_back(here);
    for (const auto& each : consoles_)
      if (each) each->Save(state);
    PutNumber(state, uint64_t(until_));
    return true;
  }
  bool LoadState(const std::vector<uint8_t>& state) override
  {
    if (state.empty()) return false;
    size_t at = 1;
    for (size_t i = 0; i < consoles_.size(); ++i)
      if (bool(state[0] >> i & 1) != bool(consoles_[i])) return false;
    for (const auto& each : consoles_)
      if (each && !each->Load(state, &at)) return false;
    if (state.size() - at < 8) return false;
    until_ = std::clamp(int64_t(GetNumber(state, at)), Mine().Time() - Mine().Frame(), Mine().Time() + Mine().Frame());
    return true;
  }

  // As a console without a cable has it
  bool SaveOwn(std::vector<uint8_t>* state) override
  {
    if (!SaveOne(mine_, state)) return false;
    PutNumber(state, uint64_t(Mine().Time()));
    return true;
  }
  bool LoadOwn(const std::vector<uint8_t>& state) override { return consoles_.size() == 1 && LoadOne(0, state); }

  int Consoles() const override { return int(consoles_.size()); }
  int Own() const override { return mine_; }
  bool SaveOne(int console, std::vector<uint8_t>* state) override
  {
    state->clear();
    consoles_[size_t(console)]->Save(state);
    return true;
  }
  bool LoadOne(int console, const std::vector<uint8_t>& state) override
  {
    size_t at = 0;
    const bool good = consoles_[size_t(console)]->Load(state, &at);
    Meet();
    // It may come from a console that had no cable: what it sees of the others is new
    for (const auto& each : consoles_)
    {
      if (!each || !each->Advance()) continue;
      GBASIO& sio = each->Gba()->sio;
      if (sio.mode == GBA_SIO_MULTI) sio.siocnt = GBASIOMultiplayerSetId(sio.siocnt, Number(*each));
      Lines(*each);
    }
    return good;
  }
  void Unplug(int console) override
  {
    if (console == mine_ || console < 0 || console >= int(consoles_.size())) return;
    consoles_[size_t(console)].reset();
    for (const auto& each : consoles_)
      if (each && each->Advance()) Lines(*each);
  }

private:
  Console& Mine() { return *consoles_[size_t(mine_)]; }

  // From here on their clocks show the same
  void Meet()
  {
    until_ = 0;
    for (const auto& each : consoles_)
      if (each) each->SetClock(0);
  }

  // `event` of `console` in so many cycles from the time it is now for `from`
  static void Schedule(Console& console, mTimingEvent* event, const Console& from, int64_t cycles)
  {
    mTimingDeschedule(console.Timing(), event);
    mTimingSchedule(console.Timing(), event, int32_t(std::max<int64_t>(from.Time() + cycles - console.Time(), 1)));
  }

  int Joined(const Console& console) override
  {
    int count = -1;
    for (const auto& each : consoles_) count += bool(each);
    return count;
  }
  int Number(const Console& console) override
  {
    int number = 0;
    for (const auto& each : consoles_)
    {
      if (each.get() == &console) break;
      number += bool(each);
    }
    return number;
  }
  Console* Beside(const Console& console, int step)
  {
    int at = 0;
    while (at < int(consoles_.size()) && consoles_[size_t(at)].get() != &console) ++at;
    for (at += step; at >= 0 && at < int(consoles_.size()); at += step)
      if (consoles_[size_t(at)]) return consoles_[size_t(at)].get();
    return nullptr;
  }

  // ---- Game Boy: two consoles, eight bits at the leading one's pace

  void Started(Console& console) override
  {
    Console* other = Beside(console, 1);
    if (!other) other = Beside(console, -1);
    if (!other) return;
    ::GB &here = *console.Gb(), &there = *other->Gb();
    const uint8_t answer = there.memory.io[GB_REG_SB];
    if ((there.memory.io[GB_REG_SC] & 0x81) != 0x80)
    {
      // It doesn't move its bits along: its line stays as it is
      here.sio.pendingSB = answer & 0x80 ? 0xFF : 0;
      return;
    }
    here.sio.pendingSB = answer;
    there.sio.pendingSB = here.memory.io[GB_REG_SB];
    there.sio.remainingBits = 8;
    // What the same time is to a console at another speed
    there.sio.period = here.sio.period * (2 - here.doubleSpeed) / (2 - there.doubleSpeed);
    Schedule(*other, &there.sio.event, console, here.sio.period * (2 - here.doubleSpeed));
  }

  // ---- Game Boy Advance

  bool All(GBASIOMode mode)
  {
    return std::all_of(consoles_.begin(), consoles_.end(), [&](const auto& each) { return !each || each->Gba()->sio.mode == mode; });
  }

  // What a console can see of the others in its control register
  void Lines(Console& console)
  {
    GBASIO& sio = console.Gba()->sio;
    sio.siocnt = Seen(console, sio.siocnt);
  }
  uint16_t Seen(Console& console, uint16_t value)
  {
    switch (console.Gba()->sio.mode)
    {
      case GBA_SIO_MULTI:
        value = GBASIOMultiplayerSetReady(value, Joined(console) && All(GBA_SIO_MULTI));
        value = GBASIOMultiplayerSetSlave(value, Number(console) || !Joined(console));
        break;
      case GBA_SIO_NORMAL_8:
      case GBA_SIO_NORMAL_32:
      {
        // The line in is the one out of the console before; the first of two hears the second
        Console* from = Beside(console, -1);
        if (!from && Joined(console) == 1) from = Beside(console, 1);
        const bool high = !from || from->Gba()->sio.mode != console.Gba()->sio.mode || GBASIONormalIsIdleSo(from->Gba()->sio.siocnt);
        value = GBASIONormalSetSi(value, high);
        break;
      }
      default: break;
    }
    return value;
  }

  void ModeChanged(Console& console) override
  {
    for (const auto& each : consoles_)
      if (each && each.get() != &console) Lines(*each);
  }

  void ControlWritten(Console& console, uint16_t* value) override
  {
    GBASIO& sio = console.Gba()->sio;
    const uint16_t before = sio.siocnt;
    *value = Seen(console, *value);
    if (!Joined(console)) return;
    if (sio.mode == GBA_SIO_MULTI)
    {
      if (GBASIOMultiplayerIsBusy(*value) && !GBASIOMultiplayerIsBusy(before) && !Number(console)) SendToAll(console, *value);
      return;
    }
    const bool starts = GBASIONormalIsStart(*value) && !GBASIONormalIsStart(before);
    sio.siocnt = *value;
    if (starts && GBASIONormalIsSc(*value)) Exchange(console, *value);
    for (Console* each : {Beside(console, 1), Beside(console, -1)})
      if (each) Lines(*each);
  }

  void SendToAll(Console& console, uint16_t control)
  {
    uint16_t data[4] = {0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF};
    int number = 0;
    for (const auto& each : consoles_)
      if (each) data[number++] = each->Gba()->sio.mode == GBA_SIO_MULTI ? each->Gba()->memory.io[GBA_REG(SIOMLT_SEND)] : 0xFFFF;
    const int32_t cycles = GBASIOTransferCycles(GBA_SIO_MULTI, control, Joined(console));
    for (const auto& each : consoles_)
    {
      if (!each || each->Gba()->sio.mode != GBA_SIO_MULTI) continue;
      ::GBA& gba = *each->Gba();
      std::memcpy(each->Incoming(), data, sizeof data);
      each->Count();
      if (each.get() != &console)
      {
        for (const uint32_t place : {GBA_REG(SIOMULTI0), GBA_REG(SIOMULTI1), GBA_REG(SIOMULTI2), GBA_REG(SIOMULTI3)}) gba.memory.io[place] = 0xFFFF;
        gba.sio.siocnt = GBASIOMultiplayerFillBusy(gba.sio.siocnt);
        gba.sio.rcnt = GBASIORegisterRCNTClearSc(gba.sio.rcnt);
      }
      Schedule(*each, &gba.sio.completeEvent, console, cycles);
    }
  }

  static uint32_t Outgoing(Console& console)
  {
    ::GBA& gba = *console.Gba();
    if (gba.sio.mode == GBA_SIO_NORMAL_8) return gba.memory.io[GBA_REG(SIODATA8)] & 0xFF;
    return gba.memory.io[GBA_REG(SIODATA32_LO)] | uint32_t(gba.memory.io[GBA_REG(SIODATA32_HI)]) << 16;
  }
  static void Give(Console& console, uint32_t data)
  {
    console.Incoming()[0] = uint16_t(data), console.Incoming()[1] = uint16_t(data >> 16);
  }

  // The clock is `console`'s. Its bits go to the one after it, and those of the one before come in; of two, each has the other's
  void Exchange(Console& console, uint16_t control)
  {
    const GBASIOMode mode = console.Gba()->sio.mode;
    const int32_t cycles = GBASIOTransferCycles(mode, control, Joined(console));
    std::vector<std::pair<Console*, uint32_t>> all; // and what goes out of each
    for (const auto& each : consoles_)
    {
      if (!each) continue;
      const GBASIO& sio = each->Gba()->sio;
      const bool moves = each.get() == &console || (sio.mode == mode && !GBASIONormalIsSc(sio.siocnt) && GBASIONormalIsStart(sio.siocnt));
      const uint32_t still = sio.mode == mode && !GBASIONormalIsIdleSo(sio.siocnt) ? 0 : 0xFFFFFFFF;
      all.emplace_back(moves ? each.get() : nullptr, moves ? Outgoing(*each) : still);
    }
    for (size_t i = 0; i < all.size(); ++i)
    {
      if (!all[i].first) continue;
      Give(*all[i].first, i ? all[i - 1].second : all.size() == 2 ? all[1].second : 0xFFFFFFFF);
      Schedule(*all[i].first, &all[i].first->Gba()->sio.completeEvent, console, cycles);
      all[i].first->Count();
    }
  }

  std::vector<std::unique_ptr<Console>> consoles_; // null: unplugged
  int mine_ = 0;
  int64_t until_ = 0;
};

} // namespace

std::unique_ptr<Core> MakeHandheld(const CoreSetup& setup, std::string* why)
{
  auto core = std::make_unique<Handheld>(setup);
  if (!core->Start(setup, why)) return nullptr;
  return core;
}

int MostOnCable(System system)
{
  return system == System::GameBoyAdvance ? CABLE_CONSOLES : system == System::GameBoy || system == System::GameBoyColor ? 2 : 0;
}

std::unique_ptr<Cable> MakeCable(const std::vector<CoreSetup>& consoles, int mine, std::string* why)
{
  auto cable = std::make_unique<CableOf>();
  if (!cable->Start(consoles, mine, why)) return nullptr;
  return cable;
}

} // namespace pogue
