#pragma once

// Scattah Studio 0.7: the fire playhead. While the song plays (glass look, Animations on), the playhead line of the
// Playlist burns: a white-hot core and a double helix of flame tongues twisting round the line like DNA, with glowing
// rungs and sparks. Every note the song plays makes it flare (harder for loud notes and chords) and spin faster.
//
// The flames are drawn procedurally (no images): about 40 tongues per line, each rising along the line from a seeded
// start, shrinking and cooling (yellow -> orange -> red) as it rises. Only the column around the line is repainted.

#include <juce_gui_basics/juce_gui_basics.h>

namespace lynx::ui::fire
{
// how far the flames reach either side of the line, in pixels (at full level)
constexpr int reach = 46;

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

// the line at x through `area` (clip to it first), at flame level 0..1 and time in seconds
void paint (juce::Graphics& g, float x, juce::Rectangle<float> area, float level, double seconds);
} // namespace lynx::ui::fire
