#include "ui/SkahPro.h"

#include "core/Offline.h"
#include "platform/Paths.h"

#include <cmath>
#include <cstring>
#if ! JUCE_WINDOWS
 #include <sys/stat.h>
#endif

namespace lynx::skah::pro
{
juce::File Settings::file() { return platform::settingsFile ("skah-pro.json"); }

Settings Settings::load()
{
    Settings s;
    const auto v = juce::JSON::parse (file().loadFileAsString());
    s.on = (bool) v["on"];
    s.key = v["key"].toString().trim();
    if (v["url"].toString().startsWith ("https://")) s.url = v["url"].toString();
    if (const auto env = juce::SystemStats::getEnvironmentVariable ("SCATTAH_PRO_URL", {}); env.startsWith ("http")) s.url = env; // (tests)
    s.url = s.url.trimCharactersAtEnd ("/ ");
    return s;
}

void Settings::save() const
{
    auto* o = new juce::DynamicObject();
    const juce::var v (o);
    o->setProperty ("on", on);
    o->setProperty ("key", key.trim());
    if (url != Settings().url) o->setProperty ("url", url);
    const auto f = file();
    f.getParentDirectory().createDirectory();
    f.replaceWithText (juce::JSON::toString (v));
   #if ! JUCE_WINDOWS
    ::chmod (f.getFullPathName().toRawUTF8(), 0600);
   #endif
}

bool ready()
{
    if (offline::enabled()) return false;
    const auto s = Settings::load();
    return s.on && s.key.isNotEmpty();
}

juce::String body (const Request& r, const juce::String& model)
{
    auto object = [] { return new juce::DynamicObject(); };
    auto* o = object();
    const juce::var all (o);
    if (model.isNotEmpty()) o->setProperty ("model", model);
    // (a tag inside the words would end them early)
    auto clean = [] (juce::String t) { return t.replace ("<", "(").replace (">", ")"); };
    auto text = "<prompt>" + clean (r.prompt) + "</prompt>";
    const auto words = r.instrumental ? juce::String ("[Instrumental]") : r.lyrics.trim();
    if (words.isNotEmpty()) text << "\n<lyrics>" << clean (words) << "</lyrics>";

    auto* message = object();
    message->setProperty ("role", "user");
    if (r.task == "text2music") message->setProperty ("content", text);
    else
    {
        auto* words2 = object();
        words2->setProperty ("type", "text");
        words2->setProperty ("text", text);
        juce::MemoryBlock data;
        r.source.loadFileAsData (data);
        auto* sound = object();
        sound->setProperty ("data", juce::Base64::toBase64 (data.getData(), data.getSize()));
        sound->setProperty ("format", r.source.getFileExtension().trimCharactersAtStart (".").toLowerCase());
        auto* part = object();
        part->setProperty ("type", "input_audio");
        part->setProperty ("input_audio", juce::var (sound));
        message->setProperty ("content", juce::Array<juce::var> { juce::var (words2), juce::var (part) });
    }
    o->setProperty ("messages", juce::Array<juce::var> { juce::var (message) });
    o->setProperty ("stream", true);
    o->setProperty ("thinking", true);
    o->setProperty ("use_cot_language", false);
    o->setProperty ("task_type", r.task);
    if (std::abs (r.wild - 0.5) > 0.01)
    {
        const auto w = juce::jlimit (0.0, 1.0, r.wild);
        o->setProperty ("temperature", w < 0.5 ? 0.55 + 0.6 * w : 0.85 + 0.6 * (w - 0.5));
        o->setProperty ("top_p", w < 0.5 ? 0.8 + 0.2 * w : 0.9 + 0.16 * (w - 0.5));
    }
    if (std::abs (r.strict - 0.5) > 0.01) o->setProperty ("guidance_scale", 4.0 + 6.0 * juce::jlimit (0.0, 1.0, r.strict));
    if (r.seed >= 0) o->setProperty ("seed", r.seed);
    if (r.task == "cover") o->setProperty ("audio_cover_strength", juce::jlimit (0.0, 1.0, r.strength));
    if (r.task == "repaint")
    {
        o->setProperty ("repainting_start", r.from);
        o->setProperty ("repainting_end", r.to);
    }
    auto* audio = object();
    if (r.seconds > 0.0) audio->setProperty ("duration", juce::jlimit (10.0, longest, r.seconds));
    if (r.bpm > 0.0) audio->setProperty ("bpm", (int) std::lround (r.bpm));
    if (r.key.isNotEmpty()) audio->setProperty ("key_scale", r.key);
    audio->setProperty ("time_signature", "4/4");
    audio->setProperty ("vocal_language", r.language);
    audio->setProperty ("instrumental", r.instrumental);
    audio->setProperty ("format", "flac");
    o->setProperty ("audio_config", juce::var (audio));
    return juce::JSON::toString (all, true);
}

juce::String pickModel (const juce::var& models)
{
    juce::String best;
    int score = -1;
    if (const auto* list = models["data"].getArray())
        for (const auto& m : *list)
        {
            const auto id = m["id"].toString();
            const auto low = id.toLowerCase();
            const int s = (low.contains ("xl") ? 4 : 0) + (low.contains ("turbo") ? 1 : 0) + (low.contains ("ace") ? 1 : 0);
            if (id.isNotEmpty() && s > score) best = id, score = s;
        }
    return best;
}

void read (const juce::String& json, Answer& a)
{
    const auto v = juce::JSON::parse (json);
    if (! v.isObject()) return;
    if (v["error"].isObject()) a.error = v["error"]["message"].toString();
    else if (v["error"].isString()) a.error = v["error"].toString();
    else if (v["detail"].isString()) a.error = v["detail"].toString();
    const auto first = [] (const juce::var& list) { return list.isArray() && list.size() > 0 ? list[0] : juce::var(); }; // (a refusal has none)
    const auto choice = first (v["choices"]);
    const auto part = choice["delta"].isObject() ? choice["delta"] : choice["message"];
    if (const auto t = part["content"].toString(); t.isNotEmpty() && t != ".") a.text << t; // ("." is the heartbeat)
    const auto url = first (part["audio"])["audio_url"]["url"].toString();
    if (const auto comma = url.indexOfChar (','); url.startsWith ("data:") && comma > 0)
    {
        juce::MemoryOutputStream out (a.audio, false);
        if (! juce::Base64::convertFromBase64 (out, juce::StringRef (url.toRawUTF8() + comma + 1))) a.error = "the audio that came back couldn't be read";
    }
    if (choice["finish_reason"].toString() == "error" && a.error.isEmpty()) a.error = "the service couldn't finish it";
}

juce::String Answer::extension() const
{
    const auto* d = static_cast<const char*> (audio.getData());
    if (audio.getSize() < 12) return {};
    if (std::memcmp (d, "fLaC", 4) == 0) return ".flac";
    if (std::memcmp (d, "RIFF", 4) == 0) return ".wav";
    if (std::memcmp (d, "OggS", 4) == 0) return ".ogg";
    if (std::memcmp (d, "ID3", 3) == 0 || ((juce::uint8) d[0] == 0xff && ((juce::uint8) d[1] & 0xe0) == 0xe0)) return ".mp3";
    return {};
}
juce::String Answer::lyrics() const { return text.contains ("## Lyrics") ? text.fromFirstOccurrenceOf ("## Lyrics", false, false).trimEnd().trimCharactersAtEnd (".").trim() : juce::String(); }
juce::String Answer::key() const { return text.fromFirstOccurrenceOf ("**Key:**", false, false).upToFirstOccurrenceOf ("\n", false, false).trim(); }
double Answer::bpm() const { return text.fromFirstOccurrenceOf ("**BPM:**", false, false).upToFirstOccurrenceOf ("\n", false, false).trim().getDoubleValue(); }

juce::String problem (int status, const juce::String& detail)
{
    if (status == 401 || status == 403) return "Sk@H Pro's key wasn't accepted. Check it in Sk@H's settings (a new one is free at acemusic.ai/api-key)";
    if (status == 429) return "the online service is full right now. Try again in a few minutes, or turn Sk@H Pro off to make it on this computer";
    if (status == 413) return "that audio is too long to send. Cut it shorter and try again";
    if (status == 504 || status == 408) return "the online service took too long. Try a shorter one";
    if (status <= 0) return "I can't reach the online service. Check your wifi, or turn Sk@H Pro off to make it on this computer";
    return "the online service said no (" + juce::String (status) + (detail.isNotEmpty() ? ": " + detail.substring (0, 160) : juce::String()) + ")";
}

void Call::cancel()
{
    const std::lock_guard<std::mutex> l (lock);
    cancelled = true;
   #if ! (JUCE_LINUX || JUCE_BSD)
    if (web != nullptr) web->cancel();
   #endif
}

Answer Call::run (const Request& r, std::function<bool()> stop, std::function<void (const juce::String&, double)> say)
{
    Answer a;
    const auto s = Settings::load();
    const auto headers = "Authorization: Bearer " + s.key + "\r\nContent-Type: application/json\r\nAccept: text/event-stream, application/json";
    auto open = [&] (const juce::URL& url, bool post, int timeout) -> int {
        {
            const std::lock_guard<std::mutex> l (lock);
            if (cancelled) return 0;
            web = std::make_unique<juce::WebInputStream> (url, post);
            web->withExtraHeaders (headers).withConnectionTimeout (timeout).withNumRedirectsToFollow (post ? 0 : 3);
        }
        return web->connect (nullptr) ? web->getStatusCode() : 0;
    };
    struct Drop { Call& c; ~Drop() { const std::lock_guard<std::mutex> l (c.lock); c.web.reset(); } } drop { *this };
    auto stopped = [&] { return stop() || cancelled; };

    say ("Connecting to Sk@H Pro", 0.01);
    juce::String model;
    const auto listed = open (juce::URL (s.url + "/v1/models"), false, 20000);
    if (stopped()) return a;
    if (listed == 200) model = pickModel (juce::JSON::parse (web->readEntireStreamAsString()));
    else if (listed <= 0 || listed == 401 || listed == 403) { a.error = problem (listed, {}); return a; }

    say (r.task == "text2music" ? "Sending your idea" : "Sending your audio", 0.03);
    const juce::URL url = juce::URL (s.url + "/v1/chat/completions").withPOSTData (body (r, model));
    int status = 0;
    for (int again = 0;; ++again)
    {
        status = open (url, true, 180000);
        if (stopped()) return a;
        if (status != 429 || again == 3) break;
        say ("The online service is busy: waiting for a place", 0.04);
        for (int i = 0; i < 40 * (again + 1); ++i) { if (stopped()) return a; juce::Thread::sleep (200); }
    }
    if (status != 200)
    {
        Answer why;
        if (status > 0) read (web->readEntireStreamAsString(), why);
        a.error = problem (status, why.error);
        return a;
    }

    // the answer comes as events: the song's plan, a heartbeat while it is played, then the audio in one very long line
    const auto start = juce::Time::getMillisecondCounterHiRes();
    const auto expected = 18.0 + 0.25 * juce::jmax (30.0, r.seconds); // seconds, for the bar only
    juce::MemoryOutputStream line;
    juce::HeapBlock<char> buf (1 << 16);
    bool events = false;
    auto take = [&] {
        const auto text = line.toUTF8();
        line.reset();
        if (text.startsWith ("data:"))
        {
            events = true;
            const auto json = text.substring (5).trim();
            if (json != "[DONE]") read (json, a);
        }
        else if (text.trimStart().startsWithChar ('{')) read (text, a);
    };
    while (! web->isExhausted())
    {
        if (stopped()) return a;
        const auto n = web->read (buf, 1 << 16);
        if (n < 0 || (n == 0 && web->isError())) { if (a.audio.isEmpty()) a.error = "the connection was lost while the song was being made. Try again"; break; }
        int from = 0;
        for (int i = 0; i < n; ++i)
            if (buf[i] == '\n')
            {
                line.write (buf + from, (size_t) (i - from));
                from = i + 1;
                take();
            }
        if (from < n) line.write (buf + from, (size_t) (n - from));
        const auto t = (juce::Time::getMillisecondCounterHiRes() - start) / 1000.0;
        if (line.getDataSize() > 200000) say ("Bringing the audio over", 0.95);
        else say (a.text.isEmpty() ? "Writing the song online" : "Playing the song online", 0.05 + 0.88 * (1.0 - std::exp (-1.6 * t / expected)));
        if (line.getDataSize() > (size_t) 300 << 20) { a.error = "the answer was too big"; break; }
    }
    if (line.getDataSize() > 0) take();
    juce::ignoreUnused (events);
    if (a.error.isEmpty() && a.audio.getSize() < 1000) a.error = "the online service finished without any audio. Try again";
    else if (a.audio.getSize() >= 1000) a.error = {};
    return a;
}
} // namespace lynx::skah::pro
