#include "ui/SkahTools.h"

#include "engine/AudioEngine.h"
#include "engine/RemoteControl.h"
#include "engine/RemoteNotes.h"
#include "ui/SkahMusic.h"
#include "core/SynthPresets.h"
#include "core/ChainPresets.h"
#include "core/LynxTune.h"
#include "core/VocalPitch.h"
#include <map>
#include <set>

#include <cmath>
#include <stdexcept>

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

[[noreturn]] void fail (const juce::String& why) { throw std::runtime_error (why.toStdString()); }

int intArg (const juce::var& input, const char* key, int fallback, int lo, int hi)
{
    const auto& v = input[key];
    if (v.isVoid() || v.isUndefined()) return fallback;
    if (! (v.isInt() || v.isInt64() || v.isDouble())) fail (juce::String (key) + " must be a number");
    return juce::jlimit (lo, hi, (int) std::lround ((double) v));
}

double numArg (const juce::var& input, const char* key, double fallback, double lo, double hi)
{
    const auto& v = input[key];
    if (v.isVoid() || v.isUndefined()) return fallback;
    if (! (v.isInt() || v.isInt64() || v.isDouble())) fail (juce::String (key) + " must be a number");
    return juce::jlimit (lo, hi, (double) v);
}

int requiredInt (const juce::var& input, const char* key)
{
    if (! input.hasProperty (key)) fail (juce::String (key) + " is required");
    return intArg (input, key, 0, 0, 1000000);
}

juce::String strArg (const juce::var& input, const char* key, const juce::String& fallback = {})
{
    return input.hasProperty (key) ? input[key].toString() : fallback;
}

juce::var schema (juce::var properties, juce::StringArray required)
{
    juce::Array<juce::var> req;
    for (const auto& r : required) req.add (r);
    return obj ({ { "type", "object" }, { "properties", properties }, { "required", req } });
}

juce::var prop (const char* type, const char* description)
{
    return obj ({ { "type", type }, { "description", description } });
}

juce::var tool (const char* name, const char* description, juce::var inputSchema)
{
    return obj ({ { "name", name }, { "description", description }, { "input_schema", inputSchema } });
}

// a full note object, as pattern.replace_notes wants it, from the few fields Sk@H writes
juce::var makeNote (std::int64_t start, std::int64_t length, int channel, int key, float velocity, bool slide)
{
    Note n;
    n.start = std::max<std::int64_t> (0, start);
    n.length = std::max<std::int64_t> (1, length);
    n.channel = channel;
    n.key = juce::jlimit (0, 127, key);
    n.velocity = juce::jlimit (0.0f, 1.0f, velocity);
    n.slide = slide;
    return remote_notes::toValue (n);
}

constexpr double tpb = music::ticksPerBeat;
} // namespace

Tools::Tools (AudioEngine& e) : engine (e), control (std::make_unique<LocalControl> (e)) {}
Tools::~Tools() = default;

juce::var Tools::call (const juce::String& op, const juce::var& args)
{
    const auto reply = control->call (op, args);
    if (! (bool) reply["ok"])
        fail (reply["error"].toString().isNotEmpty() ? reply["error"].toString() : juce::String ("The operation failed"));
    return reply["result"];
}

juce::var Tools::session()
{
    const auto s = call ("session.inspect", obj ({}));
    const auto barTicks = std::max<juce::int64> (1, (juce::int64) s["barTicks"]);
    juce::Array<juce::var> channels, patterns, clips;
    if (const auto* list = s["channels"].getArray())
        for (const auto& c : *list)
            channels.add (obj ({ { "channel", c["index"] }, { "name", c["name"] }, { "instrument", c["instrument"] },
                                 { "volume", c["volume"] }, { "pan", c["pan"] }, { "muted", c["muted"] }, { "mixer_track", c["mixer"] } }));
    if (const auto* list = s["patterns"].getArray())
        for (const auto& p : *list)
            patterns.add (obj ({ { "pattern", p["index"] }, { "name", p["name"] },
                                 { "bars", (double) (juce::int64) p["effectiveLengthTicks"] / (double) barTicks },
                                 { "notes", p["noteCount"] } }));
    if (const auto* list = s["playlist"].getArray())
        for (const auto& c : *list)
            if ((int) c["kind"] == 0)
                clips.add (obj ({ { "pattern", c["pattern"] }, { "track", c["track"] },
                                  { "start_bar", (double) (juce::int64) c["start"] / (double) barTicks },
                                  { "bars", (double) (juce::int64) c["length"] / (double) barTicks } }));
    return obj ({ { "bpm", s["bpm"] }, { "beats_per_bar", s["beatsPerBar"] }, { "playing", s["playing"] },
                  { "song_mode", s["songMode"] }, { "current_pattern", s["currentPattern"] },
                  { "channels", channels }, { "patterns", patterns }, { "playlist_pattern_clips", clips },
                  { "can_undo", s["canUndo"] } });
}

juce::var Tools::notesOf (int pattern)
{
    juce::Array<juce::var> all;
    juce::int64 offset = 0;
    for (;;)
    {
        const auto page = call ("pattern.notes", obj ({ { "index", pattern }, { "offset", offset }, { "limit", 256 } }));
        if (const auto* list = page["notes"].getArray())
            for (const auto& n : *list) all.add (n);
        if (! page.hasProperty ("nextOffset")) break;
        offset = (juce::int64) page["nextOffset"];
    }
    return all;
}

void Tools::replaceNotes (int pattern, const juce::Array<juce::var>& notes)
{
    if (notes.size() > 10000) fail ("A pattern can hold at most 10000 notes");
    call ("pattern.replace_notes", obj ({ { "index", pattern }, { "notes", notes } }));
}

