#include "ui/SkahGen.h"
#include "ui/SkahHooks.h"
#include "ui/StemExtract.h"

#include "core/KeyFollow.h"
#include "core/Offline.h"
#include "core/ProjectKey.h"
#include "core/Sha256.h"
#include "core/TempoDetect.h"
#include "engine/AudioEngine.h"
#include "engine/SampleLibrary.h"
#include "platform/Paths.h"

#include <atomic>
#include <mutex>

namespace lynx::skah
{
namespace
{
std::optional<tempodetect::Result> tempoOf (const SampleData& data)
{
    if (data.frames() < 2 || data.sampleRate <= 0.0) return std::nullopt;
    const auto r = tempodetect::detect (data.leftData(), data.isStereo() ? data.rightData() : nullptr, data.frames(), data.sampleRate);
    if (r.bpm <= 0.0 || r.confidence < 0.3) return std::nullopt;
    return r;
}

juce::File musicFolder()
{
    return juce::File::getSpecialLocation (juce::File::userMusicDirectory).getChildFile ("Scattah Studio").getChildFile ("Sk@H");
}

bool installed (const acegen::ModelFile& m) { return MusicGen::modelFolder().getChildFile (m.file).getSize() == m.bytes; }

juce::String safeName (const juce::String& s)
{
    auto t = juce::File::createLegalFileName (s).replaceCharacters ("/\\:", "---").trim();
    return t.isEmpty() ? juce::String ("Sk@H") : t.substring (0, 60);
}
} // namespace

// ---- placing audio on the Playlist ----------------------------------------------------------------------------------

int lastAudioClip (const AudioEngine& engine)
{
    const auto& song = engine.getSong();
    for (int i = (int) song.playlist.size() - 1; i >= 0; --i)
    {
        const auto& c = song.playlist[(std::size_t) i];
        if (c.kind == ClipKind::audio && c.channel >= 0 && c.channel < (int) song.channels.size()
            && ! song.channels[(std::size_t) c.channel].samplePath.empty())
            return i;
    }
    return -1;
}

int placeSampleOnPlaylist (AudioEngine& engine, const juce::File& file, bool followTempo, double* bpmOut)
{
    if (bpmOut != nullptr) *bpmOut = 0.0;
    if (! SampleLibrary::isSampleFile (file)) return -1;
    const auto data = engine.getSampleLibrary().load (file.getFullPathName());
    if (data == nullptr || data->frames() < 2 || data->sampleRate <= 0.0) return -1;
    const bool emptyPlaylist = lastAudioClip (engine) < 0;
    if (const auto tempo = tempoOf (*data))
    {
        const auto bpm = std::round (tempo->bpm * 10.0) / 10.0;
        if (bpmOut != nullptr) *bpmOut = bpm;
        if (followTempo && emptyPlaylist)
            engine.editSong ([bpm] (Song& s) { s.bpm = bpm; });
    }
    engine.stop();
    const auto seconds = (double) data->frames() / data->sampleRate;
    const auto bpm = engine.getSong().bpm;
    const auto length = juce::jmax<std::int64_t> (ppq / 4, (std::int64_t) (seconds * bpm / 60.0 * ppq));
    const auto path = file.getFullPathName().toStdString();
    const auto name = file.getFileNameWithoutExtension().toStdString();
    // its key, from the name or the audio (so "follow the project key" and Sk@H's beat-making know it)
    std::optional<keyfollow::LoopKey> key = keyfollow::keyInName (name);
    int keySource = key ? 1 : 0;
    if (! key)
        if (const auto d = keyfollow::detectKey (*data); d.key)
            key = d.key, keySource = 2;
    engine.editSong ([path, name, length, key, keySource] (Song& s) {
        int track = 0;
        for (const auto& c : s.playlist) track = juce::jmax (track, c.track + 1);
        ChannelDef c;
        c.name = name;
        c.instrument = InstrumentKind::audioClip;
        c.sampler.declickMode = audioClipDeclickMode;
        c.samplePath = path;
        c.mixerTrack = s.claimFreeInsert();
        s.channels.push_back (c);
        Clip clip;
        clip.kind = ClipKind::audio;
        clip.channel = (int) s.channels.size() - 1;
        clip.track = track;
        clip.start = 0;
        clip.length = length;
        s.playlist.push_back (clip);
        s.mode = PlayMode::song;
        if (key) keyfollow::setLoopKey (s, (int) s.channels.size() - 1, key, keySource);
    });
    return (int) engine.getSong().playlist.size() - 1;
}

// ---- where the engine lives -----------------------------------------------------------------------------------------

juce::File MusicGen::programFolder()
{
    const auto env = juce::SystemStats::getEnvironmentVariable ("SCATTAH_ACE_DIR", {});
    if (env.isNotEmpty() && juce::File::isAbsolutePath (env)) return juce::File (env);
    const auto exe = juce::File::getSpecialLocation (juce::File::currentExecutableFile);
   #if JUCE_MAC
    // Scattah Studio.app/Contents/MacOS/Scattah Studio -> Contents/Helpers/ace (Apple's place for helper programs)
    return exe.getParentDirectory().getSiblingFile ("Helpers").getChildFile ("ace");
   #else
    return exe.getParentDirectory().getChildFile ("ace");
   #endif
}

static juce::File program (const char* name)
{
   #if JUCE_WINDOWS
    return MusicGen::programFolder().getChildFile (juce::String (name) + ".exe");
   #else
    return MusicGen::programFolder().getChildFile (name);
   #endif
}

bool MusicGen::programsPresent() { return program ("ace-lm").existsAsFile() && program ("ace-synth").existsAsFile(); }

juce::File MusicGen::modelFolder()
{
    if (platform::profileOverride() != juce::File()) return platform::settingsFile ("models").getChildFile ("ace-step");
   #if JUCE_WINDOWS
    return juce::File::getSpecialLocation (juce::File::windowsLocalAppData).getChildFile ("Scattah Studio").getChildFile ("models").getChildFile ("ace-step");
   #elif JUCE_MAC
    return platform::settingsFile ("models").getChildFile ("ace-step");
   #else
    const auto xdg = juce::SystemStats::getEnvironmentVariable ("XDG_DATA_HOME", {});
    const auto data = xdg.startsWithChar ('/') ? juce::File (xdg) : juce::File::getSpecialLocation (juce::File::userHomeDirectory).getChildFile (".local/share");
    return data.getChildFile ("Scattah Studio").getChildFile ("models").getChildFile ("ace-step");
   #endif
}

acegen::Quality MusicGen::quality()
{
    const auto saved = modelFolder().getChildFile ("quality.txt").loadFileAsString().trim().toStdString();
    if (const auto q = acegen::qualityFromId (saved)) return *q;
    return acegen::defaultQuality (juce::SystemStats::getMemorySizeInMegabytes());
}

void MusicGen::setQuality (acegen::Quality q)
{
    modelFolder().createDirectory();
    modelFolder().getChildFile ("quality.txt").replaceWithText (acegen::qualityId (q));
}

juce::String MusicGen::qualityText (acegen::Quality q)
{
    const auto gb = juce::String ((double) acegen::totalBytes (q) / 1.0e9, 1) + " GB";
    switch (q)
    {
        case acegen::Quality::fast: return "Fast: quickest, simplest songs (" + gb + ")";
        case acegen::Quality::best: return "Best: the XL model, the richest sound; slowest, needs 16 GB of memory (" + gb + ")";
        case acegen::Quality::high: break;
    }
    return "High: the engine's recommended models, much better vocals and lyrics (" + gb + ")";
}

bool MusicGen::modelsInstalled()
{
    for (const auto& m : acegen::models (quality()))
        if (! installed (m)) return false;
    return true;
}

juce::String MusicGen::about()
{
    if (! programsPresent()) return "Sk@H's music engine isn't in this build of Scattah Studio (the ace programs are missing from " + programFolder().getFullPathName() + ").";
    if (modelsInstalled()) return "Sk@H's music engine is ready (ACE-Step 1.5 on this computer, " + juce::String (acegen::qualityName (quality())) + " quality).";
    std::int64_t missing = 0;
    for (const auto& m : acegen::models (quality()))
        if (! installed (m)) missing += m.bytes;
    return "Sk@H's music engine needs its AI model the first time: " + juce::String ((double) missing / 1.0e9, 1) + " GB, downloaded once, then it works offline.";
}

// ---- one job ---------------------------------------------------------------------------------------------------------

struct MusicGen::Impl : std::enable_shared_from_this<MusicGen::Impl>, private juce::Timer
{
    AudioEngine& engine;
    Callbacks cb;

