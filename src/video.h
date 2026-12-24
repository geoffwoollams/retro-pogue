// The window, and drawing the core's picture in it, with OpenGL.
#pragma once

#include "core.h"

#include <SDL3/SDL.h>

namespace pogue::video {

struct Rect
{
  int x, y, width, height;
};

// Makes the window, for pictures of that shape; `flags` are added to its own. `dim`: the console had a dark screen. Returns false if there can't be one, or no OpenGL.
// With POGUE_WINDOW_PARENT it is inside that window of another program, which decides its place and size: `windowed` means nothing then.
bool Open(const std::string& title, bool windowed, double aspect, bool dim, SDL_WindowFlags flags);
void Close();
SDL_Window* Window();
bool Inside();
// Whether the window was destroyed from outside. SDL can't take it down any more, so SDL_Quit has to be left out
bool Gone();
// Whether a graphics card draws, not the processor pretending to be one
bool Accelerated();
const std::string& Card();

// The console's picture from now on
void Refresh(const Picture& picture);
// Draws it into `where` of the window, as large as fits, and black around it
void Draw(const Rect& where);
void DrawNumber(const Rect& where, int number);
bool SaveScreenshot(const Rect& where, const fs::path& path);
// Everything in the window, for tests
bool SaveWindow(const fs::path& path);
void Show();
// Every how many of the display's frames; 0: at once
void SetVsync(int frames);
// The display's frames a second, or 0
double DisplayRate();

} // namespace pogue::video
