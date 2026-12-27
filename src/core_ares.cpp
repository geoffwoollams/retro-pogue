#include "ares/machine.h"

#include <cstring>

namespace pogue {
namespace {

Ares* s_awake;

struct Header
{
  uint32_t mark = 0, console = 0, width = 0, height = 0;
  double pixel = 0, lines = 0;
};

} // namespace

Ares::~Ares()
{
  if (s_awake == this) Unload();
}

bool Ares::Start(const CoreSetup& setup, std::string* why)
{
  setup_ = setup;
  saves_ = UnpackSaves(setup.battery, main_);
  setup_.battery.clear();
  if (s_awake) s_awake->Sleep();
  s_awake = this, ares::platform = this;
  if (!Load(why))
  {
    Unload();
    return false;
  }
  root_->power(false), Powered();
  pixels_.assign(size_t(picture_.width) * size_t(picture_.height), 0xFF000000);
  picture_.pixels = pixels_.data();
  return true;
}

bool Ares::SameGame(const Ares& other) const
{
  return setup_.system == other.setup_.system && setup_.region == other.setup_.region && (setup_.game == other.setup_.game || *setup_.game == *other.setup_.game);
}

// The other's console, with all that is plugged into it, for a state of this one's
void Ares::Take(Ares& other)
{
  root_ = std::move(other.root_);
  controls_ = std::move(other.controls_);
  streams_ = std::move(other.streams_);
  kept_ = std::move(other.kept_);
  system_pak_ = std::move(other.system_pak_), cartridge_pak_ = std::move(other.cartridge_pak_);
  rate_ = other.rate_, main_ = other.main_;
  other.controls_.clear(), other.streams_.clear(), other.kept_.clear();
  s_awake = this, ares::platform = this;
}

bool Ares::Wake()
{
  if (s_awake == this) return true;
  Ares* const other = s_awake;
  if (other)
  {
    other->SaveState(&other->asleep_);
    other->ReadSaves();
  }
  if (other && SameGame(*other)) Take(*other);
  else
  {
    if (other) other->Unload();
    s_awake = this, ares::platform = this;
    std::string why;
    if (!Load(&why)) return Log("error core: %s", why.c_str()), false;
    root_->power(false), Powered();
  }
  const std::vector<uint8_t> state = std::move(asleep_);
  asleep_.clear();
  return LoadState(state);
}

void Ares::Sleep()
{
  SaveState(&asleep_);
  ReadSaves();
  Unload();
}

void Ares::Unload()
{
  if (root_) root_->unload();
  controls_.clear();
  streams_.clear();
  root_.reset();
  kept_.clear();
  system_pak_.reset(), cartridge_pak_.reset();
  if (s_awake == this) s_awake = nullptr;
}

void Ares::RunFrame(const Pads& pads)
{
  if (!Wake()) return;
  pads_ = pads;
  root_->run();
  ++frames_;
  if (const char* trouble = Trouble())
  {
    static bool said;
    if (!said) said = true, Log("error core: %s", trouble);
  }
}

bool Ares::SaveState(std::vector<uint8_t>* state)
{
  if (!Wake()) return false;
  Ready();
  const nall::serializer console = root_->serialize();
  Header header;
  header.mark = Mark(), header.console = uint32_t(console.size());
  header.width = uint32_t(picture_.width), header.height = uint32_t(picture_.height), header.pixel = picture_.pixel, header.lines = picture_.lines;
  const size_t pixels = size_t(picture_.width) * size_t(picture_.height) * 4;
  const std::vector<uint8_t> more = More();
  state->resize(sizeof header + console.size() + pixels);
  std::memcpy(state->data(), &header, sizeof header);
  std::memcpy(state->data() + sizeof header, console.data(), console.size());
  if (pixels) std::memcpy(state->data() + sizeof header + console.size(), pixels_.data(), pixels);
  state->insert(state->end(), more.begin(), more.end());
  return true;
}

bool Ares::LoadState(const std::vector<uint8_t>& state)
{
  Header header;
  if (state.size() < sizeof header) return false;
  std::memcpy(&header, state.data(), sizeof header);
  if (header.mark != Mark() || header.width > 4096 || header.height > 4096 || !(header.pixel > 0.1 && header.pixel < 10) || !(header.lines >= 0 && header.lines < 4096)) return false;
  const size_t pixels = size_t(header.width) * header.height;
  const uint64_t before = uint64_t(sizeof header) + header.console + pixels * 4;
  if (before != state.size() && before + More().size() != state.size()) return false;
  if (!Wake()) return false;
  // It reads as much as this console has, so another size is another console's
  Ready();
  const nall::serializer now = root_->serialize();
  const std::vector<uint8_t> more_now = More();
  if (now.size() != header.console) return false;
  nall::serializer console(state.data() + sizeof header, header.console);
  if (!root_->unserialize(console))
  {
    nall::serializer back(now.data(), now.size());
    root_->unserialize(back);
    PutMore(more_now);
    return false;
  }
  Loaded();
  PutMore({state.begin() + ptrdiff_t(before), state.end()});
  pixels_.resize(pixels);
  if (pixels) std::memcpy(pixels_.data(), state.data() + sizeof header + header.console, pixels * 4);
  picture_ = {pixels_.data(), int(header.width), int(header.height), int(header.width), header.pixel, header.lines};
  sound_.clear();
  return true;
}

void Ares::ReadSaves()
{
  root_->save();
  for (const auto& [kind, where] : kept_)
    if (auto file = where.first->read(where.second)) saves_[kind].assign(file->data(), file->data() + file->size());
}

std::vector<uint8_t> Ares::Battery()
{
  if (s_awake == this) ReadSaves();
  return PackSaves(saves_, main_);
}

void Ares::Keep(Pak pak, const nall::string& file, size_t size, const std::string& kind)
{
  pak->append(file, size);
  auto made = pak->write(file);
  if (const auto it = saves_.find(kind); it != saves_.end() && !it->second.empty())
  {
    std::memcpy(made->data(), it->second.data(), std::min<size_t>(size, it->second.size()));
    made->setAttribute("loaded", true);
  }
  kept_.push_back({kind, {pak, file}});
}

void Ares::Plug(ares::Node::Port port, int number, const char* what)
{
  if (!port) return;
  auto device = port->allocate(what);
  port->connect();
  if (!device) return;
  for (auto& node : device->find<ares::Node::Input::Input>()) controls_[node.get()] = {number, node->name()};
}

auto Ares::attach(ares::Node::Object node) -> void
{
  if (auto stream = node->cast<ares::Node::Audio::Stream>())
  {
    streams_.push_back(stream);
    stream->setResamplerFrequency(SoundRate());
  }
}

auto Ares::detach(ares::Node::Object node) -> void
{
  if (auto stream = node->cast<ares::Node::Audio::Stream>()) std::erase(streams_, stream);
  controls_.erase(reinterpret_cast<ares::Core::Object*>(node.get()));
}

auto Ares::pak(ares::Node::Object node) -> std::shared_ptr<nall::vfs::directory>
{
  if (auto own = PakOf(node)) return own;
  return node->cast<ares::Node::System>() ? system_pak_ : cartridge_pak_;
}

auto Ares::video(ares::Node::Video::Screen, const u32* data, u32 pitch, u32 width, u32 height) -> void
{
  Draw(data, pitch / 4, width, height);
  picture_.pixels = pixels_.data(), picture_.stride = picture_.width;
}

auto Ares::audio(ares::Node::Audio::Stream) -> void
{
  while (!streams_.empty())
  {
    for (const auto& stream : streams_)
      if (!stream->pending()) return;
    double both[2] = {};
    for (const auto& stream : streams_)
    {
      double one[2] = {};
      const bool mono = stream->read(one) == 1;
      both[0] += one[0], both[1] += one[mono ? 0 : 1];
    }
    // (a console that sleeps and wakes, as in a test, doesn't take sound)
    if (sound_.size() > 48000) sound_.clear();
    for (const double sample : both) sound_.push_back(int16_t(std::clamp(sample, -1.0, 1.0) * 32767));
  }
}

auto Ares::input(ares::Node::Input::Input node) -> void
{
  const auto it = controls_.find(node.get());
  if (it != controls_.end()) return Held(pads_.port[it->second.port], it->second.name, node);
  // Plugged into the controller since
  if (auto motor = node->cast<ares::Node::Input::Rumble>())
    for (const auto& [other, control] : controls_)
      if (auto parent = node->parent().lock(); parent && other->parent().lock() == parent)
      {
        shaking_[control.port] = {uint16_t(motor->strongValue()), uint16_t(motor->weakValue())};
        break;
      }
}

std::unique_ptr<Core> MakeAres(const CoreSetup& setup, std::string* why)
{
  std::unique_ptr<Ares> core = setup.system == System::Nintendo64 ? NewNintendo64() : NewMegaDrive();
  if (!core->Start(setup, why)) return nullptr;
  return core;
}

} // namespace pogue
