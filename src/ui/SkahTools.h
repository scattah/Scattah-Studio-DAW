#pragma once

// Sk@H, Scattah Studio's built-in producer: the tools it works the session with. Each tool is a small, music-shaped
// action (add an instrument, write a drum pattern, write chords, arrange, mix, play) built on Remote Control's own
// operations (engine/RemoteControl.h: LocalControl), so every change is one ordinary undo step, checked like any
// other edit. Message thread.

#include <juce_core/juce_core.h>
#include <functional>
#include <memory>

namespace lynx
{
class AudioEngine;
class LocalControl;
}

namespace lynx::skah
{
class Tools
{
public:
    explicit Tools (AudioEngine&);
    ~Tools();

    // The tool definitions for the model (Anthropic's tools array: name, description, input_schema)
    static juce::var definitions();

    // Runs one tool. The result is a JSON object for the model; a failure is {"error": "..."} (never thrown).
    juce::var run (const juce::String& name, const juce::var& input);

    // Sk@H Music Engine and sample remixes (generate_song, remix_sample, beat_around_sample): they run for minutes, so the
    // chat window owns them (ui/SkahGen); it sets this to start them. The result is {"started": true} or {"error": ...}.
    std::function<juce::var (const juce::String& name, const juce::var& input)> longTools;

    // A short, plain description of what a tool call does, for the chat ("Writing drums in Pattern 1…")
    static juce::String describe (const juce::String& name, const juce::var& input);

    // (LYNX --skahtest report.txt) Builds a whole beat with the tools, as Sk@H would, on `engine`, and checks each
    // step. Returns the report; its first line is "OK" or "FAIL".
    static juce::String selfTest (AudioEngine& engine);

private:
    AudioEngine& engine;
    std::unique_ptr<LocalControl> control;

    juce::var call (const juce::String& op, const juce::var& args); // throws std::runtime_error on failure
    juce::var session();
    juce::var notesOf (int pattern);
    void replaceNotes (int pattern, const juce::Array<juce::var>& notes);
    juce::var writeNotes (int pattern, int channel, const juce::Array<juce::var>& added, bool replaceChannel);
    juce::var runTool (const juce::String& name, const juce::var& input);
};
} // namespace lynx::skah
