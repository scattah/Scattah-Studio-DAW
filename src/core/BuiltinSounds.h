#pragma once

// Scattah Studio 0.7.3: Scattah's own built-in sounds for the sample-playing engines (Granulizer, Wave Traveller, Fruity
// Slicer, Slicex, FPC), so a new channel of one of them plays at once instead of waiting silently for a sample. Generated
// in code by Scattah's own drum engines (no recording is stored). The path uses NativeData's reserved scheme, so it is
// never treated as a missing file, packed or relinked; any sample the user drops on the channel replaces it.

#include <memory>
#include <string>

#include "core/Song.h"

namespace lynx
{
struct SampleData;

namespace builtinsounds
{
// a 2-bar trap drum loop at 140 BPM (kick, snare, clap, 8th-note hats with rolls), 8 beats, a marker on every 8th note
constexpr const char* drumLoopPath = "lynxdata:scattah-drum-loop/1";

// one-shots (the FPC's default kit)
constexpr const char* kickPath = "lynxdata:scattah-kick/1";
constexpr const char* snarePath = "lynxdata:scattah-snare/1";
constexpr const char* clapPath = "lynxdata:scattah-clap/1";
constexpr const char* hatPath = "lynxdata:scattah-hat/1";
// the one-shot for a General MIDI drum note ("" = none): 35/36 kick, 37/38/40 snare, 39 clap, 42/44/46 hats
std::string oneShotForNote (int note);

// the built-in sample a new channel of `kind` starts with ("" = none for that engine)
std::string defaultFor (InstrumentKind kind);
bool isBuiltin (const std::string& path) noexcept;
// the sample for a built-in path (made once, then shared); nullptr for any other path
std::shared_ptr<const SampleData> load (const std::string& path);
} // namespace builtinsounds
} // namespace lynx
