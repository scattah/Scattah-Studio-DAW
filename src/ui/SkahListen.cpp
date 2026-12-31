#include "ui/SkahListen.h"

#include "core/MixAnalysis.h"
#include "engine/AudioEngine.h"
#include "engine/Exporter.h"

#include <juce_audio_formats/juce_audio_formats.h>
#include <algorithm>
#include <atomic>

namespace lynx::skah
{
namespace
{
std::atomic<bool> busy { false };
// 1.4: asked while one listen is on (a beat that was just made is listened to on its own): it waits its turn. Message thread
std::vector<std::function<void()>> waiting;
void next()
{
    busy = false;
    if (waiting.empty()) return;
    auto go = std::move (waiting.front());
    waiting.erase (waiting.begin());
    go();
}

juce::var obj (std::initializer_list<std::pair<const char*, juce::var>> fields)
{
    auto* o = new juce::DynamicObject();
    for (const auto& [k, v] : fields) o->setProperty (k, v);
    return juce::var (o);
}

double r1 (double v) { return std::round (v * 10.0) / 10.0; }

juce::var bandsOf (const mixanalysis::Measures& m)
{
    return obj ({ { "sub_under_60hz", r1 (m.bands[0] * 100.0) }, { "low_60_250", r1 (m.bands[1] * 100.0) }, { "lowmid_250_2k", r1 (m.bands[2] * 100.0) },
                  { "highmid_2k_6k", r1 (m.bands[3] * 100.0) }, { "air_over_6k", r1 (m.bands[4] * 100.0) } });
}

struct Audio
{
    juce::String name;
    std::vector<float> l, r;
};

bool readFile (const juce::File& f, Audio& out, double& rate)
{
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (f));
    if (reader == nullptr || reader->lengthInSamples <= 0) return false;
    const auto n = (int) juce::jmin<juce::int64> (reader->lengthInSamples, (juce::int64) (reader->sampleRate * 600.0));
    juce::AudioBuffer<float> buf ((int) juce::jmax (1u, reader->numChannels), n);
    reader->read (&buf, 0, n, 0, true, true);
    rate = reader->sampleRate;
    out.l.assign (buf.getReadPointer (0), buf.getReadPointer (0) + n);
    const int rc = buf.getNumChannels() > 1 ? 1 : 0;
    out.r.assign (buf.getReadPointer (rc), buf.getReadPointer (rc) + n);
    return true;
}
} // namespace

bool listening() { return busy.load(); }

