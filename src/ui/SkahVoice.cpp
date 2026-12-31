#include "ui/SkahVoice.h"

#include "core/Offline.h"
#include "core/Sha256.h"
#include "engine/AudioEngine.h"
#include "platform/Paths.h"

#include "ScattahArt.h"

#include <juce_audio_formats/juce_audio_formats.h>
#include <atomic>
#include <cmath>
#include <mutex>
#include <optional>

namespace lynx::skah
{
namespace
{
// OpenAI's Whisper base.en in whisper.cpp's format (MIT), ggerganov/whisper.cpp at a pinned revision
constexpr const char* hearingFile = "ggml-base.en.bin";
constexpr std::int64_t hearingBytes = 147964211;
constexpr const char* hearingSha = "a03779c86df3323075f5e796cb2ce5029f00ec8869eee3fdfb897afe36c6d002";
constexpr const char* hearingUrl = "https://huggingface.co/ggerganov/whisper.cpp/resolve/5359861c739e955e79d9a303bcbc70fb988958b1/ggml-base.en.bin";

juce::File voiceFolder() { return platform::settingsFile ("models").getChildFile ("skah-voice"); }

juce::File helpers (const char* sub)
{
    const auto exe = juce::File::getSpecialLocation (juce::File::currentExecutableFile);
   #if JUCE_MAC
    return exe.getParentDirectory().getSiblingFile ("Helpers").getChildFile (sub);
   #else
    return exe.getParentDirectory().getChildFile (sub);
   #endif
}

juce::File whisperProgram()
{
    if (const auto env = juce::SystemStats::getEnvironmentVariable ("SCATTAH_VOICE_DIR", {}); env.isNotEmpty() && juce::File::isAbsolutePath (env))
        return juce::File (env).getChildFile ("whisper-cli");
    return helpers ("voice").getChildFile ("whisper-cli");
}

juce::File sayProgram()
{
    for (auto p : { "/usr/bin/say", "/usr/bin/espeak-ng", "/usr/bin/espeak" })
        if (juce::File (p).existsAsFile()) return juce::File (p);
    return {};
}

// what the person said, cleaned: Whisper's "[BLANK_AUDIO]" / "(music)", and the name as the app writes it
juce::String cleanHeard (juce::String t)
{
    juce::String out;
    int depth = 0;
    for (auto c : t)
    {
        if (c == '[' || c == '(') { ++depth; continue; }
        if (c == ']' || c == ')') { depth = juce::jmax (0, depth - 1); continue; }
        if (depth == 0) out << juce::String::charToString (c);
    }
    out = out.replace ("\n", " ").trim();
    for (auto name : { "Scattah", "Scatta", "Skatta", "Skattah", "Scada", "Scatter", "Scotter", "Skada" })
        out = out.replace (name, "Sk@H", true);
    out = out.replace ("Sk@H Studio", "Scattah Studio", true);
    while (out.contains ("  ")) out = out.replace ("  ", " ");
    return out.trim();
}
} // namespace

struct Voice::Impl
{
    std::function<void (juce::String)> heard, failed;
    std::vector<float> recorded;
    double rate = 48000.0;
    bool openedInput = false;
    bool heardVoice = false;
    int quietBlocks = 0;
    double startedMs = 0.0;
    float noiseFloor = 0.003f;
    std::atomic<bool> downloading { false };
    std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>> (true);

    // speaking: the voice rendered to a file, its loudness every 1/60 s, played by afplay
    std::unique_ptr<juce::ChildProcess> player;
    std::vector<float> envelope;
    std::vector<std::array<float, Voice::spectrumBands>> spectra; // (0.7.4: the speech's bands every 1/60 s)
    double speakStartMs = 0.0;
    juce::File speechFile;
    int speechToken = 0;

