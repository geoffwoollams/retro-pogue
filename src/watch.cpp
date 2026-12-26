#include "watch.h"

#include "battery.h"
#include "common.h"

#include <SDL3/SDL_events.h>

#include <semaphore.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <unistd.h>

#include <atomic>
#include <cerrno>
#include <csignal>
#include <cstring>
#include <ctime>
#include <mutex>
#include <thread>

namespace pogue::watch {

namespace {

constexpr long PATIENCE = 2000;   // milliseconds from the wish to end until it is done by force
constexpr long FOR_SAVE = 700;   // and at most this much longer for the game's save
constexpr uint64_t STUCK = 1000;  // a frame that takes longer
constexpr long LOOK_EVERY = 100;

sem_t s_wanted;
std::atomic<bool> s_ending, s_only_driver;
std::atomic<int> s_status;

// Held by the main thread, but for when it is Away
std::mutex s_desktop;
std::atomic<uint64_t> s_away_since; // 0: it isn't
std::atomic<bool (*)(uint64_t)> s_wants_out;

static_assert(std::atomic<bool>::is_always_lock_free && std::atomic<int>::is_always_lock_free);

uint64_t Now()
{
  timespec now;
  clock_gettime(CLOCK_MONOTONIC, &now);
  return uint64_t(now.tv_sec) * 1000 + uint64_t(now.tv_nsec) / 1'000'000;
}

void Sleep(long milliseconds)
{
  timespec time{milliseconds / 1000, milliseconds % 1000 * 1'000'000};
  while (nanosleep(&time, &time) && errno == EINTR) {}
}

// The main thread may hold any lock there is, malloc's too: only what a signal handler may do from here on
void EndByForce()
{
  static const char stuck[] = "error the game doesn't answer, and is ended by force\n", driver[] = "the graphics driver isn't waited for any longer\n";
  [[maybe_unused]] const ssize_t wrote = s_only_driver ? write(LogFile(), driver, sizeof driver - 1) : write(LogFile(), stuck, sizeof stuck - 1);
  // A process of its own writes the save: a slow disk has all the time it needs, and isn't waited for. (fork
  // would wait for malloc's locks.) It keeps nothing open but the save's lock: not the window, nor what the launcher reads
  const long child = syscall(SYS_clone, SIGCHLD, 0, 0, 0, 0);
  if (child == 0)
  {
    const int lock = battery::LockFile();
    if (lock > 0) syscall(SYS_close_range, 0, lock - 1, 0);
    syscall(SYS_close_range, lock + 1, ~0U, 0);
    _exit(battery::WriteInCrash() ? 0 : 1);
  }
  // While it isn't done: as the last try went
  bool failed = battery::Failed();
  if (child < 0) failed = !battery::WriteInCrash();
  else
    for (long waited = 0; waited < FOR_SAVE; waited += 10)
    {
      int how = 0;
      const pid_t done = waitpid(pid_t(child), &how, WNOHANG);
      if (done == pid_t(child)) failed = !WIFEXITED(how) || WEXITSTATUS(how);
      if (done) break;
      Sleep(10);
    }
  if (failed && !s_status)
  {
    static const char log[] = "error save-not-written: the game's save can't be written\n";
    static const char json[] = "{\"error\": {\"code\": \"save-not-written\", \"message\": \"the game's save can't be written\"}}\n";
    [[maybe_unused]] ssize_t told = write(LogFile(), log, sizeof log - 1);
    told = write(STDOUT_FILENO, json, sizeof json - 1);
    s_status = 1;
  }
  _exit(s_status);
}

void WaitForEnd()
{
  while (sem_wait(&s_wanted)) {}
  Sleep(PATIENCE);
  EndByForce();
}

// A thread of its own too, as reading events can get stuck where the main thread is
void WatchDesktop()
{
  for (uint64_t wait = STUCK;;)
  {
    Sleep(long(wait));
    const uint64_t since = s_away_since, away = since ? Now() - since : 0;
    // Nothing to do before this frame has taken that long, or one that begins now
    wait = away < STUCK ? STUCK - away : LOOK_EVERY;
    if (away < STUCK || s_ending || !s_desktop.try_lock()) continue;
    // Still the same frame? The events stay where they are, for the main thread if it comes back
    const auto wants_out = s_wants_out.load();
    if (s_away_since == since && wants_out)
    {
      SDL_PumpEvents();
      if (wants_out(Now() - since)) End();
    }
    s_desktop.unlock();
  }
}

} // namespace

void Start()
{
  sem_init(&s_wanted, 0, 0);
  s_desktop.lock();
  // Signals are for the other threads
  sigset_t all, before;
  sigfillset(&all);
  for (const int crash : {SIGSEGV, SIGBUS, SIGABRT, SIGFPE, SIGILL}) sigdelset(&all, crash);
  pthread_sigmask(SIG_SETMASK, &all, &before);
  std::thread(WaitForEnd).detach();
  std::thread(WatchDesktop).detach();
  pthread_sigmask(SIG_SETMASK, &before, nullptr);
}

void End(int status)
{
  const int error = errno;
  s_status = status;
  s_ending = true;
  battery::Ending();
  sem_post(&s_wanted);
  errno = error;
}

bool Ending() { return s_ending; }

void OnlyDriver() { s_only_driver = true; }

Away::Away()
{
  s_away_since = Now();
  s_desktop.unlock();
}

Away::~Away()
{
  s_desktop.lock();
  s_away_since = 0;
}

void Look(bool (*wants_out)(uint64_t stuck)) { s_wants_out = wants_out; }

} // namespace pogue::watch
