#pragma once

// Idea Lab (Scattah Studio 0.5, core/IdeaLab.h): one window, three ways to get an idea down.
//  - Hum: sing a melody or beatbox into the microphone. "Live" plays the instrument (or a kit) as you go; "Record"
//    counts in a bar over your pattern and the metronome, records 4 or 8 bars and turns them into notes (Basic Pitch for
//    a melody, the drum detector for beatbox) in a new pattern. Both can run at once.
//  - Inspire: pick a mood and a sound, click Inspire me: a progression, a melody and a bass line loop in a new pattern.
//    Another take replaces it; Keep it leaves it and the next idea gets its own pattern.
//  - Chord pads: a mood and a key give eight chords; click a pad or press 1-8 to play a full chord. With recording on
//    they are recorded like played keys; Write to Piano Roll puts the chords you tapped in a new pattern.
// Opened from Sk@H's window, Tools > Idea Lab... and Sk@H's chat ("hum a melody", "inspire me", "chord pads").

#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>

namespace lynx
{
class AudioEngine;

class IdeaLab final : public juce::Component
{
public:
    IdeaLab (AudioEngine&, int tab);
    ~IdeaLab() override;

    // opens the window (one at a time) on a tab: 0 Hum, 1 Inspire, 2 Chord pads
    static void open (AudioEngine&, int tab = 1);

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;
    bool keyStateChanged (bool isKeyDown) override;
    void visibilityChanged() override;

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};
} // namespace lynx
