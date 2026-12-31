#pragma once

// Sk@H Pro (Scattah Studio 1.4): the music engine's biggest model, run online by its makers (ACE Music, acemusic.ai) with the
// person's own free key. Off until it is turned on in Sk@H's settings: nothing is sent anywhere before that. On, a song's
// description and words, and the sample or song being worked on, go to that service, and the audio comes back. Everything else
// about a song (mastering, the library, the Playlist, stems) is the same as with the engine on this computer ("Basic").
//
// The service speaks ACE-Step's published chat-completions API (docs/en/Openrouter_API_DOC.md in ace-step/ACE-Step-1.5).

#include <juce_core/juce_core.h>
#include <functional>
#include <memory>
#include <mutex>

namespace lynx::skah::pro
{
struct Settings
{
    bool on = false;
    juce::String key;
    juce::String url { "https://api.acemusic.ai" };
    static Settings load();
    void save() const;   // (readable by its owner only: the key is a credential)
    static juce::File file();
};
// 1.4.1: the free online service this spoke to was shut down by its makers (HTTP 410, December 2026) and what replaced it is
// paid. Scattah Studio is free only, so this is switched off for everyone: no settings, no commands, nothing is ever sent.
#ifdef SCATTAH_PRO_TEST
inline constexpr bool available = true;
#else
inline constexpr bool available = false;
#endif
// on, with a key, and Scattah Studio isn't in offline mode
bool ready();
inline constexpr double longest = 240.0; // seconds

struct Request
{
    juce::String task { "text2music" };  // "cover": `source` in a new style; "repaint": `from`..`to` of it made again
    juce::String prompt, lyrics;
    bool instrumental = false;
    double seconds = 0.0, bpm = 0.0;     // 0: the engine picks
    juce::String key, language { "en" };
    juce::int64 seed = -1;
    juce::File source;                   // WAV or FLAC
    double strength = 0.5;               // cover: how much of the source stays (0..1)
    double from = 0.0, to = 0.0;         // repaint, seconds
    double wild = 0.5;                   // 0 safe .. 1 wild: how freely the songwriter picks (0.5: the service's own setting)
    double strict = 0.5;                 // 0 loose .. 1 strict: how closely it follows the style
};
// The request's JSON (the audio in it as base64), and what an answer says; apart from the network, so they can be tested
juce::String body (const Request&, const juce::String& model);
juce::String pickModel (const juce::var& models); // from GET /v1/models: the largest one that takes songs
struct Answer
{
    juce::MemoryBlock audio;
    juce::String text;                   // what the songwriter wrote: "## Metadata ... ## Lyrics ..."
    juce::String error;
    juce::String lyrics() const, key() const;
    double bpm() const;
    juce::String extension() const;      // from the audio's own first bytes: ".flac", ".wav", ".mp3", ".ogg"
};
void read (const juce::String& json, Answer&); // one SSE event's JSON, or a whole answer
juce::String problem (int status, const juce::String& detail);

// One request, on the caller's thread. `cancel` from another ends it at once.
class Call
{
public:
    Answer run (const Request&, std::function<bool()> stop, std::function<void (const juce::String& phase, double fraction)> say);
    void cancel();
private:
    std::mutex lock;
    std::unique_ptr<juce::WebInputStream> web;
    bool cancelled = false;
};
} // namespace lynx::skah::pro
