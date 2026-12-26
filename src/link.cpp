#include "link.h"

#include "battery.h"
#include "blob.h"
#include "input.h"
#include "net.h"
#include "settings.h"

#include <SDL3/SDL_timer.h>
#include <arpa/inet.h>
#include <sys/random.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <future>
#include <map>
#include <set>

namespace pogue::link {

namespace {

// Two that don't have the same number here don't see each other. It goes up with every change to the messages, and with
// every change to how a console is emulated, as all computers have to do exactly the same
constexpr uint16_t VERSION = 3;
constexpr uint64_t MARK = 0x4B4E494C4F525421; // "!TROLINK"

constexpr uint64_t CALL_EVERY = 250, TELL_EVERY = 30, SAY_EVERY = 400; // milliseconds: to everyone; to the others while it begins; and later
constexpr uint64_t NEARER_WAY = 400;  // for one to be heard of
constexpr uint64_t LOOK_FOR = 600;    // before a game begins with fewer than there could be
// Tests under an emulator need more time
const uint64_t SLOWER = [] {
  const char* const text = std::getenv("RETRO_POGUE_SLOWER");
  return uint64_t(std::clamp(text ? std::atoi(text) : 1, 1, 100));
}();
const uint64_t GONE = 8'000 * SLOWER;       // without a word from another for so long
const uint64_t STARTING = 15'000 * SLOWER;  // to begin
constexpr uint32_t AHEAD = 240;             // frames of input that are kept
constexpr uint64_t ANSWER_EVERY = 900;       // a greeting from where no broadcast goes
const uint64_t YOUNG = 20'000 * SLOWER;      // a group that may still give itself up for another
constexpr size_t PER_PACKET = 1100;
constexpr int LEAST_DELAY = 1, MOST_DELAY = 20;
constexpr uint32_t CHECK_EVERY = 64;        // frames between two looks whether all consoles are alike
constexpr int MOST_TRIES = 5;               // to bring them together again
constexpr int MOST_MEMBERS = 8;
constexpr size_t MOST_CALLERS = 64;
constexpr int MOST_ANSWERS = 1000;           // to greetings, in CALL_EVERY
constexpr uint64_t FORGET = 3'000;           // one that calls no more
constexpr int MOST_AT_ONCE = 4096;           // messages read in one go

enum class Kind : uint8_t { Hello = 1, Join, Status, Report, Data, Got, Input, Bundle, Bye };
enum class Phase : uint8_t { Gather = 1, Scatter, Run };
enum Flags : uint8_t { GATHERED = 1, LOADED = 2, FAILED = 4 };

struct Held // a controller as it is sent, and as every computer then has it
{
  uint32_t buttons = 0;
  int8_t axes[4] = {};
};
using Frame = std::vector<Held>; // of the ports one computer has, or all

struct GameKey
{
  uint64_t hash[2] = {};
  uint8_t look = 0, region = 0;
  bool operator<(const GameKey& o) const { return std::tie(hash[0], hash[1]) < std::tie(o.hash[0], o.hash[1]); }
};

struct Way // to another copy
{
  net::Address at{};
  uint64_t heard = 0;                     // last, by this way
  uint32_t their_stamp = 0;
  uint64_t their_stamp_at = 0;
  double trip = 0;                        // there and back; 0: not known yet
};

struct Caller // one that says hello
{
  Way way;
  uint64_t id = 0, leader = 0;
  GameKey game;
  bool wants = false;
  uint8_t open = 0; // controllers or consoles it has room for
  uint8_t ports = 1;
  uint64_t answered = 0;
  uint64_t word = 0; // what it wants to hear back
};

struct Member
{
  uint64_t id = 0;
  uint8_t first = 0, first_before = 0, ports = 1; // which of the controllers are its players'; with a cable, which console is its
  GameKey game;
  // For the leader
  Way way;
  uint64_t heard = 0;
  bool here = true, is_new = true;
  uint8_t flags = 0;
  BlobHeader from;                        // its console
  BlobIn in;
  BlobOut out;
  std::map<uint32_t, Frame> inputs;
  uint32_t has_inputs = 0;                // before this frame there are all
  uint32_t has_bundles = 0;               // it does
  uint32_t waits = 0;
};

Host s_host;
bool s_on, s_cable, s_share, s_runs = true;
uint64_t s_id, s_family, s_called, s_told, s_since;
uint64_t s_secret; // nobody else knows it
int s_answers;
std::map<uint64_t, Caller> s_callers;
std::set<uint64_t> s_written; // what was written down once
int s_most = 0;                           // controllers, or consoles

// The game with others
bool s_linked, s_leads;
Phase s_phase = Phase::Run;
uint64_t s_key, s_leader, s_joining, s_joining_since, s_grouped;
uint32_t s_epoch;
std::vector<Member> s_members;            // without the leader when this is it; all others know their ids and places alone
Way s_to_leader;
uint64_t s_leader_heard;
Member s_me;
BlobIn s_in;
BlobOut s_out;
BlobHeader s_all_header;                  // what the leader sends to all
uint8_t s_flags;
bool s_guest;
std::vector<uint8_t> s_before;            // of a guest: the game it left
int s_tries;

// Running
uint32_t s_frame, s_made;                 // the next to run, and the next to be told what is held in it
std::map<uint32_t, Frame> s_mine;
struct Bundle
{
  uint8_t here = 0xFF;                    // which computers are still there, by member's place
  Frame all;
};
std::map<uint32_t, Bundle> s_bundles;
uint32_t s_bundled;                       // before this frame there are all
uint32_t s_heard_inputs;                  // the leader has
int s_delay = 1, s_base_delay = 1;
uint32_t s_waits, s_waits_seen;
uint64_t s_delay_at;
bool s_waited;
double s_ahead;
uint64_t s_sum;
uint32_t s_sum_frame;
std::map<uint32_t, uint64_t> s_sums;      // the leader's own
uint8_t s_here = 0xFF;

uint64_t Now() { return SDL_GetTicks() + 1; }

uint64_t Random()
{
  uint64_t number = 0;
  while (!number && getrandom(&number, sizeof number, 0) != sizeof number) {}
  return number;
}

const char* const LOOKS[] = {"color", "gray", "green"};
const char* const REGIONS[] = {"", "Europe", "America", "Japan"};
template <size_t N> uint8_t Place(const char* const (&list)[N], const std::string& text)
{
  for (size_t i = 0; i < N; ++i)
    if (text == list[i]) return uint8_t(i);
  return 0;
}

GameKey MyGame() { return {{s_host.hash[0], s_host.hash[1]}, Place(LOOKS, s_host.setup.look), Place(REGIONS, s_host.setup.region)}; }
bool SameGame(const GameKey& a, const GameKey& b) { return a.hash[0] == b.hash[0] && a.hash[1] == b.hash[1]; }

// ---- the others' games, for a cable between different ones. They have to be here too: a game is never sent

struct Beside
{
  System system = System::None;
  fs::path path;
  Contents game; // once another player has it: a folder can have hundreds
};
constexpr size_t MOST_READ = 8;
std::map<GameKey, Beside> s_games;
std::future<std::map<GameKey, Beside>> s_looking;
std::future<std::pair<GameKey, Contents>> s_reading;
std::atomic<bool> s_enough;
bool s_looked;

// Null if it has gone, or is another one now
Contents ReadAgain(const GameKey& key, const Beside& beside)
{
  Problem problem;
  Game game = ReadGame(beside.path, &problem);
  return game.system == beside.system && SameGame({{game.hash[0], game.hash[1]}}, key) ? AsContents(std::move(game.contents)) : nullptr;
}

void Keep(const GameKey& key, Contents game)
{
  const auto it = s_games.find(key);
  if (it == s_games.end()) return;
  if (game) it->second.game = std::move(game);
  else s_games.erase(it); // it isn't asked for again
}

enum class Found
{
  No,
  Soon, // it is looked for, or read, beside the game
  Yes,
};
Found Find(const GameKey& game)
{
  if (SameGame(game, MyGame())) return Found::Yes;
  if (!s_looked)
  {
    s_looked = true;
    const System system = s_host.setup.system;
    s_looking = std::async(std::launch::async, [folder = s_host.path.parent_path(), system] {
      std::map<GameKey, Beside> found;
      Problem problem;
      std::error_code error;
      int count = 0;
      for (const auto& entry : fs::directory_iterator(folder, fs::directory_options::skip_permission_denied, error))
      {
        if (++count > 2000 || found.size() > 200 || s_enough) break;
        if (!entry.is_regular_file(error) || !LooksLikeGame(entry.path())) continue;
        const Game game = ReadGame(entry.path(), &problem);
        const bool advance = system == System::GameBoyAdvance;
        if (!MostOnCable(game.system) || (game.system == System::GameBoyAdvance) != advance) continue;
        found[{{game.hash[0], game.hash[1]}, 0, 0}] = {game.system, entry.path(), nullptr};
      }
      return found;
    });
  }
  const auto ready = [](const auto& future) { return future.valid() && future.wait_for(std::chrono::seconds(0)) == std::future_status::ready; };
  if (ready(s_looking)) s_games = s_looking.get();
  if (ready(s_reading))
  {
    auto [key, contents] = s_reading.get();
    Keep(key, std::move(contents));
  }
  const auto it = s_games.find(game);
  if (it == s_games.end()) return s_looking.valid() ? Found::Soon : Found::No;
  if (it->second.game) return Found::Yes;
  if (s_reading.valid()) return Found::Soon;
  if (std::count_if(s_games.begin(), s_games.end(), [](const auto& each) { return each.second.game != nullptr; }) >= long(MOST_READ))
    for (auto& [key, beside] : s_games)
      if (std::none_of(s_members.begin(), s_members.end(), [&key = key](const Member& each) { return SameGame(each.game, key); })) beside.game.reset();
  s_reading = std::async(std::launch::async, [key = it->first, beside = it->second] { return std::make_pair(key, ReadAgain(key, beside)); });
  return Found::Soon;
}
bool Have(const GameKey& game) { return Find(game) == Found::Yes; }

// False if the game isn't here, or not read
bool SetupOf(const GameKey& game, CoreSetup* setup)
{
  *setup = s_host.setup;
  if (!SameGame(game, MyGame()))
  {
    const auto it = s_games.find(game);
    if (it == s_games.end() || !it->second.game) return false;
    *setup = {};
    setup->system = it->second.system;
    setup->game = it->second.game;
  }
  setup->look = LOOKS[game.look % std::size(LOOKS)];
  setup->region = REGIONS[game.region % std::size(REGIONS)];
  setup->battery.clear();
  return true;
}

// ---- messages

net::Writer Start(Kind kind, const Way* way)
{
  net::Writer message;
  const uint64_t now = Now();
  message.Put(MARK).Put(VERSION).Put(uint8_t(kind)).Put(s_id).Put(uint32_t(now));
  message.Put(way && way->their_stamp_at ? way->their_stamp : 0u);
  message.Put(uint16_t(way && way->their_stamp_at ? std::min<uint64_t>(now - way->their_stamp_at, 0xFFFF) : 0xFFFF));
  return message;
}

void Heard(Way* way, const net::Address& from, uint32_t stamp, uint32_t echo, uint16_t held)
{
  const uint64_t now = Now();
  if (!net::Same(way->at, from))
  {
    // Another way to the same one: the nearer is kept as long as it works
    if (way->heard && now - way->heard < NEARER_WAY && net::Nearness(from) <= net::Nearness(way->at)) return;
    way->at = from;
    way->trip = 0;
  }
  way->heard = now;
  way->their_stamp = stamp, way->their_stamp_at = now;
  if (held == 0xFFFF) return;
  const uint32_t trip = uint32_t(now) - echo - held;
  if (trip > 5000) return;
  way->trip = way->trip ? way->trip + (trip - way->trip) * (trip > way->trip ? 0.2 : 0.05) : std::max(double(trip), 0.1);
}

void PutKey(net::Writer& to, const GameKey& game) { to.Put(game.hash[0]).Put(game.hash[1]).Put(game.look).Put(game.region); }
GameKey GetKey(net::Reader& from)
{
  GameKey game;
  game.hash[0] = from.Get<uint64_t>(), game.hash[1] = from.Get<uint64_t>(), game.look = from.Get<uint8_t>(), game.region = from.Get<uint8_t>();
  return game;
}
void PutHeader(net::Writer& to, const BlobHeader& header) { to.Put(header.size).Put(header.whole).Put(header.sum); }
BlobHeader GetHeader(net::Reader& from)
{
  BlobHeader header;
  header.size = from.Get<uint32_t>(), header.whole = from.Get<uint32_t>(), header.sum = from.Get<uint64_t>();
  return header;
}
void PutFrame(net::Writer& to, const Frame& frame)
{
  for (const Held& held : frame)
  {
    to.Put(held.buttons);
    for (const int8_t axis : held.axes) to.Put(uint8_t(axis));
  }
}
Frame GetFrame(net::Reader& from, int ports)
{
  Frame frame{size_t(ports)};
  for (Held& held : frame)
  {
    held.buttons = from.Get<uint32_t>();
    for (int8_t& axis : held.axes) axis = int8_t(std::max<int>(int8_t(from.Get<uint8_t>()), -127));
  }
  return frame;
}
constexpr size_t HELD_SIZE = 8;

std::string Name(const net::Address& at)
{
  char text[INET_ADDRSTRLEN] = "?";
  inet_ntop(AF_INET, &at.sin_addr, text, sizeof text);
  return std::string(text) + ":" + std::to_string(ntohs(at.sin_port));
}

int PortsTaken()
{
  int taken = s_leads || !s_linked ? s_me.ports : 0;
  for (const Member& member : s_members) taken += member.here ? member.ports : 0;
  return taken;
}

bool Wants() { return s_on && s_runs && (s_cable ? s_linked || (*s_host.core)->WantsCable() : s_share); }

// What only one who gets the messages for that address can know. A copy is believed there once it says it back: so nobody else can take
// its place by repeating its greetings
uint64_t Word(const net::Address& to, uint64_t id)
{
  const uint64_t about[] = {to.sin_addr.s_addr, to.sin_port, id};
  return Sum(about, sizeof about, s_secret);
}

// To all, or to one at that address: with what it is to say back, and what it wants to hear
net::Writer Greeting(uint64_t to = 0, const net::Address& at = {}, uint64_t back = 0)
{
  net::Writer hello = Start(Kind::Hello, nullptr);
  hello.Put(s_family).Put(uint8_t(s_cable)).Put(uint8_t(s_host.setup.system == System::GameBoyColor ? System::GameBoy : s_host.setup.system));
  PutKey(hello, MyGame());
  hello.Put(s_linked ? (s_leads ? s_id : s_leader) : uint64_t(0)).Put(uint8_t(Wants()));
  const bool open = !s_linked || (s_leads && s_phase == Phase::Run);
  hello.Put(uint8_t(open ? std::max(s_most - PortsTaken(), 0) : 0)).Put(s_me.ports).Put(to ? Word(at, to) : 0).Put(back);
  hello.Put(to).Put(at.sin_addr.s_addr).Put(at.sin_port);
  return hello;
}

void Call()
{
  s_answers = 0;
  net::SendToAll(Greeting().data);
}

void SayBye(const Way& way, uint64_t key)
{
  const net::Writer bye = Start(Kind::Bye, &way).Put(key);
  for (int i = 0; i < 3; ++i) net::Send(way.at, bye.data);
}

// ---- beginning and ending

void StartRunning()
{
  s_frame = 0, s_made = 0, s_bundled = 0, s_heard_inputs = 0;
  s_mine.clear(), s_bundles.clear(), s_sums.clear();
  s_sum_frame = 0, s_sum = 0;
  s_here = uint8_t((1u << (s_members.size() + (s_leads ? 1 : 0))) - 1);
  s_ahead = 0;
  s_waits = s_waits_seen = 0;
  s_waited = false;
  s_delay_at = Now();
  for (Member& member : s_members) member.inputs.clear(), member.has_inputs = member.has_bundles = 0, member.waits = 0;
}

// The game goes on by itself. That of a guest is the one it left
void Leave(const char* why)
{
  if (!s_linked) return;
  Log("together: over: %s", why);
  if (s_leads)
    for (const Member& member : s_members) SayBye(member.way, s_key);
  else SayBye(s_to_leader, s_key);
  std::string reason;
  std::vector<uint8_t> state;
  CoreSetup setup = s_host.setup;
  if (s_cable)
  {
    if (auto* cable = dynamic_cast<Cable*>(s_host.core->get()))
    {
      cable->SaveOne(cable->Own(), &state);
      auto core = MakeCable({setup}, 0, &reason);
      std::vector<uint8_t> whole;
      if (core && core->LoadOne(0, state)) *s_host.core = std::move(core);
      else Log("error together: the console can't go on: %s", reason.c_str());
    }
  }
  else if (s_guest && !s_before.empty())
  {
    if (auto core = MakeCore(setup, &reason); core && core->LoadState(s_before)) *s_host.core = std::move(core);
    else (*s_host.core)->LoadState(s_before);
  }
  s_before.clear();
  s_linked = s_leads = s_guest = false;
  s_members.clear();
  for (auto& each : s_games) each.second.game.reset();
  s_in.Forget();
  s_joining = 0;
  s_callers.clear();
  s_phase = Phase::Run;
  s_since = 0;
  battery::Hold(false);
  s_host.alone();
}

void BeginEpoch(const char* why)
{
  ++s_epoch;
  s_phase = Phase::Gather;
  s_since = Now();
  s_all_header = {};
  Log("together: %s: %d players", why, int(s_members.size()) + 1);
  uint8_t next = s_me.ports;
  for (Member& member : s_members)
  {
    member.first = next, next = uint8_t(next + member.ports);
    member.flags = 0;
    member.from = {};
    member.in.Forget();
  }
}

// All consoles as they are now, for everyone
std::vector<uint8_t> Whole()
{
  net::Writer all;
  if (!s_cable)
  {
    std::vector<uint8_t> state;
    (*s_host.core)->SaveState(&state);
    return state;
  }
  const auto put = [&](const std::vector<uint8_t>& state) {
    all.Put(uint32_t(state.size()));
    all.data.insert(all.data.end(), state.begin(), state.end());
  };
  std::vector<uint8_t> state;
  auto* const cable = dynamic_cast<Cable*>(s_host.core->get());
  if (cable) cable->SaveOne(cable->Own(), &state);
  else (*s_host.core)->SaveState(&state);
  put(state);
  for (Member& member : s_members)
  {
    if (member.is_new) put(member.in.Take());
    else if (cable) cable->SaveOne(member.first_before, &state), put(state);
  }
  return all.data;
}

// A console of its own for everyone, made the same way everywhere
bool Build(const std::vector<uint8_t>& whole, const std::vector<GameKey>& games)
{
  std::string why;
  if (!s_cable)
  {
    auto core = MakeCore(s_host.setup, &why);
    if (!core || !core->LoadState(whole)) return Log("error together: the console can't be taken over: %s", why.c_str()), false;
    if (!s_leads && !s_guest)
    {
      battery::Flush(**s_host.core);
      battery::Hold(true);
      s_guest = true;
      (*s_host.core)->SaveState(&s_before);
    }
    *s_host.core = std::move(core);
    return true;
  }
  std::vector<CoreSetup> setups;
  for (const GameKey& game : games)
  {
    CoreSetup setup;
    if (!SetupOf(game, &setup)) return Log("together: another player's game isn't beside this one"), false;
    setups.push_back(std::move(setup));
  }
  auto cable = MakeCable(setups, s_me.first, &why);
  if (!cable) return Log("error together: %s", why.c_str()), false;
  net::Reader from(whole);
  for (int i = 0; i < int(games.size()); ++i)
  {
    const uint32_t size = from.Get<uint32_t>();
    if (!from.Good() || size > from.Left()) return false;
    const std::vector<uint8_t> state(from.Rest(), from.Rest() + size);
    from.Skip(size);
    if (!cable->LoadOne(i, state)) return Log("error together: a console can't be taken over"), false;
  }
  *s_host.core = std::move(cable);
  return true;
}

void Send(Way& way, BlobOut& blob)
{
  uint32_t index;
  const uint8_t* data;
  size_t size;
  while (blob.Next(Now(), way.trip, &index, &data, &size))
  {
    net::Writer part = Start(Kind::Data, &way).Put(s_key).Put(s_epoch).Put(index);
    part.data.insert(part.data.end(), data, data + size);
    net::Send(way.at, part.data);
  }
}

void Confirm(const Way& way, const BlobIn& blob)
{
  uint32_t first;
  uint8_t bits[32];
  blob.Missing(&first, bits);
  net::Writer got = Start(Kind::Got, &way).Put(s_key).Put(s_epoch).Put(first);
  got.data.insert(got.data.end(), bits, bits + 32);
  net::Send(way.at, got.data);
}

// ---- the leader

void TellStatus(Member& member)
{
  net::Writer status = Start(Kind::Status, &member.way).Put(s_key).Put(s_epoch).Put(uint8_t(s_phase));
  PutHeader(status, s_all_header);
  status.Put(uint8_t(s_members.size() + 1));
  status.Put(s_id).Put(s_me.first).Put(s_me.ports);
  PutKey(status, MyGame());
  for (const Member& each : s_members)
  {
    status.Put(each.id).Put(each.first).Put(each.ports);
    PutKey(status, each.game);
  }
  net::Send(member.way.at, status.data);
}

void Drop(size_t index, const char* why)
{
  Member& member = s_members[index];
  Log("together: %s has left: %s", Name(member.way.at).c_str(), why);
  SayBye(member.way, s_key);
  if (s_phase == Phase::Run)
  {
    // From the next frame that wasn't told yet
    member.here = false;
    if (std::none_of(s_members.begin(), s_members.end(), [](const Member& each) { return each.here; })) Leave("nobody else is there");
    return;
  }
  s_members.erase(s_members.begin() + long(index));
  if (s_members.empty()) Leave("nobody else is there");
  else
  {
    for (Member& each : s_members) each.first_before = each.is_new ? each.first_before : each.first;
    BeginEpoch("once more");
  }
}

void MakeBundles()
{
  while (s_bundled < s_frame + AHEAD)
  {
    const auto mine = s_mine.find(s_bundled);
    if (mine == s_mine.end()) return;
    for (const Member& member : s_members)
      if (member.here && !member.inputs.count(s_bundled)) return;
    Bundle bundle;
    bundle.here = 1;
    bundle.all = mine->second;
    for (size_t i = 0; i < s_members.size(); ++i)
    {
      Member& member = s_members[i];
      Frame held{size_t(member.ports)};
      if (member.here) held = member.inputs[s_bundled], bundle.here = uint8_t(bundle.here | 2 << i);
      member.inputs.erase(s_bundled);
      bundle.all.insert(bundle.all.end(), held.begin(), held.end());
    }
    s_mine.erase(mine);
    s_bundles[s_bundled++] = bundle;
  }
}

void SendBundles(Member& member)
{
  if (!member.here) return;
  net::Writer message = Start(Kind::Bundle, &member.way).Put(s_key).Put(s_epoch).Put(s_frame).Put(uint8_t(s_delay)).Put(member.has_inputs);
  const uint32_t first = std::max(member.has_bundles, s_bundles.empty() ? s_bundled : s_bundles.begin()->first);
  size_t ports = 0;
  if (!s_bundles.empty()) ports = s_bundles.begin()->second.all.size();
  const uint32_t most = uint32_t(ports ? PER_PACKET / (1 + ports * HELD_SIZE) : 0), count = std::min(s_bundled - std::min(first, s_bundled), most);
  message.Put(first).Put(uint8_t(count));
  for (uint32_t i = 0; i < count; ++i)
  {
    const Bundle& bundle = s_bundles[first + i];
    message.Put(bundle.here);
    PutFrame(message, bundle.all);
  }
  net::Send(member.way.at, message.data);
}

void ChooseDelay()
{
  const uint64_t now = Now();
  double trip = 0;
  uint32_t waits = s_waits;
  for (const Member& member : s_members)
    if (member.here) trip = std::max(trip, member.way.trip), waits += member.waits;
  const double frame = 1000 / (*s_host.core)->Rate();
  s_base_delay = std::clamp(int(std::ceil((trip + 5) / frame)), LEAST_DELAY, MOST_DELAY);
  if (s_delay < s_base_delay) s_delay = s_base_delay, s_delay_at = now;
  if (now - s_delay_at < 1500) return;
  const uint32_t more = waits - std::min(waits, s_waits_seen);
  s_waits_seen = waits;
  if (more >= 3 && s_delay < MOST_DELAY) ++s_delay, s_delay_at = now;
  else if (!more && now - s_delay_at > 20'000 && s_delay > s_base_delay) --s_delay, s_delay_at = now;
  else if (now - s_delay_at < 20'000) s_waits_seen = waits;
}

void Lead()
{
  const uint64_t now = Now();
  for (size_t i = 0; s_linked && i < s_members.size(); ++i)
    if (s_members[i].here && now - s_members[i].heard > GONE) Drop(i, "it doesn't answer"), i = size_t(-1);
  if (!s_linked) return;
  if (s_phase != Phase::Run && now - s_since > STARTING)
  {
    for (size_t i = 0; i < s_members.size(); ++i)
      if (!(s_members[i].flags & (s_phase == Phase::Gather ? GATHERED : LOADED))) return Drop(i, "it doesn't get any further");
  }
  if (s_phase == Phase::Gather)
  {
    const bool all = std::all_of(s_members.begin(), s_members.end(), [](const Member& each) { return !s_cable || !each.is_new || each.in.Whole(); });
    if (all)
    {
      const std::vector<uint8_t> whole = Whole();
      std::vector<GameKey> games{MyGame()};
      for (const Member& member : s_members) games.push_back(member.game);
      for (size_t i = 0; i < s_members.size(); ++i)
        if (s_cable && !Have(s_members[i].game)) return Drop(i, "its game isn't beside this one");
      if (!Build(whole, games)) return Leave("it can't begin");
      s_out.Set(whole);
      s_all_header = s_out.Header();
      for (Member& member : s_members)
      {
        member.out = s_out;
        member.is_new = false;
        member.first_before = member.first;
        member.in.Forget();
      }
      s_phase = Phase::Scatter;
      s_since = now;
      s_told = 0;
    }
  }
  if (s_phase == Phase::Scatter)
  {
    for (Member& member : s_members)
      if (!(member.flags & LOADED)) Send(member.way, member.out);
    if (std::all_of(s_members.begin(), s_members.end(), [](const Member& each) { return each.flags & LOADED; }))
    {
      s_phase = Phase::Run;
      s_told = 0;
      StartRunning();
      s_delay = LEAST_DELAY;
      ChooseDelay();
      Log("together: begins after %d ms, %d frames of delay", int(now - s_since), s_delay);
    }
  }
  if (now - s_told >= (s_phase == Phase::Run ? SAY_EVERY : TELL_EVERY))
  {
    s_told = now;
    for (Member& member : s_members)
      if (member.here) TellStatus(member);
  }
  if (s_phase == Phase::Run) ChooseDelay();
}

void AddMember(const net::Address& from, uint64_t id, const GameKey& game, int ports, const Way& way)
{
  const auto old = std::find_if(s_members.begin(), s_members.end(), [&](const Member& each) { return each.id == id; });
  if (old != s_members.end() && old->here) return;
  if (s_linked && (!s_leads || s_phase != Phase::Run)) return;
  if (!Wants() || (s_joining && s_joining < s_id)) return;
  if (PortsTaken() + ports > s_most || s_members.size() + 1 >= MOST_MEMBERS) return;
  if (const Found found = s_cable ? Find(game) : SameGame(game, MyGame()) ? Found::Yes : Found::No; found != Found::Yes)
  {
    if (found == Found::No && s_written.size() < MOST_CALLERS && s_written.insert(id).second) Log("together: %s has a game that isn't beside this one", Name(from).c_str());
    return;
  }
  // Those that left made room
  s_members.erase(std::remove_if(s_members.begin(), s_members.end(), [](const Member& each) { return !each.here; }), s_members.end());
  for (Member& each : s_members) each.first_before = each.first;
  if (!s_linked)
  {
    s_linked = s_leads = true;
    s_joining = 0;
    s_key = Random();
    s_grouped = Now();
    s_epoch = 0;
    s_tries = 0;
    s_me.first = 0;
    s_leader = s_id;
  }
  Member member;
  member.id = id, member.game = game, member.ports = uint8_t(ports);
  member.way = way;
  member.way.at = from;
  member.heard = Now();
  s_members.push_back(member);
  Log("together: %s joins", Name(from).c_str());
  BeginEpoch("this one leads");
}

// ---- the others

void TellLeader()
{
  net::Writer report = Start(Kind::Report, &s_to_leader).Put(s_key).Put(s_epoch).Put(uint8_t(s_flags));
  PutHeader(report, s_out.Header());
  net::Send(s_to_leader.at, report.data);
}

void Follow()
{
  const uint64_t now = Now();
  if (now - s_leader_heard > GONE) return Leave("the leading computer doesn't answer");
  if (s_phase == Phase::Gather && s_cable && s_flags & GATHERED && !s_out.Done()) Send(s_to_leader, s_out);
  // Another player's game may still be read: the leader hears from here meanwhile, and the window goes on
  bool soon = false;
  if (s_cable && s_phase != Phase::Run && !(s_flags & (LOADED | FAILED)))
    for (const Member& member : s_members) soon |= Find(member.game) == Found::Soon;
  if (s_phase == Phase::Scatter && s_in.Whole() && !soon && !(s_flags & (LOADED | FAILED)))
  {
    std::vector<GameKey> games;
    for (const Member& member : s_members) games.push_back(member.game);
    const std::vector<uint8_t> whole = s_in.Take();
    const bool good = !whole.empty() && Build(whole, games);
    s_flags = uint8_t(s_flags | (good ? LOADED : FAILED));
    s_in.Forget();
    if (!good)
    {
      TellLeader();
      return Leave("it can't begin");
    }
    StartRunning();
    s_told = 0;
  }
  if (now - s_told >= (s_phase == Phase::Run ? SAY_EVERY : TELL_EVERY)) s_told = now, TellLeader();
}

void SendInputs()
{
  net::Writer message = Start(Kind::Input, &s_to_leader).Put(s_key).Put(s_epoch).Put(s_frame).Put(s_bundled).Put(s_waits).Put(s_sum_frame).Put(s_sum);
  const uint32_t first = s_heard_inputs, most = uint32_t(PER_PACKET / (s_me.ports * HELD_SIZE)), count = std::min(s_made - first, std::min(most, 255u));
  message.Put(first).Put(uint8_t(count));
  for (uint32_t i = 0; i < count; ++i) PutFrame(message, s_mine[first + i]);
  net::Send(s_to_leader.at, message.data);
}

void ReadStatus(net::Reader& from, uint64_t id)
{
  const uint64_t key = from.Get<uint64_t>();
  const uint32_t epoch = from.Get<uint32_t>();
  const auto phase = Phase(from.Get<uint8_t>());
  const BlobHeader header = GetHeader(from);
  const int count = from.Get<uint8_t>();
  if (count < 2 || count > MOST_MEMBERS || phase < Phase::Gather || phase > Phase::Run) return;
  std::vector<Member> members;
  int ports = 0, me = -1;
  for (int i = 0; i < count; ++i)
  {
    Member member;
    member.id = from.Get<uint64_t>(), member.first = from.Get<uint8_t>(), member.ports = from.Get<uint8_t>();
    member.game = GetKey(from);
    if (member.first != ports || !member.ports || member.ports > s_most) return;
    ports += member.ports;
    if (member.id == s_id) me = i;
    members.push_back(member);
  }
  if (!from.Good() || me < 1 || ports > s_most || members[0].id != id || members[size_t(me)].ports != s_me.ports) return;
  if (s_linked ? s_leads || key != s_key || id != s_leader : id != s_joining || !Wants()) return;
  if (!s_linked)
  {
    s_to_leader = s_callers[id].way;
    s_linked = true, s_leads = false;
    s_key = key, s_leader = id;
    s_epoch = 0;
    s_joining = 0;
    s_leader_heard = Now();
    Log("together: %s leads", Name(s_to_leader.at).c_str());
  }
  if (epoch < s_epoch) return;
  if (epoch > s_epoch)
  {
    s_epoch = epoch;
    s_members = members;
    s_flags = 0;
    s_in.Forget();
    s_told = 0;
    // The leader has this console already, if it was there before
    std::vector<uint8_t> state;
    if (!s_cable) s_flags = GATHERED;
    else
    {
      auto* const cable = dynamic_cast<Cable*>(s_host.core->get());
      if (cable) cable->SaveOne(cable->Own(), &state);
      else (*s_host.core)->SaveState(&state);
      s_out.Set(state);
      s_flags = GATHERED;
    }
    s_me.first = members[size_t(me)].first;
    s_phase = Phase::Gather;
  }
  if (phase == Phase::Scatter && s_phase == Phase::Gather)
  {
    if (!s_in.Expect(header)) return Leave("its console can't be right");
    s_phase = Phase::Scatter;
  }
  if (phase == Phase::Run && s_phase == Phase::Scatter && s_flags & LOADED)
  {
    s_phase = Phase::Run;
    Log("together: begins, player %d of %d", me + 1, count);
  }
}

// ---- what comes in

void Look() // whom to join
{
  if (s_linked || !Wants()) return;
  const uint64_t now = Now();
  if (s_joining && now - s_joining_since > 5000) s_joining = 0;
  const Caller* best = nullptr;
  for (const auto& [id, caller] : s_callers)
  {
    if (!caller.wants || caller.open < s_me.ports || now - caller.way.heard > 1500) continue;
    if (s_cable ? !Have(caller.game) : !SameGame(caller.game, MyGame())) continue;
    // One that others are with already leads; of two that are alone, the lower number does
    if (caller.leader ? caller.leader != id : id > s_id) continue;
    if (!best || bool(caller.leader) > bool(best->leader) || (bool(caller.leader) == bool(best->leader) && id < best->id)) best = &caller;
  }
  if (!best) return;
  if (s_joining != best->id) s_joining = best->id, s_joining_since = now;
  net::Writer join = Start(Kind::Join, &best->way);
  PutKey(join, MyGame());
  join.Put(s_me.ports).Put(best->word);
  net::Send(best->way.at, join.data);
}

// Those who began at the same moment may have made two groups. Of two leaders the one with the higher number gives its group up, and all
// in it find the other. Not when they have been playing for a while
void Merge()
{
  const uint64_t now = Now();
  if (!s_leads || s_phase != Phase::Run || now - s_grouped > YOUNG) return;
  for (const auto& [id, caller] : s_callers)
    if (id < s_id && caller.leader == id && caller.wants && caller.open >= PortsTaken() && now - caller.way.heard < 1500 && SameGame(caller.game, MyGame()))
      return Leave("another group has room for this one");
}

void ReadHello(net::Reader& from, uint64_t id, const net::Address& at, uint32_t stamp)
{
  const uint64_t family = from.Get<uint64_t>();
  const bool cable = from.Get<uint8_t>();
  const auto system = System(from.Get<uint8_t>());
  Caller caller;
  caller.game = GetKey(from);
  caller.leader = from.Get<uint64_t>();
  caller.wants = from.Get<uint8_t>(), caller.open = from.Get<uint8_t>(), caller.ports = from.Get<uint8_t>();
  caller.word = from.Get<uint64_t>();
  const uint64_t back = from.Get<uint64_t>(), to = from.Get<uint64_t>();
  net::Address where{};
  where.sin_addr.s_addr = from.Get<uint32_t>(), where.sin_port = from.Get<uint16_t>();
  if (!from.Good() || family != s_family || cable != s_cable) return;
  if (system != (s_host.setup.system == System::GameBoyColor ? System::GameBoy : s_host.setup.system)) return;
  if (caller.word || back || to)
  {
    // To this copy, and to its address: or somebody passes on what was said to them. (Further away a router may have changed the address)
    if (to != s_id || (net::Nearness(at) && (net::Nearness(where) != 2 || ntohs(where.sin_port) != net::Port()))) return;
  }
  const auto old = s_callers.find(id);
  const bool fresh = old == s_callers.end(), same = !fresh && net::Same(old->second.way.at, at), told = back == Word(at, id);
  // Another way to one that is known, and no better
  if (!fresh && !same && Now() - old->second.way.heard < NEARER_WAY && net::Nearness(at) <= net::Nearness(old->second.way.at)) return;
  // It hasn't heard from here yet, at that address, or has forgotten it. (To all it says the same for ever, also to those it knows)
  if (!told && (!same || caller.word) && s_on && ++s_answers <= MOST_ANSWERS) net::Send(at, Greeting(id, at, caller.word).data);
  if (!told && !same) return;
  if (fresh && s_callers.size() >= MOST_CALLERS)
  {
    // Those that no longer call make room: made-up ones would keep everyone else out
    for (auto it = s_callers.begin(); it != s_callers.end();)
      it = it->first != s_joining && Now() - it->second.way.heard > FORGET ? s_callers.erase(it) : std::next(it);
    if (s_callers.size() >= MOST_CALLERS) return;
  }
  Caller& known = s_callers[id];
  caller.id = id;
  caller.way = known.way;
  caller.answered = known.answered;
  if (!caller.word) caller.word = known.word;
  known = caller;
  Heard(&known.way, at, stamp, 0, 0xFFFF);
  if (!same) net::Send(at, Greeting(id, at, caller.word).data);
  // It may know this address, and not be found itself. Never more than an answer, as its own may be made up
  const uint64_t now = Now();
  if (!s_on || net::Nearness(at) || (known.answered && now - known.answered < ANSWER_EVERY)) return;
  known.answered = now;
  net::Send(at, Greeting().data);
}

void ReadInput(net::Reader& from, Member& member)
{
  from.Get<uint32_t>(); // its frame
  const uint32_t has = from.Get<uint32_t>(), waits = from.Get<uint32_t>(), sum_frame = from.Get<uint32_t>();
  const uint64_t sum = from.Get<uint64_t>();
  const uint32_t first = from.Get<uint32_t>();
  const int count = from.Get<uint8_t>();
  if (!from.Good() || has > s_bundled || first > member.has_inputs || from.Left() != size_t(count) * member.ports * HELD_SIZE) return;
  member.has_bundles = std::max(member.has_bundles, has);
  member.waits = std::max(member.waits, waits);
  for (int i = 0; i < count; ++i)
  {
    const Frame frame = GetFrame(from, member.ports);
    const uint32_t at = first + uint32_t(i);
    if (at != member.has_inputs || at >= s_frame + AHEAD) continue;
    member.inputs[at] = frame;
    ++member.has_inputs;
  }
  const uint32_t before = s_bundled;
  MakeBundles();
  if (s_bundled != before)
    for (Member& each : s_members) SendBundles(each);
  if (sum_frame)
    if (const auto it = s_sums.find(sum_frame); it != s_sums.end() && it->second != sum)
    {
      Log("warning together: the consoles went apart before frame %u", sum_frame);
      if (++s_tries > MOST_TRIES) return Leave("the consoles don't stay alike");
      for (Member& each : s_members) each.first_before = each.first;
      s_members.erase(std::remove_if(s_members.begin(), s_members.end(), [](const Member& each) { return !each.here; }), s_members.end());
      BeginEpoch("the same consoles again");
    }
}

void ReadBundle(net::Reader& from)
{
  const uint32_t frame = from.Get<uint32_t>();
  const int delay = from.Get<uint8_t>();
  const uint32_t has = from.Get<uint32_t>(), first = from.Get<uint32_t>();
  const int count = from.Get<uint8_t>();
  int ports = 0;
  for (const Member& member : s_members) ports += member.ports;
  if (!from.Good() || has > s_made || first > s_bundled || from.Left() != size_t(count) * (1 + size_t(ports) * HELD_SIZE)) return;
  if (delay >= LEAST_DELAY && delay <= MOST_DELAY) s_delay = delay;
  for (; s_heard_inputs < has; ++s_heard_inputs) s_mine.erase(s_heard_inputs);
  for (int i = 0; i < count; ++i)
  {
    Bundle bundle;
    bundle.here = from.Get<uint8_t>();
    bundle.all = GetFrame(from, ports);
    if (first + uint32_t(i) != s_bundled || s_bundled >= s_frame + AHEAD) continue;
    s_bundles[s_bundled++] = std::move(bundle);
  }
  // Where the leader is about now
  const double there = frame + s_to_leader.trip / 2 / 1000 * (*s_host.core)->Rate();
  s_ahead += (std::clamp(s_frame - there, -30.0, 30.0) - s_ahead) * 0.1;
}

void Read(const std::vector<uint8_t>& message, const net::Address& at)
{
  net::Reader from(message);
  if (from.Get<uint64_t>() != MARK || from.Get<uint16_t>() != VERSION) return;
  const auto kind = Kind(from.Get<uint8_t>());
  const uint64_t id = from.Get<uint64_t>();
  const uint32_t stamp = from.Get<uint32_t>(), echo = from.Get<uint32_t>();
  const uint16_t held = from.Get<uint16_t>();
  if (!from.Good() || !id || id == s_id) return;
  if (kind == Kind::Hello) return ReadHello(from, id, at, stamp);
  if (kind == Kind::Join)
  {
    const GameKey game = GetKey(from);
    const int ports = from.Get<uint8_t>();
    const uint64_t back = from.Get<uint64_t>();
    const auto caller = s_callers.find(id);
    if (!from.Good() || ports < 1 || ports > s_most || back != Word(at, id) || caller == s_callers.end()) return;
    Heard(&caller->second.way, at, stamp, echo, held);
    return AddMember(at, id, game, ports, caller->second.way);
  }
  if (kind == Kind::Status)
  {
    if (!s_linked && (id != s_joining || !s_callers.count(id) || !net::Same(s_callers[id].way.at, at))) return;
    Way* const way = s_linked ? &s_to_leader : &s_callers[id].way;
    if (s_linked && (s_leads || id != s_leader)) return;
    net::Reader peek = from;
    if (s_linked && peek.Get<uint64_t>() != s_key) return;
    Heard(way, at, stamp, echo, held);
    if (s_linked) s_leader_heard = Now();
    return ReadStatus(from, id);
  }
  const uint64_t key = from.Get<uint64_t>();
  if (!from.Good()) return;
  Member* member = nullptr;
  if (s_linked && key == s_key && s_leads)
    for (Member& each : s_members)
      if (each.id == id && each.here) member = &each;
  const bool from_leader = s_linked && key == s_key && !s_leads && id == s_leader;
  if (!member && !from_leader)
  {
    // It hasn't heard that it is over
    if (kind == Kind::Input || kind == Kind::Report || kind == Kind::Bundle)
    {
      Way way;
      way.at = at;
      net::Send(at, Start(Kind::Bye, &way).Put(key).data);
    }
    return;
  }
  if (kind == Kind::Bye)
  {
    if (member) return Drop(size_t(member - s_members.data()), "it said so");
    return Leave("the leading computer has left");
  }
  Way& way = member ? member->way : s_to_leader;
  Heard(&way, at, stamp, echo, held);
  (member ? member->heard : s_leader_heard) = Now();
  if (from.Get<uint32_t>() != s_epoch || !from.Good()) return;
  switch (kind)
  {
    case Kind::Report:
    {
      if (!member) return;
      const uint8_t flags = from.Get<uint8_t>();
      const BlobHeader header = GetHeader(from);
      if (!from.Good()) return;
      if (flags & FAILED) return Drop(size_t(member - s_members.data()), "it can't begin");
      member->flags = uint8_t(flags & (s_phase == Phase::Gather ? GATHERED : GATHERED | LOADED));
      if (s_phase == Phase::Gather && s_cable && member->is_new && flags & GATHERED && !member->in.Expects(header) && !member->in.Expect(header))
        return Drop(size_t(member - s_members.data()), "its console can't be right");
      return;
    }
    case Kind::Data:
    {
      const uint32_t index = from.Get<uint32_t>();
      BlobIn& in = member ? member->in : s_in;
      if (!from.Good() || (member ? s_phase != Phase::Gather : s_phase != Phase::Scatter)) return;
      in.Put(index, from.Rest(), from.Left());
      static int since;
      if (in.Whole() || ++since % 8 == 0) Confirm(way, in);
      return;
    }
    case Kind::Got:
    {
      const uint32_t first = from.Get<uint32_t>();
      if (!from.Good() || from.Left() != 32) return;
      (member ? member->out : s_out).Got(first, from.Rest());
      return;
    }
    case Kind::Input:
      if (member && s_phase == Phase::Run) ReadInput(from, *member);
      return;
    case Kind::Bundle:
      if (!member && s_phase == Phase::Run) ReadBundle(from);
      return;
    default: return;
  }
}

void ReadAll()
{
  static std::vector<uint8_t> message;
  net::Address from;
  // Someone who sends without end doesn't keep the game from going on
  for (int i = 0; i < MOST_AT_ONCE && net::Receive(&message, &from); ++i) Read(message, from);
}

} // namespace

void Open(const Host& host)
{
  s_host = host;
  s_host.setup.battery.clear();
  s_cable = MostOnCable(host.setup.system) > 0;
  s_most = s_cable ? MostOnCable(host.setup.system) : MostPlayers(host.setup.system);
  s_on = s_cable ? On("link_cable") : Get("play_together") != "off";
  s_share = !s_cable && Get("play_together") == "on";
  s_id = Random();
  s_secret = Random();
  s_me.id = s_id;
  s_me.ports = uint8_t(s_cable ? 1 : std::clamp(host.players, 1, std::max(s_most - 1, 1)));
  // Copies that Pogue shows beside each other are for each other
  if (const char* parent = std::getenv("POGUE_WINDOW_PARENT"); parent && *parent)
  {
    const auto boot = ReadFile("/proc/sys/kernel/random/boot_id", 64);
    const int64_t group = getpgrp();
    s_family = Sum(&group, sizeof group, boot ? Sum(boot->data(), boot->size()) : 1) | 1;
  }
}

void Close()
{
  s_enough = true;
  if (s_linked) Leave("the game ends");
  net::Close();
}

bool CanShare() { return s_on && !s_cable && s_most > 1; }
bool Sharing() { return s_share; }

void Share(bool on)
{
  s_share = on && CanShare();
  if (!s_share && s_linked) Leave("the player chose so");
}

void Update(bool runs)
{
  s_runs = runs;
  if (!s_on) return;
  if (!Wants() && !s_linked)
  {
    s_since = 0;
    s_joining = 0;
    if (net::IsOpen()) ReadAll(); // so that nothing old waits there
    return;
  }
  if (!net::IsOpen() && !net::Open(Get("lan_peers")))
  {
    s_on = false;
    return;
  }
  const uint64_t now = Now();
  if (!s_since) s_since = now;
  ReadAll();
  if (!s_linked)
  {
    if (now - s_called >= CALL_EVERY)
    {
      s_called = now;
      Call();
      if (now - s_since >= LOOK_FOR) Look();
    }
    return;
  }
  if (now - s_called >= (s_leads && PortsTaken() < s_most ? CALL_EVERY : CALL_EVERY * 4)) s_called = now, Call();
  if (s_leads) Lead(), Merge();
  else Follow();
  if (s_linked && s_cable && s_phase == Phase::Run && !(*s_host.core)->WantsCable()) Leave("the game doesn't use the cable any more");
}

bool CanRun()
{
  if (!s_linked) return true;
  if (s_phase == Phase::Run)
  {
    // What is held now counts some frames later
    const uint32_t target = s_frame + uint32_t(s_delay) + 1;
    if (s_made < target)
    {
      const Pads pads = input::Now();
      Frame frame{size_t(s_me.ports)};
      for (int i = 0; i < s_me.ports; ++i)
      {
        frame[size_t(i)].buttons = pads.port[i].buttons;
        for (int axis = 0; axis < 4; ++axis) frame[size_t(i)].axes[axis] = int8_t(std::clamp(int(std::lround(pads.port[i].axes[axis] / 258.0)), -127, 127));
      }
      while (s_made < target) s_mine[s_made++] = frame;
      if (s_leads)
      {
        MakeBundles();
        for (Member& member : s_members) SendBundles(member);
      }
      else SendInputs();
    }
    s_waited = false;
    if (s_bundled > s_frame) return true;
  }
  const uint64_t until = Now() + (s_phase == Phase::Run ? 12 : 4);
  const uint32_t epoch = s_epoch;
  int sent = 0;
  while (Now() < until)
  {
    net::Wait(int(std::min<uint64_t>(until - Now(), 4)));
    ReadAll();
    if (!s_linked) return false; // the console is another one: a new turn
    if (s_phase != Phase::Run || s_epoch != epoch) continue;
    if (s_bundled > s_frame)
    {
      s_waited = true;
      ++s_waits;
      return true;
    }
    // Something may have been lost
    if (++sent % 2) continue;
    if (s_leads)
      for (Member& member : s_members) SendBundles(member);
    else SendInputs();
  }
  return false;
}

Pads Next()
{
  if (!s_linked) return input::Now();
  Pads pads;
  const auto it = s_bundles.find(s_frame);
  if (it == s_bundles.end()) return pads;
  const Bundle& bundle = it->second;
  for (size_t i = 0; i < bundle.all.size() && i < size_t(Pads::PORTS); ++i)
  {
    pads.port[i].buttons = bundle.all[i].buttons;
    for (int axis = 0; axis < 4; ++axis) pads.port[i].axes[axis] = int16_t(bundle.all[i].axes[axis] * 258);
  }
  if (const uint8_t gone = uint8_t(s_here & ~bundle.here); gone)
    if (auto* cable = dynamic_cast<Cable*>(s_host.core->get()))
      for (int i = 0; i < MOST_MEMBERS; ++i)
        if (gone >> i & 1 && i < cable->Consoles()) cable->Unplug(i);
  s_here = bundle.here;
  return pads;
}

void Done()
{
  if (!s_linked) return;
  if (s_leads)
  {
    // Kept until everyone has them
    uint32_t least = s_frame;
    for (const Member& member : s_members)
      if (member.here) least = std::min(least, member.has_bundles);
    while (!s_bundles.empty() && s_bundles.begin()->first < least) s_bundles.erase(s_bundles.begin());
  }
  else s_bundles.erase(s_frame);
  if (++s_frame % CHECK_EVERY == 0)
  {
    static std::vector<uint8_t> state;
    (*s_host.core)->SaveState(&state);
    s_sum = Sum(state.data(), state.size());
    s_sum_frame = s_frame;
    if (s_leads)
    {
      s_sums[s_frame] = s_sum;
      while (s_sums.size() > 8) s_sums.erase(s_sums.begin());
    }
  }
}

void Rest(uint64_t until)
{
  for (uint64_t now = SDL_GetTicksNS(); s_linked && now + 1'500'000 < until; now = SDL_GetTicksNS())
  {
    net::Wait(int((until - now) / 1'000'000));
    ReadAll();
  }
}

bool Linked() { return s_linked; }
bool Guest() { return s_guest; }
double Stretch() { return s_linked && !s_leads ? std::clamp(s_ahead * 0.02, -0.02, 0.04) : 0; }
bool Waited() { return s_linked && s_waited; }

void Report()
{
  double trip = s_leads ? 0 : s_to_leader.trip;
  for (const Member& member : s_members) trip = std::max(trip, member.way.trip);
  Log("together: frame %u, %d frames of delay, %.1f ms there and back, %.1f ahead, waited %u times", s_frame, s_delay, trip, s_ahead, s_waits);
}

} // namespace pogue::link
