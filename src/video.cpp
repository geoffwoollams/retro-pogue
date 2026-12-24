#include "video.h"

#include "gl.h"
#include "settings.h"
#include "watch.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <cstring>

// SDL's own pointer to the function in libdecor, which draws the window's frame where the desktop doesn't. Null without libdecor
extern "C" int (*WAYLAND_libdecor_dispatch)(struct libdecor*, int timeout);

namespace pogue::video {

namespace {

int (*s_libdecor_dispatch)(struct libdecor*, int);

// SDL waits here for the window's first event without a limit. If its thread for the pointer has read that event already, libdecor
// handles it and then waits for another, which doesn't come. SDL looks again each time this returns
int DispatchLibdecor(struct libdecor* context, int timeout) { return s_libdecor_dispatch(context, timeout < 0 ? 50 : timeout); }

void LimitLibdecor()
{
  if (!WAYLAND_libdecor_dispatch || WAYLAND_libdecor_dispatch == DispatchLibdecor) return;
  s_libdecor_dispatch = WAYLAND_libdecor_dispatch;
  WAYLAND_libdecor_dispatch = DispatchLibdecor;
}

SDL_Window* s_window;
SDL_GLContext s_context;
std::string s_card;
bool s_accelerated;

GLuint s_picture_texture, s_program, s_vertex_array;
Picture s_picture; // the last one, without its pixels, which are in the texture
int s_texture_width, s_texture_height;
bool s_handheld;

GLint s_u_size, s_u_output, s_u_mode, s_u_lines, s_u_dim;

const char VERTEX[] = R"(#version 330 core
out vec2 at;
void main() {
  at = vec2(gl_VertexID & 1, gl_VertexID >> 1);
  gl_Position = vec4(at * 2.0 - 1.0, 0.0, 1.0);
})";

// `size` is the picture's in texels, top row first, `shown` its size in the window
const char FRAGMENT[] = R"(#version 330 core
in vec2 at;
out vec4 colour;
uniform sampler2D picture;
uniform vec2 size;
uniform vec2 shown;
uniform int mode;
uniform float lines;
uniform bool dim;

vec3 pick(vec2 texel) { return texture(picture, clamp(texel, vec2(0.5), size - 0.5) / size).rgb; }
// Sharp texels with edges one pixel of the window wide; none at all where a texel is a whole number of pixels
vec3 sharp(vec2 texel) {
  vec2 scale = max(shown / size, 1.0);
  vec2 whole = floor(texel), part = fract(texel) - 0.5;
  vec2 edge = 0.5 - 0.5 / scale;
  return pick(whole + 0.5 + clamp((part - clamp(part, -edge, edge)) * scale, -0.5, 0.5));
}
// Where the window has fewer pixels than the picture, each covers several texels
vec3 smooth_(vec2 texel) {
  vec2 step = size / shown;
  if (max(step.x, step.y) <= 1.0) return pick(texel);
  vec2 q = step * 0.25;
  return 0.25 * (pick(texel - q) + pick(texel + q) + pick(texel + vec2(q.x, -q.y)) + pick(texel + vec2(-q.x, q.y)));
}
void main() {
  vec2 texel = vec2(at.x, 1.0 - at.y) * size;
  if (mode == 1) { colour = vec4(size.x > shown.x || size.y > shown.y ? smooth_(texel) : sharp(texel), 1.0); return; }
  if (mode == 3) {
    // A small screen: dots with dark gaps between them, and three coloured parts in each. Too small to show, they are left out
    vec3 c = sharp(texel);
    if (dim) {
      // The first Game Boy Advance's screen was dark and pale, and games were drawn brighter to make up for it.
      // After gba-color, a shader by Pokefan531 and hunterk in the public domain
      vec3 light = pow(c, vec3(3.2));
      c = pow(mat3(0.845, 0.09, 0.16, 0.17, 0.68, 0.085, 0.015, 0.23, 0.755) * light, vec3(1.0 / 2.2)) * 0.96;
    }
    vec2 each = shown / size, inside = abs(fract(texel) - 0.5) * each;
    float strength = clamp((min(each.x, each.y) - 2.5) / 1.5, 0.0, 1.0);
    vec2 gap = 1.0 - 0.3 * strength * clamp(inside - each * 0.5 + 1.0, 0.0, 1.0);
    vec3 part = abs(vec3(fract(texel.x)) - vec3(1.0, 3.0, 5.0) / 6.0);
    vec3 mask = mix(vec3(1.0), vec3(1.08) - 0.24 * smoothstep(0.1, 0.4, part), strength);
    colour = vec4(c * gap.x * gap.y * mask, 1.0);
    return;
  }
  vec3 c = smooth_(texel);
  if (mode == 2) {
    // A bright line of a television is wider than a dark one. Too small to show, lines would only be a pattern
    float each = shown.y / lines;
    float strength = clamp((each - 2.0) / 1.0, 0.0, 1.0);
    float off = abs(fract(at.y * lines) - 0.5) * 2.0;
    vec3 lit = c * c;
    vec3 width = mix(vec3(0.45), vec3(0.85), lit);
    vec3 beam = exp(-pow(vec3(off) / width, vec3(2.0))) * 1.35;
    int column = int(gl_FragCoord.x) % 3;
    vec3 mask = vec3(0.9) + 0.2 * vec3(column == 0, column == 1, column == 2);
    lit *= mix(vec3(1.0), beam * mask, strength);
    c = sqrt(lit);
  }
  colour = vec4(c, 1.0);
})";

