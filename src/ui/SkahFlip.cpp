#include "ui/SkahFlip.h"

#include "core/KeyGuess.h"
#include "core/ProjectKey.h"
#include "core/TempoDetect.h"
#include "engine/AudioEngine.h"
#include "engine/SampleLibrary.h"
#include "ui/AudioToMidi.h"
#include "ui/StemExtract.h"

#include <deque>

namespace lynx::skah
{
namespace
{
juce::var obj (std::initializer_list<std::pair<const char*, juce::var>> fields)
{
    auto* o = new juce::DynamicObject();
    for (const auto& [k, v] : fields) o->setProperty (k, v);
    return juce::var (o);
}

// what a stem file holds, from its name ("<sample> - drums.wav" ...)
juce::String partOfStem (const juce::String& fileName)
{
    const auto n = fileName.toLowerCase();
    if (n.contains ("drum")) return "drums";
    if (n.contains ("bass")) return "bass";
    if (n.contains ("vocal") || n.contains ("voice")) return "melody";
    if (n.contains ("piano")) return "piano";
    if (n.contains ("guitar")) return "guitar";
    return "chords"; // "instruments" / "other"
}
} // namespace

struct Flip::Impl : std::enable_shared_from_this<Flip::Impl>
{
    AudioEngine& engine;
    ToolRunner run;
    Report say, activity;
    std::function<void (bool, const FlipResult&)> done;
    std::unique_ptr<juce::FileChooser> chooser;
    bool running = false, useStems = true, keepAudio = false;
    FlipResult result;
    struct Job
    {
        int clip = -1;
        juce::String part;
    };
    std::deque<Job> jobs;

    Impl (AudioEngine& e, ToolRunner r, Report s, Report a, std::function<void (bool, const FlipResult&)> d)
        : engine (e), run (std::move (r)), say (std::move (s)), activity (std::move (a)), done (std::move (d)) {}

    void fail (const juce::String& why)
    {
        running = false;
        jobs.clear();
        if (say) say (why);
        if (done) done (false, result);
    }

    std::optional<tempodetect::Result> tempoOf (const SampleData& data)
    {
        if (data.frames() < 2 || data.sampleRate <= 0.0) return std::nullopt;
        const auto r = tempodetect::detect (data.leftData(), data.isStereo() ? data.rightData() : nullptr, data.frames(), data.sampleRate);
        if (r.bpm <= 0.0 || r.confidence < 0.3) return std::nullopt;
        return r;
    }

    void start (bool chooseFile, bool stems, bool keep = false)
    {
        keepAudio = keep;
        if (running)
        {
            if (say) say ("A flip is already running. Say \"cancel\" if it got stuck.");
            return;
        }
        running = true;
        useStems = stems;
        result = {};
        jobs.clear();
        if (! chooseFile)
        {
            const auto& song = engine.getSong();
            for (int i = (int) song.playlist.size() - 1; i >= 0; --i)
            {
                const auto& c = song.playlist[(std::size_t) i];
                if (c.kind == ClipKind::audio && c.channel >= 0 && c.channel < (int) song.channels.size()
                    && ! song.channels[(std::size_t) c.channel].samplePath.empty())
                {
                    flipClip (i, false);
                    return;
                }
            }
            if (say) say ("There's no audio clip on your Playlist yet, so pick a file.");
        }
        chooser = std::make_unique<juce::FileChooser> ("Pick a sample for Sk@H to flip", juce::File::getSpecialLocation (juce::File::userMusicDirectory),
                                                        "*.wav;*.mp3;*.aif;*.aiff;*.flac;*.ogg;*.m4a");
        std::weak_ptr<Impl> weak = shared_from_this();
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [weak] (const juce::FileChooser& fc) {
            auto self = weak.lock();
            if (self == nullptr) return;
            const auto file = fc.getResult();
            if (file == juce::File())
            {
                self->fail ("No file picked. Say \"flip a sample\" when you're ready.");
                return;
            }
            self->addSample (file);
        });
    }

    void addSample (const juce::File& file)
    {
        if (! SampleLibrary::isSampleFile (file))
        {
            fail ("I can't read \"" + file.getFileName() + "\" as audio. Try a WAV, MP3, AIFF or FLAC.");
            return;
        }
        const auto data = engine.getSampleLibrary().load (file.getFullPathName());
        if (data == nullptr)
        {
            fail ("I couldn't open \"" + file.getFileName() + "\".");
            return;
        }
        if (activity) activity ("Finding the tempo");
        if (const auto tempo = tempoOf (*data))
        {
            result.bpm = std::round (tempo->bpm * 10.0) / 10.0;
            run ("set_tempo", obj ({ { "bpm", result.bpm } }));
        }
        // the sample on a track of its own, from bar 1, at the project's (now its own) tempo
        engine.stop();
        const auto seconds = (double) data->frames() / data->sampleRate;
        const auto bpm = engine.getSong().bpm;
        const auto length = juce::jmax<std::int64_t> (ppq / 4, (std::int64_t) (seconds * bpm / 60.0 * ppq));
        const auto path = file.getFullPathName().toStdString();
        const auto name = file.getFileNameWithoutExtension().toStdString();
        engine.editSong ([path, name, length] (Song& s) {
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
        });
        flipClip ((int) engine.getSong().playlist.size() - 1, true);
    }

