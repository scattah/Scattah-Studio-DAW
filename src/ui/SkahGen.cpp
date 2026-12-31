#include "ui/SkahGen.h"
#include "ui/SkahHooks.h"
#include "ui/SkahLibrary.h"
#include "ui/SkahPro.h"
#include "ui/StemExtract.h"

#include "core/FlipSong.h"
#include "core/KeyFollow.h"
#include "core/Offline.h"
#include "core/ProjectKey.h"
#include "core/Sha256.h"
#include "core/SongFinish.h"
#include "core/TempoDetect.h"
#include "engine/AudioEngine.h"
#include "engine/SampleLibrary.h"
#include "platform/Paths.h"

#include <atomic>
#include <deque>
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
    // 0.10: a level picked before Sk@H knew that a processor alone needs hours for the big models doesn't count any more
    // on such a computer; picked again (setQuality leaves its note), it does
    if (hasGpu() || modelFolder().getChildFile ("quality-asked.txt").existsAsFile())
        if (const auto q = acegen::qualityFromId (saved)) return *q;
    return acegen::defaultQuality (juce::SystemStats::getMemorySizeInMegabytes(), hasGpu());
}

bool MusicGen::hasGpu()
{
   #if JUCE_MAC && (defined (__x86_64__) || defined (_M_X64))
    return false; // (the engine runs on the processor on Intel Macs)
   #elif JUCE_MAC
    return true;
   #else
    return false; // (the engine that ships is built for the processor)
   #endif
}

void MusicGen::setQuality (acegen::Quality q)
{
    modelFolder().createDirectory();
    modelFolder().getChildFile ("quality.txt").replaceWithText (acegen::qualityId (q));
    modelFolder().getChildFile ("quality-asked.txt").replaceWithText ("0.10");
}

juce::String MusicGen::qualityText (acegen::Quality q)
{
    const auto gb = juce::String ((double) acegen::totalBytes (q) / 1.0e9, 1) + " GB";
    switch (q)
    {
        case acegen::Quality::fast: return (hasGpu() ? "Fast: quickest, simplest songs (" : "Fast: the right one for this computer (") + gb + ")";
        case acegen::Quality::best: return (hasGpu() ? "Best: the XL model, the richest sound; slowest, needs 16 GB of memory (" : "Best: the XL model; can take HOURS on this computer (") + gb + ")";
        case acegen::Quality::high: break;
    }
    return (hasGpu() ? "High: the engine's recommended models, much better vocals and lyrics (" : "High: better vocals and lyrics; several times slower on this computer (") + gb + ")";
}

bool MusicGen::modelsInstalled()
{
    for (const auto& m : acegen::models (quality()))
        if (! installed (m)) return false;
    return true;
}

