#include "archive.h"

extern "C" {
#include <SevenZip/7z.h>
#include <SevenZip/7zAlloc.h>
#include <SevenZip/7zCrc.h>
#include <SevenZip/7zMemBuffer.h>
}
#define MINIZ_HEADER_FILE_ONLY
#include <Utilities/miniz.h>

#include <cstdlib>
#include <cstring>

namespace pogue {

namespace {

constexpr uint32_t MOST_LISTED = 4096; // files in an archive
constexpr uint64_t MOST_AT_ONCE = 256u << 20; // of a .7z, whose files are packed together

bool StartsWith(const std::vector<uint8_t>& file, const char* mark, size_t size)
{
  return file.size() > 32 && !std::memcmp(file.data(), mark, size);
}

bool IsZip(const std::vector<uint8_t>& file) { return StartsWith(file, "PK\3\4", 4); }
bool IsSevenZip(const std::vector<uint8_t>& file) { return StartsWith(file, "7z\xBC\xAF\x27\x1C", 6); }

std::string Utf8(const std::vector<UInt16>& text)
{
  std::string to;
  for (size_t i = 0; i < text.size() && text[i]; ++i)
  {
    uint32_t c = text[i];
    if (c >= 0xD800 && c < 0xDC00 && i + 1 < text.size() && text[i + 1] >= 0xDC00 && text[i + 1] < 0xE000)
      c = 0x10000 + ((c - 0xD800) << 10) + (text[++i] - 0xDC00u);
    if (c < 0x80) to += char(c);
    else if (c < 0x800) to += char(0xC0 | c >> 6), to += char(0x80 | (c & 63));
    else if (c < 0x10000) to += char(0xE0 | c >> 12), to += char(0x80 | (c >> 6 & 63)), to += char(0x80 | (c & 63));
    else to += char(0xF0 | c >> 18), to += char(0x80 | (c >> 12 & 63)), to += char(0x80 | (c >> 6 & 63)), to += char(0x80 | (c & 63));
  }
  return to;
}

using Wanted = bool (*)(const std::string&, uint64_t);

bool UnpackZip(const std::vector<uint8_t>& archive, Wanted wanted, size_t most, uint64_t largest, std::vector<Packed>* files)
{
  mz_zip_archive zip;
  std::memset(&zip, 0, sizeof zip);
  if (!mz_zip_reader_init_mem(&zip, archive.data(), archive.size(), 0)) return false;
  bool good = true;
  const mz_uint count = mz_zip_reader_get_num_files(&zip);
  for (mz_uint i = 0; good && i < count && i < MOST_LISTED && files->size() < most; ++i)
  {
    mz_zip_archive_file_stat about;
    if (!mz_zip_reader_file_stat(&zip, i, &about)) good = false;
    else if (!mz_zip_reader_is_file_a_directory(&zip, i) && about.m_uncomp_size <= largest && wanted(about.m_filename, about.m_uncomp_size))
    {
      Packed file{about.m_filename, std::vector<uint8_t>(size_t(about.m_uncomp_size))};
      good = !file.contents.empty() && mz_zip_reader_extract_to_mem(&zip, i, file.contents.data(), file.contents.size(), 0);
      if (good) files->push_back(std::move(file));
    }
  }
  mz_zip_reader_end(&zip);
  return good;
}

// Its reader trusts the sizes in the file: no more is given out than a game can need
size_t s_given;
void* Give(void*, size_t size)
{
  if (!size || size > MOST_AT_ONCE || s_given + size > 2 * MOST_AT_ONCE) return nullptr;
  auto* memory = static_cast<size_t*>(std::malloc(size + 16));
  if (!memory) return nullptr;
  *memory = size;
  s_given += size;
  return memory + 16 / sizeof(size_t);
}
void Take(void*, void* memory)
{
  if (!memory) return;
  size_t* const start = static_cast<size_t*>(memory) - 16 / sizeof(size_t);
  s_given -= *start;
  std::free(start);
}

bool UnpackSevenZip(const std::vector<uint8_t>& archive, Wanted wanted, size_t most, uint64_t largest, std::vector<Packed>* files)
{
  ISzAlloc memory{Give, Take};
  CMemBufferInStream stream;
  CLookToRead look;
  CSzArEx all;
  s_given = 0;
  MemBufferInit(&stream, &look, const_cast<uint8_t*>(archive.data()), archive.size());
  CrcGenerateTable();
  SzArEx_Init(&all);
  // It can be without names, which the reader doesn't expect
  bool good = SzArEx_Open(&all, &look.s, &memory, &memory) == SZ_OK && (!all.NumFiles || all.FileNameOffsets);
  UInt32 block = 0xFFFFFFFF;
  Byte* unpacked = nullptr;
  size_t unpacked_size = 0;
  for (UInt32 i = 0; good && i < all.NumFiles && i < MOST_LISTED && files->size() < most; ++i)
  {
    const uint64_t size = SzArEx_GetFileSize(&all, i);
    const size_t length = SzArEx_GetFileNameUtf16(&all, i, nullptr);
    if (SzArEx_IsDir(&all, i) || !size || size > largest || length > 4096) continue;
    std::vector<UInt16> text(length + 1);
    SzArEx_GetFileNameUtf16(&all, i, text.data());
    const std::string name = Utf8(text);
    if (!wanted(name, size)) continue;
    // Sizes of the files before it that come out as a place outside of what was packed together
    if (const UInt32 folder = all.FileToFolder[i]; folder != 0xFFFFFFFF && all.UnpackPositions[i] - all.UnpackPositions[all.FolderToFile[folder]] > MOST_AT_ONCE)
    {
      good = false;
      break;
    }
    size_t at = 0, got = 0;
    good = SzArEx_Extract(&all, &look.s, i, &block, &unpacked, &unpacked_size, &at, &got, &memory, &memory) == SZ_OK && got == size;
    if (good) files->push_back({name, std::vector<uint8_t>(unpacked + at, unpacked + at + got)});
  }
  Take(nullptr, unpacked);
  SzArEx_Free(&all, &memory);
  return good;
}

} // namespace

bool IsArchive(const std::vector<uint8_t>& file) { return IsZip(file) || IsSevenZip(file); }

bool Unpack(const std::vector<uint8_t>& archive, Wanted wanted, size_t most, uint64_t largest, std::vector<Packed>* files)
{
  files->clear();
  return IsZip(archive) ? UnpackZip(archive, wanted, most, largest, files)
                        : IsSevenZip(archive) && UnpackSevenZip(archive, wanted, most, largest, files);
}

} // namespace pogue