    // hands-free
    std::function<void (juce::String)> wakeHeard;
    std::vector<float> phrase;
    bool phraseVoice = false, wakeBusy = false;
    int phraseQuiet = 0;
    float wakeFloor = 0.003f;
};

namespace
{
// "hey scattah make a beat" -> "make a beat"; nullopt: not for Sk@H
std::optional<juce::String> wakeCommand (const juce::String& heard)
{
    auto t = heard.trim();
    const auto at = t.indexOfIgnoreCase ("Sk@H");
    if (at < 0) return std::nullopt;
    // the name near the start ("hey", "yo", "ok" before it, at most 3 words)
    juce::StringArray before;
    before.addTokens (t.substring (0, at), " ,.!?", "");
    before.removeEmptyStrings();
    if (before.size() > 3) return std::nullopt;
    auto rest = t.substring (at + 4).trimCharactersAtStart (" ,.!?:;-").trim();
    while (rest.endsWithChar ('.')) rest = rest.dropLastCharacters (1);
    return rest;
}
} // namespace

Voice::Voice (AudioEngine& e) : engine (e), impl (std::make_unique<Impl>()) {}

Voice::~Voice()
{
    *impl->alive = false;
    stopTimer();
    stopListening();
    stopSpeaking();
    stopWake();
}

bool Voice::hearingPresent() { return whisperProgram().existsAsFile(); }
bool Voice::hearingInstalled() { return voiceFolder().getChildFile (hearingFile).getSize() == hearingBytes; }
bool Voice::canSpeak() { return sayProgram() != juce::File(); }

juce::String Voice::hearingConsent()
{
    return "To hear you, Sk@H uses Whisper (by OpenAI, MIT license), run by whisper.cpp on this Mac. Its model isn't part of Scattah Studio: "
           "it's downloaded once (148 MB, from Hugging Face) into\n" + voiceFolder().getFullPathName()
           + "\n\nAfter that your voice never leaves your computer: no account, no internet. macOS will ask once to allow the microphone.";
}

void Voice::downloadHearing (std::function<void (bool, juce::String)> done)
{
    if (impl->downloading.exchange (true)) return;
    if (offline::enabled())
    {
        impl->downloading = false;
        if (done) done (false, "Scattah Studio is in offline mode");
        return;
    }
    auto alive = impl->alive;
    auto* self = impl.get();
    juce::Thread::launch ([alive, self, done] {
        juce::String error;
        const auto target = voiceFolder().getChildFile (hearingFile);
        target.getParentDirectory().createDirectory();
        const auto part = target.withFileExtension ("part");
        {
            juce::WebInputStream web (juce::URL (hearingUrl), false);
            web.withConnectionTimeout (20000).withNumRedirectsToFollow (8);
            if (! web.connect (nullptr) || web.getStatusCode() != 200) error = "the download failed";
            else
            {
                Sha256Stream hash;
                juce::FileOutputStream out (part);
                juce::HeapBlock<char> buf (1 << 16);
                std::int64_t got = 0;
                while (error.isEmpty() && ! web.isExhausted())
                {
                    const auto n = web.read (buf, 1 << 16);
                    if (n < 0 || (n == 0 && web.isError())) { error = "the connection was lost"; break; }
                    if (n == 0) continue;
                    out.write (buf, (std::size_t) n);
                    hash.update (reinterpret_cast<const std::uint8_t*> (buf.get()), (std::size_t) n);
                    if ((got += n) > hearingBytes) { error = "not the expected file"; break; }
                }
                out.flush();
                if (error.isEmpty() && (got != hearingBytes || hash.hex() != hearingSha)) error = "the file failed its checksum";
            }
        }
        if (error.isEmpty() && ! part.moveFileTo (target)) error = "can't write " + target.getFullPathName();
        if (error.isNotEmpty()) part.deleteFile();
        juce::MessageManager::callAsync ([alive, self, done, error] {
            if (*alive) self->downloading = false;
            if (done) done (error.isEmpty(), error);
        });
    });
}

bool Voice::openInput()
{
    if (! engine.hasAudioInput())
    {
        if (const auto result = engine.openAudioInput(); result.issue != AudioEngine::InputIssue::none) return false;
        impl->openedInput = true;
    }
    auto* device = engine.getDeviceManager().getCurrentAudioDevice();
    if (device == nullptr || device->getActiveInputChannels().countNumberOfSetBits() == 0) return false;
    impl->rate = device->getCurrentSampleRate();
    return true;
}

bool Voice::startListening (std::function<void (juce::String)> heard, std::function<void (juce::String)> failed)
{
    if (mode == Mode::listening || mode == Mode::transcribing) return false;
    stopSpeaking();
    auto fail = [&failed] (const juce::String& why) { if (failed) failed (why); return false; };
    if (! hearingPresent()) return fail ("Sk@H's hearing isn't in this build");
    if (! hearingInstalled()) return fail ("Sk@H's hearing isn't downloaded yet");
    if (! openInput())
    {
        if (! wakeOn && std::exchange (impl->openedInput, false)) engine.releaseAudioInputIfUnused();
        return fail ("No microphone: pick an input in Options > Audio settings (macOS may ask to allow the microphone).");
    }
    impl->recorded.clear();
    impl->heardVoice = false;
    impl->quietBlocks = 0;
    impl->noiseFloor = 0.003f;
    impl->startedMs = juce::Time::getMillisecondCounterHiRes();
    impl->heard = std::move (heard);
    impl->failed = std::move (failed);
    engine.getMeters().capture.setSource (AudioCapture::input);
    mode = Mode::listening;
    startTimerHz (60);
    return true;
}

void Voice::stopListening()
{
    if (mode != Mode::listening) return;
    finishListening();
}

void Voice::finishListening()
{
    if (! wakeOn)
    {
        engine.getMeters().capture.setSource (AudioCapture::off);
        if (std::exchange (impl->openedInput, false)) engine.releaseAudioInputIfUnused();
    }
    mode = Mode::transcribing;
    currentLevel = 0.0f;

    // 16 kHz mono for Whisper (a plain linear resample; speech has nothing up there anyway)
    const double ratio = impl->rate / 16000.0;
    std::vector<float> pcm;
    pcm.reserve ((std::size_t) ((double) impl->recorded.size() / ratio) + 1);
    for (double at = 0.0; at + 1.0 < (double) impl->recorded.size(); at += ratio)
    {
        const auto i = (std::size_t) at;
        const auto f = (float) (at - (double) i);
        pcm.push_back (impl->recorded[i] * (1.0f - f) + impl->recorded[i + 1] * f);
    }
    impl->recorded.clear();
    if (pcm.size() < 16000 / 3 || ! impl->heardVoice)
    {
        mode = Mode::idle;
        if (! wakeOn) stopTimer();
        if (impl->heard) impl->heard ({});
        return;
    }
    const auto wav = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("skah-heard", ".wav", false);
    {
        juce::AudioBuffer<float> buf (1, (int) pcm.size());
        buf.copyFrom (0, 0, pcm.data(), (int) pcm.size());
        juce::WavAudioFormat format;
        auto stream = std::make_unique<juce::FileOutputStream> (wav);
        std::unique_ptr<juce::AudioFormatWriter> w (stream->openedOk() ? format.createWriterFor (stream.get(), 16000.0, 1u, 16, {}, 0) : nullptr);
        if (w != nullptr)
        {
            stream.release();
            w->writeFromAudioSampleBuffer (buf, 0, buf.getNumSamples());
        }
    }
    auto alive = impl->alive;
    auto heard = impl->heard;
    auto failed = impl->failed;
    const int threads = juce::jlimit (1, 8, juce::SystemStats::getNumPhysicalCpus());
    juce::Thread::launch ([this, alive, heard, failed, wav, threads] {
        juce::ChildProcess p;
        // (the prompt teaches Whisper the words a producer says to Sk@H)
        juce::StringArray cmd { whisperProgram().getFullPathName(), "-m", voiceFolder().getChildFile (hearingFile).getFullPathName(), "-f", wav.getFullPathName(),
                                "-l", "en", "-nt", "-np", "-t", juce::String (threads),
                                "--prompt", "Scattah, make a trap beat at 140 BPM with 808s, hi-hats, drill, R&B, Afrobeats, lo-fi, the mixer, the piano roll, the playlist." };
        juce::String text, error;
        if (! p.start (cmd, juce::ChildProcess::wantStdOut)) error = "the hearing program didn't start";
        else
        {
            text = p.readAllProcessOutput();
            p.waitForProcessToFinish (60000);
            if (p.getExitCode() != 0 && text.trim().isEmpty()) error = "the hearing program stopped";
        }
        wav.deleteFile();
        text = cleanHeard (text);
        juce::MessageManager::callAsync ([this, alive, heard, failed, text, error] {
            if (! *alive) return;
            mode = Mode::idle;
            if (! wakeOn) stopTimer();
            if (error.isNotEmpty()) { if (failed) failed (error); }
            else if (heard) heard (text);
        });
    });
}

void Voice::startWake (std::function<void (juce::String)> heard)
{
    impl->wakeHeard = std::move (heard);
    if (wakeOn || ! hearingPresent() || ! hearingInstalled()) return;
    if (! openInput()) return;
    wakeOn = true;
    impl->phrase.clear();
    impl->phraseVoice = false;
    impl->phraseQuiet = 0;
    engine.getMeters().capture.setSource (AudioCapture::input);
    startTimerHz (60);
}

void Voice::stopWake()
{
    if (! wakeOn) return;
    wakeOn = false;
    if (mode == Mode::idle)
    {
        stopTimer();
        engine.getMeters().capture.setSource (AudioCapture::off);
        if (std::exchange (impl->openedInput, false)) engine.releaseAudioInputIfUnused();
    }
}

void Voice::wakeTick()
{
    std::vector<float> l, r;
    engine.getMeters().capture.setSource (AudioCapture::input); // (after a request or an answer: the ear opens again)
    engine.getMeters().capture.pull (l, r);
    if (l.empty() || impl->wakeBusy) return;
    double sum = 0.0;
    for (std::size_t i = 0; i < l.size(); ++i)
    {
        const float m = 0.5f * (l[i] + (i < r.size() ? r[i] : l[i]));
        if (impl->phraseVoice || impl->phrase.size() < (std::size_t) (impl->rate * 0.3)) impl->phrase.push_back (m);
        sum += (double) m * m;
    }
    // a quarter second of lead-in before the voice starts
    if (! impl->phraseVoice && impl->phrase.size() > (std::size_t) (impl->rate * 0.3))
        impl->phrase.erase (impl->phrase.begin(), impl->phrase.begin() + (long) (impl->phrase.size() - (std::size_t) (impl->rate * 0.3)));
    const auto rms = (float) std::sqrt (sum / (double) l.size());
    if (! impl->phraseVoice) impl->wakeFloor = 0.97f * impl->wakeFloor + 0.03f * rms;
    const bool voice = rms > juce::jmax (0.012f, impl->wakeFloor * 3.5f);
    if (voice) { impl->phraseVoice = true; impl->phraseQuiet = 0; }
    else if (impl->phraseVoice) ++impl->phraseQuiet;
    const auto seconds = (double) impl->phrase.size() / impl->rate;
    if (impl->phraseVoice && seconds > 9.0) { impl->phrase.clear(); impl->phraseVoice = false; return; } // (music, not a phrase)
    if (! impl->phraseVoice || impl->phraseQuiet < 45) return; // (0.75 s of quiet ends a phrase)
    auto pcm = std::move (impl->phrase);
    impl->phrase.clear();
    impl->phraseVoice = false;
    if (seconds < 0.5) return;
    // the phrase to Whisper, in the background
    const double ratio = impl->rate / 16000.0;
    std::vector<float> down;
    for (double at = 0.0; at + 1.0 < (double) pcm.size(); at += ratio) down.push_back (pcm[(std::size_t) at]);
    const auto wav = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("skah-wake", ".wav", false);
    {
        juce::AudioBuffer<float> buf (1, (int) down.size());
        buf.copyFrom (0, 0, down.data(), (int) down.size());
        juce::WavAudioFormat format;
        auto stream = std::make_unique<juce::FileOutputStream> (wav);
        std::unique_ptr<juce::AudioFormatWriter> w (stream->openedOk() ? format.createWriterFor (stream.get(), 16000.0, 1u, 16, {}, 0) : nullptr);
        if (w == nullptr) return;
        stream.release();
        w->writeFromAudioSampleBuffer (buf, 0, buf.getNumSamples());
    }
    impl->wakeBusy = true;
    auto alive = impl->alive;
    const int threads = juce::jlimit (1, 4, juce::SystemStats::getNumPhysicalCpus());
    juce::Thread::launch ([this, alive, wav, threads] {
        juce::ChildProcess p;
        juce::StringArray cmd { whisperProgram().getFullPathName(), "-m", voiceFolder().getChildFile (hearingFile).getFullPathName(), "-f", wav.getFullPathName(),
                                "-l", "en", "-nt", "-np", "-t", juce::String (threads), "--prompt", "Hey Scattah," };
        juce::String text;
        if (p.start (cmd, juce::ChildProcess::wantStdOut))
        {
            text = p.readAllProcessOutput();
            p.waitForProcessToFinish (30000);
        }
        wav.deleteFile();
        const auto command = wakeCommand (cleanHeard (text));
        juce::MessageManager::callAsync ([this, alive, command] {
            if (! *alive) return;
            impl->wakeBusy = false;
            if (command && wakeOn && mode == Mode::idle && impl->wakeHeard) impl->wakeHeard (*command);
        });
    });
}

juce::String Voice::forSpeech (const juce::String& text)
{
    juce::StringArray lines;
    lines.addLines (text);
    juce::StringArray kept;
    for (auto l : lines)
    {
        l = l.trim();
        if (l.isEmpty()) continue;
        if (l.startsWith ("Saved in ") || l.startsWith ("(") || l.containsChar ('/') && l.containsChar ('.')) continue; // (paths, asides)
        while (l.startsWithChar ('-') || l.startsWithChar ('*') || l.startsWithChar ('>') || l.startsWithChar ('#')) l = l.substring (1).trim();
        if (l.isNotEmpty() && juce::CharacterFunctions::isDigit (l[0]) && l.indexOfChar ('.') > 0 && l.indexOfChar ('.') < 3) l = l.fromFirstOccurrenceOf (".", false, false).trim();
        kept.add (l);
    }
    auto t = kept.joinIntoString (". ").replace ("..", ".");
    t = t.replace ("Sk@H", "Scattah").replace ("SK@H", "Scattah").replace ("sk@h", "Scattah").replace ("**", "").replace ("`", "")
         .replace ("BPM", "B P M").replace ("Cmd+Z", "Command Z").replace ("LUFS", "loudness units").replace ("dBTP", "dB true peak").replace ("R&B", "R and B")
         .replace ("&", " and ").replace ("\"", "");
    if (t.length() > 900) t = t.substring (0, t.substring (0, 900).lastIndexOfChar ('.') + 1); // (the start: the rest is on the screen)
    return t.trim();
}

namespace
{
// 0.7.4: the spectrum of one window of speech, in 16 bands spaced like hearing (80 Hz .. 8 kHz), by Goertzel filters
// at each band's centre and its two neighbours, each scaled to 0..1 on a dB range
std::array<float, Voice::spectrumBands> speechBands (const float* x, int n, double sampleRate)
{
    std::array<float, Voice::spectrumBands> out {};
    if (n < 64 || sampleRate <= 0.0) return out;
    for (int b = 0; b < Voice::spectrumBands; ++b)
    {
        const auto centre = 80.0 * std::pow (100.0, (b + 0.5) / Voice::spectrumBands);
        double power = 0.0;
        for (const auto f : { centre * 0.89, centre, centre * 1.12 })
        {
            if (f >= sampleRate * 0.45) continue;
            const auto w = 2.0 * juce::MathConstants<double>::pi * f / sampleRate, k = 2.0 * std::cos (w);
            double s1 = 0.0, s2 = 0.0;
            for (int i = 0; i < n; ++i)
            {
                const auto win = 0.5 - 0.5 * std::cos (2.0 * juce::MathConstants<double>::pi * i / (n - 1));
                const auto s0 = x[i] * win + k * s1 - s2;
                s2 = s1;
                s1 = s0;
            }
            power += s1 * s1 + s2 * s2 - k * s1 * s2;
        }
        // (a tilt up the bands, as voices are quieter in the highs, so every band moves)
        const auto db = 10.0 * std::log10 (power / (double) n + 1.0e-12) + 1.6 * b;
        out[(std::size_t) b] = (float) juce::jlimit (0.0, 1.0, (db + 38.0) / 46.0);
    }
    return out;
}
} // namespace

void Voice::speak (const juce::String& text)
{
    if (! enabled || ! canSpeak() || mode == Mode::listening || mode == Mode::transcribing) return;
    stopSpeaking();
    const auto words = forSpeech (text);
    if (words.isEmpty()) return;
    const int token = ++impl->speechToken;
    auto alive = impl->alive;
    juce::Thread::launch ([this, alive, words, token] {
        const auto tmp = juce::File::getSpecialLocation (juce::File::tempDirectory);
        const auto textFile = tmp.getNonexistentChildFile ("skah-say", ".txt", false);
        textFile.replaceWithText (words);
        const auto say = sayProgram();
       #if JUCE_MAC
        const auto audio = tmp.getNonexistentChildFile ("skah-say", ".aiff", false);
        juce::StringArray cmd { say.getFullPathName(), "-r", "190", "-f", textFile.getFullPathName(), "-o", audio.getFullPathName() };
       #else
        const auto audio = tmp.getNonexistentChildFile ("skah-say", ".wav", false);
        juce::StringArray cmd { say.getFullPathName(), "-s", "165", "-f", textFile.getFullPathName(), "-w", audio.getFullPathName() };
       #endif
        juce::ChildProcess p;
        if (p.start (cmd, 0)) p.waitForProcessToFinish (30000);
        textFile.deleteFile();
        // the loudness every 1/60 s, for the hologram
        std::vector<float> env;
        std::vector<std::array<float, Voice::spectrumBands>> spec;
        {
            juce::AudioFormatManager formats;
            formats.registerBasicFormats();
            std::unique_ptr<juce::AudioFormatReader> r (formats.createReaderFor (audio));
            if (r != nullptr && r->lengthInSamples > 0)
            {
                const auto n = (int) juce::jmin<juce::int64> (r->lengthInSamples, (juce::int64) (r->sampleRate * 120.0));
                juce::AudioBuffer<float> buf ((int) r->numChannels, n);
                r->read (&buf, 0, n, 0, true, true);
                const int hop = juce::jmax (1, (int) (r->sampleRate / 60.0));
                for (int at = 0; at < n; at += hop)
                {
                    env.push_back (juce::jlimit (0.0f, 1.0f, buf.getRMSLevel (0, at, juce::jmin (hop, n - at)) * 5.0f));
                    // its bands, from a window centred on this moment
                    const auto win = juce::jmin (1024, (int) (r->sampleRate * 0.03));
                    const auto from = juce::jlimit (0, juce::jmax (0, n - win), at + hop / 2 - win / 2);
                    spec.push_back (speechBands (buf.getReadPointer (0) + from, juce::jmin (win, n - from), r->sampleRate));
                }
            }
        }
        juce::MessageManager::callAsync ([this, alive, audio, env, spec, token] {
            if (! *alive || token != impl->speechToken || mode == Mode::listening || mode == Mode::transcribing)
            {
                audio.deleteFile();
                return;
            }
            impl->envelope = env;
            impl->spectra = spec;
            impl->speechFile = audio;
            impl->player = std::make_unique<juce::ChildProcess>();
           #if JUCE_MAC
            juce::StringArray play { "/usr/bin/afplay", audio.getFullPathName() };
           #else
            juce::StringArray play { "/usr/bin/aplay", "-q", audio.getFullPathName() };
           #endif
            if (! impl->player->start (play, 0)) { impl->player.reset(); audio.deleteFile(); return; }
            impl->speakStartMs = juce::Time::getMillisecondCounterHiRes();
            mode = Mode::speaking;
            startTimerHz (60);
        });
    });
}

void Voice::stopSpeaking()
{
    ++impl->speechToken;
    if (impl->player != nullptr)
    {
        if (impl->player->isRunning()) impl->player->kill();
        impl->player.reset();
    }
    if (impl->speechFile != juce::File()) impl->speechFile.deleteFile();
    impl->speechFile = juce::File();
    if (mode == Mode::speaking)
    {
        mode = Mode::idle;
        currentLevel = 0.0f;
        currentSpectrum.fill (0.0f);
        if (! wakeOn) stopTimer();
    }
}

void Voice::timerCallback()
{
    if (mode == Mode::speaking)
    {
        const auto i = (std::size_t) ((juce::Time::getMillisecondCounterHiRes() - impl->speakStartMs) / (1000.0 / 60.0));
        currentLevel = i < impl->envelope.size() ? impl->envelope[i] : 0.0f;
        if (i < impl->spectra.size()) currentSpectrum = impl->spectra[i];
        else currentSpectrum.fill (0.0f);
        if (impl->player == nullptr || ! impl->player->isRunning()) stopSpeaking();
        return;
    }
    if (mode == Mode::idle && wakeOn) { wakeTick(); return; }
    if (mode != Mode::listening) return;
    std::vector<float> l, r;
    engine.getMeters().capture.pull (l, r);
    if (! l.empty())
    {
        double sum = 0.0;
        for (std::size_t i = 0; i < l.size(); ++i)
        {
            const float m = 0.5f * (l[i] + (i < r.size() ? r[i] : l[i]));
            impl->recorded.push_back (m);
            sum += (double) m * m;
        }
        const auto rms = (float) std::sqrt (sum / (double) l.size());
        // speech: well over the room's noise; then 1.2 s of quiet ends it
        if (! impl->heardVoice) impl->noiseFloor = 0.95f * impl->noiseFloor + 0.05f * rms;
        const bool voice = rms > juce::jmax (0.01f, impl->noiseFloor * 3.0f);
        if (voice) { impl->heardVoice = true; impl->quietBlocks = 0; }
        else if (impl->heardVoice) ++impl->quietBlocks;
        currentLevel = juce::jlimit (0.0f, 1.0f, rms * 8.0f);
        // (0.7.4: what the mic hears, as bands, for the disc's analyzer)
        const auto win = (int) juce::jmin<std::size_t> (impl->recorded.size(), 1024);
        if (win >= 256)
        {
            auto bands = speechBands (impl->recorded.data() + impl->recorded.size() - (std::size_t) win, win, impl->rate);
            for (auto& v : bands) v = juce::jlimit (0.0f, 1.0f, v * 1.15f - 0.1f);
            currentSpectrum = bands;
        }
    }
    const auto elapsed = juce::Time::getMillisecondCounterHiRes() - impl->startedMs;
    if ((impl->heardVoice && impl->quietBlocks > 72) || elapsed > 20000.0 || (! impl->heardVoice && elapsed > 8000.0))
        finishListening();
}

// ---- the disc and its hologram -------------------------------------------------------------------------------------

SkahOrb::SkahOrb()
{
    // (0.7.4: the full-size disc, for the big hologram)
    disc = juce::ImageCache::getFromMemory (scattahart::scattahdischd_png, scattahart::scattahdischd_pngSize);
    if (! disc.isValid())
        disc = juce::ImageCache::getFromMemory (scattahart::scattahdisc_png, scattahart::scattahdisc_pngSize);
    setTitle ("Sk@H: click to talk");
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
    startTimerHz (60);
}

void SkahOrb::mouseUp (const juce::MouseEvent& e)
{
    if (contains (e.getPosition()) && onClick) onClick();
}

void SkahOrb::timerCallback()
{
    const int state = stateSource ? stateSource() : 0;
    const float level = levelSource ? juce::jlimit (0.0f, 1.0f, levelSource()) : 0.0f;
    // (0.7.4: a slow, steady turn, like a record: about a third of the old speed)
    const float spin = state == 1 ? 0.01f : state == 3 ? 0.008f + 0.006f * level : state == 2 ? 0.005f : 0.002f;
    angle = std::fmod (angle + spin, juce::MathConstants<float>::twoPi);
    phase += 0.05f + level * 0.25f;
    const float targetGlow = state == 0 ? 0.25f : 0.55f + 0.45f * level;
    glow += (targetGlow - glow) * 0.15f;
    // 0.7.4: rings of light rippling out of the disc while it speaks (faster, louder words), and a breath at rest
    voiceLevel += ((state == 3 || state == 2 ? level : 0.0f) - voiceLevel) * 0.3f;
    ripple = std::fmod (ripple + (state == 3 ? 0.012f + 0.03f * level : state == 2 ? 0.01f : 0.004f), 1.0f);
    // the hologram's bars: each one follows the level with its own wobble
    for (std::size_t i = 0; i < bars.size(); ++i)
    {
        const float wobble = 0.5f + 0.5f * std::sin (phase * (1.3f + 0.07f * (float) i) + (float) i * 0.9f);
        const float target = (state >= 2 ? level : state == 1 ? 0.18f : 0.06f) * (0.35f + 0.65f * wobble);
        bars[i] += (target - bars[i]) * 0.35f;
    }
    // the analyzer's bands: up fast, down smoothly, from the real spectrum
    if (spectrumSource)
    {
        const auto& spec = spectrumSource();
        for (std::size_t i = 0; i < shown.size(); ++i)
        {
            const auto target = i < spec.size() ? spec[i] : 0.0f;
            shown[i] += (target - shown[i]) * (target > shown[i] ? 0.6f : 0.18f);
        }
    }
    else
        shown.fill (0.0f);
    repaint();
}

void SkahOrb::paint (juce::Graphics& g)
{
    // 0.7.4: the Scattah disc is Sk@H. It spins; its black centre is where it lives: that circle glows in the disc's own
    // rainbow and holds a ring of fine lines, a circular analyzer of Sk@H's real voice (its spectrum, measured from the
    // speech being played, or the mic while listening), coloured round the ring like the disc's light.
    const auto b = getLocalBounds().toFloat();
    const auto c = b.getCentre();
    const float radius = juce::jmin (b.getWidth(), b.getHeight()) * 0.5f;
    const bool big = radius > 70.0f;
    const float discR = radius * 0.9f;
    const int state = stateSource ? stateSource() : 0;

    // the disc, spinning
    if (disc.isValid())
    {
        juce::Graphics::ScopedSaveState s (g);
        g.addTransform (juce::AffineTransform::rotation (angle, c.x, c.y));
        g.setOpacity (1.0f); // (the logo at full strength, not at the last colour's alpha)
        g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
        g.drawImage (disc, juce::Rectangle<float> (discR * 2.0f, discR * 2.0f).withCentre (c), juce::RectanglePlacement::centred);
    }

    // the centre: a black circle
    const float holeR = discR * 0.40f;
    const auto hole = juce::Rectangle<float> (holeR * 2.0f, holeR * 2.0f).withCentre (c);
    auto rainbow = [this] (float u, float alpha) { // round the ring, turning with the disc
        auto h = std::fmod (u + angle / juce::MathConstants<float>::twoPi + 1.0f, 1.0f);
        return juce::Colour::fromHSV (h, 0.85f, 1.0f, alpha);
    };
    // its glow: rainbow light round its rim, swelling with the voice
    {
        const auto strength = (state == 0 ? 0.35f : state == 1 ? 0.55f : 0.6f) + 0.6f * voiceLevel;
        const int segs = 72;
        for (int layer = 3; layer >= 1; --layer)
        {
            const auto w = (float) layer * (big ? 4.5f : 1.4f) * (0.7f + 0.9f * voiceLevel);
            for (int k = 0; k < segs; ++k)
            {
                const auto a0 = (float) k / (float) segs * juce::MathConstants<float>::twoPi;
                const auto a1 = (float) (k + 1) / (float) segs * juce::MathConstants<float>::twoPi + 0.01f;
                juce::Path arc;
                arc.addCentredArc (c.x, c.y, holeR + w * 0.5f, holeR + w * 0.5f, 0.0f, a0, a1, true);
                g.setColour (rainbow ((float) k / (float) segs, strength * 0.22f * (float) (4 - layer)));
                g.strokePath (arc, juce::PathStrokeType (w));
            }
        }
    }
    {
        juce::Graphics::ScopedSaveState s (g);
        g.setColour (juce::Colour (0xff020204));
        g.fillEllipse (hole);
        juce::Path window;
        window.addEllipse (hole.reduced (1.0f));
        g.reduceClipRegion (window);
        // the ring of lines: 96 of them round a circle, each as long as its part of the voice's spectrum (low notes
        // to high and back, three times round); quiet, a fine resting ring
        const int lines = big ? 96 : 48;
        const auto inner = holeR * 0.60f, room = holeR * 0.36f;
        for (int k = 0; k < lines; ++k)
        {
            const auto u = (float) k / (float) lines;
            // the bands go round the ring three times over (low to high, then back), so the whole circle moves
            const auto turn = std::fmod (u * 3.0f, 1.0f);
            const auto mirror = turn < 0.5f ? turn * 2.0f : (1.0f - turn) * 2.0f;
            const auto pos = mirror * (float) (shown.size() - 1);
            const auto i0 = (std::size_t) pos;
            const auto i1 = std::min (shown.size() - 1, i0 + 1);
            const auto f = pos - (float) i0;
            const auto v = shown[i0] * (1.0f - f) + shown[i1] * f;
            const auto breathe = state == 0 ? 0.04f + 0.02f * std::sin (phase * 0.6f + u * 12.0f) : 0.05f;
            const auto len = room * juce::jlimit (breathe, 1.0f, v);
            const auto a = u * juce::MathConstants<float>::twoPi - juce::MathConstants<float>::halfPi;
            const juce::Point<float> dir (std::cos (a), std::sin (a));
            g.setColour (rainbow (u, 0.55f + 0.45f * v));
            g.drawLine ({ c + dir * inner, c + dir * (inner + len) }, big ? 1.8f : 1.0f);
        }
        // 1.4.2: Scattah's mango in the middle, upright while the disc turns
        if (const auto mango = juce::ImageCache::getFromMemory (scattahart::scattahcenter_png, scattahart::scattahcenter_pngSize); mango.isValid())
        {
            const auto m = holeR * (0.57f + 0.03f * voiceLevel);
            g.setOpacity (1.0f);
            g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
            g.drawImage (mango, juce::Rectangle<float> (m * 2.0f, m * 2.0f).withCentre (c));
        }
        // a faint inner circle the lines rise from
        g.setColour (juce::Colours::white.withAlpha (0.12f + 0.25f * voiceLevel));
        g.drawEllipse (juce::Rectangle<float> (inner * 2.0f, inner * 2.0f).withCentre (c), 1.0f);
    }
    // the rim of the black circle, lit
    g.setColour (juce::Colours::white.withAlpha (0.2f + 0.35f * voiceLevel));
    g.drawEllipse (hole, 1.0f);
}
} // namespace lynx::skah
