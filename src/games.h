// What a file is: which console it is for, by its contents, and what the game is called.
#pragma once

#include "core.h"

namespace pogue {

struct Game
{
  fs::path path;       // the file, or the archive it is in
  System system = System::None;
  std::string name;
  std::string id;      // the console and a hash of the contents, without what copiers put before them
  std::string title;   // as the game itself has it, or empty
  std::string region;  // Europe, America, Japan, or empty
  std::string needs;   // what it can't run without: a chip's name, or "bios"; or empty
  uint64_t hash[2] = {}; // of all that is run
  std::vector<uint8_t> contents; // as the console has them
};

struct Problem
{
  std::string code, message;
};

const char* SystemCode(System system); // "gba"
const char* SystemName(System system); // "Game Boy Advance"

// By its name alone; it can still be something else, or in an archive
bool LooksLikeGame(const fs::path& path);
// One file. Its system is None if it isn't a game, and `problem` says why
Game ReadGame(const fs::path& path, Problem* problem);
// All in a file or anywhere in a folder, without their contents
std::vector<Game> FindGames(const fs::path& path, Problem* problem);
int PrintGames(const std::string& path);
int PrintSaves(const std::string& path);

} // namespace pogue
