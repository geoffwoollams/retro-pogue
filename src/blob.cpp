#include "blob.h"

#include "states.h"

#include <algorithm>
#include <cstring>

namespace pogue {

namespace {
constexpr uint32_t MOST_PACKED = 48u << 20;
constexpr uint32_t WINDOW = 512;         // parts under way
constexpr uint32_t A_MILLISECOND = 40;   // parts: about 400 Mbit a second
uint32_t PartsOf(uint32_t size) { return uint32_t((size + BLOB_PART - 1) / BLOB_PART); }
} // namespace

// Not a secret one: it finds what was damaged, and consoles that went apart
uint64_t Sum(const void* data, size_t size, uint64_t start)
{
  uint64_t hash = start ^ 0x9E3779B97F4A7C15u ^ size;
  const auto* at = static_cast<const uint8_t*>(data);
  const auto mix = [&](uint64_t word) {
    hash = (hash ^ word) * 0xD6E8FEB86659FD93u;
    hash ^= hash >> 32;
  };
  for (; size >= 8; at += 8, size -= 8)
  {
    uint64_t word;
    std::memcpy(&word, at, 8);
    mix(word);
  }
  uint64_t last = 0;
  std::memcpy(&last, at, size);
  mix(last);
  return hash;
}

void BlobOut::Set(const std::vector<uint8_t>& data)
{
  packed_ = states::Pack(data);
  header_ = {uint32_t(packed_.size()), uint32_t(data.size()), Sum(packed_.data(), packed_.size())};
  Start();
}

void BlobOut::Start()
{
  sent_.assign(Parts(), 0);
  first_ = 0;
}

uint32_t BlobOut::Parts() const { return PartsOf(header_.size); }

bool BlobOut::Next(uint64_t now, double trip, uint32_t* index, const uint8_t** data, size_t* size)
{
  if (now != window_at_) window_at_ = now, in_window_ = 0;
  if (in_window_ >= A_MILLISECOND * 4) return false;
  const uint64_t again = uint64_t(std::clamp(trip * 2, 30.0, 1000.0));
  for (uint32_t i = first_; i < std::min(Parts(), first_ + WINDOW); ++i)
  {
    if (sent_[i] == 1 || (sent_[i] && now - sent_[i] < again)) continue;
    sent_[i] = std::max<uint64_t>(now, 2);
    ++in_window_;
    *index = i;
    *data = packed_.data() + size_t(i) * BLOB_PART;
    *size = std::min(BLOB_PART, packed_.size() - size_t(i) * BLOB_PART);
    return true;
  }
  return false;
}

void BlobOut::Got(uint32_t first, const uint8_t bits[32])
{
  if (first > Parts()) return;
  for (; first_ < first; ++first_) sent_[first_] = 1;
  for (uint32_t i = 0; i < 256 && first + i < Parts(); ++i)
    if (bits[i / 8] >> (i % 8) & 1) sent_[first + i] = 1;
}

bool BlobIn::Expect(const BlobHeader& header)
{
  if (!header.size || header.size > MOST_PACKED || !header.whole || header.whole > states::MOST) return false;
  header_ = header;
  expects_ = true;
  packed_.assign(header.size, 0);
  there_.assign(PartsOf(header.size), false);
  first_ = 0;
  return true;
}

void BlobIn::Forget()
{
  expects_ = false;
  packed_ = {};
  there_ = {};
  first_ = 0;
}

void BlobIn::Put(uint32_t index, const uint8_t* data, size_t size)
{
  if (!expects_ || index >= there_.size() || there_[index]) return;
  if (size != std::min(BLOB_PART, packed_.size() - size_t(index) * BLOB_PART)) return;
  std::memcpy(packed_.data() + size_t(index) * BLOB_PART, data, size);
  there_[index] = true;
  while (first_ < there_.size() && there_[first_]) ++first_;
}

void BlobIn::Missing(uint32_t* first, uint8_t bits[32]) const
{
  *first = first_;
  std::memset(bits, 0, 32);
  for (uint32_t i = 0; i < 256 && first_ + i < there_.size(); ++i)
    if (there_[first_ + i]) bits[i / 8] = uint8_t(bits[i / 8] | 1 << (i % 8));
}

bool BlobIn::Whole() const { return expects_ && first_ == there_.size(); }

std::vector<uint8_t> BlobIn::Take() const
{
  std::vector<uint8_t> data;
  if (!Whole() || Sum(packed_.data(), packed_.size()) != header_.sum || !states::Unpack(packed_.data(), packed_.size(), header_.whole, &data)) return {};
  return data;
}

} // namespace pogue