    struct Job final : juce::Thread
    {
        Job() : juce::Thread ("Sk@H music engine") {}
        // what to make
        bool isRemix = false;
        bool isSampleSong = false;   // 0.6: a whole song around a sample (complete)
        bool stems = false;          // then split into stems
        acegen::SampleSongRequest sampleReq;
        acegen::SongRequest songReq;
        acegen::RemixRequest remixReq;
        juce::File source;    // remix: the file
        bool deleteSource = false; // (a WAV made from another format, removed when the job ends)
        ~Job() override { if (deleteSource) source.deleteFile(); }
        double seconds = 60.0;
        acegen::Quality quality = acegen::Quality::high;
        // what came out
        juce::File output, lmJson;
        juce::String error;
        std::atomic<double> progress { 0.0 };
        std::atomic<bool> ok { false };
        std::mutex lock;
        juce::String phase = "Starting the engine";
        std::unique_ptr<juce::ChildProcess> child;
        std::unique_ptr<juce::WebInputStream> web;

        void setPhase (const juce::String& p, double f)
        {
            const std::lock_guard<std::mutex> l (lock);
            phase = p;
            progress = f;
        }

        void stopNow()
        {
            signalThreadShouldExit();
            const std::lock_guard<std::mutex> l (lock);
            if (child != nullptr) child->kill();
           #if ! (JUCE_LINUX || JUCE_BSD)
            if (web != nullptr) web->cancel();
           #endif
        }

