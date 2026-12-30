#pragma once

// Scattah Studio 0.7: the fire playhead (0.11: thinner, and only fire). While the song plays (glass look, Animations on),
// the playhead of the Playlist burns: two thin strands of flame twisting round each other like DNA. Every note the song
// plays makes them flare (harder for loud notes and chords). No images: only the column around it is worked out and drawn.

#include <vector>

#include <juce_gui_basics/juce_gui_basics.h>

namespace lynx::ui::fire
{
// how far the flames reach either side of the line, in pixels (at full level)
constexpr int reach = 60;

// the flame's level: flares on every note the song plays (the note's velocity, more for a chord), then dies down fast
// (call once a frame with the hits since the last one)
struct Level
{
    float value = 0.0f;
    double lastMs = -1.0;
    void advance (float strongestVelocity, unsigned notes, double nowMs) noexcept;
};

// on while the view should burn (the glass look and Animations on; the caller adds "playing")
bool enabled() noexcept;

// 0.11: where the line has touched a note: the place burns like paper. `x` from the line (0 or less: behind it), `y` in the
// view, how hard the note was (0..1) and how long ago (seconds)
struct Touch
{
    float x = 0.0f, y = 0.0f, strength = 0.0f, age = 0.0f;
    float from = -1000.0f, top = -1.0e6f, bottom = 1.0e6f; // the paper (the clip): nothing chars outside it. From the line, and in the view
};
constexpr float burnsFor = 1.1f; // seconds

// the line at x through `area` (clip to it first), at flame level 0..1 and time in seconds
void paint (juce::Graphics& g, float x, juce::Rectangle<float> area, float level, double seconds, const std::vector<Touch>& touches = {});
} // namespace lynx::ui::fire
