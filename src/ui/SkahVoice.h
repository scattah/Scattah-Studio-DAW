#pragma once

// Sk@H's voice (Scattah Studio 0.6, "Jarvis"): the person talks to Sk@H through the microphone (whisper.cpp, MIT,
// bundled in Contents/Helpers/voice, with OpenAI's Whisper base.en model, MIT, downloaded once, ~148 MB) and Sk@H
// answers out loud with the Mac's own voice (/usr/bin/say). Everything runs on this computer. The level of what is
// heard or said drives the disc's hologram (SkahOrb). Message thread.

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <functional>
#include <memory>

namespace lynx
{
class AudioEngine;
}

namespace lynx::skah
{
class Voice final : private juce::Timer
{
public:
    explicit Voice (AudioEngine&);
    ~Voice() override;

    // --- hearing
    static bool hearingPresent();   // whisper-cli is in this build
    static bool hearingInstalled(); // its model is downloaded
    static juce::String hearingConsent();
    void downloadHearing (std::function<void (bool, juce::String)> done);
    // Starts listening; it stops by itself after a pause (or stopListening()), then `heard (text)` (empty: nothing
    // understood) or `failed (why)`.
    bool startListening (std::function<void (juce::String)> heard, std::function<void (juce::String)> failed);
    void stopListening();

    // 0.7 hands-free: Sk@H keeps an ear open for its name ("Hey Scattah, make a drill beat"); each pause-ended phrase
    // that starts with it calls `heard (the rest)` (empty: just the name). Paused while Sk@H listens or speaks.
    void startWake (std::function<void (juce::String)> heard);
    void stopWake();
    bool waking() const noexcept { return wakeOn; }
    bool listening() const noexcept { return mode == Mode::listening; }
    bool transcribing() const noexcept { return mode == Mode::transcribing; }

    // --- speaking
    static bool canSpeak();
    void speak (const juce::String& text); // replaces what's being said
    void stopSpeaking();
    bool speaking() const noexcept { return mode == Mode::speaking; }
    bool enabled = true;                   // answers out loud

    // 0..1: what's heard (listening) or said (speaking) right now, for the hologram
    float level() const noexcept { return currentLevel; }
    // 0.7.4: the voice's real spectrum right now, 16 bands from low to high (0..1 each): measured from Sk@H's own
    // speech (speaking) or the mic (listening); all zero otherwise
    static constexpr int spectrumBands = 16;
    const std::array<float, spectrumBands>& spectrum() const noexcept { return currentSpectrum; }

    // the text as it should be said: "Sk@H" is "Scattah", no markdown, no lists' dashes
    static juce::String forSpeech (const juce::String&);

private:
    enum class Mode { idle, listening, transcribing, speaking };
    AudioEngine& engine;
    Mode mode = Mode::idle;
    float currentLevel = 0.0f;
    std::array<float, spectrumBands> currentSpectrum {};
    struct Impl;
    std::unique_ptr<Impl> impl;
    void timerCallback() override;
    void finishListening();
    bool wakeOn = false;
    void wakeTick();
    bool openInput();
};

// The Sk@H disc with its hologram: it spins slowly while Sk@H works, and the center glows and ripples with the voice
// (what Sk@H says, or what it hears). Clicking it starts / stops listening.
class SkahOrb final : public juce::Component, public juce::SettableTooltipClient, private juce::Timer
{
public:
    SkahOrb();
    void paint (juce::Graphics&) override;
    void mouseUp (const juce::MouseEvent&) override;
    std::function<float()> levelSource;   // 0..1
    std::function<int()> stateSource;     // 0 idle, 1 working, 2 listening, 3 speaking
    std::function<const std::array<float, 16>&()> spectrumSource; // 0.7.4: the voice's real bands (Voice::spectrum)
    std::function<void()> onClick;

private:
    juce::Image disc;
    float angle = 0.0f, glow = 0.0f, phase = 0.0f, ripple = 0.0f, voiceLevel = 0.0f;
    std::array<float, 48> bars {};
    std::array<float, 16> shown {}; // (0.7.4: the analyzer's bands as drawn, smoothed)
    void timerCallback() override;
};
} // namespace lynx::skah