juce::var Tools::writeNotes (int pattern, int channel, const juce::Array<juce::var>& added, bool replaceChannel)
{
    juce::Array<juce::var> notes;
    int kept = 0;
    if (const auto* existing = notesOf (pattern).getArray())
        for (const auto& n : *existing)
            if (! replaceChannel || (int) n["channel"] != channel) { notes.add (n); ++kept; }
    notes.addArray (added);
    replaceNotes (pattern, notes);
    return obj ({ { "pattern", pattern }, { "channel", channel }, { "notes_written", added.size() }, { "other_notes_kept", kept } });
}

namespace
{
// The song's key from its notes (Krumhansl-Schmuckler: each pitch class weighted by how long it sounds, against the
// major and minor key profiles). Channels whose notes sit on one or two pitches (drums) are left out.
struct KeyGuess
{
    int root = 0;
    bool minor = true;
    double confidence = 0.0;
    int notes = 0;
};

KeyGuess guessKey (const lynx::Song& song)
{
    static const double maj[12] { 6.35, 2.23, 3.48, 2.33, 4.38, 4.09, 2.52, 5.19, 2.39, 3.66, 2.29, 2.88 };
    static const double mnr[12] { 6.33, 2.68, 3.52, 5.38, 2.60, 3.53, 2.54, 4.75, 3.98, 2.69, 3.34, 3.17 };
    std::map<int, std::set<int>> pitchesOf;
    for (const auto& pat : song.patterns)
        for (const auto& n : pat.notes)
            if (! n.muted) pitchesOf[n.channel].insert (n.key);
    double w[12] {};
    KeyGuess g;
    for (const auto& pat : song.patterns)
        for (const auto& n : pat.notes)
        {
            if (n.muted || pitchesOf[n.channel].size() < 3) continue;
            w[((n.key % 12) + 12) % 12] += (double) std::max<std::int64_t> (n.length, 1);
            ++g.notes;
        }
    if (g.notes == 0) return g;
    auto corr = [&w] (const double* prof, int root) {
        double mx = 0, mp = 0;
        for (int i = 0; i < 12; ++i) mx += w[i], mp += prof[i];
        mx /= 12, mp /= 12;
        double num = 0, dx = 0, dp = 0;
        for (int i = 0; i < 12; ++i)
        {
            const auto x = w[(i + root) % 12] - mx, y = prof[i] - mp;
            num += x * y, dx += x * x, dp += y * y;
        }
        return dx > 0 && dp > 0 ? num / std::sqrt (dx * dp) : 0.0;
    };
    double best = -2;
    for (int r = 0; r < 12; ++r)
        for (int m = 0; m < 2; ++m)
            if (const auto c = corr (m ? mnr : maj, r); c > best) best = c, g.root = r, g.minor = m == 1;
    g.confidence = best;
    return g;
}

const char* const keyNames[12] { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };

int parseKeyName (juce::String k)
{
    k = k.trim().removeCharacters (" ");
    if (k.isEmpty()) return -1;
    static const int base[7] { 9, 11, 0, 2, 4, 5, 7 }; // A B C D E F G
    const auto c = juce::CharacterFunctions::toUpperCase (k[0]);
    if (c < 'A' || c > 'G') return -1;
    int r = base[c - 'A'];
    if (k.length() > 1 && k[1] == '#') ++r;
    else if (k.length() > 1 && k[1] == 'b') --r;
    return (r + 12) % 12;
}

// vocal::Scale for a scale word (chromatic when unknown or not given)
int parseScaleName (const juce::String& raw)
{
    const auto t = raw.trim().toLowerCase();
    if (t.contains ("harmonic")) return (int) lynx::vocal::Scale::harmonicMinor;
    if (t.contains ("melodic")) return (int) lynx::vocal::Scale::melodicMinor;
    if (t.contains ("pent") && t.contains ("min")) return (int) lynx::vocal::Scale::minorPentatonic;
    if (t.contains ("pent")) return (int) lynx::vocal::Scale::majorPentatonic;
    if (t.contains ("blues")) return (int) lynx::vocal::Scale::blues;
    if (t.contains ("dorian")) return (int) lynx::vocal::Scale::dorian;
    if (t.contains ("mixo")) return (int) lynx::vocal::Scale::mixolydian;
    if (t.contains ("min")) return (int) lynx::vocal::Scale::minor;
    if (t.contains ("maj")) return (int) lynx::vocal::Scale::major;
    return (int) lynx::vocal::Scale::chromatic;
}

// Key / Scale on every Scattah Tune in a mixer track
int setTuneKey (lynx::Song& s, int track, int root, int scale)
{
    if (track < 0 || track >= (int) s.mixer.size()) return 0;
    int n = 0;
    auto& t = s.mixer[(std::size_t) track];
    for (auto& slot : t.effects)
        if (slot.kind == lynx::EffectKind::lynxTune && slot.params.size() > (std::size_t) lynx::lynxtune::scale)
        {
            slot.params[(std::size_t) lynx::lynxtune::key] = (float) root / 11.0f;
            slot.params[(std::size_t) lynx::lynxtune::scale] = (float) scale / (float) (lynx::vocal::scaleCount - 1);
            ++n;
        }
    return n;
}
} // namespace

juce::var Tools::run (const juce::String& name, const juce::var& input)
{
    try
    {
        return runTool (name, input);
    }
    catch (const std::exception& e)
    {
        return obj ({ { "error", juce::String (e.what()) } });
    }
    catch (...)
    {
        return obj ({ { "error", "The tool failed" } });
    }
}

