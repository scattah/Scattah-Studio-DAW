#pragma once

// Session Drummer (Scattah Studio 0.8): Scattah's drum kits and the player behind them.
//
// The sounds: twenty-two kits of sixteen pads, all synthesized here (no samples from anywhere) at the project's own sample
// rate, in stereo. Every sound is rendered once when a kit is chosen, off the audio thread.
//
// The keys: the pads sit where General MIDI has them (kick C2 = 36, snare D2 = 38, clap 39, closed hat 42, open hat 46,
// crash 49), the other sounds on the keys between; from C5 (60) up the kit's 808 plays in tune.
//
// The player (writePart): a drummer's part for a channel — a groove per kit, made simpler or busier, softer or harder, with
// swing, a human feel and fills at the ends of phrases. It writes ordinary notes, so the part is yours to edit.
//
// No JUCE.

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "core/EngineParams.h"
#include "core/Song.h"

namespace lynx
{
class Instrument;

namespace drummer
{
namespace p
{
enum Index
{
    kit, tune, decay, punch, drive, room, width, volume, // the sound
    complexity, intensity, swing, feel, fills, bars, take, // the player
    mutes,                                               // the pads switched off (bits 0 … 15 as a number)
    count
};
}
constexpr int paramCount = p::count;
constexpr int kitCount = 22, padCount = 16;
constexpr int bassKey = 60; // from here up, the kit's 808 in tune

const char* kitName (int kit) noexcept;     // "Phonk"
const char* kitCategory (int kit) noexcept; // "Trap"…
double kitTempo (int kit) noexcept;         // the tempo it is played at (the UI's hint)
const char* padName (int kit, int pad) noexcept; // "Drift Kick"
int padKey (int kit, int pad) noexcept;     // its MIDI key
int padOfKey (int kit, int key) noexcept;   // −1 = none

const std::vector<EngineParam>& params();
float defaultValue (int index) noexcept;
float value (const ChannelDef& channel, int index) noexcept;
bool setValue (ChannelDef& channel, int index, float raw);
std::string paramText (int index, float raw);

// One pad's sound at `rate` (stereo, peak ≤ 1); the same every time
struct Sound
{
    std::vector<float> left, right;
};
Sound renderPad (int kit, int pad, double rate);

// The player's settings (from the channel's values) and its part: notes on `channel` over [from, from + bars)
struct Performance
{
    int kit = 0;
    double complexity = 0.5, intensity = 0.6, swing = 0.0, feel = 0.35, fills = 0.5;
    int bars = 4;
    int take = 1;
};
Performance performanceOf (const ChannelDef& channel) noexcept;
std::vector<Note> writePart (const Performance& how, int channel, std::int64_t from = 0);
// The part written into the pattern: the channel's own notes are replaced, the pattern grows to hold it
void writeIntoPattern (Pattern& pattern, const Performance& how, int channel);
} // namespace drummer

std::unique_ptr<Instrument> makeDrummerInstrument();

namespace modelparams
{
struct Table;
Table drummerModelTable();
} // namespace modelparams
} // namespace lynx
