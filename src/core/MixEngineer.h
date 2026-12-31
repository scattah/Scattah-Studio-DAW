#pragma once

// Scattah Studio 0.7.5, the Sk@H mix engineer: from what Sk@H heard (core/MixAnalysis.h: every stem's level, spectrum
// and clashes) and a style ("UK drill", "R&B", "afrobeats", or an artist's sound), a plan in real units: each stem's
// level, its EQ (high pass, cuts where it masks a part that should lead, static or dynamic bands), compression (and a
// sidechain duck for the 808 under the kick), saturation, de-essing, room and echo, and the master's chain and loudness.
// Pure: no engine, no JUCE. The UI turns the plan into Facet EQ, Crest Compressor, Ember, Hush, Atrium and Echoform
// settings (ui/SkahMixEngineer.cpp), and says why each move was made.

#include "core/MixAnalysis.h"

#include <cmath>
#include <string>
#include <vector>

namespace lynx::mixeng
{
struct Style
{
    std::string id, name;
    double targetLufs = -9.0;     // the mastered loudness
    // each part's loudness against the kick, LU (the kick is the anchor; without one, the mix)
    double vocal = 2.0, bass = 0.5, snare = 0.0, hats = -7.0, lead = -3.0, keys = -4.0, pad = -8.0, perc = -6.0;
    double vocalReverb = 0.12, vocalDelay = 0.12, melodicReverb = 0.18; // wet amounts (0..1)
    double bassSaturation = 0.35; // 808 drive (0..1)
    double vocalAirDb = 2.0;      // high shelf at 10 kHz on the vocal
    double vocalRatio = 4.0;      // the vocal compressor
    double bassUnderKickDuck = 1.0; // 0..1: how hard the 808 ducks under the kick when they clash
    std::string master = "Master Loud"; // the factory chain for the master
    std::string sound;            // one line on what defines the style's mix
};

// the styles, and the one a request names (a genre, an alias or an artist; "" or unknown: a clean modern rap mix)
const std::vector<Style>& styles();
const Style& findStyle (const std::string& request);

struct EqBand
{
    enum Type { bell, lowCut, highCut, lowShelf, highShelf };
    Type type = bell;
    double hz = 1000.0, db = 0.0, q = 1.0;
    int slopeDb = 24;              // cuts
    double dynamicRangeDb = 0.0;   // < 0: a dynamic band that dips this far only when the band is loud (gain stays `db`)
    double dynamicThresholdDb = -30.0;
    std::string why;
};

struct Comp
{
    bool on = false;
    double thresholdDb = -18.0, ratio = 3.0, attackMs = 10.0, releaseMs = 100.0;
    bool duckUnderKick = false;    // a sidechain from the kick's insert
    std::string why;
};

struct StemMove
{
    std::string name, role;
    double levelDb = 0.0;          // up / down
    std::vector<EqBand> eq;
    Comp comp;
    double saturation = 0.0;       // 0..1 drive
    bool deess = false;
    double deessHz = 6500.0;
    double reverb = 0.0, delay = 0.0; // wet amounts on its own insert
    std::vector<std::string> why;  // the moves in words, for the chat
};

struct Plan
{
    Style style;
    std::vector<StemMove> stems;
    std::string masterPreset;
    double targetLufs = -9.0;
    std::string anchor;            // the stem the levels are set against
    std::vector<std::string> notes;
};

Plan plan (const mixanalysis::Report&, const Style&);

// 1.4: what a part's fader still needs once the effects are on (they change how loud it is): the same places as the plan's,
// against the kick as it is now. `report`: a listen after the plan was applied. dB by stem name, only what is off by 0.7 or more
std::vector<std::pair<std::string, double>> settle (const mixanalysis::Report& report, const Style&);
// where a part belongs against the kick (LU). Without a voice in the song the music is the lead: it isn't tucked under one
double placeOf (const Style&, const std::string& role, bool voice);

// "320 Hz", "2.4 kHz"
std::string hzText (double hz);
} // namespace lynx::mixeng