void listenForReport (AudioEngine& engine, bool pattern, int bars, std::function<void (std::shared_ptr<Heard>, juce::String error)> done)
{
    auto fail = [&done] (const juce::String& why) { if (done) done (nullptr, why); };
    if (busy.exchange (true))
    {
        if (waiting.size() >= 4) return fail ("I'm still listening to it: ask again in a moment");
        waiting.push_back ([&engine, pattern, bars, done] { listenForReport (engine, pattern, bars, done); });
        return;
    }

    auto song = engine.getSong();
    if (bars > 0 && ! song.playlist.empty())
    {
        // some of its bars say what it needs, in a part of the time: from its first hook (where everything plays), else from
        // its start. (1.4: it was from the start, which is an intro.) A clip that runs through that point keeps it at the start
        auto from = song.playlist.front().start;
        for (const auto& c : song.playlist)
            if (! c.muted) from = std::min (from, c.start);
        auto hook = from;
        for (const auto& c : song.playlist)
            if (! c.muted && c.kind == ClipKind::pattern && c.pattern >= 0 && c.pattern < (int) song.patterns.size()
                && juce::String (song.patterns[(std::size_t) c.pattern].name).containsIgnoreCase ("hook") && (hook == from || c.start < hook)) hook = c.start;
        bool through = false;
        for (const auto& c : song.playlist) through = through || (c.start < hook && c.start + c.length > hook);
        if (hook > from && ! through)
        {
            for (auto i = (int) song.playlist.size() - 1; i >= 0; --i)
                if (song.playlist[(std::size_t) i].start < hook) song.playlist.erase (song.playlist.begin() + i);
            for (auto& c : song.playlist) c.start -= hook;
            from = 0;
        }
        const auto to = from + (std::int64_t) bars * std::max<std::int64_t> (1, song.barTicks());
        for (auto i = (int) song.playlist.size() - 1; i >= 0; --i)
        {
            auto& c = song.playlist[(std::size_t) i];
            if (c.start >= to) song.playlist.erase (song.playlist.begin() + i);
            else if (c.start + c.length > to) c.length = to - c.start;
        }
    }
    bool anyClip = false;
    for (const auto& c : song.playlist) anyClip = anyClip || c.kind == ClipKind::pattern || c.kind == ClipKind::audio;
    exportopts::Options o;
    o.format = exportopts::Format::wav;
    o.wavBits = 32;
    o.sampleRate = 44100.0;
    o.dither = exportopts::DitherMode::none;
    o.tail = exportopts::TailMode::leave;
    o.maxTailSeconds = 3.0;
    o.range = pattern || ! anyClip ? exportopts::Range::pattern : exportopts::Range::song;
    o.stems = exportopts::Stems::channels;
    o.stemsIncludeMaster = true;
    o.showWhenDone = false;
    o.sections = false;
    o.moreFormats = 0;

    const auto folder = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("skah-listen-" + juce::Uuid().toString().substring (0, 10));
    folder.createDirectory();
    auto plan = std::make_shared<StemPlan> (planStemExport (song, o, folder.getChildFile ("mix_$track.wav")));
    if (plan->items.empty())
    {
        folder.deleteRecursively();
        fail ("there's nothing to render yet");
        return next();
    }
    // each stem's channel, by its name (the stems are the channels)
    std::vector<int> stemChannel;
    for (const auto& item : plan->items)
    {
        int at = -1;
        for (int ci = 0; ci < (int) song.channels.size() && at < 0; ++ci)
            if (juce::String (song.channels[(std::size_t) ci].name) == item.name && std::find (stemChannel.begin(), stemChannel.end(), ci) == stemChannel.end()) at = ci;
        stemChannel.push_back (item.track == 0 ? -1 : at);
    }
    const bool usedPattern = o.range == exportopts::Range::pattern;

    juce::Thread::launch (juce::Thread::Priority::low, [plan, folder, done, usedPattern, stemChannel] {
        std::vector<char> made (plan->items.size(), 0);
        runStemExport (
            *plan, [] (std::function<void()> f) { juce::MessageManager::callAsync (std::move (f)); }, [] { return false; }, [] (double) {},
            [] (const juce::String&) {}, [&made] (std::size_t i, bool ok, float) { if (ok && i < made.size()) made[i] = 1; }, false, false);

        Audio mix;
        std::vector<Audio> stems;
        std::vector<int> channelOf;
        double rate = 44100.0;
        bool haveMix = false;
        for (std::size_t i = 0; i < plan->items.size(); ++i)
        {
            if (made[i] == 0) continue;
            const auto& item = plan->items[i];
            Audio a;
            a.name = item.name;
            if (! readFile (item.file, a, rate)) continue;
            if (item.track == 0 && ! haveMix) { mix = std::move (a); haveMix = true; }
            else { stems.push_back (std::move (a)); channelOf.push_back (stemChannel[i]); }
        }
        folder.deleteRecursively();

        auto heard = std::make_shared<Heard>();
        heard->usedPattern = usedPattern;
        juce::String error;
        if (! haveMix) error = "the render failed";
        else
        {
            std::vector<mixanalysis::Signal> signals;
            std::vector<std::string> names;
            names.reserve (stems.size());
            for (const auto& s : stems) names.push_back (s.name.toStdString());
            for (std::size_t i = 0; i < stems.size(); ++i)
                signals.push_back ({ names[i], stems[i].l.data(), stems[i].r.data(), (long) stems[i].l.size() });
            heard->report = mixanalysis::analyze ({ "Mix", mix.l.data(), mix.r.data(), (long) mix.l.size() }, signals, rate);
            heard->seconds = (double) mix.l.size() / rate;
            for (std::size_t i = 0; i < stems.size(); ++i) heard->channelOf[names[i]] = channelOf[i];
        }
        juce::MessageManager::callAsync ([done, heard, error] {
            if (done) done (error.isEmpty() ? heard : nullptr, error);
            next(); // (after `done`: a mix that listens twice asks for its second listen in there, and waits like the others)
        });
    });
}

