#pragma once

// Sk@H's sample flip (Scattah Studio 0.9): what a producer does with a record. The best bars of a sample are found, brought to
// the beat's tempo the classic way (faster is higher, slower is lower, in whole semitones, so its new key is known), cut on
// its own hits and replayed in a new order: chops for the hook, and a filtered bed of the same bars for the verses. The
// result is whole bars at the beat's tempo. Deterministic: the same seed gives the same flip. No JUCE.

#include <cstdint>
#include <vector>

namespace lynx::flip
{
enum class Style { chops, stutter, halftime, reverse, bed }; // bed: the bars in their order, dark, to rap over
constexpr int styleCount = 5;
const char* styleName (Style);

struct Source
{
    const float* left = nullptr;
    const float* right = nullptr; // null: mono
    std::int64_t frames = 0;
    double rate = 48000.0;
    double bpm = 0.0;             // its tempo; 0: not known (taken as the beat's)
    double firstBeat = 0.0;       // seconds: a downbeat
};
struct Options
{
    Style style = Style::chops;
    double bpm = 140.0;           // the beat's tempo
    int bars = 4;
    int seed = 1;
    int semitones = 100;          // 100: what brings its tempo closest (see fitSemitones)
    double outRate = 48000.0;
};
struct Flip
{
    std::vector<float> left, right;
    int semitones = 0;            // how far its key moved
    double from = 0.0;            // seconds: where in the sample the bars were taken
    int slices = 0;               // how many different places are heard
};

// The whole semitones that bring `sourceBpm` closest to `bpm` when the sample is played faster or slower (half and double
// time count as the same tempo), kept within -5 .. +4 so voices and keys stay believable
int fitSemitones (double sourceBpm, double bpm);

// Where the best `seconds` of a sample start: loud and full from its first bar to its last, on a bar of its own
double bestStart (const Source&, double seconds);

Flip make (const Source&, const Options&);
} // namespace lynx::flip
