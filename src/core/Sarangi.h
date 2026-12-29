#pragma once

// Scattah Sarangi (0.7.3): Scattah Studio's own bowed sarangi, the North Indian bowed lute. Written from published DSP
// only (the bowed-string waveguide with a friction bow table, as in the classic digital-waveguide literature); no
// samples and no third-party code.
//
// The voice: a waveguide string bowed by a friction table (velocity sets the bow's speed and pressure), its delay
// lines read with fractional delays so the pitch glides. Then a skin-covered body (parallel resonances that give the
// sarangi its nasal, vocal tone), and a bank of sympathetic strings (tarab) tuned to the key's notes, which ring on
// when the played note's harmonics meet them, spread across the stereo field.
//
// Playing: monophonic and legato, the way the instrument sings. A note played while another is held glides to it
// (meend); a held note grows a slow vibrato after a moment (gamak), deeper with the mod wheel (CC 1). Releasing the
// last key lifts the bow and the strings ring out.

#include <memory>

namespace lynx
{
class Instrument;

namespace sarangi
{
// the key the sympathetic strings are tuned to: 0 = C … 11 = B (the scale is its major-scale set, as tarabs are
// commonly tuned to the raga's notes); default C# (the reference sarangi's Sa)
constexpr int defaultKey = 1;
} // namespace sarangi

std::unique_ptr<Instrument> makeSarangiInstrument();
} // namespace lynx