void listenToMix (AudioEngine& engine, bool pattern, std::function<void (juce::var, juce::String)> done, int bars)
{
    listenForReport (engine, pattern, bars, [done] (std::shared_ptr<Heard> heard, juce::String error) {
        juce::var result;
        juce::String text;
        if (heard == nullptr)
        {
            result = obj ({ { "error", error } });
            text = "I couldn't listen to the mix: " + error + ".";
        }
        else
        {
            const auto& report = heard->report;
            const bool usedPattern = heard->usedPattern;
            juce::Array<juce::var> channels, findings, clashes;
            for (const auto& m : report.stems)
                channels.add (obj ({ { "name", juce::String (m.name) }, { "lufs", r1 (m.lufs) }, { "peak_db", r1 (m.samplePeakDb) },
                                     { "low_end_share_under_150hz", r1 (m.lowShare150 * 100.0) }, { "bands_percent", bandsOf (m) } }));
            for (const auto& f : report.findings)
                findings.add (obj ({ { "priority", f.priority }, { "found", juce::String (f.what) }, { "fix", juce::String (f.fix) }, { "channel", juce::String (f.channel) }, { "auto_fix", juce::String (f.action) } }));
            for (const auto& s : report.spots)
                clashes.add (obj ({ { "leads", juce::String (s.a) }, { "makes_room", juce::String (s.b) }, { "region", juce::String (mixanalysis::regionName (s.region)) },
                                    { "around_hz", (int) std::lround (s.centreHz) }, { "overlap_percent", (int) std::lround (s.overlap * 100.0) } }));
            const auto& m = report.mix;
            result = obj ({ { "listened_to", usedPattern ? "the current pattern" : "the song" }, { "seconds", r1 (heard->seconds) },
                            { "summary", juce::String (report.summary) },
                            { "mix", obj ({ { "lufs", r1 (m.lufs) }, { "true_peak_dbtp", r1 (m.truePeakDb) }, { "crest_db", r1 (m.crestDb) },
                                            { "clipped_samples", (int) m.clipped }, { "stereo_correlation", std::round (m.correlation * 100.0) / 100.0 },
                                            { "side_vs_mid_db", r1 (m.sideDb) }, { "bands_percent", bandsOf (m) } }) },
                            { "channels", channels }, { "clashes", clashes }, { "findings", findings } });

            text << "I listened to " << (usedPattern ? "the pattern" : "the song") << ". " << juce::String (report.summary);
            int shown = 0;
            for (const auto& f : report.findings)
            {
                if (++shown > 4) break;
                text << "\n- " << juce::String (f.what) << " " << juce::String (f.fix);
            }
            if (report.findings.size() > 4) text << "\n(" << juce::String ((int) report.findings.size() - 4) << " smaller things too.)";
            if (! report.findings.empty()) text << "\n\nWant me to fix " << (report.findings.size() == 1 ? "it" : "these") << "? Say \"mix it\" (or \"mix it like UK drill\", \"like R&B\"...) and I'll do the EQ, compression and levels.";
        }
        if (done) done (result, text);
    });
}
} // namespace lynx::skah