        void run() override
        {
            const auto work = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("scattah-skah-" + juce::String::toHexString (juce::Random::getSystemRandom().nextInt64()));
            work.createDirectory();
            struct Cleanup { juce::File f; ~Cleanup() { f.deleteRecursively(); } } cleanup { work };

            // 1. the model, once
            const auto list = isSampleSong ? acegen::sampleSongModels (quality) : acegen::models (quality);
            std::int64_t needed = 0, got = 0;
            for (const auto& m : list)
                if (! installed (m)) needed += m.bytes;
            for (const auto& m : list)
            {
                if (installed (m)) continue;
                if (! download (m, got, needed)) return;
                got += m.bytes;
            }
            if (threadShouldExit()) return;

            // 2. the programs
            const auto request = work.getChildFile ("request.json");
            juce::String synthRequest;
            if (isSampleSong)
            {
                // the songwriter plans the song (lyrics, structure, codes), then the base DiT completes the sample into it
                request.replaceWithText (acegen::sampleSongJson (sampleReq));
                acegen::Progress p (true, seconds);
                if (! runProgram ("ace-lm", { "--request", request.getFullPathName() }, p)) return;
                lmJson = juce::File (acegen::lmOutput (request.getFullPathName().toStdString()));
                if (! lmJson.existsAsFile())
                {
                    error = "the songwriter finished without writing the song's plan";
                    return;
                }
                synthRequest = lmJson.getFullPathName();
                acegen::Progress q (true, seconds);
                q.line ("[LM-Phase2] Step 1, 1 active, 100000 total codes");
                if (! runProgram ("ace-synth", { "--request", synthRequest, "--src-audio", source.getFullPathName() }, q)) return;
            }
            else if (! isRemix)
            {
                request.replaceWithText (acegen::songJson (songReq));
                acegen::Progress p (true, seconds);
                if (! runProgram ("ace-lm", { "--request", request.getFullPathName() }, p)) return;
                lmJson = juce::File (acegen::lmOutput (request.getFullPathName().toStdString()));
                if (! lmJson.existsAsFile())
                {
                    error = "the songwriter finished without writing the song's plan";
                    return;
                }
                synthRequest = lmJson.getFullPathName();
                acegen::Progress q (true, seconds);
                q.line ("[LM-Phase2] Step 1, 1 active, 100000 total codes"); // (the synth's bar starts where the LM's ended)
                if (! runProgram ("ace-synth", { "--request", synthRequest }, q)) return;
            }
            else
            {
                request.replaceWithText (acegen::remixJson (remixReq));
                synthRequest = request.getFullPathName();
                acegen::Progress p (false, seconds);
                juce::StringArray args { "--request", synthRequest, "--src-audio", source.getFullPathName() };
                if (remixReq.close) args.addArray ({ "--ref-audio", source.getFullPathName() });
                if (! runProgram ("ace-synth", args, p)) return;
            }
            const auto made = juce::File (acegen::synthOutput (synthRequest.toStdString()));
            if (! made.existsAsFile() || made.getSize() < 1000)
            {
                error = "the engine finished without writing the audio";
                return;
            }
            // 3. kept in Music/Scattah Studio/Sk@H (the project refers to it like any sample)
            const auto folder = musicFolder();
            folder.createDirectory();
            const auto name = safeName (juce::String (acegen::clipName (isSampleSong ? sampleReq.caption : isRemix ? remixReq.caption : songReq.caption, 40)))
                              + (isSampleSong ? " (Sk@H sample song)" : isRemix ? " (Sk@H remix)" : " (Sk@H)") + " " + juce::Time::getCurrentTime().formatted ("%Y-%m-%d %H%M%S");
            output = folder.getNonexistentChildFile (name, ".wav", false);
            if (! made.copyFileTo (output))
            {
                error = "can't write " + output.getFullPathName();
                return;
            }
            if (lmJson.existsAsFile())
            {
                // the song's plan (lyrics, tempo, key) beside the audio: the work folder goes when this job ends
                const auto saved = output.withFileExtension (".json");
                lmJson.copyFileTo (saved);
                lmJson = saved;
            }
            setPhase ("Done", 1.0);
            ok = true;
        }