juce::var Tools::runTool (const juce::String& name, const juce::var& in)
{
    if (name == "get_session") return session();

    if (name == "find_instruments" || name == "find_effects")
    {
        const auto instruments = name == "find_instruments";
        const auto r = call (instruments ? "instrument.catalog" : "effect.catalog",
                             obj ({ { "query", strArg (in, "query") }, { "limit", 60 } }));
        juce::Array<juce::var> out;
        if (const auto* list = r[instruments ? "instruments" : "effects"].getArray())
            for (const auto& e : *list)
            {
                if (instruments && ! (bool) e["available"]) continue; // (only what can load on this computer)
                out.add (obj ({ { instruments ? "instrument_id" : "effect_id", e[instruments ? "instrumentId" : "effectId"] },
                                { "name", e["name"] }, { "type", e["type"] } }));
            }
        return obj ({ { instruments ? "instruments" : "effects", out }, { "total_matches", r["count"] } });
    }

    if (name == "set_instrument")
    {
        // another instrument (and/or Synth preset) on an existing channel: its notes stay
        const auto at = requiredInt (in, "channel");
        if (at >= (int) engine.getSong().channels.size()) fail ("No channel " + juce::String (at));
        if (in.hasProperty ("instrument_id"))
            call ("instrument.replace", obj ({ { "channelIndex", at }, { "instrumentId", strArg (in, "instrument_id") } }));
        if (in.hasProperty ("name"))
            engine.editSong ([at, name = strArg (in, "name").toStdString()] (Song& s) {
                if (at < (int) s.channels.size()) s.channels[(std::size_t) at].name = name;
            });
        juce::String presetApplied;
        if (const auto preset = strArg (in, "preset"); preset.isNotEmpty())
        {
            if (engine.getSong().channels[(std::size_t) at].instrument != InstrumentKind::synth)
                fail ("preset needs the built-in Synth instrument on that channel");
            bool found = false;
            for (const auto& [presetName, settings] : synthPresets())
                if (juce::String (presetName).equalsIgnoreCase (preset))
                {
                    found = true;
                    presetApplied = presetName;
                    engine.editSong ([at, settings = settings] (Song& s) {
                        if (at < (int) s.channels.size()) s.channels[(std::size_t) at].synth = settings;
                    });
                    break;
                }
            if (! found) fail ("Unknown Synth preset: " + preset);
        }
        return obj ({ { "channel", at }, { "name", juce::String (engine.getSong().channels[(std::size_t) at].name) }, { "preset", presetApplied } });
    }

    if (name == "add_instrument")
    {
        juce::var args = obj ({ { "instrumentId", strArg (in, "instrument_id") } });
        if (in.hasProperty ("name")) args.getDynamicObject()->setProperty ("name", strArg (in, "name"));
        call ("channel.create", args);
        const auto at = (int) engine.getSong().channels.size() - 1;
        juce::String presetApplied;
        if (const auto preset = strArg (in, "preset"); preset.isNotEmpty())
        {
            // (Synth's presets: core/SynthPresets.h; only on a channel that plays the built-in Synth)
            if (engine.getSong().channels[(std::size_t) at].instrument != InstrumentKind::synth)
                fail ("preset needs the built-in Synth instrument (the channel was added without it)");
            bool found = false;
            for (const auto& [presetName, settings] : synthPresets())
                if (juce::String (presetName).equalsIgnoreCase (preset))
                {
                    found = true;
                    presetApplied = presetName;
                    engine.editSong ([at, settings = settings] (Song& s) {
                        if (at < (int) s.channels.size()) s.channels[(std::size_t) at].synth = settings;
                    });
                    break;
                }
            if (! found) fail ("Unknown Synth preset: " + preset + " (808 Bass, Reese Bass, Lead, Supersaw, Pad, Pluck, Bell)");
        }
        const auto s = session();
        auto r = obj ({ { "channel", at }, { "name", s["channels"][at]["name"] } });
        if (presetApplied.isNotEmpty()) r.getDynamicObject()->setProperty ("preset", presetApplied);
        return r;
    }

    if (name == "set_swing")
    {
        const auto amount = (float) numArg (in, "amount", 0.0, 0.0, 1.0);
        engine.editSong ([amount] (Song& s) { s.swing = amount; });
        return obj ({ { "swing", amount } });
    }

    if (name == "set_tempo")
    {
        const auto r = call ("tempo.set", obj ({ { "bpm", numArg (in, "bpm", 140.0, 20.0, 999.0) } }));
        return obj ({ { "bpm", r["bpm"] } });
    }

    if (name == "new_pattern")
    {
        const auto barTicks = std::max<std::int64_t> (1, engine.getSong().barTicks());
        const auto bars = intArg (in, "bars", 0, 0, 999);
        juce::var args = obj ({ { "lengthTicks", (juce::int64) bars * barTicks } });
        if (in.hasProperty ("name")) args.getDynamicObject()->setProperty ("name", strArg (in, "name"));
        const auto r = call ("pattern.create", args);
        return obj ({ { "pattern", r["index"] }, { "name", r["name"] }, { "bars", bars } });
    }

    if (name == "write_drums")
    {
        const auto pattern = requiredInt (in, "pattern");
        const auto channel = requiredInt (in, "channel");
        const auto steps = strArg (in, "steps");
        if (music::stepCount (steps) == 0) fail ("steps is empty");
        const auto barTicks = std::max<std::int64_t> (1, engine.getSong().barTicks());
        const auto stepsPerBar = (int) std::max<std::int64_t> (1, barTicks / music::ticksPerStep);
        const auto bars = intArg (in, "bars", 0, 0, 256);
        const auto total = bars > 0 ? bars * stepsPerBar : 0;
        const auto key = in.hasProperty ("note") ? music::parseNote (strArg (in, "note")).value_or (60) : 60;
        const auto offset = (std::int64_t) std::llround (numArg (in, "start_beat", 0.0, 0.0, 100000.0) * tpb);
        const auto scale = (float) numArg (in, "velocity", 1.0, 0.05, 1.0);
        juce::Array<juce::var> notes;
        for (const auto& h : music::drumSteps (steps, total, true))
            notes.add (makeNote (offset + h.start, h.length, channel, key, h.velocity * scale, false));
        return writeNotes (pattern, channel, notes, strArg (in, "mode", "replace") != "add");
    }

    if (name == "write_notes")
    {
        const auto pattern = requiredInt (in, "pattern");
        const auto channel = requiredInt (in, "channel");
        const auto* list = in["notes"].getArray();
        if (list == nullptr) fail ("notes must be a list");
        juce::Array<juce::var> notes;
        for (const auto& n : *list)
        {
            const auto key = n["note"].isString() ? music::parseNote (n["note"].toString())
                           : (n["note"].isInt() || n["note"].isDouble()) ? std::optional<int> ((int) n["note"]) : std::nullopt;
            if (! key) fail ("Not a note: " + n["note"].toString() + " (write names like C3, F#4, Bb2, or MIDI numbers)");
            const auto start = (std::int64_t) std::llround (numArg (n, "start", 0.0, 0.0, 100000.0) * tpb);
            const auto length = (std::int64_t) std::llround (numArg (n, "length", 0.25, 1.0 / 64.0, 1024.0) * tpb);
            notes.add (makeNote (start, length, channel, *key, (float) numArg (n, "velocity", 0.8, 0.05, 1.0), (bool) n["slide"]));
        }
        return writeNotes (pattern, channel, notes, strArg (in, "mode", "replace") != "add");
    }

    if (name == "write_chords")
    {
        const auto pattern = requiredInt (in, "pattern");
        const auto channel = requiredInt (in, "channel");
        const auto* list = in["chords"].getArray();
        if (list == nullptr || list->isEmpty()) fail ("chords must be a non-empty list");
        const auto octave = intArg (in, "octave", 4, 1, 7);
        const auto rhythm = strArg (in, "rhythm", "sustain");
        const auto velocity = (float) numArg (in, "velocity", 0.7, 0.05, 1.0);
        auto at = (std::int64_t) std::llround (numArg (in, "start_beat", 0.0, 0.0, 100000.0) * tpb);
        const auto repeats = intArg (in, "repeat", 1, 1, 64);
        juce::Array<juce::var> notes;
        for (int pass = 0; pass < repeats; ++pass)
            for (const auto& c : *list)
            {
                const auto symbol = c["chord"].toString();
                const auto chord = music::chordNotes (symbol, octave);
                if (! chord) fail ("Not a chord this reads: " + symbol);
                const auto span = (std::int64_t) std::llround (numArg (c, "beats", 4.0, 0.25, 64.0) * tpb);
                if (rhythm == "sustain")
                    for (const auto k : *chord) notes.add (makeNote (at, span - 10, channel, k, velocity, false));
                else if (rhythm == "stabs" || rhythm == "offbeat" || rhythm == "pulse8")
                {
                    // stabs: on the beat; offbeat: on the 'and'; pulse8: every eighth
                    const auto every = rhythm == "pulse8" ? (std::int64_t) (tpb / 2) : (std::int64_t) tpb;
                    const auto shift = rhythm == "offbeat" ? (std::int64_t) (tpb / 2) : 0;
                    for (std::int64_t t = at + shift; t < at + span; t += every)
                        for (const auto k : *chord) notes.add (makeNote (t, every / 2, channel, k, velocity, false));
                }
                else if (rhythm == "arp_up" || rhythm == "arp_updown")
                {
                    std::vector<int> order (chord->begin(), chord->end());
                    if (rhythm == "arp_updown")
                        for (int i = (int) chord->size() - 2; i > 0; --i) order.push_back ((*chord)[(std::size_t) i]);
                    const auto step = (std::int64_t) music::ticksPerStep; // 16ths
                    std::size_t i = 0;
                    for (std::int64_t t = at; t < at + span; t += step, ++i)
                        notes.add (makeNote (t, step, channel, order[i % order.size()], velocity, false));
                }
                else fail ("rhythm must be sustain, stabs, offbeat, pulse8, arp_up or arp_updown");
                at += span;
            }
        return writeNotes (pattern, channel, notes, strArg (in, "mode", "replace") != "add");
    }

    if (name == "get_notes")
    {
        const auto pattern = requiredInt (in, "pattern");
        const auto only = in.hasProperty ("channel") ? intArg (in, "channel", -1, 0, 100000) : -1;
        juce::Array<juce::var> out;
        if (const auto* list = notesOf (pattern).getArray())
            for (const auto& n : *list)
            {
                if (only >= 0 && (int) n["channel"] != only) continue;
                if (out.size() >= 400) break;
                out.add (obj ({ { "channel", n["channel"] }, { "note", music::noteName ((int) n["key"]) },
                                { "start", (double) (juce::int64) n["start"] / tpb }, { "length", (double) (juce::int64) n["length"] / tpb },
                                { "velocity", n["velocity"] }, { "slide", n["slide"] } }));
            }
        return obj ({ { "pattern", pattern }, { "notes", out } });
    }

    if (name == "clear_notes")
    {
        const auto pattern = requiredInt (in, "pattern");
        if (! in.hasProperty ("channel"))
        {
            replaceNotes (pattern, {});
            return obj ({ { "pattern", pattern }, { "cleared", "all channels" } });
        }
        return writeNotes (pattern, requiredInt (in, "channel"), {}, true);
    }

    if (name == "mix")
    {
        const auto isMixer = in.hasProperty ("mixer_track");
        juce::var args = obj ({ { "index", requiredInt (in, isMixer ? "mixer_track" : "channel") } });
        auto* p = args.getDynamicObject();
        if (in.hasProperty ("volume")) p->setProperty ("volume", numArg (in, "volume", 0.78, 0.0, 1.0));
        if (in.hasProperty ("pan")) p->setProperty ("pan", numArg (in, "pan", 0.0, -1.0, 1.0));
        if (in.hasProperty ("muted")) p->setProperty ("muted", (bool) in["muted"]);
        if (isMixer && in.hasProperty ("solo")) p->setProperty ("solo", (bool) in["solo"]);
        call (isMixer ? "mixer.set" : "channel.set", args);
        return obj ({ { "changed", true } });
    }

    if (name == "add_effect")
    {
        call ("effect.load", obj ({ { "mixerIndex", requiredInt (in, "mixer_track") }, { "effectId", strArg (in, "effect_id") } }));
        return obj ({ { "added", true }, { "mixer_track", in["mixer_track"] } });
    }

    if (name == "detect_key")
    {
        const auto g = guessKey (engine.getSong());
        if (g.notes == 0) return obj ({ { "key", "unknown" }, { "reason", "No melodic notes in the song yet" } });
        return obj ({ { "key", juce::String (keyNames[g.root]) + (g.minor ? " minor" : " major") }, { "root", keyNames[g.root] },
                      { "scale", g.minor ? "minor" : "major" }, { "confidence", std::round (g.confidence * 100.0) / 100.0 }, { "notes_read", g.notes } });
    }

    if (name == "list_presets")
    {
        const auto cat = strArg (in, "category");
        juce::Array<juce::var> out;
        for (const auto& p : chains::factory())
            if (cat.isEmpty() || cat.equalsIgnoreCase (p.category))
                out.add (obj ({ { "name", p.name }, { "category", p.category }, { "description", p.description } }));
        return obj ({ { "presets", out } });
    }

    if (name == "vocal_preset" || name == "autopitch" || name == "master_it")
    {
        juce::String preset;
        int track = 0;
        if (name == "master_it")
        {
            const auto style = strArg (in, "style", "loud").toLowerCase();
            preset = style.startsWith ("bal") ? "Master Balanced" : style.startsWith ("warm") ? "Master Warm" : "Master Loud";
        }
        else
        {
            track = requiredInt (in, "mixer_track");
            if (track == 0) fail ("Mixer track 0 is the master; put vocal presets on the insert the vocal plays through");
            if (name == "autopitch")
            {
                const auto style = strArg (in, "style", "classic").toLowerCase();
                preset = style.contains ("hard") || style.contains ("rap") || style.contains ("snap") ? "AutoPitch Hard"
                         : style.contains ("robot") ? "AutoPitch Robot"
                         : style.contains ("harm") ? "AutoPitch Big Harmony"
                         : style.contains ("duet") || style.contains ("double") ? "AutoPitch Duet"
                         : style.contains ("nat") || style.contains ("soft") || style.contains ("gentle") ? "AutoPitch Natural"
                                                                                                          : "AutoPitch Classic";
            }
            else
                preset = strArg (in, "preset");
        }
        const auto* p = chains::find (preset.toStdString());
        if (p == nullptr) fail ("No preset called '" + preset + "' (list_presets shows them)");
        // the key: given, or read from the song's notes (chromatic, the nearest note, when the song has none yet)
        int root = 0, scale = (int) vocal::Scale::chromatic;
        juce::String keyText = "any key (nearest note)";
        const auto keyArg = strArg (in, "key");
        if (parseKeyName (keyArg) >= 0)
        {
            root = parseKeyName (keyArg);
            const auto minorHint = keyArg.endsWithIgnoreCase ("m") || keyArg.containsIgnoreCase ("min");
            const auto scaleArg = strArg (in, "scale", minorHint ? "minor" : "major");
            scale = parseScaleName (scaleArg);
            keyText = juce::String (keyNames[root]) + " " + scaleArg;
        }
        else if (const auto g = guessKey (engine.getSong()); g.notes > 0 && g.confidence > 0.5)
        {
            root = g.root, scale = (int) (g.minor ? vocal::Scale::minor : vocal::Scale::major);
            keyText = juce::String (keyNames[root]) + (g.minor ? " minor (from your notes)" : " major (from your notes)");
        }
        bool ok = false;
        int tunes = 0;
        engine.editSong ([&] (Song& s) {
            if (track >= (int) s.mixer.size()) return;
            ok = chains::apply (s, track, *p);
            if (ok) tunes = setTuneKey (s, track, root, scale);
        });
        if (! ok) fail ("Mixer track " + juce::String (track) + " doesn't exist");
        auto r = obj ({ { "mixer_track", track }, { "preset", preset }, { "effects", (int) p->steps.size() } });
        if (tunes > 0) r.getDynamicObject()->setProperty ("tuned_to", keyText);
        return r;
    }

    if (name == "arrange")
    {
        const auto* list = in["clips"].getArray();
        if (list == nullptr || list->isEmpty()) fail ("clips must be a non-empty list");
        const auto barTicks = std::max<std::int64_t> (1, engine.getSong().barTicks());
        juce::Array<juce::var> edits;
        if ((bool) in["clear_existing"])
        {
            const auto view = call ("playlist.inspect", obj ({ { "limit", 1000 } }));
            if (const auto* clips = view["clips"].getArray())
                for (const auto& c : *clips)
                    if (c["kind"].toString() == "pattern" || (c["kind"].isInt() && (int) c["kind"] == 0))
                        edits.add (obj ({ { "action", "remove" }, { "clipId", c["clipId"] } }));
        }
        for (const auto& c : *list)
            edits.add (obj ({ { "action", "add" }, { "kind", "pattern" }, { "pattern", requiredInt (c, "pattern") },
                              { "track", intArg (c, "track", 0, 0, 499) },
                              { "start", (juce::int64) std::llround (numArg (c, "start_bar", 0.0, 0.0, 10000.0) * (double) barTicks) },
                              { "length", (juce::int64) std::llround (numArg (c, "bars", 4.0, 0.25, 10000.0) * (double) barTicks) } }));
        // (128 edits a request)
        for (int i = 0; i < edits.size(); i += 128)
        {
            juce::Array<juce::var> chunk;
            for (int j = i; j < std::min (i + 128, edits.size()); ++j) chunk.add (edits[j]);
            call ("playlist.edit", obj ({ { "edits", chunk } }));
        }
        return obj ({ { "clips_added", list->size() } });
    }

    if (name == "play")
    {
        const auto song = strArg (in, "what", "pattern") == "song";
        const auto pattern = in.hasProperty ("pattern") ? intArg (in, "pattern", 0, 0, 100000) : -1;
        engine.stop();
        engine.editSong ([song, pattern] (Song& s) {
            s.mode = song ? PlayMode::song : PlayMode::pattern;
            if (pattern >= 0 && pattern < (int) s.patterns.size()) s.currentPattern = pattern;
        }, false);
        call ("transport.play", obj ({}));
        return obj ({ { "playing", true }, { "mode", song ? "song" : "pattern" } });
    }

    if (name == "stop")
    {
        call ("transport.stop", obj ({}));
        return obj ({ { "playing", false } });
    }

    if (name == "undo")
    {
        const auto steps = intArg (in, "steps", 1, 1, 50);
        int done = 0;
        for (; done < steps; ++done)
            if (! (bool) call ("history.undo", obj ({}))["changed"]) break;
        return obj ({ { "undone", done } });
    }

    fail ("Unknown tool: " + name);
}

