// Controllers and the keyboard as the console's controllers.
#pragma once

#include "core.h"

#include <pogue_overlay_sdl3.h>

#include <SDL3/SDL.h>

namespace pogue {

// --player's DEVICE=N. Returns whether it makes sense
bool AddPlayer(const std::string& value);
// --only-players: devices that --player doesn't name aren't player 1's, but nobody's
void OnlyPlayers();
int PrintControllers();

namespace input {

// How many players there are controllers for: as many as --player names, and at least one
int Players();
// Before SDL starts
void Prepare();
// After that, and before SDL looks for controllers. The helper has SDL keep to those that are this copy's now
void Share(PogueOverlaySDL3* helper);
void Open();
void Close();

void Event(const SDL_Event& event);
// Whether an event is this copy's: with --only-players those of other devices aren't, for the game or the menu.
// The mouse and a touch screen belong to the keyboard
bool Ours(const SDL_Event& event);
bool HasKeyboard();
// The menu has the input: nothing is held, and nothing shakes
void LetGo();
// The game has it again: the sticks are where they are
void TakeUp();

Pads Now();
// Only sent on when it changes
void Rumble(int port, uint16_t strong, uint16_t weak);

} // namespace input
} // namespace pogue