        bool runProgram (const char* name, juce::StringArray args, acegen::Progress& p)
        {
            juce::StringArray cmd;
           #if ! JUCE_WINDOWS
            if (juce::File ("/usr/bin/nice").existsAsFile()) cmd.addArray ({ "/usr/bin/nice", "-n", "10" }); // (playback keeps the CPU first)
           #endif
            cmd.add (program (name).getFullPathName());
            cmd.addArray ({ "--models", MusicGen::modelFolder().getFullPathName() });
            cmd.addArray (args);
           #if JUCE_MAC && (defined (__x86_64__) || defined (_M_X64))
            cmd.addArray ({ "--device", "CPU" }); // (Intel Macs: GGML's Metal backend is for Apple silicon)
           #endif
            {
                const std::lock_guard<std::mutex> l (lock);
                child = std::make_unique<juce::ChildProcess>();
                if (! child->start (cmd, juce::ChildProcess::wantStdOut | juce::ChildProcess::wantStdErr))
                {
                    error = juce::String ("couldn't start ") + name;
                    child.reset();
                    return false;
                }
            }
            juce::String pending;
            juce::StringArray tail;
            char buffer[4096];
            for (;;)
            {
                if (threadShouldExit()) return false;
                const auto n = child->readProcessOutput (buffer, sizeof (buffer));
                if (n > 0)
                {
                    pending += juce::String::fromUTF8 (buffer, n);
                    for (;;)
                    {
                        auto at = pending.indexOfAnyOf ("\r\n");
                        if (at < 0) break;
                        const auto line = pending.substring (0, at).trim();
                        pending = pending.substring (at + 1);
                        if (line.isEmpty()) continue;
                        tail.add (line);
                        if (tail.size() > 6) tail.remove (0);
                        if (p.line (line.toStdString()))
                            setPhase (juce::String (p.phase()), p.fraction());
                    }
                }
                else if (! child->isRunning())
                    break;
                else
                    juce::Thread::sleep (40);
            }
            const auto code = child->getExitCode();
            {
                const std::lock_guard<std::mutex> l (lock);
                child.reset();
            }
            if (threadShouldExit()) return false;
            if (code != 0 || p.failed())
            {
                error = p.failed() ? juce::String (p.failure()) : (juce::String (name) + " stopped (code " + juce::String ((int) code) + "): " + tail.joinIntoString (" / "));
                return false;
            }
            return true;
        }

        bool download (const acegen::ModelFile& m, std::int64_t doneBefore, std::int64_t total)
        {
            if (offline::enabled())
            {
                error = "Scattah Studio is in offline mode, so the model isn't downloaded";
                return false;
            }
            const auto target = MusicGen::modelFolder().getChildFile (m.file);
            target.getParentDirectory().createDirectory();
            const auto part = target.withFileExtension ("part");
            part.deleteFile();
            setPhase ("Downloading the music model (" + juce::String ((double) total / 1.0e9, 1) + " GB, once)", (double) doneBefore / (double) total * 0.999);
            {
                const std::lock_guard<std::mutex> l (lock);
                web = std::make_unique<juce::WebInputStream> (juce::URL (juce::String (acegen::modelUrl (m))), false);
                web->withConnectionTimeout (20000).withNumRedirectsToFollow (8);
            }
            struct Drop { Job& j; ~Drop() { const std::lock_guard<std::mutex> l (j.lock); j.web.reset(); } } drop { *this };
            if (threadShouldExit()) return false;
            if (! web->connect (nullptr) || web->getStatusCode() != 200)
            {
                if (! threadShouldExit()) error = web->getStatusCode() > 0 ? "the download failed (HTTP " + juce::String (web->getStatusCode()) + ")" : juce::String ("no internet connection for the download");
                return false;
            }
            Sha256Stream hash;
            {
                juce::FileOutputStream out (part);
                if (! out.openedOk())
                {
                    error = "can't write " + part.getFullPathName();
                    return false;
                }
                juce::HeapBlock<char> buf (1 << 16);
                std::int64_t got = 0;
                while (! web->isExhausted())
                {
                    if (threadShouldExit()) { out.flush(); part.deleteFile(); return false; }
                    const auto n = web->read (buf, 1 << 16);
                    if (n < 0 || (n == 0 && web->isError())) { error = "the connection was lost during the download"; return false; }
                    if (n == 0) continue;
                    if (! out.write (buf, (std::size_t) n)) { error = "can't write " + part.getFullPathName() + " (is the disk full?)"; return false; }
                    hash.update (reinterpret_cast<const std::uint8_t*> (buf.get()), (std::size_t) n);
                    got += n;
                    if (got > m.bytes) { error = "the downloaded model is not the expected file"; return false; }
                    progress = juce::jmin (0.999, (double) (doneBefore + got) / (double) total);
                }
                out.flush();
                if (! out.getStatus().wasOk()) { error = "can't write " + part.getFullPathName(); return false; }
            }
            if (part.getSize() != m.bytes || hash.hex() != m.sha256)
            {
                part.deleteFile();
                error = "the downloaded model failed its checksum, so it was not used";
                return false;
            }
            if (! part.moveFileTo (target))
            {
                error = "can't write " + target.getFullPathName();
                return false;
            }
            return true;
        }
    };

    std::unique_ptr<Job> job;
    int sourceClip = -1;   // remix: the clip it replaces
    juce::String lastPhase;
    int lastPercent = -1;

    Impl (AudioEngine& e, Callbacks c) : engine (e), cb (std::move (c)) {}
    ~Impl() override
    {
        stopTimer();
        if (job != nullptr)
        {
            job->stopNow();
            job->stopThread (8000);
        }
    }

