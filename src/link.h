// Playing with other computers: a cable between handheld consoles, or one console for all.
//
// Every computer runs all of it by itself, a cable's consoles too, and what is held on the controllers is all that goes over the
// network. One computer leads: the others tell it what their players hold some frames before it counts, and it tells all of them what
// counts in each frame. So a cable has no delay at all, as games expect, and that of the network is one of the buttons.
#pragma once

#include "games.h"

namespace pogue::link {

struct Host
{
  std::unique_ptr<Core>* core; // another one is put here when it begins and ends
  CoreSetup setup;             // of a new one, without a battery
  fs::path path;               // the game's: another player's can be beside it
  uint64_t hash[2];
  int players = 1;             // here
  void (*alone)();             // called when the game goes on by itself again
};

void Open(const Host& host);
void Close();

// For consoles that all share: whether the player wants others
bool CanShare();
void Share(bool on);
bool Sharing();

// Once for each turn of the main loop, outside of a frame. `runs`: the player hasn't stopped the game
void Update(bool runs);
// Whether the next frame can be run now. If not, it waited for a moment, and the window wants looking after
bool CanRun();
// What is held in it
Pads Next();
// After it
void Done();

// What is left of a frame's time (SDL_GetTicksNS), all but the last moment: what comes in is passed on at once
void Rest(uint64_t until);

// There are others: the game doesn't stop for one player alone, and only goes on
bool Linked();
// This computer's player is at another's console
bool Guest();
// How much longer than usual a frame should take, so that no computer runs ahead
double Stretch();
// The last frame waited for the others: hurrying after the lost time would only make it wait again
bool Waited();

void Report();

} // namespace pogue::link