    void flipClip (int clipIndex, bool tempoDone)
    {
        const auto& song = engine.getSong();
        const auto& clip = song.playlist[(std::size_t) clipIndex];
        const auto& channel = song.channels[(std::size_t) clip.channel];
        result.name = juce::File (juce::String::fromUTF8 (channel.samplePath.c_str())).getFileNameWithoutExtension();
        result.bars = (double) clip.length / (double) juce::jmax<std::int64_t> (1, song.barTicks());
        result.audioChannels.add (clip.channel);
        if (! tempoDone)
            if (const auto data = engine.getSampleLibrary().load (juce::String::fromUTF8 (channel.samplePath.c_str())))
                if (const auto tempo = tempoOf (*data); tempo && say)
                    say ("It sounds like " + juce::String (tempo->bpm, 1) + " BPM. (I'm leaving your project's tempo as it is, since the clip is already placed.)");

        if (useStems)
        {
            const auto before = (int) song.playlist.size();
            std::weak_ptr<Impl> weak = shared_from_this();
            if (say)
                say ("Splitting it into stems. Keep the four stems ticked in the window and click Extract. The first time it asks to download "
                     "the HT-Demucs model once (free); after that it all runs offline. It takes a minute or two on a laptop.");
            extractStemsFromClip (engine, clipIndex, [weak, before] {
                if (auto self = weak.lock()) self->stemsReady (before);
            });
            return;
        }
        // quick mode: the whole mix, three ways
        jobs.push_back ({ clipIndex, "drums" });
        jobs.push_back ({ clipIndex, "bass" });
        jobs.push_back ({ clipIndex, "chords" });
        jobs.push_back ({ clipIndex, "melody" });
        next();
    }

    void stemsReady (int firstNewClip)
    {
        if (! running) return;
        const auto& song = engine.getSong();
        for (int i = firstNewClip; i < (int) song.playlist.size(); ++i)
        {
            const auto& c = song.playlist[(std::size_t) i];
            if (c.kind != ClipKind::audio || c.channel < 0 || c.channel >= (int) song.channels.size()) continue;
            const auto file = juce::File (juce::String::fromUTF8 (song.channels[(std::size_t) c.channel].samplePath.c_str()));
            result.audioChannels.addIfNotAlreadyThere (c.channel);
            jobs.push_back ({ i, partOfStem (file.getFileNameWithoutExtension()) });
        }
        if (jobs.empty())
        {
            fail ("The stems didn't come back, so I stopped. Try again, or say \"quick flip\" to convert the whole sample without splitting it.");
            return;
        }
        // drums first, then the bass, the instruments, the vocal line
        std::stable_sort (jobs.begin(), jobs.end(), [] (const Job& a, const Job& b) {
            auto rank = [] (const juce::String& p) { return p == "drums" ? 0 : p == "bass" ? 1 : p == "melody" ? 3 : 2; };
            return rank (a.part) < rank (b.part);
        });
        next();
    }

    void next()
    {
        if (! running) return;
        if (jobs.empty())
        {
            finish();
            return;
        }
        const auto job = jobs.front();
        jobs.pop_front();
        const auto& song = engine.getSong();
        if (job.clip < 0 || job.clip >= (int) song.playlist.size())
        {
            next();
            return;
        }
        const auto channelsBefore = (int) song.channels.size();
        const auto patternsBefore = (int) song.patterns.size();
        if (activity) activity ("Turning the " + (job.part == "melody" ? juce::String ("vocal / lead line") : job.part) + " into MIDI");
        std::weak_ptr<Impl> weak = shared_from_this();
        auto after = [weak, job, channelsBefore, patternsBefore] {
            if (auto self = weak.lock())
            {
                self->converted (job, channelsBefore, patternsBefore);
                self->next();
            }
        };
        if (job.part == "drums")
        {
            convertClipToMidi (engine, job.clip, a2m::Mode::drums, after);
            return;
        }
        a2m::ConvertOptions o;
        o.channel = -1;
        o.quantize = false;
        if (job.part == "bass")
        {
            o.polyphonic = false;
            o.maxKey = useStems ? 64 : 52; // (the whole mix: only the low end is the bass)
        }
        else if (job.part == "melody")
        {
            o.polyphonic = false;
            o.minKey = useStems ? 40 : 60;
        }
        else
        {
            o.polyphonic = true;
            o.minKey = useStems ? 36 : 48;
            o.maxKey = 96;
        }
        convertClipToMidi (engine, job.clip, o, after);
    }

