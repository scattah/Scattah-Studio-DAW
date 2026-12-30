#pragma once

// Sk@H listens to the mix (Scattah Studio 0.6, analyze_mix): the song (or the current pattern) is rendered offline with
// a stem per channel in one pass (engine/Exporter.h, as Export › Split channels does), each file is measured
// (core/MixAnalysis.h) and the findings come back with fixes. Nothing playing is touched. Message thread in and out.

#include "core/MixAnalysis.h"

#include <juce_core/juce_core.h>
#include <functional>
#include <map>
#include <memory>

namespace lynx
{
class AudioEngine;
}

namespace lynx::skah
{
// `pattern`: the current pattern instead of the song (also when the Playlist is empty). `done` gets the tool result
// ({ summary, mix, channels, findings } or { error }) and a plain-text report for the chat.
// `bars` > 0: only the first bars of the song
void listenToMix (AudioEngine&, bool pattern, std::function<void (juce::var result, juce::String text)> done, int bars = 0);
bool listening(); // one at a time

// 0.7.5: what was heard, for the mix engineer: the measures and clashes, and each stem's channel (−1: unknown)
struct Heard
{
    mixanalysis::Report report;
    std::map<std::string, int> channelOf;
    double seconds = 0.0;
    bool usedPattern = false;
};
// `done` gets what was heard, or nullptr and why not
void listenForReport (AudioEngine&, bool pattern, int bars, std::function<void (std::shared_ptr<Heard>, juce::String error)> done);
} // namespace lynx::skah
