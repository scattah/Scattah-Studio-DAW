#pragma once

// Scattah Nova (Scattah Studio 0.10): Scattah's flagship synthesizer. Two wavetable oscillators that morph through sixteen
// waves (up to nine voices in unison, the second one also bends the first: FM), a sub and noise, a filter with five
// characters, two envelopes, a pitch envelope, an LFO that can follow the tempo, and its own finish: drive, Age (worn tape),
// chorus, delay, reverb. Its sounds (core/NovaPresets.inc) are all made here, none of them sampled or taken from another
// synth. Twelve notes at once.
//
// No JUCE.

#include <memory>
#include <string>
#include <vector>

#include "core/EngineParams.h"
#include "core/Song.h"

namespace lynx
{
class Instrument;

namespace nova
{
namespace p
{
// (saved by position in .lynx: new ones go at the end)
enum Index
{
    waveA, unison, detune, spread, levelA, waveB, levelB, semiB, fineB, fm, fmEnv, sub, noise,
    filterType, cutoff, reso, envCut, keyTrack, attack, decay, sustain, release, fAttack, fDecay, fSustain, fRelease,
    pitchEnv, pitchTime, lfoRate, lfoSync, lfoShape, lfoPitch, lfoCut, lfoAmp, lfoWave, glide, mono, drift,
    drive, age, chorus, delay, delayTime, feedback, reverb, size, tone, width, volume, count
};
}
constexpr int paramCount = p::count;
constexpr int waveCount = 16;

const char* waveName (int i) noexcept;
// one period of the wave at `position` (0 … waveCount - 1, between two waves = both), for the window's picture
float waveAt (float position, float phase) noexcept;

const std::vector<EngineParam>& params();
float defaultValue (int index) noexcept;
float value (const ChannelDef& channel, int index) noexcept;
bool setValue (ChannelDef& channel, int index, float raw);
std::string paramText (int index, float raw);

struct Sound
{
    const char *name, *category, *tags; // tags: words apart by spaces
    const char* recipe;                 // "w=2 u=7 c=60": what differs from the start sound (the keys: NovaSynth.cpp)
};
const std::vector<Sound>& sounds();
const std::vector<std::string>& categories();
void apply (ChannelDef& channel, int sound);
int soundOf (const ChannelDef& channel) noexcept; // the sound whose values these are; -1 = changed by hand
int comfortableKey (int sound) noexcept;          // where it is heard best
} // namespace nova

std::unique_ptr<Instrument> makeNovaInstrument();

namespace modelparams
{
struct Table;
Table novaModelTable();
} // namespace modelparams
} // namespace lynx
