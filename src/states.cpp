#include "states.h"

#include "battery.h"

#include <Utilities/miniz.h>
#include <sys/stat.h>

#include <cstring>

namespace pogue::states {

namespace {

// Ahead of the core's own state, compressed
struct Header
{
  char mark[8] = {'R', 'E', 'T', 'R', 'O', 'P', 'O', 'G'};
  uint32_t version = 1;
  uint32_t size = 0;
};

fs::path s_folder;
fs::path File(int slot) { return s_folder / ("slot" + std::to_string(slot + 1) + ".state"); }

} // namespace

void Open(const fs::path& folder) { s_folder = folder; }

std::vector<uint8_t> Pack(const std::vector<uint8_t>& data)
{
  mz_ulong size = mz_compressBound(mz_ulong(data.size()));
  std::vector<uint8_t> packed(size);
  if (mz_compress2(packed.data(), &size, data.data(), mz_ulong(data.size()), MZ_BEST_SPEED) != MZ_OK) return {};
  packed.resize(size);
  return packed;
}

bool Unpack(const uint8_t* packed, size_t size, size_t unpacked, std::vector<uint8_t>* data)
{
  if (unpacked > MOST) return false;
  data->resize(unpacked);
  mz_ulong got = mz_ulong(unpacked);
  return mz_uncompress(data->data(), &got, packed, mz_ulong(size)) == MZ_OK && got == unpacked;
}

bool Save(Core& core, int slot)
{
  std::vector<uint8_t> state;
  if (!core.SaveState(&state)) return false;
  const std::vector<uint8_t> packed = Pack(state);
  if (packed.empty()) return false;
  Header header;
  header.size = uint32_t(state.size());
  std::vector<uint8_t> file(sizeof header);
  std::memcpy(file.data(), &header, sizeof header);
  file.insert(file.end(), packed.begin(), packed.end());
  return WriteFile(File(slot), file.data(), file.size());
}

bool Load(Core& core, int slot)
{
  const auto file = ReadFile(File(slot), MOST);
  Header header;
  const Header right;
  if (!file || file->size() < sizeof header) return false;
  std::memcpy(&header, file->data(), sizeof header);
  if (std::memcmp(header.mark, right.mark, sizeof header.mark) || header.version != right.version) return false;
  std::vector<uint8_t> state;
  if (!Unpack(file->data() + sizeof header, file->size() - sizeof header, header.size, &state)) return false;
  // Should the core stop half way, the game goes on from where it was
  std::vector<uint8_t> now;
  if (!battery::Flush(core) || !core.SaveState(&now)) return false;
  const std::vector<uint8_t> saved = core.Battery();
  if (!core.LoadState(state))
  {
    core.LoadState(now);
    return false;
  }
  // The state brings the save of its time with it
  if (core.Battery() != saved) battery::Keep();
  return true;
}

int64_t Time(int slot)
{
  struct stat info;
  return stat(File(slot).c_str(), &info) == 0 ? int64_t(info.st_mtime) : 0;
}

} // namespace pogue::states
