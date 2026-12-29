#pragma once

// Sk@H's AI brain on this computer (Scattah Studio 0.6): runs llama.cpp's llama-server (bundled in
// Scattah Studio.app/Contents/Helpers/llm) with an open model (ui/SkahLLM.h) downloaded once with the person's yes.
// The server listens on 127.0.0.1 only, with a random key for this run, and stops when Scattah Studio quits (a small
// shell watcher ends it even after a crash). One per app; callbacks arrive on the message thread.

#include "ui/SkahLLM.h"

#include <juce_events/juce_events.h>
#include <atomic>
#include <functional>
#include <memory>

namespace lynx::skah
{
class LocalMind final
{
public:
    static LocalMind& get();

    enum class State { off, downloading, starting, ready, failed };

    static juce::File programFolder();  // Contents/Helpers/llm (or SCATTAH_LLM_DIR)
    static bool programPresent();
    static juce::File modelFolder();    // the settings folder's models/skah-brain
    static skahllm::Tier tier();        // the person's pick (saved), or the default for this Mac's memory
    static void setTier (skahllm::Tier);
    static bool installed();            // the picked model is downloaded
    static bool available() { return programPresent() && installed(); }
    static juce::String about();        // a line for Settings

    State state() const noexcept { return st.load(); }
    double progress() const noexcept { return prog.load(); } // the download, 0..1
    juce::String status() const;        // "Downloading Sk@H's brain: 1.2 of 2.7 GB" / "Waking up Sk@H's brain..."

    // Downloads the picked model (call after the person said yes; offline mode refuses). `done (ok, error)`.
    void download (std::function<void (bool, juce::String)> done);
    // Starts the server when it isn't running; `then (ok, error)` once it answers (at once when it already does)
    void whenReady (std::function<void (bool, juce::String)> then);
    // Sends `body` once in the background so the prompt (instructions + tools) is processed before the first message
    void warmUp (const juce::var& chatBody);
    void cancel();                      // stops a download
    void shutdown();                    // stops the server (Scattah Studio quits; the tier changed)

    juce::String endpoint() const;      // http://127.0.0.1:PORT/v1/chat/completions
    juce::String key() const;           // this run's key (Authorization: Bearer)

    // the consent text for the download
    static juce::String consentText();

    ~LocalMind();

private:
    LocalMind();
    struct Impl;
    std::unique_ptr<Impl> impl;
    std::atomic<State> st { State::off };
    std::atomic<double> prog { 0.0 };
};
} // namespace lynx::skah
