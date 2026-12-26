#pragma once

// Sk@H's own brain: free, offline, built into Scattah Studio (no API key, no internet). It reads what the person asks
// for (a style, artists, mood, tempo, key, sounds), produces the beat with Sk@H's tools (ui/SkahTools.h) from its style
// library and music theory (voice-led chords, motif melodies, 808s that follow the kick), keeps tweaking it from the
// chat ("hats busier", "new chords", "in F minor", "808 louder"), answers how-to questions about Scattah Studio, and
// drives "Flip a sample" (ui/SkahFlip.h). Message thread.

#include <juce_core/juce_core.h>
#include <juce_events/juce_events.h>
#include <deque>
#include <functional>
#include <map>
#include <memory>

namespace lynx::skah
{
// What a flip of a sample left in the session (ui/SkahFlip.h), for the chat's remix commands
struct FlipResult
{
    juce::String name;                    // the sample's name
    double bpm = 0.0;                     // the detected tempo (0 = none)
    juce::String key;                     // the detected key, e.g. "A minor" (empty = unknown)
    int keyRoot = -1;                     // its pitch class (0 = C), -1 unknown
    bool keyMinor = true;
    double bars = 4.0;                    // the sample's length in bars
    std::map<juce::String, int> parts;    // the re-created parts' channels: "drums kick", "drums snare", "drums hat", "bass", "chords", "melody"
    juce::Array<int> patterns;            // the patterns the conversion made
    juce::Array<int> audioChannels;       // the sample's and the stems' audio channels (muted after the flip)
};

class LocalBrain final : private juce::Timer
{
public:
    using ToolRunner = std::function<juce::var (const juce::String& name, const juce::var& input)>;

    struct Callbacks
    {
        std::function<void (const juce::String&)> text;     // Sk@H's answer
        std::function<void (const juce::String&)> activity; // "Programming drums..."
        std::function<void (const juce::String&)> error;
        std::function<void()> finished;                     // the turn ended
    };

    // Flip a sample: `chooseFile` true asks for a file, false flips the last audio clip on the Playlist (or asks for a
    // file when there is none); `useStems` false converts the whole mix without splitting it first (no model download).
    // Implemented by ui/SkahFlip; it reports through the callbacks and calls flipDone.
    std::function<void (bool chooseFile, bool useStems)> startFlip;

    LocalBrain (ToolRunner, Callbacks);
    ~LocalBrain() override;

    void send (const juce::String& message);
    void stop();
    void newChat();
    bool busy() const noexcept { return ! steps.empty(); }

    // ui/SkahFlip: the flip finished (or failed: `ok` false, the reason already told)
    void flipDone (bool ok, const FlipResult&);

    // (tests) every queued step runs at once instead of one per timer tick
    bool runImmediately = false;

    struct Memory; // (defined in SkahLocal.cpp)

private:
    ToolRunner run;
    Callbacks callbacks;
    std::unique_ptr<Memory> mem;
    struct Step
    {
        juce::String activity;
        std::function<void()> action;
    };
    std::deque<Step> steps;
    bool stopRequested = false;

    void timerCallback() override;
    void queue (const juce::String& activity, std::function<void()> action);
    void startSteps();
    void finishTurn();
    void say (const juce::String& text);

    // the parts of a turn
    void handle (const juce::String& message);
    void build (bool fresh);
    void renderParts (const juce::StringArray& roles); // rewrite these roles in every section
    juce::var tool (const juce::String& name, const juce::var& input);
    int channelFor (const juce::String& role);
    juce::String instrumentIdFor (const juce::StringArray& names);
};

// (tests) the reply for a how-to question, empty when no answer matches
juce::String howToAnswer (const juce::String& question);
} // namespace lynx::skah
