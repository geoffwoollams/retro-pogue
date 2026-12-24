#include "core.h"

#include <cstring>

namespace pogue {

std::unique_ptr<Core> MakeCore(const CoreSetup& setup, std::string* why)
{
  switch (setup.system)
  {
    case System::GameBoy:
    case System::GameBoyColor:
    case System::GameBoyAdvance: return MakeHandheld(setup, why);
    case System::Nes:
    case System::Snes:
    case System::MasterSystem: return MakeNintendo(setup, why);
    case System::MegaDrive:
    case System::Nintendo64: return MakeAres(setup, why);
    default: break;
  }
  *why = "no such console";
  return nullptr;
}

int MostPlayers(System system)
{
  switch (system)
  {
    case System::Nes: case System::Nintendo64: return 4;
    case System::Snes: return 5;
    case System::MegaDrive: case System::MasterSystem: return 2;
    default: return 1;
  }
}

namespace {

constexpr char TRAILER[8] = {'P', 'O', 'G', 'U', 'E', 'S', 'A', 'V'};
constexpr size_t KIND = 16;

void PutNumber(std::vector<uint8_t>* to, size_t number)
{
  for (int i = 0; i < 4; ++i) to->push_back(uint8_t(number >> 8 * i));
}

size_t NumberAt(const std::vector<uint8_t>& file, size_t at)
{
  return size_t(file[at]) | size_t(file[at + 1]) << 8 | size_t(file[at + 2]) << 16 | size_t(file[at + 3]) << 24;
}

} // namespace

std::vector<uint8_t> PackSaves(const std::map<std::string, std::vector<uint8_t>>& parts, const std::string& main)
{
  std::vector<uint8_t> file;
  if (const auto it = parts.find(main); it != parts.end()) file = it->second;
  const size_t size = file.size();
  bool more = false;
  for (const auto& [kind, contents] : parts)
  {
    if (kind == main || contents.empty()) continue;
    char name[KIND] = {};
    std::memcpy(name, kind.data(), std::min(kind.size(), KIND - 1));
    file.insert(file.end(), name, name + KIND);
    PutNumber(&file, contents.size());
    file.insert(file.end(), contents.begin(), contents.end());
    more = true;
  }
  if (more)
  {
    PutNumber(&file, size);
    file.insert(file.end(), TRAILER, TRAILER + sizeof TRAILER);
  }
  return file;
}

std::map<std::string, std::vector<uint8_t>> UnpackSaves(const std::vector<uint8_t>& file, const std::string& main)
{
  std::map<std::string, std::vector<uint8_t>> parts;
  size_t end = file.size();
  if (end >= sizeof TRAILER + 4 && !std::memcmp(file.data() + end - sizeof TRAILER, TRAILER, sizeof TRAILER))
  {
    const size_t size = NumberAt(file, end - sizeof TRAILER - 4);
    const size_t last = end - sizeof TRAILER - 4;
    if (size <= last)
    {
      for (size_t at = size; last - at >= KIND + 4;)
      {
        const std::string kind(reinterpret_cast<const char*>(file.data() + at), strnlen(reinterpret_cast<const char*>(file.data() + at), KIND));
        const size_t length = NumberAt(file, at + KIND);
        at += KIND + 4;
        if (length > last - at) break;
        parts[kind].assign(file.begin() + long(at), file.begin() + long(at + length));
        at += length;
      }
      end = size;
    }
  }
  if (end) parts[main].assign(file.begin(), file.begin() + long(end));
  return parts;
}

} // namespace pogue