GLuint Compile(GLenum type, const char* source)
{
  const GLuint shader = gl::CreateShader(type);
  gl::ShaderSource(shader, 1, &source, nullptr);
  gl::CompileShader(shader);
  GLint good = 0;
  gl::GetShaderiv(shader, GL_COMPILE_STATUS, &good);
  if (!good)
  {
    char text[1024];
    gl::GetShaderInfoLog(shader, sizeof text, nullptr, text);
    Log("error shader: %s", text);
  }
  return shader;
}

bool MakeProgram()
{
  const GLuint vertex = Compile(GL_VERTEX_SHADER, VERTEX), fragment = Compile(GL_FRAGMENT_SHADER, FRAGMENT);
  s_program = gl::CreateProgram();
  gl::AttachShader(s_program, vertex);
  gl::AttachShader(s_program, fragment);
  gl::LinkProgram(s_program);
  gl::DeleteShader(vertex);
  gl::DeleteShader(fragment);
  GLint good = 0;
  gl::GetProgramiv(s_program, GL_LINK_STATUS, &good);
  s_u_size = gl::GetUniformLocation(s_program, "size");
  s_u_output = gl::GetUniformLocation(s_program, "shown");
  s_u_mode = gl::GetUniformLocation(s_program, "mode");
  s_u_lines = gl::GetUniformLocation(s_program, "lines");
  s_u_dim = gl::GetUniformLocation(s_program, "dim");
  gl::GenVertexArrays(1, &s_vertex_array);
  return good;
}

// Where the picture goes: as large as fits in its shape. With whole pixels each of its rows is as many of the window's as the next,
// where that isn't much smaller
Rect Fit(const Rect& where)
{
  if (!s_picture.width || !s_picture.height) return {where.x, where.y, 0, 0};
  const double aspect = s_picture.width * s_picture.pixel / s_picture.height;
  double height = std::min(double(where.height), where.width / aspect);
  const std::string& size = Get("size");
  const double lines = s_picture.lines > 0 ? s_picture.lines : s_picture.height;
  const double whole = std::floor(height / lines + 1e-6) * lines;
  if (whole > 0 && (size == "whole" || (size == "auto" && whole >= height * 0.8))) height = whole;
  const int tall = int(std::lround(height)), wide = std::min(int(std::lround(height * aspect)), where.width);
  return {where.x + (where.width - wide) / 2, where.y + (where.height - tall) / 2, wide, tall};
}

// The state the overlay may have left behind
void PlainState()
{
  gl::Disable(GL_BLEND);
  gl::Disable(GL_CULL_FACE);
  gl::Disable(GL_DEPTH_TEST);
  gl::Disable(GL_SCISSOR_TEST);
  gl::Disable(GL_STENCIL_TEST);
  gl::Disable(GL_FRAMEBUFFER_SRGB);
  gl::ColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
  gl::PolygonMode(GL_FRONT_AND_BACK, GL_FILL);
}

