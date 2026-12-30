#include "games.h"

#include "archive.h"
#include "battery.h"

#include <mgba-util/sha1.h>
#include <mgba-util/crc32.h>

#include <algorithm>
#include <cstring>
#include <fstream>
#include <set>

namespace pogue {

namespace {

using Bytes = std::vector<uint8_t>;

constexpr size_t LARGEST = 64u << 20;      // of a game: the largest Nintendo 64 cartridges
constexpr size_t LARGEST_FILE = 128u << 20; // of an archive
constexpr size_t SMALLEST = 1024;
const Problem NOT_A_GAME{"not-a-game", "it isn't a game for any of these consoles"};

struct SystemWords
{
  System system;
  const char *code, *name, *id;
};
const SystemWords SYSTEMS[] = {
  {System::GameBoy, "gb", "Game Boy", "GB"},
  {System::GameBoyColor, "gbc", "Game Boy Color", "GBC"},
  {System::GameBoyAdvance, "gba", "Game Boy Advance", "GBA"},
  {System::Nes, "nes", "NES", "NES"},
  {System::Snes, "snes", "SNES", "SNES"},
  {System::Nintendo64, "n64", "Nintendo 64", "N64"},
  {System::MegaDrive, "megadrive", "Mega Drive", "MD"},
  {System::MasterSystem, "mastersystem", "Master System", "SMS"},
};

const SystemWords* Words(System system)
{
  for (const SystemWords& words : SYSTEMS)
    if (words.system == system) return &words;
  return nullptr;
}

const char* const EXTENSIONS[] = {".nes", ".fds", ".sfc", ".smc", ".gb", ".gbc", ".gba", ".z64", ".n64", ".v64", ".md", ".gen", ".bin", ".sms"};

bool HasGameName(const std::string& name)
{
  const std::string extension = Lower(fs::path(name).extension().string());
  return std::any_of(std::begin(EXTENSIONS), std::end(EXTENSIONS), [&](const char* each) { return extension == each; });
}

uint32_t Little16(const Bytes& data, size_t at) { return at + 2 <= data.size() ? uint32_t(data[at] | data[at + 1] << 8) : 0; }

bool Has(const Bytes& data, size_t at, const char* text)
{
  const size_t size = std::strlen(text);
  return at + size <= data.size() && !std::memcmp(&data[at], text, size);
}

// A name in a cartridge: plain letters, without what fills it up. Others have none here
std::string HeaderText(const Bytes& data, size_t at, size_t size)
{
  std::string text;
  for (size_t i = at; i < at + size && i < data.size() && data[i]; ++i)
  {
    if (data[i] < ' ' || data[i] > '~') return {};
    if (data[i] != ' ' || (!text.empty() && text.back() != ' ')) text += char(data[i]);
  }
  while (!text.empty() && text.back() == ' ') text.pop_back();
  return text;
}

// ---- what each console's games look like

// Before a SNES game or a Mega Drive one, from the devices that copied cartridges
constexpr size_t COPIER_HEADER = 512;

bool IsGameBoy(const Bytes& data, bool named)
{
  if (data.size() < 0x8000 / 2 || data.size() < 0x150) return false;
  uint8_t sum = 0;
  for (size_t i = 0x134; i < 0x14D; ++i) sum = uint8_t(sum - data[i] - 1);
  const bool logo = doCrc32(&data[0x104], 48) == 0x46195417;
  // Games without a licence often have another logo, or a wrong sum
  return (sum == data[0x14D] && logo) || (named && (sum == data[0x14D] || logo));
}

bool IsGameBoyAdvance(const Bytes& data)
{
  if (data.size() < 0xC0 || data[3] != 0xEA || data[0xB2] != 0x96) return false;
  return true;
}

// The score of a SNES cartridge's header at `at`, -1: there can't be one
int SnesScore(const Bytes& data, size_t at, bool high)
{
  if (at + 0x50 > data.size()) return -1;
  const uint32_t reset = Little16(data, at + 0x4C);
  if (reset < 0x8000) return -1;
  int score = 0;
  const uint8_t map = data[at + 0x25] & 0xEF, kind = data[at + 0x26], size = data[at + 0x27], ram = data[at + 0x28];
  if (high ? map == 0x21 || map == 0x25 || map == 0x31 || map == 0x35 : map == 0x20 || map == 0x22 || map == 0x23) score += 2;
  score += (kind & 15) <= 10, score += size >= 7 && size <= 13, score += ram <= 8;
  const uint32_t complement = Little16(data, at + 0x2C), sum = Little16(data, at + 0x2E);
  if ((sum ^ complement) == 0xFFFF && sum && complement) score += 6;
  const size_t start = at - (high ? 0xFFB0 : 0x7FB0) + (high ? reset : reset & 0x7FFF);
  if (start < data.size())
  {
    static const uint8_t likely[] = {0x78, 0x18, 0x38, 0x9C, 0x4C, 0x5C, 0x20, 0x22, 0xC2, 0xE2, 0xA9, 0xA2, 0xA0};
    if (std::memchr(likely, data[start], sizeof likely)) score += 2;
    else if (data[start] == 0x00 || data[start] == 0xFF) score -= 4;
  }
  return score;
}

// Where a SNES cartridge's header is, or 0
size_t SnesHeader(const Bytes& data, bool named)
{
  int best = named ? 4 : 9;
  size_t where = 0;
  for (const auto& [at, high] : {std::pair<size_t, bool>(0x7FB0, false), {0xFFB0, true}, {0x40FFB0, true}, {0x407FB0, false}})
    if (const int score = SnesScore(data, at, high); score > best) best = score, where = at;
  return where;
}

// The chip in a SNES cartridge whose program isn't here, and which the console doesn't work without
std::string SnesNeeds(const Bytes& data, size_t header)
{
  const uint8_t kind = data[header + 0x26], more = data[header + 0x0F];
  const std::string title(data.begin() + long(header) + 0x10, data.begin() + long(header) + 0x25);
  if ((kind & 15) < 3) return {};
  if (kind >> 4 == 0 && title.compare(0, 11, "SD\xB6\xDE\xDD\xC0\xDE\xD1GX") == 0) return "DSP-3";
  if (kind >> 4 == 15 && more == 1 && title.compare(0, 18, "2DAN MORITA SHOUGI") == 0) return "ST011";
  if (kind >> 4 == 15 && more == 2) return "ST018";
  return {};
}

size_t MegaDriveHeader(const Bytes& data)
{
  return Has(data, 0x100, "SEGA") || Has(data, 0x101, "SEGA") ? 0x100 : 0;
}

// 16 KB at a time: the odd bytes first, then the even ones
Bytes Untangle(const Bytes& data)
{
  constexpr size_t BLOCK = 16384;
  Bytes to(data.size() / BLOCK * BLOCK);
  for (size_t block = 0; block + BLOCK <= data.size(); block += BLOCK)
    for (size_t i = 0; i < BLOCK / 2; ++i) to[block + i * 2 + 1] = data[block + i], to[block + i * 2] = data[block + BLOCK / 2 + i];
  return to;
}

size_t MasterSystemHeader(const Bytes& data)
{
  for (const size_t at : {0x7FF0, 0x3FF0, 0x1FF0})
    if (Has(data, at, "TMR SEGA")) return at;
  return 0;
}

// The Nintendo 64's own order of bytes
bool SortNintendo64(Bytes* data)
{
  if (data->size() < 4096 || data->size() % 4) return false;
  uint8_t* const d = data->data();
  const uint32_t mark = uint32_t(d[0]) << 24 | uint32_t(d[1]) << 16 | uint32_t(d[2]) << 8 | d[3];
  if (mark == 0x80371240) return true;
  if (mark != 0x37804012 && mark != 0x40123780) return false;
  for (size_t i = 0; i < data->size(); i += 4)
  {
    if (mark == 0x37804012) std::swap(d[i], d[i + 1]), std::swap(d[i + 2], d[i + 3]);
    else std::swap(d[i], d[i + 3]), std::swap(d[i + 1], d[i + 2]);
  }
  return true;
}

const char* RegionOf(char letter)
{
  switch (letter)
  {
    case 'J': return "Japan";
    case 'E': case 'N': case 'B': return "America";
    case 'P': case 'D': case 'F': case 'I': case 'S': case 'X': case 'Y': case 'Z': case 'H': case 'U': case 'L': case 'W': return "Europe";
    default: return "";
  }
}

// ---- names

// What is in round and square brackets, by its words
std::set<std::string> Marks(const std::string& name)
{
  std::set<std::string> marks;
  std::string word;
  int depth = 0;
  for (const char c : name)
  {
    if (c == '(' || c == '[') ++depth;
    else if (depth && c != ')' && c != ']' && c != ',')
    {
      if (c != ' ' || !word.empty()) word += c;
      continue;
    }
    if (!word.empty()) marks.insert(word), word.clear();
    if ((c == ')' || c == ']') && depth) --depth;
  }
  return marks;
}

std::string RegionByName(const std::string& name)
{
  const std::set<std::string> marks = Marks(name);
  const auto any = [&](std::initializer_list<const char*> words) {
    return std::any_of(words.begin(), words.end(), [&](const char* word) { return marks.count(word); });
  };
  if (any({"USA", "U", "UE", "JU", "JUE", "World", "W", "Brazil", "Canada"})) return "America";
  if (any({"Europe", "E", "Germany", "France", "Spain", "Italy", "Australia", "Sweden", "Netherlands", "UK", "G", "F", "S", "I", "A"})) return "Europe";
  if (any({"Japan", "J", "Korea", "K", "Asia"})) return "Japan";
  return {};
}

// "Test Game, The (USA) [!]" is The Test Game
std::string CleanName(std::string name)
{
  if (name.find(' ') == name.npos) std::replace(name.begin(), name.end(), '_', ' ');
  std::string clean;
  int depth = 0;
  for (const char c : name)
  {
    if (c == '(' || c == '[') ++depth;
    else if ((c == ')' || c == ']') && depth) --depth;
    else if (!depth && (c != ' ' || (!clean.empty() && clean.back() != ' '))) clean += c;
  }
  while (!clean.empty() && clean.back() == ' ') clean.pop_back();
  for (const char* article : {"The", "A", "An", "Der", "Die", "Das", "Le", "La", "Les", "El", "Il"})
  {
    const std::string after = std::string(", ") + article;
    const size_t at = clean.find(after);
    if (at == clean.npos || !at) continue;
    const std::string rest = clean.substr(at + after.size());
    if (!rest.empty() && rest.compare(0, 3, " - ") != 0) continue;
    clean = std::string(article) + " " + clean.substr(0, at) + rest;
    break;
  }
  return clean;
}

std::string Hex(const uint8_t* data, size_t size)
{
  std::string text;
  for (size_t i = 0; i < size; ++i) text += "0123456789ABCDEF"[data[i] >> 4], text += "0123456789ABCDEF"[data[i] & 15];
  return text;
}

// Knows what `data` is, or leaves the system at None
void Recognise(Bytes data, const std::string& file_name, Game* game)
{
  const std::string extension = Lower(fs::path(file_name).extension().string());
  const auto named = [&](std::initializer_list<const char*> names) {
    return std::any_of(names.begin(), names.end(), [&](const char* name) { return extension == name; });
  };
  size_t apart = 0; // what of the contents isn't the cartridge's
  std::string region;
  // Devices that copied cartridges put a header of 512 bytes before SNES and Mega Drive games
  const bool copied = data.size() % 1024 == COPIER_HEADER && data.size() > 0x4000;
  const Bytes plain = copied ? Bytes(data.begin() + COPIER_HEADER, data.end()) : Bytes();

  if (Has(data, 0, "NES\x1A") && data.size() > 16 + 8192)
  {
    game->system = System::Nes;
    apart = 16;
    const bool newer = (data[7] & 0x0C) == 0x08;
    if (newer ? (data[12] & 3) == 1 : data[9] == 1 && !data[10]) region = "Europe";
  }
  else if (Has(data, 0, "FDS\x1A") || Has(data, 0, "\1*NINTENDO-HVC*"))
  {
    game->system = System::Nes;
    apart = data[0] == 'F' ? 16 : 0;
    region = "Japan";
    game->needs = "bios";
  }
  else if (SortNintendo64(&data))
  {
    game->system = System::Nintendo64;
    game->title = HeaderText(data, 0x20, 20);
    region = RegionOf(char(data[0x3E]));
  }
  else if (IsGameBoy(data, named({".gb", ".gbc"})))
  {
    game->system = data[0x143] & 0x80 ? System::GameBoyColor : System::GameBoy;
    game->title = HeaderText(data, 0x134, data[0x143] & 0x80 ? 11 : 16);
    if (!data[0x14A] && (data[0x14B] || data[0x144])) region = "Japan";
  }
  else if (IsGameBoyAdvance(data))
  {
    game->system = System::GameBoyAdvance;
    game->title = HeaderText(data, 0xA0, 12);
    region = RegionOf(char(data[0xAF]));
  }
  else if (MasterSystemHeader(data) && !MegaDriveHeader(data))
  {
    const uint8_t where = data[MasterSystemHeader(data) + 15] >> 4;
    if (where >= 5 && where <= 7) return; // for the Game Gear
    game->system = System::MasterSystem;
    if (where == 3) region = "Japan";
  }
  else
  {
    if (copied)
    {
      if (MegaDriveHeader(plain)) data = plain;
      else if (const Bytes sorted = Untangle(plain); MegaDriveHeader(sorted)) data = sorted;
    }
    if (MegaDriveHeader(data))
    {
      if (Has(data, 0x105, "32X")) return;
      game->system = System::MegaDrive;
      game->title = HeaderText(data, 0x150, 48);
      if (game->title.empty()) game->title = HeaderText(data, 0x120, 48);
      // The one game with a chip like that, whose program isn't in most copies of it
      if (Lower(game->title) == "virtua racing") game->needs = "SVP";
      const std::string regions = HeaderText(data, 0x1F0, 3);
      const auto sold = [&](const char* letters) { return regions.find_first_of(letters) != regions.npos; };
      if (regions.size() == 1 && std::string("0123456789ABCDF").find(regions) != std::string::npos && regions != "E")
      {
        const long bits = std::strtol(regions.c_str(), nullptr, 16);
        region = bits & 4 ? "America" : bits & 8 ? "Europe" : bits & 1 ? "Japan" : "";
      }
      else region = sold("U") ? "America" : sold("E") ? "Europe" : sold("J") ? "Japan" : "";
    }
    else
    {
      const bool snes = named({".sfc", ".smc"});
      if (copied && SnesHeader(plain, true)) data = plain;
      if (const size_t header = SnesHeader(data, snes))
      {
        game->system = System::Snes;
        game->title = HeaderText(data, header + 0x10, 21);
        game->needs = SnesNeeds(data, header);
        const uint8_t country = data[header + 0x29];
        region = !country || country == 13 ? "Japan" : country == 1 || country == 15 || country == 16 ? "America" : country <= 17 ? "Europe" : "";
      }
      else if (named({".sms"}) && data.size() >= 8192)
      {
        // The oldest games, and homebrew, needn't have a header
        if (copied) data = plain;
        game->system = System::MasterSystem;
      }
      else return;
    }
  }

  const std::string by_name = RegionByName(file_name);
  // A game that was sold with the same contents in several places
  game->region = game->system == System::Nes || game->system == System::GameBoy || game->system == System::GameBoyColor || region.empty()
                   ? (by_name.empty() ? region : by_name) : region;
  game->name = CleanName(fs::path(file_name).stem().string());
  if (game->name.empty() || !ValidUtf8(game->name)) game->name = game->title.empty() ? SystemName(game->system) : game->title;
  uint8_t digest[20];
  sha1Buffer(data.data() + apart, data.size() - apart, digest);
  game->id = std::string(Words(game->system)->id) + "-" + Hex(digest, 8);
  if (apart) sha1Buffer(data.data(), data.size(), digest);
  std::memcpy(game->hash, digest, sizeof game->hash);
  game->contents = std::move(data);
}

// Without reading all of it: the files of a disc are often as large as an archive can be. One that can't be read is left to ReadFile
bool ArchiveBegins(const fs::path& path)
{
  Bytes start(64);
  std::ifstream file(path, std::ios::binary);
  return !file.read(reinterpret_cast<char*>(start.data()), std::streamsize(start.size())) || IsArchive(start);
}

void Folder(const fs::path& folder, int depth, std::vector<fs::path>* files)
{
  std::error_code error;
  for (fs::directory_iterator it(folder, error), end; !error && it != end; it.increment(error))
  {
    std::error_code ignored;
    const fs::path& path = it->path();
    if (path.filename().string()[0] == '.') continue;
    if (it->is_directory(ignored) && !it->is_symlink(ignored) && depth) Folder(path, depth - 1, files);
    else if (it->is_regular_file(ignored))
      if (LooksLikeGame(path))
        files->push_back(path);
  }
}

} // namespace

bool LooksLikeGame(const fs::path& path)
{
  const std::string extension = Lower(path.extension().string());
  return HasGameName(path.string()) || extension == ".zip" || extension == ".7z";
}

const char* SystemCode(System system) { return Words(system) ? Words(system)->code : ""; }
const char* SystemName(System system) { return Words(system) ? Words(system)->name : ""; }

Game ReadGame(const fs::path& path, Problem* problem)
{
  Game game;
  std::error_code error;
  game.path = path;
  const uintmax_t size = fs::file_size(path, error);
  if (error)
  {
    *problem = {fs::exists(path, error) ? "not-a-game" : "missing", "the file can't be read: " + path.string()};
    return game;
  }
  if (size > LARGEST_FILE || size < 22)
  {
    *problem = size < 22 ? Problem{"damaged", "the file is empty, or nearly: " + path.string()} : NOT_A_GAME;
    return game;
  }
  if (size > LARGEST + COPIER_HEADER && !ArchiveBegins(path))
  {
    *problem = NOT_A_GAME;
    return game;
  }
  auto file = ReadFile(path, LARGEST_FILE);
  if (!file)
  {
    *problem = {"damaged", "the file can't be read: " + path.string()};
    return game;
  }
  if (!IsArchive(*file))
  {
    if (file->size() >= SMALLEST && file->size() <= LARGEST + COPIER_HEADER) Recognise(std::move(*file), path.filename().string(), &game);
    if (game.system == System::None)
    {
      // Zeros all through is a file that was never written
      *problem = NOT_A_GAME;
    }
    return game;
  }
  std::vector<Packed> packed;
  const auto wanted = [](const std::string& name, uint64_t bytes) { return HasGameName(name) && bytes >= SMALLEST; };
  if (!Unpack(*file, wanted, 2, LARGEST + COPIER_HEADER, &packed))
  {
    *problem = {"damaged", "the archive is damaged: " + path.string()};
    return game;
  }
  if (packed.size() > 1)
  {
    *problem = {"several-games", "there are several games in the archive " + path.string()};
    return game;
  }
  if (!packed.empty()) Recognise(std::move(packed[0].contents), fs::path(packed[0].name).filename().string(), &game);
  if (game.system == System::None) *problem = NOT_A_GAME;
  return game;
}

std::vector<Game> FindGames(const fs::path& given, Problem* problem)
{
  std::error_code error;
  const fs::path path = fs::absolute(given, error).lexically_normal();
  std::vector<fs::path> files;
  if (!fs::exists(path, error))
  {
    *problem = {"missing", "there is nothing at " + path.string()};
    return {};
  }
  if (fs::is_directory(path, error)) Folder(path, 12, &files);
  else if (fs::is_regular_file(path, error)) files.push_back(path);
  std::sort(files.begin(), files.end());
  std::vector<Game> games;
  *problem = NOT_A_GAME;
  for (const fs::path& file : files)
  {
    Problem one;
    Game game = ReadGame(file, &one);
    if (game.system == System::None)
    {
      *problem = one;
      continue;
    }
    game.contents = {};
    games.push_back(std::move(game));
  }
  return games;
}

int PrintGames(const std::string& path)
{
  Problem problem;
  const std::vector<Game> games = FindGames(path, &problem);
  std::error_code error;
  if (games.empty() && !(problem.code == NOT_A_GAME.code && fs::is_directory(path, error))) return Fail(problem.code.c_str(), problem.message);
  Json json;
  json.Open('[');
  for (const Game& game : games)
  {
    json.Open('{');
    json.Key("path").Text(game.path.string());
    json.Key("name").Text(game.name);
    json.Key("id").Text(game.id);
    json.Key("system").Text(SystemCode(game.system));
    json.Key("system_name").Text(SystemName(game.system));
    json.Key("title").Text(game.title);
    json.Key("region").Text(game.region);
    json.Key("needs").Text(game.needs);
    json.Close('}');
  }
  json.Close(']').Print();
  return 0;
}

int PrintSaves(const std::string& path)
{
  Problem problem;
  const std::vector<Game> games = FindGames(path, &problem);
  if (games.empty()) return Fail(problem.code.c_str(), problem.message);
  Json json;
  json.Open('{').Key("saves").Open('[');
  std::set<std::string> ids;
  for (const Game& game : games)
    if (ids.insert(game.id).second) json.Text("saves/" + game.id + "/" + battery::FILE_NAME);
  json.Close(']').Key("shared").Bool(false).Close('}').Print();
  return 0;
}

} // namespace pogue
