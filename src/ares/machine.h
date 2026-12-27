// The consoles of ares. All of one is in variables that are there once, so of several cores only one is awake, with the console
// in it, and the others sleep, each with its console's state
#pragma once

#include "../core.h"

#include <ares/ares.hpp>

#include <map>

namespace pogue {

class Ares : public Core, protected ares::Platform
{
public:
  ~Ares() override;
  bool Start(const CoreSetup& setup, std::string* why);

  void RunFrame(const Pads& pads) override;
  Picture Shown() override { return picture_; }
  void TakeSound(std::vector<int16_t>* to) override { to->clear(), to->swap(sound_); }
  int SoundRate() const override { return 48000; }
  double Rate() const override { return rate_; }
  Rumble Shaking(int port) override { return port >= 0 && port < 4 ? shaking_[port] : Rumble(); }
  void SetTime(int64_t seconds, int offset) override { setup_.time = seconds, setup_.time_offset = offset, frames_ = 0; }
  bool SaveState(std::vector<uint8_t>* state) override;
  bool LoadState(const std::vector<uint8_t>& state) override;
  std::vector<uint8_t> Battery() override;

protected:
  using Pak = std::shared_ptr<nall::vfs::directory>;
  struct Control // a button, a stick's direction or a motor of a controller
  {
    int port;
    nall::string name;
  };

  // What is different for each console. Load puts it together, with the cartridge in it and controllers plugged in
  virtual bool Load(std::string* why) = 0;
  virtual void Held(const Pads::Port& pad, const nall::string& name, ares::Node::Input::Input node) = 0;
  virtual void Draw(const u32* data, u32 pitch, u32 width, u32 height) = 0;
  virtual void Powered() {} // it was just switched on
  virtual void Ready() {}   // before the console's state is taken
  virtual void Loaded() {}  // after one was put in
  // What the console's own state leaves out. Empty: it is from before this was kept
  virtual std::vector<uint8_t> More() { return {}; }
  virtual void PutMore(const std::vector<uint8_t>& more) {}
  virtual uint32_t Mark() const = 0;
  virtual const char* Trouble() { return nullptr; }

  void Plug(ares::Node::Port port, int number, const char* what);
  // A part of the save, with what the battery's file has for it
  void Keep(Pak pak, const nall::string& file, size_t size, const std::string& kind);

  CoreSetup setup_;
  std::string main_; // the part of the save that is first in its file
  std::map<std::string, std::vector<uint8_t>> saves_;
  std::vector<std::pair<std::string, std::pair<Pak, nall::string>>> kept_;
  Pak system_pak_, cartridge_pak_;
  ares::Node::System root_;
  std::vector<uint32_t> pixels_;
  Picture picture_;
  double rate_ = 60;
  Rumble shaking_[4];

private:
  auto attach(ares::Node::Object node) -> void override;
  auto detach(ares::Node::Object node) -> void override;
  auto pak(ares::Node::Object node) -> std::shared_ptr<nall::vfs::directory> override;
  auto video(ares::Node::Video::Screen, const u32* data, u32 pitch, u32 width, u32 height) -> void override;
  auto audio(ares::Node::Audio::Stream) -> void override;
  auto input(ares::Node::Input::Input) -> void override;
  auto time() -> s64 override { return setup_.time + setup_.time_offset + int64_t(double(frames_) / rate_); }
  virtual Pak PakOf(ares::Node::Object node) { return {}; }

  bool Wake();
  bool SameGame(const Ares& other) const;
  void Take(Ares& other);
  void Sleep();
  void Unload();
  void ReadSaves();

  std::vector<uint8_t> asleep_;
  std::map<ares::Core::Object*, Control> controls_;
  std::vector<ares::Node::Audio::Stream> streams_;
  std::vector<int16_t> sound_;
  Pads pads_;
  int64_t frames_ = 0;
};

std::unique_ptr<Ares> NewMegaDrive();
std::unique_ptr<Ares> NewNintendo64();

} // namespace pogue