juce::String MusicGen::about()
{
    if (pro::ready()) return "Sk@H Pro is on: songs, flips and remixes are made online by the big model.";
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
        bool online = pro::ready(); // 1.4, Sk@H Pro: made by the big model online; else by the engine on this computer
        pro::Call call;
        juce::File source;    // remix: the file
        bool deleteSource = false; // (a WAV made from another format, removed when the job ends)
        ~Job() override { if (deleteSource) source.deleteFile(); }
        double seconds = 60.0;
        acegen::Quality quality = acegen::Quality::high;
        // 0.9, Sk@H Studio
        bool toLibrary = false;    // the audio is only kept in the library
        bool isEdit = false, extend = false, isLyrics = false;
        acegen::EditRequest editReq;
        juce::File song;           // the library song it is made from
        std::function<void (const juce::String&, const juce::String&)> lyricsReady;
        juce::String words;        // isLyrics: what was written
        std::vector<juce::File> landed; // (under `lock`) takes that are ready, not told yet
        // what came out
        juce::File output, lmJson;
        juce::String error;
        std::atomic<double> progress { 0.0 };
        std::atomic<double> fetched { 0.0 }; // of what this run has to download (what was there already doesn't count)
        std::int64_t toFetch = 0, fetchedBytes = 0;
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
            call.cancel();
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

            if (online)
            {
                if (! runOnline (work)) return;
                setPhase ("Done", 1.0);
                ok = true;
                return;
            }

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
            if (isLyrics)
            {
                request.replaceWithText (acegen::lyricsJson (songReq));
                acegen::Progress p (true, seconds);
                if (! runProgram ("ace-lm", { "--request", request.getFullPathName() }, p)) return;
                const auto plan = juce::JSON::parse (juce::File (acegen::lmOutput (request.getFullPathName().toStdString())));
                words = plan["lyrics"].toString().trim();
                if (words.isEmpty() || words.equalsIgnoreCase ("[instrumental]")) { error = "the songwriter wrote no words"; return; }
                ok = true;
                return;
            }
            if (isEdit)
            {
                if (! editSong (work, request)) return;
                setPhase ("Done", 1.0);
                ok = true;
                return;
            }
            if (toLibrary && ! isRemix)
            {
                if (! makeTakes (request)) return;
                setPhase ("Done", 1.0);
                ok = true;
                return;
            }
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
            if (! keep (made)) return;
            setPhase ("Done", 1.0);
            ok = true;
        }

        // what was made, finished like a release and kept with its plan; a remix of a library song goes into the library
        bool keep (const juce::File& made)
        {
            // 3. kept in Music/Scattah Studio/Sk@H (the project refers to it like any sample)
            const auto folder = musicFolder();
            folder.createDirectory();
            if (threadShouldExit()) return false;
            setPhase ("Mastering", 0.98);
            finishFile (made);
            const auto name = safeName (juce::String (acegen::clipName (isSampleSong ? sampleReq.caption : isRemix ? remixReq.caption : songReq.caption, 40)))
                              + (isSampleSong ? " (Sk@H sample song)" : isRemix ? " (Sk@H remix)" : " (Sk@H)") + " " + juce::Time::getCurrentTime().formatted ("%Y-%m-%d %H%M%S");
            output = folder.getNonexistentChildFile (name, ".wav", false);
            if (! made.copyFileTo (output))
            {
                error = "can't write " + output.getFullPathName();
                return false;
            }
            if (lmJson.existsAsFile())
            {
                // the song's plan (lyrics, tempo, key) beside the audio: the work folder goes when this job ends
                const auto saved = output.withFileExtension (".json");
                lmJson.copyFileTo (saved);
                lmJson = saved;
            }
            if (toLibrary)
            {
                auto s = library::read (output);
                const auto from = library::read (song);
                s.title = from.title + " (Remix)";
                s.styles = juce::String (remixReq.caption);
                s.lyrics = remixReq.keepVocals ? juce::String (remixReq.lyrics) : juce::String ("[Instrumental]");
                s.kind = "remix";
                s.parent = song.getFileName();
                s.bpm = from.bpm;
                s.key = from.key;
                s.made = juce::Time::getCurrentTime();
                library::save (s);
                land (output);
            }
            return true;
        }

        // ---- 1.4, Sk@H Pro: the same jobs, made online (ui/SkahPro) ----

        // One request; the audio as a 24-bit WAV in `to`, and the song's plan beside it. false: `error` says why
        bool online1 (const pro::Request& q, const juce::File& to, pro::Answer& a)
        {
            a = call.run (q, [this] { return threadShouldExit(); }, [this] (const juce::String& p, double f) { const bool two = isSampleSong; setPhase (two ? p + (second ? " (take 2 of 2)" : " (take 1 of 2)") : p, two ? 0.5 * f + (second ? 0.5 : 0.0) : f); });
            if (threadShouldExit()) return false;
            if (a.error.isNotEmpty()) { error = a.error; return false; }
            const auto raw = to.withFileExtension (a.extension().isEmpty() ? juce::String (".mp3") : a.extension()).getSiblingFile ("came" + juce::String (juce::Random::getSystemRandom().nextInt (1 << 30)) + (a.extension().isEmpty() ? juce::String (".mp3") : a.extension()));
            juce::AudioBuffer<float> b;
            double rate = 48000.0;
            const bool good = raw.replaceWithData (a.audio.getData(), a.audio.getSize()) && readAudio (raw, b, rate) && writeAudio (to, b, rate, 24);
            raw.deleteFile();
            if (! good) { error = "the audio that came back couldn't be opened"; return false; }
            auto* o = new juce::DynamicObject();
            const juce::var plan (o);
            o->setProperty ("caption", q.prompt);
            o->setProperty ("lyrics", q.instrumental ? juce::String ("[Instrumental]") : a.lyrics().isNotEmpty() ? a.lyrics() : q.lyrics);
            o->setProperty ("keyscale", a.key().isNotEmpty() ? a.key() : q.key);
            o->setProperty ("bpm", q.bpm > 0.0 ? q.bpm : a.bpm());
            o->setProperty ("duration", (double) b.getNumSamples() / rate);
            to.withFileExtension (".json").replaceWithText (juce::JSON::toString (plan));
            return true;
        }

        // the source as FLAC (a third of a WAV to send), at most as long as the service takes
        juce::File packed (const juce::File& f, const juce::File& work)
        {
            juce::AudioBuffer<float> b;
            double rate = 48000.0;
            if (! readAudio (f, b, rate)) return {};
            b.setSize (2, juce::jmin (b.getNumSamples(), (int) (pro::longest * rate)), true);
            const auto to = work.getChildFile ("source.flac");
            juce::FlacAudioFormat flac;
            auto stream = std::make_unique<juce::FileOutputStream> (to);
            if (! stream->openedOk()) return {};
            std::unique_ptr<juce::AudioFormatWriter> w (flac.createWriterFor (stream.get(), rate, 2u, 16, {}, 5));
            if (w == nullptr) return {};
            stream.release();
            const bool good = w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
            w.reset();
            return good ? to : juce::File();
        }

        bool runOnline (const juce::File& work)
        {
            if (isLyrics)
            {
                error = "Sk@H Pro writes the words together with the song: leave them empty and press Create. (Turn Pro off in Sk@H's settings to have them written first.)";
                return false;
            }
            pro::Request q;
            if (isEdit)
            {
                q.task = "repaint";
                q.prompt = juce::String::fromUTF8 (editReq.caption.c_str());
                q.lyrics = juce::String::fromUTF8 (editReq.lyrics.c_str());
                q.instrumental = editReq.instrumental;
                q.seconds = juce::jmax (editReq.end, editReq.songSeconds);
                q.bpm = editReq.bpm;
                q.key = editReq.key;
                q.from = editReq.start;
                q.to = editReq.end;
                q.seed = editReq.seed;
                if (q.seconds > pro::longest) { error = "Sk@H Pro works on songs up to 4 minutes. Turn it off to do this one on your Mac"; return false; }
                onlineEdit = q;
                return editSong (work, work.getChildFile ("request.json"));
            }
            if (isRemix)
            {
                q.task = "cover";
                q.prompt = juce::String::fromUTF8 (remixReq.caption.c_str());
                q.lyrics = juce::String::fromUTF8 (remixReq.lyrics.c_str());
                q.instrumental = ! remixReq.keepVocals;
                q.seconds = seconds;
                q.seed = remixReq.seed;
                // (0..1 of the person's words "closer" / "wilder" onto the part of the range that still sounds like a remix)
                q.strength = (remixReq.close ? 0.45 : 0.2) + 0.5 * remixReq.strength;
                if (seconds > pro::longest) { error = "Sk@H Pro remixes up to 4 minutes. Cut a section out and remix that"; return false; }
            }
            else if (isSampleSong)
            {
                q.task = "cover";
                q.prompt = juce::String::fromUTF8 (sampleReq.caption.c_str());
                q.lyrics = juce::String::fromUTF8 (sampleReq.lyrics.c_str());
                q.instrumental = sampleReq.instrumental;
                q.seconds = sampleReq.seconds;
                q.bpm = sampleReq.bpm;
                q.key = sampleReq.key;
                q.seed = sampleReq.seed;
                if (! sampleReq.language.empty()) q.language = sampleReq.language;
                q.wild = sampleReq.weirdness;
                if (sampleReq.acapella) q.strength = q.wild > 0.7 ? 0.15 : 0.25; // (its timing and notes lead; nothing of the voice is wanted in the beat)
                else q.strength = q.wild > 0.7 ? 0.28 : 0.45; // (the sample's melody and chords stay; the drums, the bass and the sounds are new)
            }
            else
            {
                q.prompt = juce::String::fromUTF8 (songReq.caption.c_str());
                if (! songReq.exclude.empty()) q.prompt << ". Without: " << juce::String::fromUTF8 (songReq.exclude.c_str());
                q.lyrics = juce::String::fromUTF8 (songReq.lyrics.c_str());
                q.instrumental = songReq.instrumental;
                q.seconds = songReq.seconds > pro::longest ? pro::longest : songReq.seconds;
                q.bpm = songReq.bpm;
                q.key = songReq.key;
                q.seed = songReq.seed;
                if (! songReq.language.empty()) q.language = songReq.language;
                q.wild = songReq.weirdness;
                q.strict = songReq.styleInfluence;
            }
            if (isRemix || isSampleSong)
            {
                setPhase ("Getting your audio ready", 0.01);
                q.source = packed (source, work);
                if (q.source == juce::File()) { error = "I can't read that audio"; return false; }
            }
            pro::Answer a;
            const auto to = work.getChildFile ("made.wav");
            if (! toLibrary || isRemix)
            {
                if (! online1 (q, to, a)) return false;
                auto best = to;
                if (isSampleSong)
                {
                    // two takes of a flip: the one that holds the sample's tempo and key and doesn't fall apart is kept
                    const auto other = work.getChildFile ("other.wav");
                    pro::Answer b;
                    q.seed = q.seed >= 0 ? q.seed + 1 : -1;
                    second = true;
                    if (online1 (q, other, b))
                    {
                        const auto one = worth (to), two = worth (other);
                        if (two > one) best = other;
                    }
                    else if (threadShouldExit()) return false;
                    else error = {}; // (the first one is good on its own)
                }
                if (! isRemix) lmJson = best.withFileExtension (".json");
                return keep (best);
            }
            // Sk@H Studio's Create: each take is a request of its own and lands when it is ready
            const auto takes = juce::jlimit (1, 4, songReq.takes);
            int made = 0;
            for (int i = 0; i < takes; ++i)
            {
                if (songReq.seed >= 0) q.seed = songReq.seed + i;
                if (! online1 (q, to, a)) return made > 0 && ! threadShouldExit();
                const auto lyrics = juce::JSON::parse (to.withFileExtension (".json"))["lyrics"].toString();
                auto title = juce::String::fromUTF8 (songReq.title.c_str()).trim();
                if (title.isEmpty()) title = juce::String (acegen::songTitle (songReq.instrumental ? std::string() : lyrics.toStdString(), songReq.caption));
                if (title.isEmpty()) title = "Untitled";
                setPhase ("Mastering", 0.98);
                finishFile (to);
                const auto f = songFile (title, "Sk@H Pro");
                if (! to.copyFileTo (f)) { error = "can't write " + f.getFullPathName(); return made > 0; }
                to.withFileExtension (".json").copyFileTo (f.withFileExtension (".json"));
                auto s = library::read (f);
                s.title = title;
                s.styles = juce::String::fromUTF8 (songReq.caption.c_str());
                s.kind = "song";
                s.take = takes > 1 ? i + 1 : 0;
                s.made = juce::Time::getCurrentTime();
                library::save (s);
                land (f);
                ++made;
            }
            return made > 0;
        }
        std::optional<pro::Request> onlineEdit;
        bool second = false;

        // how well a take came out (0..1): it plays all the way, isn't crushed, and is at the tempo and in the key asked for
        double worth (const juce::File& f) const
        {
            juce::AudioBuffer<float> b;
            double rate = 48000.0;
            if (! readAudio (f, b, rate)) return 0.0;
            const int n = b.getNumSamples(), block = juce::jmax (1, (int) rate);
            int quiet = 0, blocks = 0, over = 0;
            for (int at = 0; at + block <= n; at += block, ++blocks) quiet += b.getRMSLevel (0, at, block) < 0.004f;
            for (int i = 0; i < n; i += 7) over += std::abs (b.getSample (0, i)) > 0.995f;
            double score = 0.35 * (1.0 - (blocks > 0 ? (double) quiet / blocks : 1.0)) + 0.1 * (1.0 - juce::jmin (1.0, over * 7.0 * 50.0 / juce::jmax (1, n)));
            const auto t = tempodetect::detect (b.getReadPointer (0), b.getReadPointer (1), n, rate);
            if (t.bpm > 0.0 && sampleReq.bpm > 0.0)
            {
                auto ratio = t.bpm / sampleReq.bpm;
                while (ratio > 1.42) ratio *= 0.5;
                while (ratio < 0.71) ratio *= 2.0;
                score += 0.3 * juce::jmax (0.0, 1.0 - std::abs (ratio - 1.0) * 25.0);
            }
            // the song's own length is the last thing: one that stops early is worth less
            if (seconds > 0.0) score += 0.25 * juce::jmin (1.0, (double) n / rate / seconds);
            return score;
        }

        void land (const juce::File& f)
        {
            output = f;
            const std::lock_guard<std::mutex> l (lock);
            landed.push_back (f);
        }

        // where a new song of the library is written
        static juce::File songFile (const juce::String& name, const char* what)
        {
            musicFolder().createDirectory();
            return musicFolder().getNonexistentChildFile (safeName (name) + " (" + what + ") " + juce::Time::getCurrentTime().formatted ("%Y-%m-%d %H%M%S"), ".wav", false);
        }

        // Sk@H Studio's Create: the songwriter writes each take, then each is played and lands as soon as it is ready
        bool makeTakes (const juce::File& request)
        {
            const auto takes = juce::jlimit (1, 4, songReq.takes);
            songReq.takes = takes;
            request.replaceWithText (acegen::songJson (songReq));
            acegen::Progress p (true, seconds);
            if (! runProgram ("ace-lm", { "--request", request.getFullPathName() }, p)) return false;
            int made = 0;
            for (int i = 0; i < takes; ++i)
            {
                const juce::File plan (acegen::lmOutput (request.getFullPathName().toStdString(), i));
                if (! plan.existsAsFile()) continue;
                acegen::Progress q (true, seconds);
                q.line ("[LM-Phase2] Step 1, 1 active, 100000 total codes");
                take = takes > 1 ? i + 1 : 0;
                if (! runProgram ("ace-synth", { "--request", plan.getFullPathName() }, q)) return made > 0 && ! threadShouldExit();
                const juce::File audio (acegen::synthOutput (plan.getFullPathName().toStdString()));
                if (! audio.existsAsFile() || audio.getSize() < 1000) continue;
                const auto written = juce::JSON::parse (plan);
                const auto lyrics = written["lyrics"].toString();
                auto title = juce::String (songReq.title).trim();
                if (title.isEmpty()) title = juce::String (acegen::songTitle (songReq.instrumental ? std::string() : lyrics.toStdString(), songReq.caption));
                if (title.isEmpty()) title = "Untitled";
                if (threadShouldExit()) return made > 0;
                setPhase ("Mastering", 0.98);
                finishFile (audio);
                const auto to = songFile (title, "Sk@H");
                if (! audio.copyFileTo (to)) { error = "can't write " + to.getFullPathName(); return made > 0; }
                plan.copyFileTo (to.withFileExtension (".json"));
                auto s = library::read (to);
                s.title = title;
                s.styles = juce::String (songReq.caption); // (what the person asked for, not the engine's longer text)
                s.kind = "song";
                s.take = take;
                s.made = juce::Time::getCurrentTime();
                library::save (s);
                land (to);
                ++made;
            }
            if (made == 0) error = "the engine finished without writing the audio";
            return made > 0;
        }

        static bool readAudio (const juce::File& f, juce::AudioBuffer<float>& out, double& rate)
        {
            juce::AudioFormatManager formats;
            formats.registerBasicFormats();
            const std::unique_ptr<juce::AudioFormatReader> r (formats.createReaderFor (f));
            if (r == nullptr || r->lengthInSamples < 2 || r->lengthInSamples > 48000 * 700) return false;
            rate = r->sampleRate;
            out.setSize (2, (int) r->lengthInSamples);
            return r->read (&out, 0, (int) r->lengthInSamples, 0, true, true);
        }

        static bool writeAudio (const juce::File& f, const juce::AudioBuffer<float>& b, double rate, int bits)
        {
            juce::WavAudioFormat wav;
            auto stream = std::make_unique<juce::FileOutputStream> (f);
            if (! stream->openedOk()) return false;
            stream->setPosition (0);
            stream->truncate();
            std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (stream.get(), rate, 2u, bits, {}, 0));
            if (w == nullptr) return false;
            stream.release();
            return w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
        }

        // 0.9: what the engine made, finished like a release (core/SongFinish). When anything goes wrong the file stays as it was.
        static void finishFile (const juce::File& f)
        {
            juce::AudioBuffer<float> b;
            double rate = 48000.0;
            if (! readAudio (f, b, rate)) return;
            const auto n = b.getNumSamples();
            std::vector<float> l (b.getReadPointer (0), b.getReadPointer (0) + n), r (b.getReadPointer (1), b.getReadPointer (1) + n);
            songfinish::finish (l, r, rate);
            if ((int) l.size() != n || (int) r.size() != n) return;
            b.copyFrom (0, 0, l.data(), n);
            b.copyFrom (1, 0, r.data(), n);
            const auto to = f.getSiblingFile (f.getFileNameWithoutExtension() + "-finished.wav");
            if (writeAudio (to, b, rate, 24)) to.moveFileTo (f);
            else to.deleteFile();
        }

        // A part made again, or the song going on. Outside the region the result is the original recording.
        bool editSong (const juce::File& work, const juce::File& request)
        {
            juce::AudioBuffer<float> original;
            double rate = 48000.0;
            if (! readAudio (song, original, rate)) { error = "can't read " + song.getFileName(); return false; }
            if (extend && editReq.start * rate < original.getNumSamples() - 1) // goes on from an earlier point: what follows is dropped
                original.setSize (2, juce::jmax (2, (int) std::llround (editReq.start * rate)), true);
            const auto src = work.getChildFile ("song.wav");
            if (! writeAudio (src, original, rate, 24)) { error = "can't write " + src.getFullPathName(); return false; }
            juce::File result (acegen::synthOutput (request.getFullPathName().toStdString()));
            if (onlineEdit)
            {
                onlineEdit->source = packed (src, work);
                result = work.getChildFile ("edited.wav");
                pro::Answer a;
                if (! online1 (*onlineEdit, result, a)) return false;
            }
            else
            {
                request.replaceWithText (acegen::editJson (editReq));
                acegen::Progress p (false, juce::jmax (editReq.end, editReq.songSeconds));
                if (! runProgram ("ace-synth", { "--request", request.getFullPathName(), "--src-audio", src.getFullPathName() }, p)) return false;
            }
            juce::AudioBuffer<float> made;
            double madeRate = 0.0;
            if (! readAudio (result, made, madeRate))
            {
                error = "the engine finished without writing the audio";
                return false;
            }
            if (std::abs (madeRate - rate) > 0.5) // (songs that came from elsewhere: brought to the engine's rate)
            {
                const auto ratio = rate / madeRate;
                juce::AudioBuffer<float> at (2, (int) std::floor (original.getNumSamples() / ratio));
                for (int ch = 0; ch < 2; ++ch)
                {
                    juce::LagrangeInterpolator in;
                    in.process (ratio, original.getReadPointer (ch), at.getWritePointer (ch), at.getNumSamples(), original.getNumSamples(), 0);
                }
                original = std::move (at);
                rate = madeRate;
            }
            // the engine evens out its level over the whole song: the part comes back at the level of what stays around it
            const auto from = (juce::int64) std::llround (editReq.start * rate), to = (juce::int64) std::llround (editReq.end * rate);
            const auto common = juce::jmin (original.getNumSamples(), made.getNumSamples());
            double a = 0.0, b = 0.0;
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < common; i += 3)
                    if (i < from || i >= to)
                    {
                        a += juce::square ((double) original.getSample (ch, i));
                        b += juce::square ((double) made.getSample (ch, i));
                    }
            if (a > 1.0e-3 && b > 1.0e-3) made.applyGain ((float) juce::jlimit (0.5, 2.0, std::sqrt (a / b)));
            juce::AudioBuffer<float> out;
            for (int ch = 0; ch < 2; ++ch)
            {
                const std::vector<float> o (original.getReadPointer (ch), original.getReadPointer (ch) + original.getNumSamples()),
                    m (made.getReadPointer (ch), made.getReadPointer (ch) + made.getNumSamples());
                const auto x = acegen::splice (o, m, from, to, (std::int64_t) (0.045 * rate));
                if (ch == 0) out.setSize (2, (int) x.size());
                out.copyFrom (ch, 0, x.data(), (int) x.size());
            }
            const auto peak = out.getMagnitude (0, out.getNumSamples());
            if (peak > 1.0f) // (only the new part can be over: it is held, the original isn't touched)
                for (int ch = 0; ch < 2; ++ch)
                    for (int i = 0; i < out.getNumSamples(); ++i) out.setSample (ch, i, juce::jlimit (-1.0f, 1.0f, out.getSample (ch, i)));
            const auto was = library::read (song);
            const auto to2 = songFile (was.title, extend ? "Sk@H extended" : "Sk@H edit");
            if (! writeAudio (to2, out, rate, 24)) { error = "can't write " + to2.getFullPathName(); return false; }
            auto s = was;
            s.file = to2;
            s.title = was.title;
            for (const auto* tail : { " (Extended)", " (Edit)" })
                if (s.title.endsWith (tail)) s.title = s.title.dropLastCharacters ((int) juce::String (tail).length());
            s.title << (extend ? " (Extended)" : " (Edit)");
            s.kind = extend ? "extended" : "edit";
            s.parent = song.getFileName();
            s.favourite = false;
            s.take = 0;
            s.lyrics = songLyrics;
            s.made = juce::Time::getCurrentTime();
            library::save (s);
            land (to2);
            return true;
        }
        int take = 0;
        juce::String songLyrics; // the whole song's words after the edit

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
            // 0.10: a download that was stopped, or lost its connection, goes on where it was (the checksum is over the whole file)
            Sha256Stream hash;
            std::int64_t have = 0;
            if (part.existsAsFile() && part.getSize() > 0 && part.getSize() < m.bytes)
            {
                setPhase ("Picking the download up where it stopped", (double) doneBefore / (double) total * 0.999);
                juce::FileInputStream in (part);
                juce::HeapBlock<char> buf (1 << 20);
                if (in.openedOk())
                    for (int n; (n = in.read (buf, 1 << 20)) > 0;)
                    {
                        if (threadShouldExit()) return false;
                        hash.update (reinterpret_cast<const std::uint8_t*> (buf.get()), (std::size_t) n);
                        have += n;
                    }
            }
            else part.deleteFile();
            setPhase ("Downloading the music model (" + juce::String ((double) total / 1.0e9, 1) + " GB, once)", (double) doneBefore / (double) total * 0.999);
            {
                const std::lock_guard<std::mutex> l (lock);
                web = std::make_unique<juce::WebInputStream> (juce::URL (juce::String (acegen::modelUrl (m))), false);
                web->withConnectionTimeout (20000).withNumRedirectsToFollow (8);
                if (have > 0) web->withExtraHeaders ("Range: bytes=" + juce::String (have) + "-");
            }
            struct Drop { Job& j; ~Drop() { const std::lock_guard<std::mutex> l (j.lock); j.web.reset(); } } drop { *this };
            if (threadShouldExit()) return false;
            if (! web->connect (nullptr) || (web->getStatusCode() != 200 && ! (have > 0 && web->getStatusCode() == 206)))
            {
                if (! threadShouldExit()) error = web->getStatusCode() > 0 ? "the download failed (HTTP " + juce::String (web->getStatusCode()) + ")" : juce::String ("no internet connection for the download");
                return false;
            }
            if (have > 0 && web->getStatusCode() == 200) { have = 0; hash = Sha256Stream(); part.deleteFile(); } // (the server sends it whole)
            toFetch = juce::jmax<std::int64_t> (1, (toFetch == 0 ? total : toFetch) - have); // (all of this run's files; what was kept isn't fetched again)
            {
                juce::FileOutputStream out (part); // (goes on at its end)
                if (! out.openedOk())
                {
                    error = "can't write " + part.getFullPathName();
                    return false;
                }
                juce::HeapBlock<char> buf (1 << 16);
                std::int64_t got = have;
                while (! web->isExhausted())
                {
                    if (threadShouldExit()) { out.flush(); return false; } // (kept: it goes on from here next time)
                    const auto n = web->read (buf, 1 << 16);
                    if (n < 0 || (n == 0 && web->isError())) { out.flush(); error = "the connection was lost during the download (ask again: it goes on from where it stopped)"; return false; }
                    if (n == 0) continue;
                    if (! out.write (buf, (std::size_t) n)) { error = "can't write " + part.getFullPathName() + " (is the disk full?)"; return false; }
                    hash.update (reinterpret_cast<const std::uint8_t*> (buf.get()), (std::size_t) n);
                    got += n;
                    fetchedBytes += n;
                    fetched = (double) fetchedBytes / (double) toFetch;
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
    std::deque<std::function<void()>> queue; // 0.9: Sk@H Studio's songs that wait
    bool asking = false;   // the download question is open
    int sourceClip = -1;   // remix: the clip it replaces
    juce::String lastPhase;
    int lastPercent = -1;
    double phaseStart = 0.0, shownAt = 0.0; // 0.10: when this job's work (or its download) began, for the time left
    bool wasDownloading = false;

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
        if (pro::ready()) return true; // (nothing is needed on this computer)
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
        if (pro::ready()) { go(); return; }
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
                          + (q == acegen::Quality::fast ? "minutes" : q == acegen::Quality::high ? "much longer (half an hour is normal)" : "hours")
                          + "; you can keep working while it cooks. (Change the quality in Sk@H's Settings, or say \"fast quality\" / \"best quality\".)";
        std::weak_ptr<Impl> weak = shared_from_this();
        asking = true;
        juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::QuestionIcon, "Sk@H music engine", text, "Download", "Not now", nullptr,
                                            juce::ModalCallbackFunction::create ([weak, go] (int result) {
                                                auto self = weak.lock();
                                                if (self == nullptr) return;
                                                self->asking = false;
                                                if (result != 1) self->queue.clear();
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
        phaseStart = shownAt = juce::Time::getMillisecondCounterHiRes() / 1000.0;
        wasDownloading = false;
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
        r.acapella = r.acapella && pro::ready();
        if (r.acapella) r.seconds = juce::jlimit (10.0, pro::longest, std::ceil ((double) data->frames() / data->sampleRate * bpm / 240.0) * 240.0 / bpm);
        else if (r.seconds <= 0.0) r.seconds = 90.0;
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
        const bool online = pro::ready();
        juce::String shape;
        if (r.acapella)
        {
            // the voice from its start to its end, once
            out.clear();
            const int n = juce::jmin (total, frames);
            out.copyFrom (0, 0, data->leftData(), n);
            out.copyFrom (1, 0, data->isStereo() ? data->rightData() : data->leftData(), n);
        }
        else if (online)
        {
            // 1.4, Sk@H Pro: the engine follows what it hears, so it hears a flip arranged like a beat, not a loop
            const flip::Source from { data->leftData(), data->isStereo() ? data->rightData() : nullptr, (std::int64_t) frames, rate, bpm, 0.0 };
            const auto arranged = flip::arrangeBeat (from, bpm, juce::roundToInt (r.seconds * bpm / 240.0), juce::Random::getSystemRandom().nextInt (10000), rate);
            const int n = juce::jmin (total, (int) arranged.left.size());
            out.clear();
            out.copyFrom (0, 0, arranged.left.data(), n);
            out.copyFrom (1, 0, arranged.right.data(), n);
            juce::StringArray names;
            for (const auto& p : arranged.parts) names.add (juce::String (p.name).toLowerCase());
            shape = names.joinIntoString (", ");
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
        if (r.acapella)
            say ("Making a beat for your vocal with Sk@H Pro at " + juce::String (bpm, 0) + " BPM" + (r.key.empty() ? juce::String() : " in " + juce::String (r.key))
                 + ". Your voice stays exactly as you recorded it; the beat goes under it on its own track. (Wrong tempo? Say \"cancel\", set the right one and ask again.)");
        else if (online)
            say ("Turning your sample into a " + juce::String (r.instrumental ? "beat" : "song") + " with Sk@H Pro at " + juce::String (bpm, 0) + " BPM" + (r.key.empty() ? juce::String() : " in " + juce::String (r.key))
                 + ". I chopped it into a real arrangement first (" + shape + "), and the big model plays a new record from it" + (stems ? "; then I split it into stems" : "") + ". Keep working: I'll say when it's in.");
        else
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
        // 0.10: how long it still takes, from how fast it really goes here
        const auto now = juce::Time::getMillisecondCounterHiRes() / 1000.0;
        const bool downloading = phase.startsWith ("Downloading");
        if (downloading != wasDownloading) phaseStart = now, wasDownloading = downloading;
        if (percent != lastPercent || now - shownAt > 5.0)
        {
            lastPercent = percent;
            shownAt = now;
            const juce::String left (acegen::timeLeft (downloading ? job->fetched.load() : job->progress.load(), now - phaseStart));
            if (cb.status) cb.status (phase + "... " + juce::String (percent) + "%" + (left.isNotEmpty() ? ", " + left : juce::String()));
        }
        tellLanded();
        if (job->isThreadRunning()) return;
        tellLanded(); // (one that landed between)
        stopTimer();
        auto finished = std::move (job);
        // the next one that waits starts once this one has been told of
        struct Next { Impl& self; ~Next() { self.startNext(); } } next { *this };
        if (finished->isLyrics)
        {
            if (cb.status) cb.status ({});
            if (finished->lyricsReady) finished->lyricsReady (finished->words, finished->threadShouldExit() ? juce::String ("Stopped") : finished->error);
            return;
        }
        if (finished->toLibrary && finished->ok)
        {
            if (cb.status) cb.status ({});
            say (finished->isEdit ? juce::String (finished->extend ? "Your song goes on now" : "That part is new") + ". The version is in your library; the one before is still there."
                                  : juce::String ("Your song is in the library (Songs). \"Add to project\" puts it on the Playlist."));
            if (cb.done) cb.done (true);
            return;
        }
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

    void tellLanded()
    {
        std::vector<juce::File> files;
        {
            const std::lock_guard<std::mutex> l (job->lock);
            files.swap (job->landed);
        }
        for (const auto& f : files)
            if (cb.made) cb.made (f);
    }

    void startNext()
    {
        if (queue.empty() || job != nullptr || asking) return;
        auto go = std::move (queue.front());
        queue.pop_front();
        std::weak_ptr<Impl> weak = shared_from_this();
        juce::MessageManager::callAsync ([weak, go] { if (const auto self = weak.lock()) go(); });
    }

    // Sk@H Studio's jobs: started now, or when the ones before are done
    void studio (std::function<void()> go)
    {
        if (job != nullptr || asking) queue.push_back (std::move (go));
        else go();
    }

    void create (acegen::SongRequest r)
    {
        studio ([this, r]() mutable {
            if (! preflight()) { if (cb.done) cb.done (false); return; }
            if (r.seconds > 0.0 && r.bpm > 0.0) r.seconds = acegen::wholeBars (r.seconds, r.bpm, 4);
            withConsent ([this, r] {
                auto j = std::make_unique<Job>();
                j->quality = quality();
                j->songReq = r;
                j->songReq.quality = j->quality;
                j->seconds = r.seconds > 0.0 ? r.seconds : 150.0;
                j->toLibrary = true;
                start (std::move (j));
            });
        });
    }

    void edit (const juce::File& f, acegen::EditRequest r, bool extend, juce::String wholeLyrics)
    {
        studio ([this, f, r, extend, wholeLyrics]() mutable {
            if (! preflight()) { if (cb.done) cb.done (false); return; }
            const auto s = library::read (f);
            if (s.seconds < 1.0) { say ("I can't read that song's file (" + f.getFullPathName() + ")."); if (cb.done) cb.done (false); return; }
            r.songSeconds = s.seconds;
            if (r.bpm <= 0.0) r.bpm = s.bpm;
            if (r.key.empty()) r.key = s.key.toStdString();
            acegen::fitRegion (r, extend);
            withConsent ([this, f, r, extend, wholeLyrics] {
                auto j = std::make_unique<Job>();
                j->quality = quality();
                j->isEdit = true;
                j->extend = extend;
                j->editReq = r;
                j->editReq.quality = j->quality;
                j->song = f;
                j->songLyrics = wholeLyrics;
                j->toLibrary = true;
                j->seconds = juce::jmax (r.end, r.songSeconds);
                start (std::move (j));
            });
        });
    }

    void remixSong (const juce::File& f, acegen::RemixRequest r)
    {
        studio ([this, f, r] {
            if (! preflight()) { if (cb.done) cb.done (false); return; }
            const auto s = library::read (f);
            if (s.seconds < 1.0) { say ("I can't read that song's file (" + f.getFullPathName() + ")."); if (cb.done) cb.done (false); return; }
            withConsent ([this, f, r, s] {
                auto j = std::make_unique<Job>();
                j->quality = quality();
                j->isRemix = true;
                j->remixReq = r;
                j->remixReq.quality = j->quality;
                j->source = f;
                j->song = f;
                j->toLibrary = true;
                j->seconds = s.seconds;
                start (std::move (j));
            });
        });
    }

    void writeLyrics (acegen::SongRequest r, std::function<void (const juce::String&, const juce::String&)> ready)
    {
        if (job != nullptr || asking)
        {
            ready ({}, "Sk@H is making a song right now; it writes one thing at a time");
            return;
        }
        if (! preflight()) { ready ({}, "Sk@H's music engine isn't ready"); return; }
        withConsent ([this, r, ready] {
            auto j = std::make_unique<Job>();
            j->quality = quality();
            j->isLyrics = true;
            j->songReq = r;
            j->songReq.quality = j->quality;
            j->lyricsReady = ready;
            start (std::move (j));
        });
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
            engine.editSong ([songBpm, src, voice = j.sampleReq.acapella] (Song& s) {
                if (songBpm > 0.0) s.bpm = songBpm;
                if (! voice && src >= 0 && src < (int) s.playlist.size()) s.playlist[(std::size_t) src].muted = true;
            });
        }
        if (! j.isRemix)
        {
            const auto bpm = engine.getSong().bpm;
            const auto length = juce::jmax<std::int64_t> (ppq, (std::int64_t) std::llround (seconds * bpm / 60.0 * ppq));
            std::int64_t at = 0; // (a beat for a voice starts with it)
            if (const auto& clips = engine.getSong().playlist; j.isSampleSong && j.sampleReq.acapella && sourceClip >= 0 && sourceClip < (int) clips.size())
                at = juce::jmax<std::int64_t> (0, clips[(std::size_t) sourceClip].start - clips[(std::size_t) sourceClip].offset);
            engine.editSong ([path, label, length, at] (Song& s) {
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
                clip.start = at;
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
            if (j.isSampleSong && j.sampleReq.acapella)
                text << "\nIt's under your vocal. Now say \"rap vocal\" or \"R&B vocal\" for a chain on your voice, or \"wild version\" for another beat.";
            else if (j.isSampleSong)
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
        queue.clear();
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
void MusicGen::create (acegen::SongRequest r) { impl->create (std::move (r)); }
void MusicGen::edit (const juce::File& f, acegen::EditRequest r, bool extend, const juce::String& lyrics) { impl->edit (f, std::move (r), extend, lyrics); }
void MusicGen::remix (const juce::File& f, acegen::RemixRequest r) { impl->remixSong (f, std::move (r)); }
void MusicGen::writeLyrics (acegen::SongRequest r, std::function<void (const juce::String&, const juce::String&)> ready) { impl->writeLyrics (std::move (r), std::move (ready)); }
int MusicGen::waiting() const { return (int) impl->queue.size(); }
double MusicGen::progress() const { return impl->job != nullptr ? impl->job->progress.load() : 0.0; }
juce::String MusicGen::doing() const
{
    if (impl->job == nullptr) return {};
    const std::lock_guard<std::mutex> l (impl->job->lock);
    return impl->job->phase;
}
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
