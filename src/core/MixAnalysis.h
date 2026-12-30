#pragma once

// Sk@H listens to a mix (Scattah Studio 0.6, analyze_mix): the measures of a rendered mix and of each channel's stem,
// and what a producer would say about them. Loudness and true peak after BS.1770 (core/Loudness.h); the balance in
// five bands (sub < 60 Hz, low 60-250, low-mid 250-2k, high-mid 2k-6k, air > 6k); stereo correlation and width; the
// low end's clashes (two stems loud below 150 Hz at the same moments: kick and 808). No JUCE: tested on its own.

#include <string>
#include <vector>

namespace lynx::mixanalysis
{
// Scattah Studio 0.7.5 (the Sk@H mix engineer): a 24-band spectrum per stem (log spaced, 25 Hz to 16 kHz) and the
// clashes between stems anywhere in the range, region by region (the parts loud in the same band at the same moments)
constexpr int spectrumBands = 24;
double spectrumHz (int band);       // the band's centre
double spectrumEdgeHz (int edge);   // its lower edge (edge = band) or upper (edge = band + 1)
// the five regions clashes are looked for in
constexpr int regions = 5;
const char* regionName (int region); // "low end", "low mids", "mids", "presence", "air"
double regionLoHz (int region);
double regionHiHz (int region);

struct Signal
{
    std::string name;            // the channel's name ("Kick", "808", "Keys"); the mix: "Mix"
    const float* left = nullptr; // (right may equal left for mono)
    const float* right = nullptr;
    long frames = 0;
};

struct Measures
{
    std::string name;
    double lufs = -120.0;       // integrated loudness
    double truePeakDb = -120.0;
    double samplePeakDb = -120.0;
    double rmsDb = -120.0;
    double crestDb = 0.0;       // peak to RMS
    long clipped = 0;           // samples at or above 0 dBFS
    double bands[5] {};         // the share of the energy (0..1) in sub, low, low-mid, high-mid, air
    double correlation = 1.0;   // -1..1 (1 = mono)
    double sideDb = -120.0;     // side energy relative to mid, dB (−120: mono)
    double lowShare150 = 0.0;   // the share of the energy below 150 Hz
    bool silent = true;
    double spectrumDb[spectrumBands]; // mean power per band of the mid signal, dB re a full-scale sine (−120 = nothing)
    double regionShare[regions] {};   // the share of the stem's energy in each clash region
    Measures() { for (auto& v : spectrumDb) v = -120.0; }
};

// two stems loud in the same region at the same moments: `a` is the one that should lead there (by role), `b` the one
// to make room (an EQ cut at `centreHz`, a high pass in the low end, or a sidechain duck for kick and 808)
struct ClashSpot
{
    std::string a, b;
    int region = 0;
    double centreHz = 0.0;   // the band in the region where both are loudest
    double overlap = 0.0;    // the share of the loud moments they share (0..1)
    double aDb = -120.0, bDb = -120.0; // each one's level in that band
};

struct Finding
{
    int priority = 2;           // 1 = fix first, 2 = worth fixing, 3 = a nicety
    std::string what;           // what was measured, plainly
    std::string fix;            // what to do (and what Sk@H can do)
    std::string channel;        // the stem it's about, or "" for the mix
    std::string action;         // what "fix the mix" does: "down 3" / "up 3" (dB on `channel`), "master", or "" (by hand)
};

struct Report
{
    Measures mix;
    std::vector<Measures> stems;
    std::vector<Finding> findings; // the most important first
    std::vector<std::pair<std::string, std::string>> clashes; // stems fighting in the low end
    std::vector<ClashSpot> spots;  // every clash, all regions (0.7.5), the worst first
    std::string summary;           // one or two sentences
};

Measures measure (const Signal&, double sampleRate);
// `clashOverlap`: the share of moments both are loud below 150 Hz from which two stems "fight" (default 0.3)
Report analyze (const Signal& mix, const std::vector<Signal>& stems, double sampleRate, double clashOverlap = 0.3);

// the role a channel's name suggests: "kick", "bass" (808 / sub / bass), "snare", "hats", "perc", "vocal", "keys",
// "lead", "pad", or "other"
std::string roleOf (const std::string& channelName);
// how much a role should lead in a region (higher leads; the lower one makes room)
int leadRank (const std::string& role, int region);
} // namespace lynx::mixanalysis
