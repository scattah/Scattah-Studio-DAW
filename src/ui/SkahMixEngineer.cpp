#include "ui/SkahMixEngineer.h"

#include "core/Effects.h"
#include "core/MixEngineer.h"
#include "engine/AudioEngine.h"
#include "ui/SkahKnobs.h"
#include "ui/SkahListen.h"

#include <atomic>
#include <cmath>
#include <optional>

namespace lynx::skah
{
namespace
{
std::atomic<bool> busy { false };

juce::var obj (std::initializer_list<std::pair<const char*, juce::var>> fields)
{
    auto* o = new juce::DynamicObject();
    for (const auto& [k, v] : fields) o->setProperty (k, v);
    return juce::var (o);
}

double r1 (double v) { return std::round (v * 10.0) / 10.0; }

const juce::String tag = "Sk@H "; // the slots the mix engineer adds carry it in their title (and are replaced next time)

// the mix as it was, for A/B
struct MixState
{
    decltype (Song::mixer) mixer;
    std::vector<std::pair<int, float>> channels; // mixer track, volume
};
std::optional<MixState> before, after;
bool showingAfter = true;

MixState capture (const Song& s)
{
    MixState m;
    m.mixer = s.mixer;
    for (const auto& c : s.channels) m.channels.push_back ({ c.mixerTrack, c.volume });
    return m;
}

void restore (Song& s, const MixState& m)
{
    s.mixer = m.mixer;
    for (std::size_t i = 0; i < s.channels.size() && i < m.channels.size(); ++i)
    {
        s.channels[i].mixerTrack = m.channels[i].first;
        s.channels[i].volume = m.channels[i].second;
    }
}

std::array<float, 24> spectrumOf (const mixanalysis::Measures& m)
{
    std::array<float, 24> a {};
    for (int b = 0; b < 24; ++b) a[(std::size_t) b] = (float) m.spectrumDb[b];
    return a;
}

juce::String fmtDb (double db) { return juce::String (db, 1) + " dB"; }

// one slot of the chain, its knobs set by name in their real units (errors are kept, not fatal)
struct Slot
{
    EffectSlot slot;
    double bpm;
    juce::StringArray& problems;
    Slot (EffectKind k, const juce::String& title, double tempo, juce::StringArray& p) : slot (makeEffectSlot (k)), bpm (tempo), problems (p) { slot.title = (tag + title).toStdString(); }
    Slot& set (const juce::String& param, const juce::String& value, bool raw = false)
    {
        const int i = knobs::findParam (slot.kind, param);
        juce::String error;
        if (i < 0) problems.add (knobs::effectName (slot) + ": no knob \"" + param + "\"");
        else if (knobs::set (slot, i, value, bpm, error, raw).isEmpty()) problems.add (knobs::effectName (slot) + " " + param + ": " + error);
        return *this;
    }
};

// the free insert for a channel that shares one (or plays straight to the master)
int freeInsert (const Song& s)
{
    std::vector<char> used (s.mixer.size(), 0);
    for (const auto& c : s.channels)
        if (c.mixerTrack > 0 && c.mixerTrack < (int) used.size()) used[(std::size_t) c.mixerTrack] = 1;
    for (int i = 1; i < (int) s.mixer.size(); ++i)
        if (used[(std::size_t) i] == 0 && s.mixer[(std::size_t) i].effects.empty()) return i;
    return -1;
}

void applyPlan (Song& s, const mixeng::Plan& plan, const std::map<std::string, int>& channelOf, juce::StringArray& moves, juce::StringArray& problems)
{
    const double bpm = s.bpm;
    // every part on its own insert, named after it
    std::map<std::string, int> insertOf;
    for (const auto& m : plan.stems)
    {
        const auto it = channelOf.find (m.name);
        if (it == channelOf.end() || it->second < 0 || it->second >= (int) s.channels.size()) continue;
        auto& c = s.channels[(std::size_t) it->second];
        int shared = 0;
        for (const auto& o : s.channels) shared += o.mixerTrack == c.mixerTrack;
        if (c.mixerTrack <= 0 || c.mixerTrack >= (int) s.mixer.size() || shared > 1)
        {
            const int free = freeInsert (s);
            if (free < 0) { problems.add ("No free mixer insert for \"" + juce::String (m.name) + "\""); continue; }
            c.mixerTrack = free;
            auto& t = s.mixer[(std::size_t) free];
            t.name = m.name;
        }
        insertOf[m.name] = c.mixerTrack;
    }
    int kickInsert = -1;
    for (const auto& m : plan.stems)
        if (m.role == "kick" && insertOf.count (m.name)) kickInsert = insertOf[m.name];

    for (const auto& m : plan.stems)
    {
        if (! insertOf.count (m.name)) continue;
        auto& track = s.mixer[(std::size_t) insertOf[m.name]];
        // last time's Sk@H slots go; the person's own stay first in the chain
        std::vector<EffectSlot> chain;
        for (const auto& e : track.effects)
            if (! juce::String (e.title).startsWith (tag)) chain.push_back (e);

        // the EQ: up to 8 bands
        if (! m.eq.empty())
        {
            Slot eq (EffectKind::facetEq, "EQ", bpm, problems);
            int b = 1;
            for (const auto& band : m.eq)
            {
                if (b > 8) break;
                const auto n = juce::String (b);
                static const char* shapes[] = { "Bell", "Low Cut", "High Cut", "Low Shelf", "High Shelf" };
                eq.set (n + " Shape", shapes[(int) band.type]).set (n + " Freq", juce::String (band.hz, 0) + " Hz");
                if (band.type == mixeng::EqBand::lowCut || band.type == mixeng::EqBand::highCut) eq.set (n + " Slope", juce::String (band.slopeDb) + " dB");
                else eq.set (n + " Gain", fmtDb (band.db)).set (n + " Q", juce::String (band.q, 2));
                if (band.dynamicRangeDb < 0.0) eq.set (n + " Range", fmtDb (band.dynamicRangeDb)).set (n + " Threshold", fmtDb (band.dynamicThresholdDb));
                moves.add (juce::String (m.name) + ": " + juce::String (band.why));
                ++b;
            }
            chain.push_back (eq.slot);
        }
        // (1.4: an 808 that is driven already isn't driven again: twice is fizz)
        const bool driven = std::any_of (chain.begin(), chain.end(), [] (const EffectSlot& e) { return e.kind == EffectKind::ember; });
        if (m.saturation > 0.0 && ! driven)
        {
            Slot sat (EffectKind::ember, "Saturation", bpm, problems);
            sat.set ("Drive", juce::String (m.saturation * 0.45, 3), true);
            chain.push_back (sat.slot);
        }
        if (m.comp.on)
        {
            Slot comp (EffectKind::crestCompressor, m.comp.duckUnderKick ? "Duck" : "Comp", bpm, problems);
            comp.set ("Threshold", fmtDb (m.comp.thresholdDb)).set ("Ratio", juce::String (m.comp.ratio, 1) + ":1")
                .set ("Attack", juce::String (m.comp.attackMs, 1) + " ms").set ("Release", juce::String (m.comp.releaseMs, 0) + " ms");
            if (m.comp.duckUnderKick && kickInsert > 0)
            {
                comp.set ("External SC", "On");
                comp.slot.sidechain = kickInsert;
            }
            chain.push_back (comp.slot);
            moves.add (juce::String (m.name) + ": " + juce::String (m.comp.why));
        }
        if (m.deess)
        {
            Slot hush (EffectKind::hushDeEsser, "De-ess", bpm, problems);
            hush.set ("Frequency", juce::String (m.deessHz / 1000.0, 1) + " kHz");
            chain.push_back (hush.slot);
        }
        if (m.delay > 0.01)
        {
            Slot d (EffectKind::echoform, "Delay", bpm, problems);
            d.slot.mix = (float) m.delay;
            chain.push_back (d.slot);
        }
        if (m.reverb > 0.01)
        {
            Slot r (EffectKind::atrium, "Room", bpm, problems);
            r.slot.mix = (float) m.reverb;
            chain.push_back (r.slot);
        }
        while ((int) chain.size() > maxEffectSlots) chain.erase (chain.begin());
        track.effects = decltype (track.effects) (chain.begin(), chain.end());
        if (std::abs (m.levelDb) > 0.01)
        {
            const float g = juce::jlimit (0.05f, maxFaderGain, faderGain (track.volume) * juce::Decibels::decibelsToGain ((float) m.levelDb));
            track.volume = faderPosition (g);
        }
        for (const auto& w : m.why) moves.add (juce::String (m.name) + ": " + juce::String (w));
    }
}

juce::String masterStyle (const std::string& preset)
{
    if (preset.find ("Warm") != std::string::npos) return "warm";
    if (preset.find ("Balanced") != std::string::npos) return "balanced";
    return "loud";
}
} // namespace

bool mixing() { return busy.load(); }

void mixLike (AudioEngine& engine, ToolRunner tool, const juce::String& request, bool pattern, std::function<void (const juce::String&)> step,
              std::function<void (juce::var, juce::String, std::shared_ptr<MixCard>)> done)
{
    auto fail = [done] (const juce::String& why) { done (obj ({ { "error", why } }), "I couldn't mix it: " + why + ".", nullptr); };
    if (busy.exchange (true)) return fail ("I'm already mixing it");
    const auto& style = mixeng::findStyle (request.toStdString());
    step ("Listening to every part (" + juce::String (style.name) + " is the target)");
    listenForReport (engine, pattern, 8, [&engine, tool, step, done, fail, style, pattern] (std::shared_ptr<Heard> heard, juce::String error) {
        if (heard == nullptr) { busy = false; return fail (error); }
        auto plan = mixeng::plan (heard->report, style);
        step ("Found " + juce::String ((int) heard->report.spots.size()) + " clashes across " + juce::String ((int) heard->report.stems.size()) + " parts; writing the " + juce::String (style.name) + " mix");
        // A/B: the mix as it was before the first Sk@H mix of this round
        const auto& now = engine.getSong();
        before = capture (now);
        juce::StringArray moves, problems;
        step ("Routing each part to its own insert and dialling EQ, compression, saturation, de-essing, room and delay");
        engine.editSong ([&] (Song& s) { applyPlan (s, plan, heard->channelOf, moves, problems); });
        // 1.4: the effects changed how loud each part is: heard with them on, and put where the style wants it
        step ("Listening again with the effects on");
        auto first = std::make_shared<mixanalysis::Report> (heard->report);
        listenForReport (engine, pattern, 8, [&engine, tool, step, done, plan, moves, problems, first, pattern] (std::shared_ptr<Heard> on, juce::String) mutable {
        if (on != nullptr)
        {
            juce::Array<juce::var> parts;
            for (const auto& [name, db] : mixeng::settle (on->report, plan.style))
                if (const auto it = on->channelOf.find (name); it != on->channelOf.end() && it->second >= 0) parts.add (obj ({ { "channel", it->second }, { "db", db } }));
            if (! parts.isEmpty())
            {
                step ("Setting the levels");
                tool ("level_parts", obj ({ { "parts", parts } }));
            }
        }
        step ("Mastering: " + juce::String (plan.masterPreset));
        tool ("master_it", obj ({ { "style", masterStyle (plan.masterPreset) } }));
        step ("One last listen");
        listenForReport (engine, pattern, 8, [&engine, tool, done, plan, moves, problems, first] (std::shared_ptr<Heard> again, juce::String error2) {
            busy = false;
            auto card = std::make_shared<MixCard>();
            card->title = "Mixed like " + juce::String (plan.style.name);
            card->before = spectrumOf (first->mix);
            card->lufsBefore = (float) first->mix.lufs;
            card->clashesBefore = (int) first->spots.size();
            card->target = (float) plan.targetLufs;
            double lufs = first->mix.lufs, peak = first->mix.truePeakDb;
            if (again != nullptr)
            {
                card->after = spectrumOf (again->report.mix);
                card->clashesAfter = (int) again->report.spots.size();
                lufs = again->report.mix.lufs;
                peak = again->report.mix.truePeakDb;
                // what is still off (a compressor gives some of a fader's move back)
                juce::Array<juce::var> parts;
                for (const auto& [name, db] : mixeng::settle (again->report, plan.style))
                    if (const auto it = again->channelOf.find (name); it != again->channelOf.end() && it->second >= 0) parts.add (obj ({ { "channel", it->second }, { "db", db } }));
                if (! parts.isEmpty()) tool ("level_parts", obj ({ { "parts", parts } }));
                // the loudness to the style's target, on the limiter
                const double push = juce::jlimit (-8.0, 8.0, plan.targetLufs - lufs);
                if (std::abs (push) > 0.5)
                {
                    const auto r = tool ("master_gain", obj ({ { "db", r1 (push) } }));
                    if (! r.hasProperty ("error")) lufs += push * 0.85; // (a limiter gives back a little less than it's pushed)
                }
            }
            else card->after = card->before;
            card->lufsAfter = (float) lufs;
            card->peakAfter = (float) juce::jmin (-0.3, peak);
            after = capture (engine.getSong());
            showingAfter = true;
            for (int i = 0; i < moves.size() && card->moves.size() < 6; ++i) card->moves.add (moves[i]);

            juce::Array<juce::var> list;
            for (const auto& m : moves) list.add (m);
            juce::String text;
            text << "Mixed like " << juce::String (plan.style.name) << ": " << juce::String (plan.notes.front()) << "\n";
            text << "I made " << moves.size() << " moves across " << (int) plan.stems.size() << " parts (anchored on the " << juce::String (plan.anchor) << "):";
            for (int i = 0; i < juce::jmin (8, moves.size()); ++i) text << "\n- " << moves[i];
            if (moves.size() > 8) text << "\n(+" << (moves.size() - 8) << " more in the Mixer: every slot I added is named Sk@H.)";
            text << "\n\nLoudness " << juce::String (first->mix.lufs, 1) << " to about " << juce::String (lufs, 1) << " LUFS (target " << juce::String (plan.targetLufs, 0)
                 << "), clashes " << (int) first->spots.size() << " to " << card->clashesAfter << ". Say \"A/B\" to hear it against your mix, or \"undo the mix\".";
            if (! problems.isEmpty()) text << "\n(" << problems.size() << " knob" << (problems.size() > 1 ? "s" : "") << " I couldn't set: " << problems[0] << ")";
            juce::String err = error2;
            done (obj ({ { "style", juce::String (plan.style.name) }, { "moves", list }, { "lufs_before", r1 (first->mix.lufs) }, { "lufs_after", r1 (lufs) },
                         { "target_lufs", r1 (plan.targetLufs) }, { "clashes_before", card->clashesBefore }, { "clashes_after", card->clashesAfter },
                         { "could_not_set", problems.joinIntoString ("; ") }, { "second_listen_error", err } }),
                  text, card);
        });
        });
    });
}

juce::var compareMix (AudioEngine& engine, const juce::String& which)
{
    if (! before || ! after) return obj ({ { "error", "There's no Sk@H mix to compare yet: mix_like first" } });
    const auto w = which.toLowerCase();
    const bool wantAfter = w.startsWith ("a") ? true : w.startsWith ("b") || w.contains ("orig") || w.contains ("mine") ? false : ! showingAfter;
    engine.editSong ([&] (Song& s) { restore (s, wantAfter ? *after : *before); });
    showingAfter = wantAfter;
    return obj ({ { "playing", wantAfter ? "Sk@H's mix" : "your mix from before" } });
}
} // namespace lynx::skah
