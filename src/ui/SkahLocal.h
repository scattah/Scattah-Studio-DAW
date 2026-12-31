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

namespace lynx::plugins { struct Known; }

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
    bool keptAudio = false;               // 0.7: a MIDI copy of an AI beat: the audio keeps playing, the copy is muted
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

    // Scattah Studio 0.5, set by the chat window: the Sk@H Music Engine's running job (generate_song / remix_sample run
    // through the tools and report to the chat themselves), and a file picker that puts a sample on the Playlist and
    // hands back its clip index (-1: nothing picked).
    std::function<bool()> longRunning;
    std::function<void()> cancelLong;
    std::function<void (std::function<void (int clip)>)> chooseSample;

    // Scattah Studio 0.6: listen to the mix (ui/SkahListen: the tool result and a report for the chat, later), and teach
    // mode (after each build, how to do it by hand and why it works; `teachChanged` saves the switch)
    std::function<void (std::function<void (juce::var result, juce::String text)>)> listenMix;
    // 0.7.5: the mix engineer (ui/SkahMixEngineer): a style in words, the result and the chat text when it's done
    std::function<void (const juce::String& style, std::function<void (juce::var result, juce::String text)>)> mixLike;
    std::function<juce::var (const juce::String& which)> compareMix;
    // 0.9: the same, of the beat's first bars only: how Sk@H balances what it just made
    std::function<void (std::function<void (juce::var result, juce::String text)>)> hearBeat;
    bool teach = false;
    std::function<void (bool)> teachChanged;

    // Scattah Studio 0.7: new beats are real AI audio from the Sk@H Music Engine (Suno-style), then an editable MIDI
    // copy. `aiBeats` says whether the engine is in this build; `makeAiBeat` starts one: { caption, seconds, key, clip
    // (a sample to build from, -1 none), how ("beat", "sample") }. "midi" / "quick" / "instant" in a request keeps the
    // old instant MIDI builder.
    std::function<bool()> aiBeats;
    std::function<void (const juce::var& request)> makeAiBeat;
    // 1.4, Sk@H Pro: on and ready; and turning it on or off (false: it has no key yet, its settings were opened)
    std::function<bool()> pro;
    std::function<bool (bool on)> setPro;
    // 0.10: the last AI beat on the Playlist into stems and notes on Scattah's instruments, the audio staying (asked for only)
    std::function<void()> midiCopy;

    LocalBrain (ToolRunner, Callbacks);
    ~LocalBrain() override;

    void send (const juce::String& message);
    // 0.9: does it at once when it is a plain request these rules know well (a beat in a named style, a sound, an effect, a level,
    // play, undo...); false: nothing was done or said, the AI brain should think about it
    bool sendIfSure (const juce::String& message);
    void stop();
    void newChat();
    bool busy() const noexcept { return ! steps.empty() || waitingAsync; }

    // ui/SkahFlip: the flip finished (or failed: `ok` false, the reason already told)
    void flipDone (bool ok, const FlipResult&);

    // Keep a sample playing and build a beat around it (beat_around_sample): its tempo and key are read, it's warped to
    // the grid and looped, and drums, 808 and optionally chords in its key are written and arranged under it.
    void beatAround (int clip, const juce::String& style, bool chords, bool voice = false, double askedBpm = 0.0);

    // A sample was dropped on the chat window and put on the Playlist as clip `clip`: Sk@H says what it found and what
    // it can do with it, and the next "remix it" / "beat around it" / "slice it" works on it.
    void sampleAdded (int clip);
    // the audio clip "it" means from now on (a song or remix the music engine just made)
    void setFocusClip (int clip);

    int flipSeed = 0; // the next flip of a sample (another number: another flip)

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
    bool trying = false, notSure = false; // (sendIfSure)
    bool handling = false; // inside send(): send() starts the queued steps itself
    bool planThisTurn = false;
    bool wildThisTurn = false;     // 1.4: "wild", "experimental": the engine picks more freely
    bool aiAudioThisTurn = false;  // 0.10: "AI version", "real audio": the music engine; everything else is built at once
    juce::String aiOffer() const;  // the line that offers it under a beat
    bool midiOnlyThisTurn = false; // "midi beat", "quick beat": the instant builder, not the music engine
    bool aiBeatFromSpec();         // true: the music engine took the new beat
    bool aiBeatFromSample (int clip, const juce::String& styleText); // this message planned the song's sections (a beat, not a sung song)
    bool waitingAsync = false; // a turn waiting for a long job (listening to the mix): it ends when the job reports
    std::shared_ptr<bool> alive = std::make_shared<bool> (true);
    bool handleProducerTools (const juce::String& message, const juce::String& n); // 0.6: plans, listening, teach, app actions
    bool handleDesk (const juce::String& message, const juce::String& n); // 0.9: sounds, effects, levels, pan on any channel by name
    int channelNamed (const juce::String& n, const juce::var& session, juce::String& called);
    bool handlePlugin (const plugins::Known&, const juce::String& n); // a plugin asked for by name
    void balance();                                                       // 0.9: hears the beat it made and sets its levels
    bool runAppAction (const juce::String& n);
    juce::String lesson() const;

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