    void say (const juce::String& t) { if (cb.say) cb.say (t); }

    bool preflight()
    {
        if (job != nullptr)
        {
            say ("I'm already making one. Say \"cancel\" to stop it.");
            return false;
        }
        if (! programsPresent())
        {
            say ("Sk@H's music engine isn't part of this build of Scattah Studio yet (the ace programs aren't in " + programFolder().getFullPathName()
                 + "). Download the latest Scattah Studio from the website and try again.");
            return false;
        }
        if (! modelsInstalled() && offline::enabled())
        {
            say ("Scattah Studio is in offline mode, so I can't download the music models it needs once. Start it without offline mode and ask again.");
            return false;
        }
        return true;
    }

    // the model's download needs a yes, once
    void withConsent (std::function<void()> go, bool sampleSong = false)
    {
        const auto q = quality();
        const auto list = sampleSong ? acegen::sampleSongModels (q) : acegen::models (q);
        std::int64_t missing = 0;
        for (const auto& m : list)
            if (! installed (m)) missing += m.bytes;
        if (missing == 0)
        {
            go();
            return;
        }
        const auto text = "Sk@H's music engine is ACE-Step 1.5 (MIT license, by ACE Studio and StepFun), at " + juce::String (acegen::qualityName (q))
                          + " quality. Its models aren't part of Scattah Studio: they are downloaded once (" + juce::String ((double) missing / 1.0e9, 1)
                          + " GB, from Hugging Face) and kept in\n" + modelFolder().getFullPathName()
                          + "\n\nAfter that everything runs on this computer, with no internet and no account. On an Intel Mac a one-minute song takes "
                          + (q == acegen::Quality::fast ? "a few minutes" : q == acegen::Quality::high ? "around 5 to 15 minutes" : "15 minutes or more")
                          + "; you can keep working while it cooks. (Change the quality in Sk@H's Settings, or say \"fast quality\" / \"best quality\".)";
        std::weak_ptr<Impl> weak = shared_from_this();
        juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::QuestionIcon, "Sk@H music engine", text, "Download", "Not now", nullptr,
                                            juce::ModalCallbackFunction::create ([weak, go] (int result) {
                                                auto self = weak.lock();
                                                if (self == nullptr) return;
                                                if (result == 1) go();
                                                else
                                                {
                                                    self->say ("OK, no download. Ask again whenever you want me to make songs and remixes.");
                                                    if (self->cb.done) self->cb.done (false);
                                                }
                                            }));
    }

    void start (std::unique_ptr<Job> j)
    {
        job = std::move (j);
        lastPhase = {};
        lastPercent = -1;
        job->startThread (juce::Thread::Priority::low);
        startTimer (250);
    }

    void song (acegen::SongRequest r)
    {
        if (! preflight()) { if (cb.done) cb.done (false); return; }
        const auto bpm = engine.getSong().bpm;
        r.bpm = bpm;
        if (r.seconds <= 0.0) r.seconds = 60.0;
        r.seconds = acegen::wholeBars (r.seconds, bpm, juce::jmax (1, engine.getSong().beatsPerBar));
        if (r.key.empty())
            if (const auto k = projectkey::get (engine.getSong()))
                r.key = acegen::keyText (k->root, projectkey::isMinor (*k));
        withConsent ([this, r] {
            auto j = std::make_unique<Job>();
            j->quality = quality();
            j->songReq = r;
            j->songReq.quality = j->quality;
            j->seconds = r.seconds;
            sourceClip = -1;
            start (std::move (j));
        });
    }

