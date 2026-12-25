#include "ares/machine.h"
#include "ares/lists.h"

#include <md/md.hpp>

#include <bit>
#include <cstring>

namespace pogue {
namespace lists {
#include <mia/medium/mega-drive.cpp>
}

namespace {

constexpr int STEER = 16000;

class MegaDrive : public Ares
{
public:
  MegaDrive() { main_ = "ram"; }

protected:
  uint32_t Mark() const override { return 0x3144474D; }

  bool Load(std::string* why) override
  {
    std::vector<u8> game = *setup_.game;
    lists::MegaDrive list;
    const nall::string about = list.analyze(game);
    auto document = nall::BML::unserialize(about);
    if (!about || !document) return *why = "the game can't be read", false;
    cartridge_pak_ = std::make_shared<nall::vfs::directory>();
    cartridge_pak_->setAttribute("title", "game");
    cartridge_pak_->setAttribute("region", document["game/region"].string());
    cartridge_pak_->setAttribute("board", document["game/board"].string());
    cartridge_pak_->setAttribute("bootable", true);
    cartridge_pak_->setAttribute("jcart", (bool)document["game/board(peripheral=J-Cart)"]);
    cartridge_pak_->append("program.rom", game);
    if (auto node = document["game/board/memory(type=RAM,content=Save)"])
    {
      Keep(cartridge_pak_, "save.ram", std::min<size_t>(node["size"].natural(), 1u << 20), "ram");
      auto file = cartridge_pak_->read("save.ram");
      file->setAttribute("mode", node["mode"].string());
      file->setAttribute("address", node["address"].natural());
      file->setAttribute("enable", node["enable"].boolean());
    }
    if (auto node = document["game/board/memory(type=EEPROM,content=Save)"])
    {
      main_ = "eeprom";
      Keep(cartridge_pak_, "save.eeprom", std::min<size_t>(node["size"].natural(), 1u << 20), "eeprom");
      auto file = cartridge_pak_->read("save.eeprom");
      for (const char* name : {"address", "rsda", "wsda", "wscl"}) file->setAttribute(name, node[name].natural());
      file->setAttribute("mode", node["mode"].string());
    }
    system_pak_ = std::make_shared<nall::vfs::directory>();

    const char* const kind = setup_.region == "Europe" ? "[Sega] Mega Drive (PAL)" : setup_.region == "Japan" ? "[Sega] Mega Drive (NTSC-J)" : "[Sega] Mega Drive (NTSC-U)";
    ares::MegaDrive::option("TMSS", "false");
    if (!ares::MegaDrive::load(root_, kind)) return *why = "the console can't be made", false;
    ares::MegaDrive::vdp.screen->setOverscan(false);
    if (auto slot = root_->find<ares::Node::Port>("Cartridge Slot")) slot->allocate(), slot->connect();
    Plug(root_->find<ares::Node::Port>("Controller Port 1"), 0, "Fighting Pad");
    Plug(root_->find<ares::Node::Port>("Controller Port 2"), 1, "Fighting Pad");
    // 3420 clocks a line, of 262 or 313 lines
    rate_ = ares::MegaDrive::system.frequency() / 3420 / (setup_.region == "Europe" ? 313 : 262);
    if (!picture_.width) picture_ = {nullptr, 320, 224, 320, 1, 224};
    return true;
  }

  void Held(const Pads::Port& pad, const nall::string& name, ares::Node::Input::Input node) override
  {
    auto button = node->cast<ares::Node::Input::Button>();
    if (!button) return;
    const auto held = [&](SDL_GamepadButton which) { return bool(pad.buttons >> which & 1); };
    bool on = false;
    if (name == "Up") on = held(SDL_GAMEPAD_BUTTON_DPAD_UP) || pad.axes[1] < -STEER;
    else if (name == "Down") on = held(SDL_GAMEPAD_BUTTON_DPAD_DOWN) || pad.axes[1] > STEER;
    else if (name == "Left") on = held(SDL_GAMEPAD_BUTTON_DPAD_LEFT) || pad.axes[0] < -STEER;
    else if (name == "Right") on = held(SDL_GAMEPAD_BUTTON_DPAD_RIGHT) || pad.axes[0] > STEER;
    else if (name == "A") on = held(SDL_GAMEPAD_BUTTON_WEST);
    else if (name == "B") on = held(SDL_GAMEPAD_BUTTON_SOUTH);
    else if (name == "C") on = held(SDL_GAMEPAD_BUTTON_EAST);
    else if (name == "X") on = held(SDL_GAMEPAD_BUTTON_LEFT_SHOULDER);
    else if (name == "Y") on = held(SDL_GAMEPAD_BUTTON_NORTH);
    else if (name == "Z") on = held(SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER);
    else if (name == "Mode") on = held(SDL_GAMEPAD_BUTTON_BACK);
    else if (name == "Start") on = held(SDL_GAMEPAD_BUTTON_START);
    button->setValue(on);
  }

  void Draw(const u32* data, u32 pitch, u32 width, u32 height) override
  {
    // Four of its dots are a pixel, or five
    const bool wide = ares::MegaDrive::vdp.h40();
    const u32 step = wide ? 4 : 5;
    const int columns = int(width / step), rows = int(height);
    pixels_.resize(size_t(columns) * size_t(rows));
    uint32_t* to = pixels_.data();
    for (u32 y = 0; y < height; ++y)
      for (u32 x = 0; x < u32(columns); ++x) *to++ = data[y * pitch + x * step];
    const bool pal = setup_.region == "Europe";
    const bool twice = rows > 300;
    picture_.width = columns, picture_.height = rows, picture_.lines = twice ? rows / 2 : rows;
    picture_.pixel = (pal ? 41.0 / 37 : 32.0 / 35) * step / 4 * (twice ? 2 : 1);
  }
};

} // namespace

std::unique_ptr<Ares> NewMegaDrive() { return std::make_unique<MegaDrive>(); }

} // namespace pogue
