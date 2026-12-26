#pragma once

// Sk@H, Scattah Studio's built-in producer: the music helpers its tools use to turn what it writes (note names, chord
// symbols, drum step patterns) into notes. Pure functions of their input; no engine, no UI.

#include <juce_core/juce_core.h>
#include <optional>
#include <vector>

namespace lynx::skah::music
{
constexpr int ticksPerBeat = 960;          // the song's PPQ
constexpr int ticksPerStep = ticksPerBeat / 4; // a 16th note

// "C4" (= 60, middle C), "F#3", "Bb2", "e5", or a MIDI number as text ("36"). nullopt: not a note.
std::optional<int> parseNote (const juce::String& text);
// 60 → "C4" (sharps)
juce::String noteName (int midi);

// The notes of a chord symbol, low to high: "C", "Am", "F#m7", "Bbmaj7", "G7", "Dm9", "Esus4", "Cadd9", "Bdim",
// "Caug", "Am7b5", "C6", "Cm6", "Bdim7", "G9", "C/E" (slash bass under the chord). The root is placed in `octave`
// (C4 = middle C octave 4); the chord is voiced close above it; a slash bass goes an octave below the root.
// nullopt: not a chord symbol this reads.
std::optional<std::vector<int>> chordNotes (const juce::String& symbol, int octave = 4);

// A scale's MIDI notes from `root` up one octave (root and its octave included): major, minor, harmonic minor,
// melodic minor, dorian, phrygian, lydian, mixolydian, locrian, minor pentatonic, major pentatonic, blues.
std::optional<std::vector<int>> scaleNotes (int root, const juce::String& scale);

// One hit of a drum step pattern
struct Hit
{
    std::int64_t start = 0;  // ticks from the pattern's start
    std::int64_t length = ticksPerStep;
    float velocity = 0.8f;
};

// A drum step pattern, one character per 16th step ('|' and spaces are ignored, for readability):
//   x  hit            X  accent (louder)       o  ghost (soft)       - or .  rest
//   r  roll: two 32nds in the step              t  triplet: three hits in the step     f  four 64ths in the step
// The pattern repeats until `totalSteps` (0 = its own length). Velocities get a small, fixed humanizing variation
// (the same every time for the same pattern), so rolls and hats don't sound like a machine gun.
std::vector<Hit> drumSteps (const juce::String& steps, int totalSteps = 0, bool humanize = true);
// The number of 16th steps the pattern string holds (characters other than '|' and spaces)
int stepCount (const juce::String& steps);
} // namespace lynx::skah::music
