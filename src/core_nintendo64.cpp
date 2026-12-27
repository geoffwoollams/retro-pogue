#include "ares/machine.h"
#include "ares/lists.h"

#include <n64/n64.hpp>

#include <cstdio>
#include <cstring>

namespace pogue {
namespace lists {
#include <mia/medium/nintendo-64.cpp>
}

namespace {

namespace n64 = ares::Nintendo64;

constexpr int STEER = 16000;
constexpr int PORTS = 4;
constexpr size_t PAK = 32768; // what a Controller Pak keeps

class Nintendo64 : public Ares
{
protected:
  uint32_t Mark() const override { return 0x3134364E; }

  bool Load(std::string* why) override
  {
    std::vector<u8> game = *setup_.game;
    lists::Nintendo64 list;
    const nall::string about = list.analyze(game);
    auto document = nall::BML::unserialize(about);
    if (!about || !document) return *why = "the game can't be read", false;
    const bool pal = document["game/region"].string() == "PAL";
    cartridge_pak_ = std::make_shared<nall::vfs::directory>();
    cartridge_pak_->setAttribute("title", "game");
    cartridge_pak_->setAttribute("region", document["game/region"].string());
    cartridge_pak_->setAttribute("id", document["game/id"].string());
    cartridge_pak_->setAttribute("cic", document["game/board/cic"].string());
    cartridge_pak_->append("program.rom", game);
    main_ = "pak1";
    bool own = false;
    for (const auto& [type, file, kind] : {std::tuple{"RTC", "save.rtc", "rtc"}, {"RAM", "save.ram", "ram"}, {"EEPROM", "save.eeprom", "eeprom"}, {"Flash", "save.flash", "flash"}})
    {
      auto node = document[nall::string{"game/board/memory(type=", type, ",content=Save)"}];
      if (!node) continue;
      Keep(cartridge_pak_, file, std::min<size_t>(node["size"].natural(), 1u << 20), kind);
      if (std::strcmp(kind, "rtc")) main_ = kind, own = true;
    }
    system_pak_ = std::make_shared<nall::vfs::directory>();

    ares::Memory::FixedAllocator::wanted = u32(setup_.code_room) << 20;
    const int room = int(ares::Memory::FixedAllocator::get().capacity() >> 20);
    if (!room) return *why = "there is no memory for its compiled program", false;
    if (room < setup_.code_room) Log("warning memory: %d MB for the compiled program, not %d", room, setup_.code_room);
    n64::option("Recompiler", "true");
    n64::vulkan.enable = true;
    n64::vulkan.pciAddress = ~0u;
    if (unsigned domain, bus, device, function; std::sscanf(setup_.card.c_str(), "%x:%x:%x.%x", &domain, &bus, &device, &function) == 4)
      n64::vulkan.pciAddress = domain << 16 | bus << 8 | device << 3 | function;
    if (!n64::load(root_, pal ? "[Nintendo] Nintendo 64 (PAL)" : "[Nintendo] Nintendo 64 (NTSC)")) return *why = "the console can't be made", false;
    n64::vulkan.load(root_);
    if (!n64::vulkan.implementation) return *why = "Vulkan: no graphics card can draw for this console", false;
    if (auto slot = root_->find<ares::Node::Port>("Cartridge Slot")) slot->allocate(), slot->connect();
    cartridge_pak_->remove(cartridge_pak_->read("program.rom")); // the cartridge has its own copy now
    for (int i = 0; i < PORTS; ++i)
    {
      const nall::string number{i + 1};
      const auto port = root_->find<ares::Node::Port>({"Controller Port ", number});
      const bool shakes = bool(document[{"game/controllers/port", number, "/rpak"}]), keeps = bool(document[{"game/controllers/port", number, "/cpak"}]);
      paks_[i] = std::make_shared<nall::vfs::directory>();
      Plug(port, i, "Gamepad");
      // One of them fits into a controller: what the game keeps goes before what it shakes, unless it has a save of its own
      const bool memory = keeps && !(own && shakes);
      if (memory) Keep(paks_[i], "save.pak", PAK, std::string("pak") + char('1' + i));
      if (auto pak = port->find<ares::Node::Port>("Pak")) pak->allocate(memory ? "Controller Pak" : "Rumble Pak"), pak->connect();
    }
    rate_ = pal ? 50 : 59.94;
    if (!picture_.width) picture_ = {nullptr, 640, pal ? 288 : 240, 640, pal ? 0.6 : 0.5, pal ? 288.0 : 240.0};
    return true;
  }

  Pak PakOf(ares::Node::Object node) override
  {
    if (node->name() != "Gamepad") return {};
    auto port = node->parent().lock();
    const int number = port ? int(port->name().trimLeft("Controller Port ", 1L).natural()) : 0;
    return number >= 1 && number <= PORTS ? paks_[number - 1] : Pak();
  }