// `y` counts from the bottom here, as OpenGL does
void DrawPicture(int x, int y, int width, int height)
{
  if (!s_picture.width || width <= 0 || height <= 0) return;
  gl::Viewport(x, y, width, height);
  gl::ActiveTexture(GL_TEXTURE0);
  gl::BindSampler(0, 0);
  gl::BindTexture(GL_TEXTURE_2D, s_picture_texture);
  gl::UseProgram(s_program);
  gl::Uniform2f(s_u_size, float(s_picture.width), float(s_picture.height));
  gl::Uniform2f(s_u_output, float(width), float(height));
  const std::string& screen = Get("screen");
  gl::Uniform1i(s_u_mode, screen == "sharp" ? 1 : screen == "scanlines" ? 2 : screen == "handheld" ? 3 : 0);
  gl::Uniform1f(s_u_lines, float(s_picture.lines > 0 ? s_picture.lines : s_picture.height));
  gl::Uniform1i(s_u_dim, s_handheld);
  gl::BindVertexArray(s_vertex_array);
  gl::DrawArrays(GL_TRIANGLE_STRIP, 0, 4);
  gl::BindVertexArray(0);
  gl::UseProgram(0);
  gl::BindTexture(GL_TEXTURE_2D, 0);
}

const char* Parent()
{
  const char* parent = std::getenv("POGUE_WINDOW_PARENT");
  return parent && *parent ? parent : nullptr;
}

struct WindowError // Xlib's XErrorEvent
{
  int type;
  void* display;
  unsigned long id, serial;
  unsigned char code, request, minor;
};
std::atomic<unsigned long> s_inside_as;
std::atomic<bool> s_not_put_in, s_gone;

// The other program is gone, and this window with it: the game ends as if it was told to
void WindowIsGone()
{
  s_gone = true;
  watch::End();
}

int WindowFailed(void*, WindowError* error)
{
  constexpr int BAD_WINDOW = 3, BAD_DRAWABLE = 9;
  const unsigned long ours = s_inside_as;
  if (!ours) s_not_put_in = true;
  else if (error->id == ours && (error->code == BAD_WINDOW || error->code == BAD_DRAWABLE)) WindowIsGone();
  return 0;
}

struct WindowGone // Xlib's XDestroyWindowEvent
{
  int type;
  unsigned long serial;
  int sent;
  void* display;
  unsigned long told, window;
};

// Drawing into a window that is gone needn't fail
bool WindowEvent(void*, XEvent* event)
{
  constexpr int DESTROY_NOTIFY = 17;
  const auto* gone = reinterpret_cast<const WindowGone*>(event);
  if (gone->type == DESTROY_NOTIFY && gone->window == s_inside_as) WindowIsGone();
  return true;
}

// Puts the window into the other program's before it is ever seen
bool EnterParent()
{
  using Id = unsigned long;
  char* end = nullptr;
  const Id parent = std::strtoul(Parent(), &end, 10);
  if (!parent || *end) return SDL_SetError("POGUE_WINDOW_PARENT isn't a window's number: %s", Parent());
  const SDL_PropertiesID all = SDL_GetWindowProperties(s_window);
  void* display = SDL_GetPointerProperty(all, SDL_PROP_WINDOW_X11_DISPLAY_POINTER, nullptr);
  const Id window = Id(SDL_GetNumberProperty(all, SDL_PROP_WINDOW_X11_WINDOW_NUMBER, 0));
  if (!display) return SDL_SetError("POGUE_WINDOW_PARENT is for X11 only");
  SDL_SharedObject* library = SDL_LoadObject("libX11.so.6"); // SDL has it open too
  const auto find = [&](const char* name) { return library ? SDL_LoadFunction(library, name) : nullptr; };
  using Handler = int (*)(void*, WindowError*);
  const auto handle = reinterpret_cast<Handler (*)(Handler)>(find("XSetErrorHandler"));
  const auto measure = reinterpret_cast<int (*)(void*, Id, Id*, int*, int*, unsigned*, unsigned*, unsigned*, unsigned*)>(find("XGetGeometry"));
  const auto move = reinterpret_cast<int (*)(void*, Id, Id, int, int)>(find("XReparentWindow"));
  const auto sync = reinterpret_cast<int (*)(void*, int)>(find("XSync"));
  if (!handle || !measure || !move || !sync) return SDL_SetError("libX11.so.6 can't be used");
  sync(display, 0);
  handle(WindowFailed);
  Id root;
  int x, y;
  unsigned width, height, border, depth;
  if (!measure(display, parent, &root, &x, &y, &width, &height, &border, &depth)) s_not_put_in = true;
  else move(display, window, parent, 0, 0);
  sync(display, 0);
  if (s_not_put_in) return SDL_SetError("there is no window %lu to be in", parent);
  s_inside_as = window;
  SDL_SetX11EventHook(WindowEvent, nullptr);
  // Its size is only known once it is there
  SDL_ShowWindow(s_window);
  SDL_SyncWindow(s_window);
  SDL_GetWindowSizeInPixels(s_window, &x, &y);
  Log("window: in %lu, %dx%d", parent, x, y);
  return true;
}