    void remixClip (int clipIndex, acegen::RemixRequest r)
    {
        if (! preflight()) { if (cb.done) cb.done (false); return; }
        if (clipIndex < 0) clipIndex = lastAudioClip (engine);
        const auto& s = engine.getSong();
        if (clipIndex < 0 || clipIndex >= (int) s.playlist.size() || s.playlist[(std::size_t) clipIndex].kind != ClipKind::audio)
        {
            say ("There's no audio clip on your Playlist to remix. Drop a sample on this window or say \"remix a sample\" to pick a file.");
            if (cb.done) cb.done (false);
            return;
        }
        const auto& ch = s.channels[(std::size_t) s.playlist[(std::size_t) clipIndex].channel];
        const juce::File file (juce::String::fromUTF8 (ch.samplePath.c_str()));
        if (! file.existsAsFile())
        {
            say ("I can't find that clip's file (" + file.getFullPathName() + ").");
            if (cb.done) cb.done (false);
            return;
        }
        double seconds = 30.0;
        if (const auto data = engine.getSampleLibrary().load (file.getFullPathName()))
            seconds = (double) data->frames() / juce::jmax (1.0, data->sampleRate);
        if (seconds > 600.0)
        {
            say ("That clip is over 10 minutes, the longest the engine can remix. Cut a section out in the audio editor and remix that.");
            if (cb.done) cb.done (false);
            return;
        }
        // the engine reads WAV and MP3: anything else (AIFF, FLAC, OGG, M4A...) is written out as a WAV first
        juce::File source = file;
        bool temporary = false;
        if (! file.hasFileExtension ("wav;mp3"))
        {
            const auto data = engine.getSampleLibrary().load (file.getFullPathName());
            if (data == nullptr || data->frames() < 2)
            {
                say ("I can't read that clip's file as audio.");
                if (cb.done) cb.done (false);
                return;
            }
            source = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("scattah-skah-source", ".wav", false);
            juce::AudioBuffer<float> buffer (data->isStereo() ? 2 : 1, (int) data->frames());
            buffer.copyFrom (0, 0, data->leftData(), (int) data->frames());
            if (data->isStereo()) buffer.copyFrom (1, 0, data->rightData(), (int) data->frames());
            juce::WavAudioFormat wav;
            std::unique_ptr<juce::OutputStream> stream (new juce::FileOutputStream (source));
            std::unique_ptr<juce::AudioFormatWriter> writer (static_cast<juce::FileOutputStream*> (stream.get())->openedOk()
                                                                 ? wav.createWriterFor (stream.get(), data->sampleRate, (unsigned int) buffer.getNumChannels(), 16, {}, 0)
                                                                 : nullptr);
            if (writer == nullptr || ! writer->writeFromAudioSampleBuffer (buffer, 0, buffer.getNumSamples()))
            {
                say ("I couldn't prepare that clip for the engine (can't write " + source.getFullPathName() + ").");
                if (cb.done) cb.done (false);
                return;
            }
            stream.release(); // (the writer owns the stream now)
            writer.reset();
            temporary = true;
        }
        withConsent ([this, r, source, temporary, clipIndex, seconds] {
            auto j = std::make_unique<Job>();
            j->quality = quality();
            j->isRemix = true;
            j->remixReq = r;
            j->remixReq.quality = j->quality;
            j->source = source;
            j->deleteSource = temporary;
            j->seconds = seconds;
            sourceClip = clipIndex;
            start (std::move (j));
        });
    }

    void sampleToSong (int clipIndex, acegen::SampleSongRequest r, bool stems)
    {
        if (! preflight()) { if (cb.done) cb.done (false); return; }
        if (clipIndex < 0) clipIndex = lastAudioClip (engine);
        const auto& s = engine.getSong();
        if (clipIndex < 0 || clipIndex >= (int) s.playlist.size() || s.playlist[(std::size_t) clipIndex].kind != ClipKind::audio)
        {
            say ("There's no sample on your Playlist to build a song from. Drop one on this window (or say \"pick a sample\") and ask again.");
            if (cb.done) cb.done (false);
            return;
        }
        const auto& ch = s.channels[(std::size_t) s.playlist[(std::size_t) clipIndex].channel];
        const auto data = engine.getSampleLibrary().load (juce::String::fromUTF8 (ch.samplePath.c_str()));
        if (data == nullptr || data->frames() < 2)
        {
            say ("I can't read that clip's audio.");
            if (cb.done) cb.done (false);
            return;
        }
        // the sample's tempo and key: the song is made in them, so the sample sits in it
        double bpm = 0.0;
        if (const auto t = tempoOf (*data)) bpm = t->bpm;
        if (! (bpm > 0.0)) bpm = s.bpm;
        r.bpm = bpm;
        if (r.key.empty())
        {
            if (const auto k = keyfollow::detectKey (*data).key) r.key = acegen::keyText (k->root, k->minor);
            else if (const auto pk = projectkey::get (s)) r.key = acegen::keyText (pk->root, projectkey::isMinor (*pk));
        }
        if (r.seconds <= 0.0) r.seconds = 90.0;
        r.seconds = acegen::wholeBars (r.seconds, bpm, 4);

        // the sample looped to the song's length: whole bars of it (a one-shot or a long sample: as it is, then silence)
        const double rate = data->sampleRate;
        const auto total = (int) std::llround (r.seconds * rate);
        const auto frames = (int) data->frames();
        const double bar = 4.0 * 60.0 / bpm * rate;
        int loop = frames;
        if (frames > (int) bar * 0.9)
        {
            const auto bars = juce::jmax (1.0, std::round ((double) frames / bar));
            if (std::abs (bars * bar - frames) < 0.12 * bar * bars) loop = juce::jmin (frames, (int) std::llround (bars * bar));
        }
        juce::AudioBuffer<float> out (2, total);
        out.clear();
        for (int at = 0; at < total; at += loop)
        {
            const int n = juce::jmin (loop, total - at);
            out.copyFrom (0, at, data->leftData(), n);
            out.copyFrom (1, at, data->isStereo() ? data->rightData() : data->leftData(), n);
            // a short fade at each seam
            const int fade = juce::jmin (n, (int) (0.004 * rate));
            out.applyGainRamp (at, fade, 0.0f, 1.0f);
            if (frames >= (int) bar * 0.9 && n > fade) out.applyGainRamp (at + n - fade, fade, 1.0f, 0.0f);
            if (frames < (int) bar * 0.9) break; // (a one-shot plays once)
        }
        const auto source = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("scattah-skah-sample", ".wav", false);
        {
            juce::WavAudioFormat wav;
            auto stream = std::make_unique<juce::FileOutputStream> (source);
            std::unique_ptr<juce::AudioFormatWriter> writer (stream->openedOk() ? wav.createWriterFor (stream.get(), rate, 2u, 16, {}, 0) : nullptr);
            if (writer == nullptr || ! writer->writeFromAudioSampleBuffer (out, 0, total))
            {
                say ("I couldn't prepare the sample for the engine (can't write " + source.getFullPathName() + ").");
                if (cb.done) cb.done (false);
                return;
            }
            stream.release();
        }
        say ("Building a whole " + juce::String (juce::roundToInt (r.seconds)) + "-second song around your sample at " + juce::String (bpm, 0) + " BPM"
             + (r.key.empty() ? juce::String() : " in " + juce::String (r.key)) + ": " + juce::String (r.instrumental ? "an instrumental" : "with vocals")
             + (stems ? ", then I'll split it into stems for you" : juce::String()) + ". This is the heavy one: on an Intel Mac it takes a while "
             + "(20 minutes or more at High). Keep working; I'll say when it's in.");
        withConsent ([this, r, source, clipIndex, stems] {
            auto j = std::make_unique<Job>();
            j->quality = quality();
            j->isSampleSong = true;
            j->stems = stems;
            j->sampleReq = r;
            j->sampleReq.quality = j->quality;
            j->source = source;
            j->deleteSource = true;
            j->seconds = r.seconds;
            sourceClip = clipIndex;
            start (std::move (j));
        }, true);
    }

