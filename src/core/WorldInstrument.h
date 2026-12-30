#pragma once

// Scattah World (Scattah Studio 0.8): instruments of the world in one channel — struck and plucked strings (Santoor, Setar,
// Tar, Oud, Rubab, Saz, Tumbi, Kora, Koto), bowed strings (Kamancheh, Erhu, Sarangi Ensemble), winds (Ney, Duduk, Bansuri),
// reeds and drones (Harmonium, Tanpura, Throat Drone).
//
// Every sound is made here, partial by partial, from what the instrument does: where a string is plucked and how hard, how
// its partials die and stretch, two strings a hair apart, the body's resonances, the breath's noise around the notes of a
// flute. No samples. Sixteen notes at once (winds and bowed strings glide between legato notes when Glide is up).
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

namespace world
{
namespace p
{
enum Index { instrument, tone, decay, body, attack, vibrato, breath, glide, width, volume, count };
}
constexpr int paramCount = p::count;
constexpr int instrumentCount = 18;

const char* instrumentName (int i) noexcept;   // "Santoor"
const char* instrumentFamily (int i) noexcept; // "Struck strings"
const char* instrumentPlace (int i) noexcept;  // "Iran" (the UI's line under the name)
bool sustains (int i) noexcept;                // a held note sounds as long as the key is down
int comfortableKey (int i) noexcept;           // the middle of its range

const std::vector<EngineParam>& params();
float defaultValue (int index) noexcept;
float value (const ChannelDef& channel, int index) noexcept;
bool setValue (ChannelDef& channel, int index, float raw);
std::string paramText (int index, float raw);
} // namespace world

std::unique_ptr<Instrument> makeWorldInstrument();

namespace modelparams
{
struct Table;
Table worldModelTable();
} // namespace modelparams
} // namespace lynx
