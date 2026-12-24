#include "audio.h"

#include "common.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <vector>

namespace pogue::audio {

namespace {

constexpr int FRAME = 4;                     // bytes: two channels of 16 bits
constexpr double WAITING = 50;               // milliseconds to have ready: two frames, and what the device takes at once
constexpr double MORE = 15, MOST_WAITING = 110; // where that keeps running out, this much more each time, up to that
constexpr uint64_t AGAIN = 10'000;           // milliseconds: once is a hitch, twice in this time is a computer that needs more
constexpr double MOST = 200;                 // more than that is a delay to hear: after the computer was held up
constexpr double BEND = 0.0075;              // the most the pitch moves to keep it there; that can't be heard

constexpr int DEVICE = 48000;                // of the device: at a handheld's own rate a sound server takes too little of it

int s_from;          // of what the console makes
int s_rate = DEVICE; // of what goes to the device's stream
SDL_AudioStream* s_stream;
double s_wanted = WAITING, s_average = WAITING;
bool s_paused, s_filled;
uint64_t s_ran_out;
Report s_report{1e9, 0, 0, 0};
long s_count;

// A handheld's rate is far above the device's. What can't be heard would come back as tones that can, so it is taken out first
struct Lower
{
  int every = 1; // of so many, one is kept
  std::vector<float> taps;
  std::vector<int16_t> samples; // the end of what came before, and what comes

  int Start(int rate)
  {
    every = rate > 2 * DEVICE ? 2 : 1;
    taps.clear();
    samples.clear();
    if (rate <= DEVICE) return rate;
    // all up to 19 kHz, nothing from 29 kHz on
    const int count = int(5.5 * rate / 10000) | 1;
    double sum = 0;
    for (int i = 0; i < count; ++i)
    {
      const double x = i - count / 2, turn = 2 * std::numbers::pi * i / (count - 1), cut = 2 * 24000.0 / rate;
      const double window = 0.42 - 0.5 * std::cos(turn) + 0.08 * std::cos(2 * turn);
      const double tap = window * (x == 0 ? cut : std::sin(std::numbers::pi * cut * x) / (std::numbers::pi * x));
      taps.push_back(float(tap));
      sum += tap;
    }
    for (float& tap : taps) tap = float(tap / sum);
    samples.assign((taps.size() - 1) * 2, 0);
    return rate / every;
  }

  void Run(const int16_t* from, size_t frames, std::vector<int16_t>& to)
  {
    samples.insert(samples.end(), from, from + frames * 2);
    size_t at = 0;
    for (; (at + taps.size()) * 2 <= samples.size(); at += size_t(every))
    {
      float left = 0, right = 0;
      for (size_t i = 0; i < taps.size(); ++i) left += samples[(at + i) * 2] * taps[i], right += samples[(at + i) * 2 + 1] * taps[i];
      for (const float each : {left, right}) to.push_back(int16_t(std::clamp(std::lround(each), -32768l, 32767l)));
    }
    samples.erase(samples.begin(), samples.begin() + std::ptrdiff_t(std::min(at * 2, samples.size())));
  }
} s_lower;

double Waiting() { return SDL_GetAudioStreamQueued(s_stream) * 1000.0 / (s_rate * FRAME); }

} // namespace

void Open(int rate)
{
  s_from = rate;
  s_rate = s_lower.Start(rate);
  SDL_SetHint(SDL_HINT_AUDIO_DEVICE_SAMPLE_FRAMES, "512");
  SDL_SetHint(SDL_HINT_AUDIO_DEVICE_STREAM_ROLE, "game");
  const SDL_AudioSpec device{SDL_AUDIO_S16, 2, DEVICE}, spec{SDL_AUDIO_S16, 2, s_rate};
  if (SDL_InitSubSystem(SDL_INIT_AUDIO)) s_stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &device, nullptr, nullptr);
  if (!s_stream)
  {
    Log("warning no sound: %s", SDL_GetError());
    return;
  }
  SDL_SetAudioStreamFormat(s_stream, &spec, nullptr);
  SDL_ResumeAudioStreamDevice(s_stream);
}

void SetRate(int rate)
{
  if (rate == s_from || !s_stream) return;
  Log("sound: %d Hz", rate);
  s_from = rate;
  s_rate = s_lower.Start(rate);
  const SDL_AudioSpec spec{SDL_AUDIO_S16, 2, s_rate};
  SDL_SetAudioStreamFormat(s_stream, &spec, nullptr);
}

void Close()
{
  if (s_stream) SDL_DestroyAudioStream(s_stream);
  s_stream = nullptr;
}

void Add(const int16_t* samples, size_t frames)
{
  if (!s_stream) return;
  static std::vector<int16_t> lower;
  if (!s_lower.taps.empty())
  {
    lower.clear();
    s_lower.Run(samples, frames, lower);
    samples = lower.data();
    frames = lower.size() / 2;
  }
  double waiting = Waiting();
  if (waiting > MOST)
  {
    SDL_ClearAudioStream(s_stream);
    waiting = 0;
    s_filled = false;
  }
  if (waiting < 1)
  {
    // At the start, after a pause, or it ran out: silence first, so that it doesn't run out again at once
    if (s_filled)
    {
      ++s_report.ran_out;
      const uint64_t now = SDL_GetTicks();
      if (s_ran_out && now - s_ran_out < AGAIN) s_wanted = std::min(s_wanted + MORE, MOST_WAITING);
      s_ran_out = now;
    }
    const std::vector<int16_t> silence(size_t(s_rate * s_wanted / 1000) * 2);
    SDL_PutAudioStreamData(s_stream, silence.data(), int(silence.size() * sizeof silence[0]));
    s_filled = true;
    s_average = waiting = s_wanted;
  }
  // The console's clock, the sound card's and the display's all differ a little. Playing a trace faster or slower makes
  // up for it
  s_average += (waiting - s_average) * 0.03;
  const double off = std::clamp((s_average - s_wanted) / s_wanted, -1.0, 1.0);
  SDL_SetAudioStreamFrequencyRatio(s_stream, float(1 + off * BEND));
  s_report.lowest = std::min(s_report.lowest, waiting);
  s_report.highest = std::max(s_report.highest, waiting);
  s_report.average += (waiting - s_report.average) / double(++s_count);
  SDL_PutAudioStreamData(s_stream, samples, int(frames * FRAME));
}

void SetVolume(int percent)
{
  // Ears hear in proportions: half way is a quarter of the strength
  const float part = float(percent) / 100;
  if (s_stream) SDL_SetAudioStreamGain(s_stream, part * part);
}

void SetPaused(bool paused)
{
  if (!s_stream || paused == s_paused) return;
  s_paused = paused;
  if (paused) SDL_PauseAudioStreamDevice(s_stream);
  else SDL_ResumeAudioStreamDevice(s_stream);
}

Report Measure()
{
  const Report report = s_report;
  s_report = {1e9, 0, 0, 0};
  s_count = 0;
  return report;
}

void Hang()
{
  if (!s_stream) return;
  SDL_SetAudioStreamGetCallback(s_stream, [](void*, SDL_AudioStream*, int, int) { for (;;) SDL_Delay(1000); }, nullptr);
}

} // namespace pogue::audio
