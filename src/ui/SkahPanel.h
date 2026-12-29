#pragma once

// Sk@H, Scattah Studio's built-in producer: its chat window (Tools › Sk@H producer...). The person asks for a beat, a
// change or how to do something; Sk@H answers and works the session with its tools (ui/SkahTools.h).

#include <juce_gui_basics/juce_gui_basics.h>
#include <atomic>
#include <memory>

namespace lynx
{
class AudioEngine;

class SkahPanel final : public juce::Component,
                        public juce::FileDragAndDropTarget
{
public:
    explicit SkahPanel (AudioEngine&);
    ~SkahPanel() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    // samples dropped on the window go on the Playlist and Sk@H asks what to do with them (remix, beat around, chop...)
    bool isInterestedInFileDrag (const juce::StringArray& files) override;
    void filesDropped (const juce::StringArray& files, int x, int y) override;

    // opens Sk@H's window (one at a time)
    static void open (AudioEngine&);

    // (tests) sends a message as if typed
    void sendForTest (const juce::String& text);

    // true while Sk@H is working on a request (the logo spins)
    static bool working();

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};

// The Scattah Studio disc at the toolbar's top-left corner: a click opens Sk@H's chat. It lights up under the mouse
// and spins slowly while Sk@H works.
class SkahLogoButton final : public juce::Component, public juce::SettableTooltipClient, private juce::Timer
{
public:
    explicit SkahLogoButton (AudioEngine&);
    void paint (juce::Graphics&) override;
    void mouseEnter (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override { repaint(); }
    void mouseUp (const juce::MouseEvent&) override;

private:
    AudioEngine& engine;
    juce::Image disc;
    float angle = 0.0f;
    void timerCallback() override;
};
} // namespace lynx
