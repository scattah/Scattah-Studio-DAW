#pragma once

// Sk@H listens to a mix (Scattah Studio 0.6, analyze_mix): the measures of a rendered mix and of each channel's stem,
// and what a producer would say about them. Loudness and true peak after BS.1770 (core/Loudness.h); the balance in
// five bands (sub < 60 Hz, low 60-250, low-mid 250-2k, high-mid 2k-6k, air > 6k); stereo correlation and width; the
// low end's clashes (two stems loud below 150 Hz at the same moments: kick and 808). No JUCE: tested on its own.

#include <string>
#include <vector>

namespace lynx::mixanalysis
{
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
    std::string summary;           // one or two sentences
};

Measures measure (const Signal&, double sampleRate);
// `clashOverlap`: the share of moments both are loud below 150 Hz from which two stems "fight" (default 0.3)
Report analyze (const Signal& mix, const std::vector<Signal>& stems, double sampleRate, double clashOverlap = 0.3);

// the role a channel's name suggests: "kick", "bass" (808 / sub / bass), "snare", "hats", "perc", "vocal", "keys",
// "lead", "pad", or "other"
std::string roleOf (const std::string& channelName);
} // namespace lynx::mixanalysis