    void timerCallback() override
    {
        if (job == nullptr) { stopTimer(); return; }
        juce::String phase;
        {
            const std::lock_guard<std::mutex> l (job->lock);
            phase = job->phase;
        }
        const auto percent = (int) std::floor (job->progress.load() * 100.0);
        if (phase != lastPhase)
        {
            lastPhase = phase;
            if (cb.activity && phase != "Done") cb.activity (phase);
        }
        if (percent != lastPercent)
        {
            lastPercent = percent;
            if (cb.status) cb.status (phase + "... " + juce::String (percent) + "%");
        }
        if (job->isThreadRunning()) return;
        stopTimer();
        auto finished = std::move (job);
        if (finished->threadShouldExit())
        {
            if (cb.status) cb.status ({});
            if (cb.done) cb.done (false);
            return;
        }
        if (! finished->ok)
        {
            say ("The music engine stopped: " + finished->error + ". Try again, or try a shorter one.");
            if (cb.status) cb.status ({});
            if (cb.done) cb.done (false);
            return;
        }
        land (*finished);
    }

    // the audio on the Playlist (message thread)
    void land (Job& j)
    {
        const auto data = engine.getSampleLibrary().load (j.output.getFullPathName());
        if (data == nullptr || data->frames() < 2)
        {
            say ("The engine wrote " + j.output.getFullPathName() + " but I couldn't open it.");
            if (cb.done) cb.done (false);
            return;
        }
        const auto seconds = (double) data->frames() / data->sampleRate;
        const auto path = j.output.getFullPathName().toStdString();
        const auto label = (j.isRemix ? "Remix: " : "Sk@H: ") + acegen::clipName (j.isSampleSong ? j.sampleReq.caption : j.isRemix ? j.remixReq.caption : j.songReq.caption, 24);
        engine.stop();
        if (j.isSampleSong)
        {
            // the song was made at the sample's tempo: the project takes it; the sample's own clip goes quiet
            const double songBpm = j.sampleReq.bpm;
            const int src = sourceClip;
            engine.editSong ([songBpm, src] (Song& s) {
                if (songBpm > 0.0) s.bpm = songBpm;
                if (src >= 0 && src < (int) s.playlist.size()) s.playlist[(std::size_t) src].muted = true;
            });
        }
        if (! j.isRemix)
        {
            const auto bpm = engine.getSong().bpm;
            const auto length = juce::jmax<std::int64_t> (ppq, (std::int64_t) std::llround (seconds * bpm / 60.0 * ppq));
            engine.editSong ([path, label, length] (Song& s) {
                int track = 0;
                for (const auto& c : s.playlist) track = juce::jmax (track, c.track + 1);
                ChannelDef c;
                c.name = label;
                c.instrument = InstrumentKind::audioClip;
                c.sampler.declickMode = audioClipDeclickMode;
                c.samplePath = path;
                c.mixerTrack = s.claimFreeInsert();
                s.channels.push_back (c);
                Clip clip;
                clip.kind = ClipKind::audio;
                clip.channel = (int) s.channels.size() - 1;
                clip.track = track;
                clip.start = 0;
                clip.length = length;
                s.playlist.push_back (clip);
                s.mode = PlayMode::song;
            });
        }
        else
        {
            const auto src = sourceClip;
            engine.editSong ([path, label, src] (Song& s) {
                if (src < 0 || src >= (int) s.playlist.size()) return;
                const auto from = s.playlist[(std::size_t) src];
                if (from.channel < 0 || from.channel >= (int) s.channels.size()) return;
                int track = 0;
                for (const auto& c : s.playlist) track = juce::jmax (track, c.track + 1);
                // the remix keeps the source's timing (same length, same tempo), so it takes the source's clip settings:
                // its trim, stretch and warp markers line it up the same way
                auto c = s.channels[(std::size_t) from.channel];
                c.name = label;
                c.samplePath = path;
                c.muted = false;
                c.mixerTrack = s.claimFreeInsert();
                c.sampler.loopKeySource = 0;
                s.channels.push_back (c);
                s.channels[(std::size_t) from.channel].muted = true; // (the original goes quiet; unmute to compare)
                auto clip = from;
                clip.channel = (int) s.channels.size() - 1;
                clip.track = track;
                clip.muted = false;
                s.playlist.push_back (clip);
                s.mode = PlayMode::song;
            });
        }
        // the summary
        juce::String text;
        if (! j.isRemix)
        {
            text << "Your song is on the Playlist (bottom track), " << juce::String (juce::roundToInt (seconds)) << " seconds at " << juce::String (engine.getSong().bpm, 0) << " BPM.";
            if (const auto plan = juce::JSON::parse (j.lmJson); plan.isObject() || plan.isArray())
            {
                const auto p = plan.isArray() ? plan[0] : plan;
                if (p["keyscale"].toString().isNotEmpty()) text << " Key: " << p["keyscale"].toString() << ".";
                const auto lyrics = p["lyrics"].toString().trim();
                if (lyrics.isNotEmpty() && lyrics != "[Instrumental]")
                {
                    juce::StringArray lines;
                    lines.addLines (lyrics);
                    lines.removeEmptyStrings();
                    juce::StringArray firstBars;
                    for (const auto& l : lines)
                        if (! l.trim().startsWithChar ('[') && firstBars.size() < 4) firstBars.add (l.trim());
                    if (! firstBars.isEmpty()) text << "\nIt opens with:\n  " << firstBars.joinIntoString ("\n  ");
                    text << "\n(All the lyrics are saved next to the audio, in " << j.lmJson.getFileName() << ".)";
                }
            }
            if (j.isSampleSong)
                text << "\nIt's built around your sample (I muted the sample's own clip so you hear the song; unmute it to layer them).";
            text << "\n\nIt's an audio clip: drag it, chop it, slice it to pads (\"slice it\"), or say \"make another\", \"remix it as drill\" or \"split it into stems\".";
        }
        else
            text << "Remix done: it's on a new Playlist track, lined up with the original, which I muted so you hear the remix (unmute the original's channel to compare). "
                    "Say \"remix it again\" for another take, or \"wilder\" / \"closer\" to change how far it goes.";
        text << "\nSaved in " << j.output.getParentDirectory().getFullPathName() << ".";
        if (j.isSampleSong && j.stems)
            text << "\nNow splitting it into stems (vocals, drums, bass, the rest): they land on their own tracks under the song, ready to mix.";
        say (text);
        engine.seek (0.0);
        engine.play();
        if (cb.status) cb.status ({});
        if (j.isSampleSong && j.stems)
        {
            const int clip = (int) engine.getSong().playlist.size() - 1;
            extractStemsFromClip (engine, clip, nullptr);
        }
        if (cb.done) cb.done (true);
    }