bool SavePixels(int x, int y, int width, int height, const fs::path& path)
{
  if (width <= 0 || height <= 0) return false;
  std::vector<uint8_t> pixels(size_t(width) * height * 3), turned(pixels.size());
  gl::BindBuffer(GL_PIXEL_PACK_BUFFER, 0);
  gl::PixelStorei(GL_PACK_ALIGNMENT, 1);
  gl::PixelStorei(GL_PACK_ROW_LENGTH, 0);
  gl::ReadPixels(x, y, width, height, GL_RGB, GL_UNSIGNED_BYTE, pixels.data());
  const size_t row = size_t(width) * 3;
  for (int i = 0; i < height; ++i) std::memcpy(&turned[i * row], &pixels[(height - 1 - i) * row], row);
  SDL_Surface* surface = SDL_CreateSurfaceFrom(width, height, SDL_PIXELFORMAT_RGB24, turned.data(), int(row));
  const bool saved = surface && SDL_SavePNG(surface, path.c_str());
  SDL_DestroySurface(surface);
  return saved;
}

} // namespace

bool Open(const std::string& title, bool windowed, double aspect, bool dim, SDL_WindowFlags flags)
{
  s_handheld = dim;
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
  SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
  SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 0);
  // Two thirds of the display, where 720 lines are too few or too many
  int height = 720;
  SDL_Rect display;
  if (SDL_GetDisplayUsableBounds(SDL_GetPrimaryDisplay(), &display)) height = std::clamp(display.h * 2 / 3, 240, 1440);
  const int width = int(std::lround(height * aspect));
  LimitLibdecor();
  s_window = SDL_CreateWindow(title.c_str(), width, height, SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY |
                              (Inside() ? SDL_WINDOW_HIDDEN | SDL_WINDOW_BORDERLESS : windowed ? 0 : SDL_WINDOW_FULLSCREEN) | flags);
  if (!s_window) return false;
  if (Inside() && !EnterParent())
  {
    Close();
    return false;
  }
  s_context = SDL_GL_CreateContext(s_window);
  if (!s_context || !gl::Find([](const char* name) { return reinterpret_cast<void*>(SDL_GL_GetProcAddress(name)); }))
  {
    Close();
    return false;
  }
  s_card = reinterpret_cast<const char*>(gl::GetString(GL_RENDERER));
  s_accelerated = s_card.find("llvmpipe") == s_card.npos && s_card.find("softpipe") == s_card.npos && s_card.find("SWR") == s_card.npos;
  Log("graphics: %s, OpenGL %s, %s", s_card.c_str(), gl::GetString(GL_VERSION), SDL_GetCurrentVideoDriver());
  SDL_GL_SetSwapInterval(0);
  gl::ClearColor(0, 0, 0, 1);
  gl::Clear(GL_COLOR_BUFFER_BIT);
  return MakeProgram();
}

void Close()
{
  if (s_context) SDL_GL_DestroyContext(s_context);
  // (SDL would wait for ever for word that it is hidden)
  if (s_window && !s_gone) SDL_DestroyWindow(s_window);
  s_context = nullptr, s_window = nullptr;
}

SDL_Window* Window() { return s_window; }
bool Inside() { return Parent(); }
bool Gone() { return s_gone; }
bool Accelerated() { return s_accelerated; }
const std::string& Card() { return s_card; }

