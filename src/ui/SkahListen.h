#pragma once

// Sk@H listens to the mix (Scattah Studio 0.6, analyze_mix): the song (or the current pattern) is rendered offline with
// a stem per channel in one pass (engine/Exporter.h, as Export › Split channels does), each file is measured
// (core/MixAnalysis.h) and the findings come back with fixes. Nothing playing is touched. Message thread in and out.

#include <juce_core/juce_core.h>
#include <functional>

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
} // namespace lynx::skah
