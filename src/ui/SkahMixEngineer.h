#pragma once

// Scattah Studio 0.7.5, the Sk@H mix engineer (the mix_like tool, "mix it like UK drill"): listens to every part
// (ui/SkahListen), writes a plan in the style asked for (core/MixEngineer.h), routes each part to its own insert and
// dials real plugins on it (Facet EQ with static and dynamic bands, Crest Compressor with the 808's sidechain from the
// kick, Ember saturation, Hush de-essing, Atrium room, Echoform delay; every knob set in its real unit through
// ui/SkahKnobs), masters it, listens again and brings the loudness to the style's target. What it changed can be
// compared with what was there (compareMix). Message thread.

#include <juce_core/juce_core.h>
#include <array>
#include <functional>
#include <memory>

namespace lynx
{
class AudioEngine;
}

namespace lynx::skah
{
// the before / after picture for the chat (ui/SkahChatView's graph card)
struct MixCard
{
    juce::String title;                  // "Mixed like UK drill"
    std::array<float, 24> before {}, after {}; // the mix's spectrum (dB)
    float lufsBefore = -120, lufsAfter = -120, peakAfter = -120, target = -9;
    int clashesBefore = 0, clashesAfter = 0;
    juce::StringArray moves;             // the main moves, short
};

using ToolRunner = std::function<juce::var (const juce::String& name, const juce::var& input)>;

bool mixing();
// `request`: the person's words ("mix it like central cee", "R&B", ""); `pattern`: the pattern instead of the song.
// `step` gets each stage; `done` the tool result ({ style, moves, before, after } or { error }), the chat text and the card
void mixLike (AudioEngine&, ToolRunner tool, const juce::String& request, bool pattern, std::function<void (const juce::String&)> step,
              std::function<void (juce::var result, juce::String text, std::shared_ptr<MixCard> card)> done);
// A/B against the mix before Sk@H's last mix_like: "before", "after" or "toggle". Returns which one plays now, or an error
juce::var compareMix (AudioEngine&, const juce::String& which);
} // namespace lynx::skah
