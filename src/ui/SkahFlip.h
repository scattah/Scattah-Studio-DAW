#pragma once

// Sk@H's "Flip a sample": the sample goes on the Playlist at its own tempo, HT-Demucs splits it into stems
// (ui/StemExtract, the model is downloaded once), Basic Pitch and the drum detector turn each stem into notes
// (ui/AudioToMidi), and Sk@H remakes them with Scattah's instruments: the bass on an 808, the instruments on keys, the
// vocal line on a lead, the drums on Kick, Snare and Hat. The original audio is muted so the remake is what plays.
// Everything runs on this computer. Message thread.

#include "ui/SkahLocal.h"

#include <juce_gui_basics/juce_gui_basics.h>

namespace lynx
{
class AudioEngine;
}

namespace lynx::skah
{
class Flip final
{
public:
    using ToolRunner = LocalBrain::ToolRunner;
    using Report = std::function<void (const juce::String&)>;

    // `say` and `activity` go to the chat; `done` gets the result (ok false: it stopped, the reason was said)
    Flip (AudioEngine&, ToolRunner, Report say, Report activity, std::function<void (bool ok, const FlipResult&)> done);
    ~Flip();

    // `keepAudio` (0.7, the MIDI copy of an AI beat): the audio keeps playing and the remade MIDI parts are muted
    void start (bool chooseFile, bool useStems, bool keepAudio = false);

private:
    struct Impl;
    std::shared_ptr<Impl> impl;
};
} // namespace lynx::skah
