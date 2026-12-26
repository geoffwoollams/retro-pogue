#include "battery.h"

#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <future>
#include <thread>

namespace pogue::battery {

namespace {

using Bytes = std::vector<uint8_t>;
constexpr int EVERY = 6;            // frames between two looks
constexpr int QUIET = 5;            // looks without a change: the game is done, half a second after
constexpr int PATIENCE = 100;       // looks, for a game that never stops: ten seconds
constexpr size_t MOST = 1u << 20;
constexpr int LONGEST_END = 30'000; // milliseconds: a slow disk has that long to take what an ending game writes

fs::path s_folder;
std::string s_path, s_draft;
int s_lock = -1;
Bytes s_seen, s_written, s_being_written; // as of the last look, and in the file
int s_frame, s_quiet, s_since, s_rest;
std::future<bool> s_writing;
bool s_held;
std::atomic<bool> s_hang, s_failed, s_whole; // the last: whether s_seen can be written by a signal handler

// A memory that no game wrote to: not worth a file
bool Blank(const Bytes& data)
{
  return std::all_of(data.begin(), data.end(), [&](uint8_t byte) { return byte == data[0]; }) && (data.empty() || data[0] == 0 || data[0] == 0xFF);
}

bool Finish()
{
  if (!s_writing.valid()) return true;
  if (s_writing.get())
  {
    s_written = s_being_written;
    s_rest = 0;
    s_failed = false;
    return true;
  }
  Log("error the game's save can't be written");
  s_rest = PATIENCE, s_since = 0;
  s_failed = true;
  return false;
}

// On a thread of its own, as a disk can take longer than a frame
void Write()
{
  Finish();
  s_being_written = s_seen;
  s_writing = std::async(std::launch::async, [] {
    while (s_hang) sleep(1);
    return WriteFile(s_path, s_being_written.data(), s_being_written.size());
  });
}

bool Wanted() { return s_seen != s_written && !s_seen.empty() && !(s_written.empty() && Blank(s_seen)); }

} // namespace

bool Lock(const fs::path& folder)
{
  s_folder = folder;
  s_path = (folder / FILE_NAME).string();
  s_draft = s_path + ".crash";
  // Held until the program ends
  s_lock = open(folder.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
  if (s_lock < 0) return false;
  // Alone it is a game that runs; shared, one that ends
  for (int waited = 0; flock(s_lock, LOCK_EX | LOCK_NB); waited += 20)
  {
    if (errno != EWOULDBLOCK || waited >= LONGEST_END || flock(s_lock, LOCK_SH | LOCK_NB)) return false;
    flock(s_lock, LOCK_UN);
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
  }
  return true;
}

void Ending()
{
  const int error = errno;
  if (s_lock >= 0) flock(s_lock, LOCK_SH | LOCK_NB);
  errno = error;
}

int LockFile() { return s_lock; }

Bytes Read()
{
  std::error_code error;
  if (!fs::exists(s_path, error)) return {};
  if (auto data = ReadFile(s_path, MOST)) return *data;
  // Not a save: it is kept, and the game starts with a new one
  Log("error %s can't be used as a save", FILE_NAME);
  fs::rename(s_path, s_path + ".damaged", error);
  return {};
}

void Open(const Bytes& now)
{
  s_seen = s_written = now;
  s_whole = true;
}

void Update(Core& core)
{
  if (s_writing.valid() && s_writing.wait_for(std::chrono::seconds(0)) == std::future_status::ready) Finish();
  if (s_held || ++s_frame % EVERY) return;
  if (s_rest) --s_rest; // a full disk isn't tried again at once. (The menu and the end do)
  Bytes now = core.Battery();
  if (now != s_seen)
  {
    s_whole = false;
    s_seen.swap(now);
    s_quiet = 0;
  }
  else if (s_quiet < QUIET) ++s_quiet;
  if (!Wanted() || s_rest)
  {
    s_since = 0;
    if (!s_rest || s_quiet >= QUIET) s_whole = true;
    return;
  }
  if (++s_since < PATIENCE && s_quiet < QUIET) return;
  s_whole = true;
  if (!s_writing.valid()) Write(), s_since = 0;
}

bool Flush(Core& core)
{
  Finish();
  if (s_held) return true;
  s_whole = false;
  s_seen = core.Battery();
  s_whole = true;
  if (!Wanted()) return true;
  Write();
  return Finish();
}

void Hold(bool on) { s_held = on; }

void Keep()
{
  if (s_seen.empty() || Blank(s_seen)) return;
  WriteFile(s_folder / KEPT_NAME, s_seen.data(), s_seen.size());
}

bool WriteInCrash()
{
  // In the middle of the game's saving the file stays as it was before, which is whole
  if (!s_whole || s_seen.empty() || (s_seen.size() == s_written.size() && !std::memcmp(s_seen.data(), s_written.data(), s_seen.size()))) return true;
  if (s_written.empty() && Blank(s_seen)) return true;
  const int file = open(s_draft.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
  if (file < 0) return false;
  size_t at = 0;
  while (at < s_seen.size())
  {
    const ssize_t wrote = write(file, s_seen.data() + at, s_seen.size() - at);
    if (wrote <= 0) break;
    at += size_t(wrote);
  }
  const bool good = at == s_seen.size() && fsync(file) == 0 && std::rename(s_draft.c_str(), s_path.c_str()) == 0;
  close(file);
  return good;
}

bool Failed() { return s_failed; }

void Hang() { s_hang = true; }

} // namespace pogue::battery
