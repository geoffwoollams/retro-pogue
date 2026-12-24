// Something large on its way to another computer, in parts that can get lost.
#pragma once

#include "net.h"

namespace pogue {

struct BlobHeader
{
  uint32_t size = 0, whole = 0; // packed, and not
  uint64_t sum = 0;
  bool operator==(const BlobHeader& o) const { return size == o.size && whole == o.whole && sum == o.sum; }
};

uint64_t Sum(const void* data, size_t size, uint64_t start = 0);

class BlobOut
{
public:
  void Set(const std::vector<uint8_t>& data);
  const BlobHeader& Header() const { return header_; }
  void Start(); // to somebody else, from the first part on
  // The next part that is due, or false. `trip`: there and back, in milliseconds
  bool Next(uint64_t now, double trip, uint32_t* index, const uint8_t** data, size_t* size);
  // The other one has all before `first`, and those of `bits` from there on
  void Got(uint32_t first, const uint8_t bits[32]);
  bool Done() const { return first_ >= Parts(); }

private:
  uint32_t Parts() const;
  BlobHeader header_;
  std::vector<uint8_t> packed_;
  std::vector<uint64_t> sent_; // when; 0: not yet, 1: it is there
  uint32_t first_ = 0;
  uint64_t window_at_ = 0;
  uint32_t in_window_ = 0;
};

class BlobIn
{
public:
  // False if nobody would send such a thing
  bool Expect(const BlobHeader& header);
  bool Expects(const BlobHeader& header) const { return expects_ && header == header_; }
  void Forget();
  void Put(uint32_t index, const uint8_t* data, size_t size);
  void Missing(uint32_t* first, uint8_t bits[32]) const;
  bool Whole() const;
  // Unpacked; empty if it is damaged
  std::vector<uint8_t> Take() const;

private:
  BlobHeader header_;
  bool expects_ = false;
  std::vector<uint8_t> packed_;
  std::vector<bool> there_;
  uint32_t first_ = 0;
};

constexpr size_t BLOB_PART = 1200;

} // namespace pogue
