#pragma once

// Sk@H, Scattah Studio's built-in producer: a bar of liquid glass over the main window (0.11; a click on the disc shows and
// hides it), with subtitles for its answers and a sheet that opens for the conversation, its songs or its settings. The person asks for a beat, a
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
    bool hitTest (int x, int y) override;
    void mouseUp (const juce::MouseEvent&) override;

    // the window it lies on: where the bar goes (empty: at the bottom), full screen for what is being worked in, Escape
    std::function<juce::Rectangle<int>()> barSpot;
    std::function<int()> clearAbove; // the top of what the words shouldn't cover
    std::function<void()> onFullScreen, onClose;
    std::function<bool()> isFullScreen;
    void arrive(); // shown: its subtitles, and the keyboard
    void showPageForSnapshot (int page, bool full); // 0 the bar, 1 the conversation, 2 songs, 3 settings
    juce::String subtitlesForCheck() const;

    // samples dropped on the window go on the Playlist and Sk@H asks what to do with them (remix, beat around, chop...)
    bool isInterestedInFileDrag (const juce::StringArray& files) override;
    void filesDropped (const juce::StringArray& files, int x, int y) override;

    // (tests) sends a message as if typed
    void sendForTest (const juce::String& text);

    // true while Sk@H is working on a request (the logo spins)
    static bool working();

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};

// The Scattah Studio disc at the toolbar's top-left corner: a click brings Sk@H's bar or puts it away. It lights up under the mouse
// and spins slowly while Sk@H works.
class SkahLogoButton final : public juce::Component, public juce::SettableTooltipClient, private juce::Timer
{
public:
    explicit SkahLogoButton (AudioEngine&);
    void paint (juce::Graphics&) override;
    void mouseEnter (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override { repaint(); }
    void mouseUp (const juce::MouseEvent&) override;
    std::function<void()> onClick;

private:
    AudioEngine& engine;
    juce::Image disc;
    float angle = 0.0f;
    void timerCallback() override;
};
// 1.7.6: Scattah's mango at the toolbar's left end, as tall as its two rows (click: the Fruit Feature Finder)
class MangoLogoButton final : public juce::Component, public juce::SettableTooltipClient
{
public:
    MangoLogoButton();
    void paint (juce::Graphics&) override;
    void mouseEnter (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override { repaint(); }
    void mouseUp (const juce::MouseEvent&) override;
    std::function<void()> onClick;
    // the width it wants at a height (the mango's own proportions)
    static int widthFor (int height) { return juce::roundToInt ((float) height * 0.63f); }

private:
    juce::Image mango;
};

} // namespace lynx
