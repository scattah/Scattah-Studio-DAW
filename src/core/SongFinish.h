#pragma once

// Scattah Studio 0.9: the finish a song from the Sk@H music engine gets before it lands in the library, so it comes out
// sounding like a release: rumble out, its tone brought toward the balance of finished records (a few dB at most), the low
// end centred and the sides opened when they are narrow, then core/Mastering to -10 LUFS with the true peaks under -1 dB.
// Same length as it was, sample for sample in time. No JUCE.

#include <vector>

namespace lynx::songfinish
{
struct Report
{
    double lufsBefore = 0.0, lufsAfter = 0.0, truePeak = 0.0;
    double lowDb = 0.0, midDb = 0.0, highDb = 0.0; // what the tone got
    double sideDb = 0.0;                            // what the sides got
};
// Silence is left alone.
Report finish (std::vector<float>& left, std::vector<float>& right, double sampleRate, double targetLufs = -10.0);
} // namespace lynx::songfinish
