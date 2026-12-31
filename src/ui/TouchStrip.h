#pragma once

// The MacBook's Touch Bar (Scattah Studio 0.11), drawn and played by the app itself: the disc, Play and Record, then one of
// three pages: the whole song as a small map (drag: move through it), the live visuals, or keys in the song's own key. This
// part is plain JUCE, so that it can be tested anywhere; ui/TouchBarMac.mm puts its picture on the bar and brings the touches.

#include <functional>
#include <map>
#include <memory>
#include <set>
#include <vector>

#include <juce_gui_basics/juce_gui_basics.h>

namespace lynx
{
struct Song;
class LiveVisuals;

class TouchStrip final
{
public:
    enum class Page { song, visuals, keys, count };
    enum class Phase { began, moved, ended };
    struct Hooks
    {
        std::function<void()> skah, play, record;
        std::function<bool()> playing, recording, skahShown;
        std::function<double()> playhead;                   // ticks
        std::function<std::pair<double, double>()> view;    // the ticks the Playlist shows
        std::function<void (double)> seek;
        std::function<void (int key, bool on)> note;
        std::function<const Song&()> song;
        std::function<void (int page)> paged;               // the person chose a page
        std::function<juce::int64()> songState;             // changes when the song does
        LiveVisuals* visuals = nullptr;
    };
    explicit TouchStrip (Hooks);

    static constexpr int height = 30; // points; the picture has two pixels a point
    juce::Image frame (int widthPoints);
    void touch (int finger, float x, Phase);
    void letGo(); // every finger (the bar went away)

    Page page = Page::song;
    int keyAt (float x) const;      // the note under a finger on the keys page, -1 none
    std::vector<int> keysShown() const { return keys; }

private:
    enum class Part { none, skah, play, record, pager, map, visuals, lower, higher, keys };
    Part partAt (float x) const;
    void layout (int width);
    void drawMap (juce::Graphics&, juce::Rectangle<float>);
    void drawKeys (juce::Graphics&);
    double tickAt (float x) const;
    double length() const;

    Hooks hooks;
    juce::Image disc, map, small;
    juce::int64 mapState = -1;
    int width = 0, octave = 0;
    juce::Rectangle<float> skahBox, playBox, recordBox, pagerBox, body, mapBox, visualsBox, lowerBox, higherBox;
    std::vector<int> keys;
    juce::Rectangle<float> keysBox;
    struct Finger { Part part = Part::none; int key = -1; };
    std::map<int, Finger> fingers;
};
} // namespace lynx
