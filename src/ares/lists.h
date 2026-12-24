// What the lists of games in upstream/ares/mia want around them: only their analysis of a game's contents is used, never files
#pragma once

#include <ares/ares.hpp>
#include <nall/hash/sha256.hpp>
#include <nall/string/markup/bml.hpp>

namespace pogue::lists {

inline auto operator+=(string& to, const string& more) -> string& { return to.append(more), to; }

enum ResultEnum { successful, romNotFound, couldNotParseManifest };
struct LoadResult
{
  LoadResult(ResultEnum) {}
};
namespace Resource::MegaDrive {
inline const u8 SVP[0x800] = {}; // (not here: such a game says that it needs it)
}

struct Medium
{
  virtual ~Medium() = default;
  virtual auto name() -> string { return {}; }
  virtual auto extensions() -> std::vector<string> { return {}; }
  virtual auto load(string) -> LoadResult { return romNotFound; }
  virtual auto save(string) -> bool { return false; }
  auto name(string location) const -> string { return location; }
  auto read(string) -> std::vector<u8> { return {}; }
  auto append(std::vector<u8>&, string) -> bool { return false; }
  auto load(Markup::Node, string) -> bool { return false; }
  auto save(Markup::Node, string) -> bool { return false; }

  std::shared_ptr<vfs::directory> pak;
  string location, manifest, sha256;
};
struct Cartridge : Medium
{
};

} // namespace pogue::lists