juce::String Tools::describe (const juce::String& name, const juce::var& in)
{
    const auto pattern = in.hasProperty ("pattern") ? " in pattern " + in["pattern"].toString() : juce::String();
    if (name == "get_session") return "Looking at the session";
    if (name == "find_instruments") return "Looking for instruments: " + in["query"].toString();
    if (name == "find_effects") return "Looking for effects: " + in["query"].toString();
    if (name == "add_instrument") return "Adding " + (in.hasProperty ("name") ? in["name"].toString() : juce::String ("an instrument"));
    if (name == "set_tempo") return "Setting the tempo to " + in["bpm"].toString() + " BPM";
    if (name == "set_swing") return "Setting the swing";
    if (name == "set_instrument") return "Changing the sound on channel " + in["channel"].toString();
    if (name == "new_pattern") return "Making a new pattern" + (in.hasProperty ("name") ? ": " + in["name"].toString() : juce::String());
    if (name == "write_drums") return "Programming drums on channel " + in["channel"].toString() + pattern;
    if (name == "write_notes") return "Writing notes on channel " + in["channel"].toString() + pattern;
    if (name == "write_chords") return "Writing chords on channel " + in["channel"].toString() + pattern;
    if (name == "get_notes") return "Reading the notes" + pattern;
    if (name == "clear_notes") return "Clearing notes" + pattern;
    if (name == "mix") return "Mixing";
    if (name == "add_effect") return "Adding an effect on mixer track " + in["mixer_track"].toString();
    if (name == "arrange") return "Arranging the song on the Playlist";
    if (name == "detect_key") return "Finding the song's key";
    if (name == "list_presets") return "Looking at the vocal and mix presets";
    if (name == "autopitch") return "Putting AutoPitch (" + (in.hasProperty ("style") ? in["style"].toString() : juce::String ("classic")) + ") on mixer track " + in["mixer_track"].toString();
    if (name == "vocal_preset") return "Loading " + in["preset"].toString() + " on mixer track " + in["mixer_track"].toString();
    if (name == "master_it") return "Mastering the beat (" + (in.hasProperty ("style") ? in["style"].toString() : juce::String ("loud")) + ")";
    if (name == "play") return in["what"].toString() == "song" ? juce::String ("Playing the song") : juce::String ("Playing the pattern");
    if (name == "stop") return "Stopping playback";
    if (name == "undo") return "Undoing";
    return name;
}