    void converted (const Job& job, int channelsBefore, int patternsBefore)
    {
        const auto& song = engine.getSong();
        for (int p = patternsBefore; p < (int) song.patterns.size(); ++p) result.patterns.addIfNotAlreadyThere (p);
        for (int c = channelsBefore; c < (int) song.channels.size(); ++c)
        {
            const auto name = juce::String (song.channels[(std::size_t) c].name).toLowerCase();
            if (job.part == "drums")
            {
                const auto which = name.contains ("kick") ? "kick" : name.contains ("snare") ? "snare" : name.contains ("hat") ? "hat" : "perc";
                result.parts["drums " + juce::String (which)] = c;
                continue;
            }
            // the remade sound
            auto part = job.part;
            if (result.parts.count (part) > 0) part = part + " 2";
            result.parts[part] = c;
            if (job.part == "bass")
                run ("set_instrument", obj ({ { "channel", c }, { "preset", "808 Bass" }, { "name", "808 (remake)" } }));
            else if (job.part == "melody")
                run ("set_instrument", obj ({ { "channel", c }, { "preset", "Lead" }, { "name", "Lead line (remake)" } }));
            else
            {
                // the instruments on keys when FL Keys can play here, else a pad / pluck
                juce::String keysId;
                if (job.part != "guitar")
                    if (const auto found = run ("find_instruments", obj ({ { "query", "FL Keys" } })); const auto* list = found["instruments"].getArray()) // (0.7.3: kept alive)
                        for (const auto& e : *list)
                            if (e["name"].toString() == "FL Keys") keysId = e["instrument_id"].toString();
                const auto label = job.part == "guitar" ? "Guitar (remake)" : job.part == "piano" ? "Piano (remake)" : "Keys (remake)";
                if (keysId.isNotEmpty())
                    run ("set_instrument", obj ({ { "channel", c }, { "instrument_id", keysId }, { "name", label } }));
                else
                    run ("set_instrument", obj ({ { "channel", c }, { "preset", job.part == "guitar" ? "Pluck" : "Pad" }, { "name", label } }));
            }
            break; // (one instrument channel per conversion)
        }
    }

    void finish()
    {
        running = false;
        if (result.parts.empty())
        {
            if (say) say ("I couldn't find notes in that sample. It may be too quiet or too noisy; try another one.");
            if (done) done (false, result);
            return;
        }
        result.keptAudio = keepAudio;
        if (keepAudio)
        {
            // the AI beat keeps playing; its stems' audio and the MIDI copy wait, muted, for the person
            if (activity) activity ("Keeping the AI beat playing; the MIDI copy is muted, ready to edit");
            for (int i = 1; i < result.audioChannels.size(); ++i)
                run ("mix", obj ({ { "channel", result.audioChannels[i] }, { "muted", true } }));
            for (const auto& [part, c] : result.parts)
                run ("mix", obj ({ { "channel", c }, { "muted", true } }));
        }
        else
        {
            if (activity) activity ("Muting the original so you hear the remake");
            for (auto c : result.audioChannels)
                run ("mix", obj ({ { "channel", c }, { "muted", true } }));
        }
        // the key, from the remade pitched parts only
        {
            const auto& song = engine.getSong();
            std::set<int> pitched;
            for (const auto& [part, c] : result.parts)
                if (! part.startsWith ("drums")) pitched.insert (c);
            keyguess::Histogram h;
            for (auto p : result.patterns)
                if (p >= 0 && p < (int) song.patterns.size())
                    for (const auto& n : song.patterns[(std::size_t) p].notes)
                        if (pitched.count (n.channel) > 0 && ! n.muted)
                        {
                            const auto w = (double) std::max<std::int64_t> (1, n.length);
                            h.weight[(std::size_t) (((n.key % 12) + 12) % 12)] += w;
                            h.total += w;
                            h.keys.push_back (n.key);
                        }
            const auto keys = keyguess::guess (h, 1);
            if (! keys.empty())
            {
                const auto scale = juce::String (projectkey::shortScaleName (keys.front().key.flScale));
                result.keyRoot = keys.front().key.root;
                result.keyMinor = scale.containsIgnoreCase ("minor");
                result.key = juce::String (projectkey::rootName (result.keyRoot)) + " " + (scale.isNotEmpty() ? scale : juce::String ("scale"));
            }
        }
        run ("play", obj ({ { "what", "song" } }));
        if (done) done (true, result);
    }
};

Flip::Flip (AudioEngine& e, ToolRunner r, Report s, Report a, std::function<void (bool, const FlipResult&)> d)
    : impl (std::make_shared<Impl> (e, std::move (r), std::move (s), std::move (a), std::move (d)))
{
}

Flip::~Flip()
{
    // (callbacks still pending find nothing: they hold weak pointers)
    impl->running = false;
}

void Flip::start (bool chooseFile, bool useStems, bool keepAudio) { impl->start (chooseFile, useStems, keepAudio); }
} // namespace lynx::skah