    void cancel()
    {
        if (job == nullptr) return;
        job->stopNow();
        say ("Stopped. Nothing was added.");
    }
};

MusicGen::MusicGen (AudioEngine& e, Callbacks c) : impl (std::make_shared<Impl> (e, std::move (c))) {}
MusicGen::~MusicGen() = default;
bool MusicGen::running() const { return impl->job != nullptr; }
void MusicGen::song (acegen::SongRequest r) { impl->song (std::move (r)); }
void MusicGen::remixClip (int clipIndex, acegen::RemixRequest r) { impl->remixClip (clipIndex, std::move (r)); }
void MusicGen::remixFile (const juce::File& f, acegen::RemixRequest r)
{
    if (! impl->preflight()) { if (impl->cb.done) impl->cb.done (false); return; }
    const auto clip = placeSampleOnPlaylist (impl->engine, f, true);
    if (clip < 0)
    {
        impl->say ("I can't read \"" + f.getFileName() + "\" as audio. Try a WAV, MP3, AIFF or FLAC.");
        if (impl->cb.done) impl->cb.done (false);
        return;
    }
    impl->remixClip (clip, std::move (r));
}
void MusicGen::cancel() { impl->cancel(); }
void MusicGen::sampleToSong (int clipIndex, acegen::SampleSongRequest r, bool stems) { impl->sampleToSong (clipIndex, std::move (r), stems); }
} // namespace lynx::skah

namespace lynx::skah
{
AppHooks& appHooks()
{
    static AppHooks hooks;
    return hooks;
}
} // namespace lynx::skah