  // The console begins with a program of Nintendo's, which isn't here. What it leaves behind is put in place, and the
  // cartridge's own first program, which it would copy to the signal processor's memory, is started
  void Powered() override
  {
    auto &cpu = n64::cpu;
    auto& rom = n64::cartridge.rom;
    const auto word = [&](u32 address) { return u32(rom.read<n64::Word>(address)); };
    const u32 timing = word(0);
    n64::pi.bsd1.latency = timing, n64::pi.bsd1.pulseWidth = timing >> 8, n64::pi.bsd1.pageSize = timing >> 16, n64::pi.bsd1.releaseDuration = timing >> 20;

    n64::pif.state = n64::PIF::Run;
    n64::pif.io.romLockout = 1, n64::pif.io.resetEnabled = 1;
    n64::pif.joyInit();
    n64::pif.ram.fill();
    n64::cic.state = n64::CIC::Run;

    const bool pal = n64::Region::PAL();
    const u32 seed = n64::cic.seed;
    cpu.setControlRegister(12, 0x34000000);
    cpu.setControlRegister(16, 0x0006E463);
    cpu.ipu.r[20].u64 = pal ? 0 : 1; // the television
    cpu.ipu.r[22].u64 = seed;
    cpu.ipu.r[23].u64 = 1;
    cpu.ipu.r[29].u64 = 0xFFFF'FFFF'A400'1FF0ull;
    for (u32 at = 0x40; at < 0x1000; at += 4) n64::rsp.dmem.write<n64::Word>(at, word(at));
    if (const nall::string chip = n64::cartridge.cic(); chip != "CIC-NUS-6105" && chip != "CIC-NUS-7105")
    {
      cpu.ipu.r[11].u64 = 0xFFFF'FFFF'A400'0040ull;
      cpu.pipeline.setPc(0xFFFF'FFFF'A400'0040ull);
      return;
    }
    // This kind reads what Nintendo's program left of itself, so its work is done here: the game's first megabyte to its place in
    // memory, and what games look up there
    const u32 entry = word(8);
    auto& ram = n64::rdram.ram;
    const auto put = [&](u32 address, u32 value) { ram.write<n64::Word>(address, value, n64::RBusDevice::ARES_IPL3); };
    for (u32 at = 0; at < 0x100000 && 0x1000 + at < rom.size; at += 4) put((entry & 0x1FFFFFFF) + at, word(0x1000 + at));
    put(0x300, pal ? 0 : 1), put(0x304, 0), put(0x308, 0xB0000000), put(0x30C, 0), put(0x310, seed), put(0x314, 1);
    put(0x318, ram.size), put(0x3F0, ram.size);
    cpu.scc.count = 0x1184000;
    cpu.pipeline.setPc(u64(s64(s32(entry))));
  }

  void Ready() override { n64::vulkan.finish(); }

  // A state is often made while the game is having something drawn, and that goes on with the settings from before it
  std::vector<uint8_t> More() override
  {
    const auto* from = reinterpret_cast<const uint8_t*>(&n64::vulkan.settings);
    return {from, from + sizeof n64::vulkan.settings};
  }
  void PutMore(const std::vector<uint8_t>& more) override
  {
    n64::vulkan.settings = {};
    if (more.size() == sizeof n64::vulkan.settings) std::memcpy(&n64::vulkan.settings, more.data(), more.size());
  }

  const char* Trouble() override { return n64::vulkan.crashed(); }

  void Held(const Pads::Port& pad, const nall::string& name, ares::Node::Input::Input node) override
  {
    if (auto axis = node->cast<ares::Node::Input::Axis>())
    {
      if (name == "X-Axis") axis->setValue(pad.axes[0]);
      if (name == "Y-Axis") axis->setValue(pad.axes[1]);
      return;
    }
    auto button = node->cast<ares::Node::Input::Button>();
    if (!button) return;
    const auto held = [&](SDL_GamepadButton which) { return bool(pad.buttons >> which & 1); };
    bool on = false;
    if (name == "Up") on = held(SDL_GAMEPAD_BUTTON_DPAD_UP);
    else if (name == "Down") on = held(SDL_GAMEPAD_BUTTON_DPAD_DOWN);
    else if (name == "Left") on = held(SDL_GAMEPAD_BUTTON_DPAD_LEFT);
    else if (name == "Right") on = held(SDL_GAMEPAD_BUTTON_DPAD_RIGHT);
    else if (name == "A") on = held(SDL_GAMEPAD_BUTTON_SOUTH);
    else if (name == "B") on = held(SDL_GAMEPAD_BUTTON_WEST);
    else if (name == "C-Up") on = pad.axes[3] < -STEER || held(SDL_GAMEPAD_BUTTON_NORTH);
    else if (name == "C-Down") on = pad.axes[3] > STEER || held(SDL_GAMEPAD_BUTTON_EAST);
    else if (name == "C-Left") on = pad.axes[2] < -STEER;
    else if (name == "C-Right") on = pad.axes[2] > STEER;
    else if (name == "L") on = held(SDL_GAMEPAD_BUTTON_LEFT_SHOULDER);
    else if (name == "R") on = held(SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER);
    else if (name == "Z") on = pad.buttons & (Pads::LEFT_TRIGGER | Pads::RIGHT_TRIGGER);
    else if (name == "Start") on = held(SDL_GAMEPAD_BUTTON_START);
    button->setValue(on);
  }

  void Draw(const u32* data, u32 pitch, u32 width, u32 height) override
  {
    if (width < 2 || height < 2) return; // nothing shown: the last picture stays
    pixels_.resize(size_t(width) * height);
    for (u32 y = 0; y < height; ++y) std::memcpy(pixels_.data() + size_t(y) * width, data + size_t(y) * pitch, size_t(width) * 4);
    picture_.width = int(width), picture_.height = int(height);
    picture_.pixel = 4.0 / 3 * height / width;
    picture_.lines = height > 300 ? height / 2.0 : height;
    const double lines = (u32(n64::vi.io.halfLinesPerField) + 1) / 2.0, clocks = u32(n64::vi.io.quarterLineDuration) + 1;
    if (const double rate = n64::system.videoFrequency() / (lines * clocks); rate > 40 && rate < 70) rate_ = rate;
  }

private:
  Pak paks_[PORTS];
};

} // namespace

std::unique_ptr<Ares> NewNintendo64() { return std::make_unique<Nintendo64>(); }

} // namespace pogue