void Refresh(const Picture& picture)
{
  // Nothing new: the last one stays
  if (!picture.pixels || picture.width <= 0 || picture.height <= 0) return;
  gl::ActiveTexture(GL_TEXTURE0);
  if (!s_picture_texture)
  {
    gl::GenTextures(1, &s_picture_texture);
    gl::BindTexture(GL_TEXTURE_2D, s_picture_texture);
    for (const auto& [name, value] : {std::pair(GL_TEXTURE_MIN_FILTER, GL_LINEAR), std::pair(GL_TEXTURE_MAG_FILTER, GL_LINEAR),
                                      std::pair(GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE), std::pair(GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE)})
      gl::TexParameteri(GL_TEXTURE_2D, name, value);
  }
  gl::BindTexture(GL_TEXTURE_2D, s_picture_texture);
  gl::BindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
  gl::PixelStorei(GL_UNPACK_ALIGNMENT, 4);
  gl::PixelStorei(GL_UNPACK_ROW_LENGTH, picture.stride);
  if (picture.width != s_texture_width || picture.height != s_texture_height)
    gl::TexImage2D(GL_TEXTURE_2D, 0, GL_RGB8, picture.width, picture.height, 0, GL_BGRA, GL_UNSIGNED_INT_8_8_8_8_REV, picture.pixels);
  else gl::TexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, picture.width, picture.height, GL_BGRA, GL_UNSIGNED_INT_8_8_8_8_REV, picture.pixels);
  gl::PixelStorei(GL_UNPACK_ROW_LENGTH, 0);
  gl::BindTexture(GL_TEXTURE_2D, 0);
  s_texture_width = picture.width, s_texture_height = picture.height;
  s_picture = picture;
  s_picture.pixels = nullptr;
}

void Draw(const Rect& where)
{
  int width, height;
  SDL_GetWindowSizeInPixels(s_window, &width, &height);
  gl::BindFramebuffer(GL_FRAMEBUFFER, 0);
  PlainState();
  gl::ClearColor(0, 0, 0, 1);
  gl::Clear(GL_COLOR_BUFFER_BIT);
  const Rect at = Fit(where);
  DrawPicture(at.x, height - at.y - at.height, at.width, at.height);
}

void DrawNumber(const Rect& where, int number)
{
  // Three by five dots each, a bit for each dot from the top left
  static const uint16_t digits[] = {0x7B6F, 0x2C97, 0x73E7, 0x73CF, 0x5BC9, 0x79CF, 0x79EF, 0x7249, 0x7BEF, 0x7BCF};
  int window_height;
  SDL_GetWindowSizeInPixels(s_window, nullptr, &window_height);
  const std::string text = std::to_string(std::clamp(number, 0, 999));
  const int dot = std::max(where.height / 180, 2);
  const auto box = [&](int x, int y, int width, int height, float light) {
    gl::Scissor(where.x + x, window_height - where.y - y - height, width, height);
    gl::ClearColor(light, light, light, 1);
    gl::Clear(GL_COLOR_BUFFER_BIT);
  };
  gl::Enable(GL_SCISSOR_TEST);
  box(dot, dot, dot * (int(text.size()) * 4 + 1), dot * 7, 0);
  for (size_t i = 0; i < text.size(); ++i)
    for (int bit = 0; bit < 15; ++bit)
      if (digits[text[i] - '0'] >> (14 - bit) & 1) box(dot * (2 + int(i) * 4 + bit % 3), dot * (2 + bit / 3), dot, dot, 1);
  gl::Disable(GL_SCISSOR_TEST);
  gl::ClearColor(0, 0, 0, 1);
}

bool SaveScreenshot(const Rect& where, const fs::path& path)
{
  const Rect at = Fit(where);
  if (at.width <= 0 || at.height <= 0) return false;
  GLuint frame, texture;
  gl::GenFramebuffers(1, &frame);
  gl::GenTextures(1, &texture);
  gl::BindTexture(GL_TEXTURE_2D, texture);
  gl::TexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, at.width, at.height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
  gl::BindTexture(GL_TEXTURE_2D, 0);
  gl::BindFramebuffer(GL_FRAMEBUFFER, frame);
  gl::FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
  PlainState();
  DrawPicture(0, 0, at.width, at.height);
  const bool saved = SavePixels(0, 0, at.width, at.height, path);
  gl::BindFramebuffer(GL_FRAMEBUFFER, 0);
  gl::DeleteFramebuffers(1, &frame);
  gl::DeleteTextures(1, &texture);
  return saved;
}

bool SaveWindow(const fs::path& path)
{
  int width, height;
  SDL_GetWindowSizeInPixels(s_window, &width, &height);
  gl::BindFramebuffer(GL_FRAMEBUFFER, 0);
  return SavePixels(0, 0, width, height, path);
}

void Show() { SDL_GL_SwapWindow(s_window); }

void SetVsync(int frames)
{
  if (!SDL_GL_SetSwapInterval(frames)) Log("warning vsync: %s", SDL_GetError());
}

double DisplayRate()
{
  const SDL_DisplayMode* mode = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(s_window));
  return mode ? mode->refresh_rate : 0;
}

} // namespace pogue::video