juce::var Tools::definitions()
{
    auto noteItem = schema (obj ({
        { "note", obj ({ { "type", juce::Array<juce::var> { "string", "integer" } }, { "description", "Note name like C3, F#4, Bb2 (C4 = middle C), or a MIDI number" } }) },
        { "start", prop ("number", "Start in beats from the pattern's start (a beat = a quarter note; 0.25 = one 16th)") },
        { "length", prop ("number", "Length in beats") },
        { "velocity", prop ("number", "0.05 to 1 (default 0.8)") },
        { "slide", prop ("boolean", "Glide into this note from the previous one without retriggering (808 slides)") } }),
        { "note", "start", "length" });
    auto modeProp = obj ({ { "type", "string" }, { "enum", juce::Array<juce::var> { "replace", "add" } },
                           { "description", "replace (default): this channel's notes in the pattern are replaced; add: added to them" } });
    juce::Array<juce::var> tools {
        tool ("get_session", "The session as it is now: tempo, Channel Rack channels (instruments), patterns, Playlist clips, mixer routing. Call it first, and again after big changes.",
              schema (obj ({}), {})),
        tool ("find_instruments", "Search the instruments that can load on this computer (built-in synths, drum machines and installed plugins). Returns instrument_id values for add_instrument.",
              schema (obj ({ { "query", prop ("string", "Words to match, e.g. 'kick', '808', 'bass', 'keys', 'pad', 'drum'. Empty lists everything.") } }), {})),
        tool ("add_instrument", "Add a new Channel Rack channel with an instrument from find_instruments. Returns its channel index.",
              schema (obj ({ { "instrument_id", prop ("string", "An instrument_id from find_instruments, exactly") },
                             { "name", prop ("string", "The channel's name, e.g. 'Kick', '808', 'Hi-hat', 'Keys'") },
                             { "preset", prop ("string", "Only with the built-in 'Synth': its sound preset: '808 Bass', 'Reese Bass', 'Lead', 'Supersaw', 'Pad', 'Pluck' or 'Bell'") } }), { "instrument_id" })),
        tool ("set_instrument", "Put another instrument (from find_instruments) and/or a built-in Synth preset on an existing channel, keeping its notes; or rename it.",
              schema (obj ({ { "channel", prop ("integer", "Channel index") }, { "instrument_id", prop ("string", "An instrument_id from find_instruments") },
                             { "preset", prop ("string", "With the built-in Synth: '808 Bass', 'Reese Bass', 'Lead', 'Supersaw', 'Pad', 'Pluck' or 'Bell'") },
                             { "name", prop ("string", "A new channel name") } }), { "channel" })),
        tool ("set_tempo", "Set the song tempo.", schema (obj ({ { "bpm", prop ("number", "Beats per minute") } }), { "bpm" })),
        tool ("set_swing", "Set the song's swing (delays the off-beat 16ths, for boom bap, lo-fi, R&B, afrobeats bounce): 0 straight, 0.2-0.35 a light groove, 0.5+ heavy.",
              schema (obj ({ { "amount", prop ("number", "0 to 1") } }), { "amount" })),
        tool ("new_pattern", "Create a new pattern (a loop of notes for several channels, like FL Studio's patterns) and select it. Returns its index.",
              schema (obj ({ { "name", prop ("string", "e.g. 'Hook drums', 'Verse', 'Intro'") },
                             { "bars", prop ("integer", "Length in bars (e.g. 2, 4 or 8); 0 follows the notes") } }), {})),
        tool ("write_drums", "Program one drum channel of a pattern with a step pattern: one character per 16th note. x hit, X accent, o ghost (soft), - rest, r roll (two 32nds), t triplet (three hits), f four 64ths. '|' and spaces are ignored. The pattern repeats to fill `bars`. Example kick: 'x-----x-|--x-----'; trap hats: 'x-x-x-x-|x-x-rrx-|x-x-x-x-|x-txx-ff'.",
              schema (obj ({ { "pattern", prop ("integer", "Pattern index") }, { "channel", prop ("integer", "Channel index of the drum sound") },
                             { "steps", prop ("string", "The step string") }, { "bars", prop ("integer", "Bars to fill by repeating the steps (default: the steps' own length)") },
                             { "note", prop ("string", "The note to trigger (default C4; for a tuned 808 kick or a drum kit pad use its note)") },
                             { "velocity", prop ("number", "Overall level 0.05 to 1 (default 1)") },
                             { "start_beat", prop ("number", "Where the steps begin, in beats (default 0)") }, { "mode", modeProp } }),
                     { "pattern", "channel", "steps" })),
        tool ("write_notes", "Write melodic notes (melodies, 808 / bass lines with slides, counter-melodies) on one channel of a pattern.",
              schema (obj ({ { "pattern", prop ("integer", "Pattern index") }, { "channel", prop ("integer", "Channel index") },
                             { "notes", obj ({ { "type", "array" }, { "items", noteItem } }) }, { "mode", modeProp } }),
                     { "pattern", "channel", "notes" })),
        tool ("write_chords", "Write a chord progression on one channel of a pattern from chord symbols (C, Am, F#m7, Bbmaj7, G7, Dm9, Esus4, Cadd9, Bdim, Am7b5, C/E...), voiced close around `octave`.",
              schema (obj ({ { "pattern", prop ("integer", "Pattern index") }, { "channel", prop ("integer", "Channel index") },
                             { "chords", obj ({ { "type", "array" }, { "items", schema (obj ({ { "chord", prop ("string", "Chord symbol") },
                                                                                               { "beats", prop ("number", "How long, in beats (4 = one bar of 4/4)") } }), { "chord", "beats" }) } }) },
                             { "octave", prop ("integer", "Octave of the chord roots (default 4; 3 for darker, 5 for brighter)") },
                             { "rhythm", obj ({ { "type", "string" }, { "enum", juce::Array<juce::var> { "sustain", "stabs", "offbeat", "pulse8", "arp_up", "arp_updown" } },
                                                { "description", "sustain: held chords; stabs: on each beat; offbeat: on the 'and'; pulse8: every eighth; arp_up / arp_updown: 16th arpeggios" } }) },
                             { "velocity", prop ("number", "0.05 to 1 (default 0.7)") }, { "start_beat", prop ("number", "Where the progression begins, in beats (default 0)") },
                             { "repeat", prop ("integer", "Play the progression this many times in a row (default 1)") }, { "mode", modeProp } }),
                     { "pattern", "channel", "chords" })),
        tool ("get_notes", "Read the notes of a pattern (optionally one channel), to check or build on what is there.",
              schema (obj ({ { "pattern", prop ("integer", "Pattern index") }, { "channel", prop ("integer", "Only this channel") } }), { "pattern" })),
        tool ("clear_notes", "Remove the notes of a pattern: one channel, or all of them.",
              schema (obj ({ { "pattern", prop ("integer", "Pattern index") }, { "channel", prop ("integer", "Only this channel (omit: all)") } }), { "pattern" })),
        tool ("mix", "Set a Channel Rack channel's (channel) or a mixer track's (mixer_track) volume (0 to 1; 0.78 is the default level), pan (-1 left to 1 right), mute, or a mixer track's solo.",
              schema (obj ({ { "channel", prop ("integer", "Channel index") }, { "mixer_track", prop ("integer", "Mixer track index (0 = master)") },
                             { "volume", prop ("number", "0 to 1") }, { "pan", prop ("number", "-1 to 1") }, { "muted", prop ("boolean", "Mute") },
                             { "solo", prop ("boolean", "Solo (mixer tracks)") } }), {})),
        tool ("find_effects", "Search the audio effects that can load (EQ, compressor, reverb, delay, limiter, saturation...). Returns effect_id values for add_effect.",
              schema (obj ({ { "query", prop ("string", "Words to match, e.g. 'reverb', 'limiter', 'eq'") } }), {})),
        tool ("add_effect", "Load an effect onto a mixer track (0 = master).",
              schema (obj ({ { "mixer_track", prop ("integer", "Mixer track index") }, { "effect_id", prop ("string", "An effect_id from find_effects") } }), { "mixer_track", "effect_id" })),
        tool ("arrange", "Place patterns on the Playlist to build the song's structure (intro, hook, verse, bridge, outro).",
              schema (obj ({ { "clips", obj ({ { "type", "array" }, { "items", schema (obj ({
                                 { "pattern", prop ("integer", "Pattern index") }, { "start_bar", prop ("number", "Where it starts, in bars from the song's start (0 = bar 1)") },
                                 { "bars", prop ("number", "How long the clip is, in bars") }, { "track", prop ("integer", "Playlist track row (0 = the first)") } }),
                                 { "pattern", "start_bar", "bars" }) } }) },
                             { "clear_existing", prop ("boolean", "Remove the Playlist's pattern clips first (rebuild the arrangement)") } }), { "clips" })),
        tool ("play", "Start playback: a pattern on loop (what = pattern) or the whole arranged song (what = song).",
              schema (obj ({ { "what", obj ({ { "type", "string" }, { "enum", juce::Array<juce::var> { "pattern", "song" } } }) },
                             { "pattern", prop ("integer", "The pattern to loop (pattern mode)") } }), {})),
        tool ("stop", "Stop playback.", schema (obj ({}), {})),
        tool ("undo", "Undo the last change(s), as Ctrl/Cmd+Z does.", schema (obj ({ { "steps", prop ("integer", "How many steps (default 1)") } }), {})),
        tool ("detect_key", "Find the song's key (root and major / minor) from the notes already written. Use it before tuning vocals or writing a new part to match.",
              schema (obj ({}), {})),
        tool ("autopitch", "Sk@H AutoPitch: put pitch correction on a vocal's mixer track (the insert the vocal plays through, never 0). Styles: classic (smooth tuned vocal), hard (instant snap, modern rap), robot, harmony (octave and fifth singing along), duet (doubled, wide), natural (gentle, keeps vibrato). With no key it reads the key from the song's notes, or snaps to the nearest note.",
              schema (obj ({ { "mixer_track", prop ("integer", "Mixer track the vocal plays through") }, { "style", prop ("string", "classic, hard, robot, harmony, duet or natural") },
                             { "key", prop ("string", "Root note, e.g. 'C#' or 'F' (optional)") }, { "scale", prop ("string", "major, minor, harmonic minor, pentatonic, blues, dorian... (optional)") } }),
                      { "mixer_track" })),
        tool ("vocal_preset", "Load a ready-made effect chain on a mixer track: vocal chains (Rap Vocal, Trap Vocal, R&B Vocal, Lo-fi Vocal, Clear Voice, Radio Booth, Big Chorus, Whisper Air), AutoPitch chains, and chains for bass, drums, keys, guitar, lo-fi and space. list_presets shows them all. It replaces the track's effects.",
              schema (obj ({ { "mixer_track", prop ("integer", "Mixer track index (not 0)") }, { "preset", prop ("string", "The preset's exact name") },
                             { "key", prop ("string", "Root note for presets with tuning (optional)") }, { "scale", prop ("string", "Scale for presets with tuning (optional)") } }),
                      { "mixer_track", "preset" })),
        tool ("list_presets", "List the ready-made effect chains (name, category, description). Categories: Voice, AutoPitch, Master, Guitar, Bass, Drums, Keys, Lo-fi, Space.",
              schema (obj ({ { "category", prop ("string", "Only this category (optional)") } }), {})),
        tool ("master_it", "Master the beat: a glue compressor and a limiter into a -0.3 dB ceiling on the master track (replaces the master's effects). Styles: loud (ready to post), balanced (cleaner, a little louder), warm (full and warm).",
              schema (obj ({ { "style", prop ("string", "loud, balanced or warm") } }), {})),
    };
    return tools;
}
} // namespace lynx::skah
