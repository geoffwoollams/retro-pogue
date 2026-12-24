// The game in a .zip or .7z.
#pragma once

#include "common.h"

namespace pogue {

bool IsArchive(const std::vector<uint8_t>& file);

struct Packed
{
  std::string name;
  std::vector<uint8_t> contents;
};

// What `wanted` says yes to, by name and size. No more than `most` of them, nor files larger than `largest`. False: damaged
bool Unpack(const std::vector<uint8_t>& archive, bool (*wanted)(const std::string& name, uint64_t size), size_t most, uint64_t largest,
            std::vector<Packed>* files);

} // namespace pogue
