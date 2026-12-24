// Saved states, in files.
#pragma once

#include "core.h"

namespace pogue::states {

constexpr int SLOTS = 10;
void Open(const fs::path& folder);
bool Save(Core& core, int slot);
bool Load(Core& core, int slot);
// When it was saved, in seconds since 1970; 0: it is empty
int64_t Time(int slot);

// For the network too
std::vector<uint8_t> Pack(const std::vector<uint8_t>& data);
bool Unpack(const uint8_t* packed, size_t size, size_t unpacked, std::vector<uint8_t>* data);
constexpr size_t MOST = 64u << 20;

} // namespace pogue::states
