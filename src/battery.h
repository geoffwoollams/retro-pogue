// What a cartridge's battery keeps: in the core while a game runs, and in a file that is always whole.
#pragma once

#include "core.h"

namespace pogue::battery {

// The folder the file is in, for this program alone: false if another one has it. One that is ending may still write its save, and is
// waited for
bool Lock(const fs::path& folder);
// This program is ending: another start waits for it, rather than say that the game is running. For signal handlers too
void Ending();
// What keeps the folder this program's
int LockFile();

// The file's contents, for the console to start with; empty if there is none
std::vector<uint8_t> Read();
// With the game started: what is there now needn't be written
void Open(const std::vector<uint8_t>& now);
// Once a frame: writes the file once the game has stopped writing
void Update(Core& core);
// Now, and waits for it. False if it couldn't be written
bool Flush(Core& core);
// A state is about to put another battery in the place of this one, which is kept in a file beside it
void Keep();
// Another player's game is in this console for now: nothing is written
void Hold(bool on);
// All that is safe in a signal handler. False if it couldn't be written
bool WriteInCrash();
// Whether the last try has failed. For signal handlers too
bool Failed();

// For tests: a disk that no longer answers
void Hang();

constexpr char FILE_NAME[] = "game.sav", KEPT_NAME[] = "game.before-state.sav";

} // namespace pogue::battery
