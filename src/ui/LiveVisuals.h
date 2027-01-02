#pragma once

// Live visuals (Scattah Studio 0.10): the strip along the bottom of the main window that moves with what you hear. Three
// pictures and the levels: the heat spectrum, the ring scope (left against right as dancing points), the loudness, the glowing
// wave. Its own colours
// (the wave turns red while recording), or one set for all. Drag its top edge for its height, double-click for a window of its own, right-click for the rest.

#include <array>
#include <functional>
#include <memory>
#include <vector>

#include <juce_gui_extra/juce_gui_extra.h>

#include "ui/HintBar.h"

namespace lynx
{
class AudioEngine;

class LiveVisuals final : public juce::Component, public ui::HintSource, private juce::Timer
{
public:
    enum class Colours { scattah, thermal, fire, fireBlue, count };
    struct Options
    {
        bool shown = true;
        bool glass = true; // 0.11: liquid glass over the tracks (off: the black ground)
        int height = 118;  // the visuals alone (1.7.1: Sk@H's bar has its own room under them)
        int barPage = 1;   // 1.7.1: the Touch Bar's page (TouchStrip::Page): it opens on the visuals, and stays where it was left
        Colours colours = Colours::scattah;
        static Options load();
        void save() const;
    };
    static constexpr int leastHeight = 72, mostHeight = 900; // (0.11: as glass it can be pulled up over most of the Playlist)
    static constexpr int grab = 12; // the top edge, that is dragged

    LiveVisuals (AudioEngine& engine, bool inWindow);
    ~LiveVisuals() override;

    static Options& options(); // shared by the strip and the window
    std::function<void()> onChange; // the strip's height, or shown / hidden
    std::function<void()> onDisc;   // 1.4: the disc was clicked (it opens Sk@H)
    bool overDisc (juce::Point<int> at) const { return onDisc != nullptr && ! window && discArea.contains (at.toFloat()); }
    juce::Rectangle<float> discArea, discPixels; // where it was drawn last: in this component, and in the picture

    // 0.11, liquid glass: `behind` draws what lies under the strip, in the strip's coordinates; `behindState` changes when
    // that has to be drawn again. The ground is the blurred, bent picture of it, taken a few times a second at most (less
    // often on a slow machine); the visuals move over it at their own speed.
    std::function<void (juce::Graphics&)> behind;
    std::function<juce::int64()> behindState;
    // room kept free along the bottom, for Sk@H's bar
    void setFoot (int pixels) { if (foot != pixels) { foot = pixels; repaint(); } }
    double glassCostMs() const noexcept { return glassCost; } // (the checks)
    double glassSeenMs() const noexcept { return glassSeen; } // (of it, painting what is behind)
    // a small picture of the visuals alone, on black (the Touch Bar)
    void draw (juce::Image& image, float scale) { render (image, scale, image.getHeight(), false); }

    // one step with these samples (mid and side): the timer's work; the checks and pictures feed their own
    static constexpr int size = 2048;
    void step (const float* mid, const float* side, double rate, double seconds);
    float loudnessNow() const noexcept { return lufs; }
    bool resting() const noexcept { return still; }
    void setRecording (bool on) { recording = on; }
    void keepListening (bool on) { listening = on; } // (the Touch Bar shows them while the strip is hidden)

    static juce::PopupMenu menu (std::function<void()> changed, std::function<void()> openWindow);
    static void openWindow (AudioEngine& engine);

    void paint (juce::Graphics& g) override;
    void resized() override;
    void mouseMove (const juce::MouseEvent& e) override;
    void mouseDown (const juce::MouseEvent& e) override;
    void mouseDrag (const juce::MouseEvent& e) override;
    void mouseUp (const juce::MouseEvent& e) override;
    void mouseDoubleClick (const juce::MouseEvent& e) override;
    ui::Hint hintAt (juce::Point<int> at) override;

private:
    struct Tone { int r = 0, g = 0, b = 0; };
    void timerCallback() override;
    void makeColours();
    void render (juce::Image& image, float scale, int height, bool onGlass);
    bool listening = false;
    bool glassOn() const { return ! window && options().glass && behind != nullptr; }
    void makeGlass (int w, int h, float scale);
    juce::Image ground;          // the glass, as big as `picture`
    juce::int64 groundState = 0;
    double groundAt = 0.0, glassCost = 0.0, glassSeen = 0.0;
    int foot = 0;
    // what a picture costs this machine: too much, and they are drawn at one pixel a point, then less often
    double drawCost = 0.0;
    int drawn = 0;
    bool light = false;

    AudioEngine& engine;
    bool window;
    std::array<std::array<Tone, 256>, 4> tables {}; // the spectrum, the rings, the levels, the wave
    std::array<Tone, 256> redTable {};              // ... and the wave while recording
    Colours madeFor = Colours::count;
    int madeForMood = -1; // (1.7.5: the theme's colour mood the tables were made for)
    std::vector<float> wave, sides, window2048;
    static constexpr int bands = 512;
    std::array<float, bands> level {}, held {}, warm {};
    std::vector<float> re, im, field;
    float peakL = 0.0f, peakR = 0.0f, lufs = -70.0f;
    double power = 0.0, lastMs = 0.0, clock = 10.0;
    // 0.11: the Sk@H disc in the middle: it turns slowly with the song, and a kick gives it a push
    juce::Image disc, discAt; // the picture, and it at the size it is drawn
    float turned = 0.0f, push = 0.0f, lowWas = 0.0f;
    void drawDisc (juce::Image& image, float cx, float cy, float radius);
    bool still = false, recording = false;
    juce::Image picture;
    int dragFrom = -1, dragHeight = 0;
};
// 1.7.6: the live visuals in a small dark monitor at the toolbar's right end, beside Sk@H's disc: the same picture as the
// strip and the Touch Bar (the heat, the disc, the levels and the wave), drawn from the strip's own state
class LiveVisualsMonitor final : public juce::Component, private juce::Timer
{
public:
    explicit LiveVisualsMonitor (LiveVisuals& v) : visuals (v) { setOpaque (false); setInterceptsMouseClicks (true, false); }
    ~LiveVisualsMonitor() override { stopTimer(); visuals.keepListening (false); }
    void paint (juce::Graphics&) override;
    void visibilityChanged() override;
    void mouseUp (const juce::MouseEvent&) override;
    std::function<void()> onClick; // (opens the visuals' own window)

private:
    LiveVisuals& visuals;
    juce::Image picture;
    void timerCallback() override { repaint(); }
};

} // namespace lynx
