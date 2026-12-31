#pragma once

// Sk@H Pro (Scattah Studio 1.4): a sample arranged into the shape of a beat before the music engine hears it. The engine
// follows what it is given: a loop gives a loop back. So the sample is flipped the way a producer would (core/SampleFlip):
// a dark intro, chops for the hooks (another flip each time), a filtered bed for the verses, a half-time or backwards
// bridge. The song it makes then has a structure of its own. Deterministic for a seed. No JUCE.

#include "core/SampleFlip.h"

#include <string>
#include <vector>

namespace lynx::flip
{
struct Part
{
    std::string name; // "Intro", "Hook", "Verse", "Bridge", "Outro"
    Style style = Style::bed;
    int bars = 8;
    double level = 1.0;
};
// The parts of a beat of this many whole bars (4 at least)
std::vector<Part> beatPlan (int bars, int seed);
struct Arranged
{
    std::vector<float> left, right;
    std::vector<Part> parts;
};
// `source` at its own tempo and key (Source::bpm; not known: `bpm`), `bars` bars of 4/4 at `bpm`
Arranged arrangeBeat (const Source& source, double bpm, int bars, int seed, double outRate = 48000.0);
} // namespace lynx::flip
