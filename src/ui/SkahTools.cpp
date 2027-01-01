#include "ui/SkahTools.h"

#include "core/MixAnalysis.h"
#include "engine/AudioEngine.h"
#include "engine/RemoteControl.h"
#include "engine/RemoteNotes.h"
#include "ui/SkahMusic.h"
#include "ui/SkahGen.h"
#include "ui/SkahHooks.h"
#include "ui/AudioToMidi.h"
#include "ui/StemExtract.h"
#include "core/ClipLauncher.h"
#include "core/ActionSearch.h"
#include "core/ApexLimiter.h"
#include "core/MusicKnowledge.h"
#include "core/PluginKnowledge.h"
#include "core/IdeaLab.h"
#include "core/ProjectKey.h"
#include "ui/IdeaLab.h"
#include "core/ClipWarp.h"
#include "core/KeyFollow.h"
#include "core/TempoDetect.h"
#include "engine/SampleLibrary.h"
#include "core/SampleFlip.h"
#include "core/NativeEngines.h"
#include "core/LynxBanks.h"
#include "core/SessionDrummer.h"
#include "core/SynthPresets.h"
#include "core/WorldInstrument.h"
#include "core/ChainPresets.h"
#include "core/LynxTune.h"
#include "core/VocalPitch.h"
#include "core/Effects.h"
#include "ui/SkahKnobs.h"
#include "ui/SkahMixEngineer.h"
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
    const auto there = notesOf (pattern); // (0.8: kept alive while read, else the other channels' notes could be lost)
    if (const auto* existing = there.getArray())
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

    if (name == "music_knowledge")
    {
        // artists, genres, songs and the plugins people name (0.9)
        const auto query = strArg (in, "query").toStdString();
        const auto plugin = juce::String::fromUTF8 (plugins::lookup (query).c_str());
        const auto music = juce::String::fromUTF8 (knowledge::lookup (query).c_str());
        return obj ({ { "notes", plugin.isEmpty() ? music : knowledge::mentions (query).any() ? plugin + "\n" + music : plugin } });
    }

    if (name == "produce" || name == "analyze_mix") fail ("That needs Sk@H's chat window open");

    if (name == "do_action")
    {
        // find and run in one step (the small brain on this Mac): the best match that can run now
        const auto found = runTool ("find_action", obj ({ { "query", strArg (in, "query") } }));
        const auto* list = found["actions"].getArray();
        juce::var pick;
        for (const auto& a : *list)
            if (! a.hasProperty ("available_now")) { pick = a; break; }
        if (pick.isVoid()) fail ("\"" + (*list)[0]["name"].toString() + "\" can't run right now (it's greyed out)");
        auto r = runTool ("run_action", obj ({ { "id", pick["id"] }, { "confirm", in["confirm"] } }));
        juce::Array<juce::var> others;
        for (const auto& a : *list)
            if (a["id"] != pick["id"] && others.size() < 3) others.add (a["name"]);
        r.getDynamicObject()->setProperty ("keys", pick["keys"]);
        r.getDynamicObject()->setProperty ("other_matches", others);
        return r;
    }

    if (name == "find_action" || name == "run_action")
    {
        if (appHooks().paletteItems == nullptr) fail ("The app's actions aren't reachable here (no main window)");
        const auto items = appHooks().paletteItems();
        std::vector<actionsearch::Entry> entries;
        entries.reserve (items.size());
        for (const auto& it : items) entries.push_back (it.entry);
        if (name == "find_action")
        {
            juce::Array<juce::var> out;
            for (auto i : actionsearch::find (entries, strArg (in, "query").toStdString()))
            {
                const auto& e = entries[(std::size_t) i];
                if (e.kind == actionsearch::Kind::recent) continue; // (recent projects: opening one is the person's call)
                auto o = obj ({ { "id", juce::String (e.id) }, { "name", juce::String (e.text) }, { "where", juce::String (e.where) } });
                if (! e.keys.empty()) o.getDynamicObject()->setProperty ("keys", juce::String (e.keys));
                if (! e.state.empty()) o.getDynamicObject()->setProperty ("state", juce::String (e.state));
                if (! e.enabled) o.getDynamicObject()->setProperty ("available_now", false);
                out.add (o);
                if (out.size() >= 8) break;
            }
            if (out.isEmpty()) fail ("Nothing matches \"" + strArg (in, "query") + "\": try other words");
            return obj ({ { "actions", out } });
        }
        const auto id = strArg (in, "id").toStdString();
        for (const auto& it : items)
            if (it.entry.id == id)
            {
                if (it.entry.kind == actionsearch::Kind::recent) fail ("Opening a recent project is the person's call: ask them to open it from File > Open recent");
                const auto label = (juce::String (it.entry.text) + " " + juce::String (it.entry.id) + " " + juce::String (it.entry.where)).toLowerCase();
                bool risky = false;
                for (auto w : { "quit", "exit", "close", "new project", "new from template", "open", "revert", "delete", "clear", "remove all", "reset", "uninstall" })
                    risky = risky || label.contains (w);
                if (label.contains ("open") && (label.contains ("mixer") || label.contains ("piano") || label.contains ("browser") || label.contains ("playlist")
                                                || label.contains ("channel rack") || label.contains ("window") || label.contains ("settings")))
                    risky = false; // (opening a window is harmless)
                if (risky && ! (bool) in["confirm"])
                    fail ("\"" + juce::String (it.entry.text) + "\" can discard work: ask the person first, then call again with confirm true");
                if (! it.entry.enabled) fail ("\"" + juce::String (it.entry.text) + "\" can't run right now (it's greyed out in its menu)");
                if (it.run == nullptr || ! it.run()) fail ("\"" + juce::String (it.entry.text) + "\" didn't run");
                return obj ({ { "done", juce::String (it.entry.text) }, { "where", juce::String (it.entry.where) } });
            }
        fail ("No action has the id \"" + strArg (in, "id") + "\": use an id from find_action");
    }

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

    if (name == "session_drummer" || name == "world_instrument") // Scattah 0.8
    {
        const bool drums = name == "session_drummer";
        const auto wanted = strArg (in, drums ? "kit" : "instrument");
        const auto plain = [] (const juce::String& t) { return t.toLowerCase().retainCharacters ("abcdefghijklmnopqrstuvwxyz"); };
        int pick = -1;
        const auto count = drums ? drummer::kitCount : world::instrumentCount;
        for (int i = 0; i < count && pick < 0; ++i)
        {
            const auto own = plain (drums ? drummer::kitName (i) : world::instrumentName (i));
            if (own == plain (wanted) || (wanted.isNotEmpty() && (own.contains (plain (wanted)) || plain (wanted).contains (own))))
                pick = i;
        }
        if (pick < 0 && (wanted.isNotEmpty() || ! drums))
        {
            juce::StringArray all;
            for (int i = 0; i < count; ++i)
                all.add (drums ? drummer::kitName (i) : world::instrumentName (i));
            fail ("No such " + juce::String (drums ? "kit" : "instrument") + ": " + wanted + ". There is: " + all.joinIntoString (", "));
        }
        const auto kind = drums ? InstrumentKind::drummer : InstrumentKind::world;
        // the channel named, else (the drummer) the one already in the band, else a new one
        auto at = in.hasProperty ("channel") ? requiredInt (in, "channel") : -1;
        if (at < 0 && drums)
            for (int i = 0; i < (int) engine.getSong().channels.size() && at < 0; ++i)
                if (engine.getSong().channels[(std::size_t) i].instrument == kind)
                    at = i;
        if (at < 0)
        {
            const auto title = drums ? "Session Drummer" : "Scattah World";
            const auto found = runTool ("find_instruments", obj ({ { "query", title } }));
            juce::String id;
            if (const auto* list = found["instruments"].getArray())
                for (const auto& e : *list)
                    if (e["name"].toString() == title)
                        id = e["instrument_id"].toString();
            if (id.isEmpty()) fail (juce::String (title) + " is not available");
            call ("channel.create", obj ({ { "instrumentId", id }, { "name", juce::String (drums ? drummer::kitName (std::max (0, pick)) : world::instrumentName (pick)) } }));
            at = (int) engine.getSong().channels.size() - 1;
        }
        if (at >= (int) engine.getSong().channels.size() || engine.getSong().channels[(std::size_t) at].instrument != kind)
            fail ("Channel " + juce::String (at) + " is not a " + (drums ? "Session Drummer" : "Scattah World"));
        int written = 0;
        const auto percent = [&in] (const char* key, float now) { return in.hasProperty (key) ? (float) (numArg (in, key, 0.5, 0.0, 1.0) * 100.0) : now; };
        engine.editSong ([&] (Song& s) {
            auto& c = s.channels[(std::size_t) at];
            if (! drums)
            {
                world::setValue (c, world::p::instrument, (float) pick);
                c.name = world::instrumentName (pick);
                return;
            }
            namespace dp = drummer::p;
            if (pick >= 0)
            {
                drummer::setValue (c, dp::kit, (float) pick);
                c.name = drummer::kitName (pick);
            }
            drummer::setValue (c, dp::complexity, percent ("complexity", drummer::value (c, dp::complexity)));
            drummer::setValue (c, dp::intensity, percent ("intensity", drummer::value (c, dp::intensity)));
            drummer::setValue (c, dp::swing, percent ("swing", drummer::value (c, dp::swing)));
            drummer::setValue (c, dp::fills, percent ("fills", drummer::value (c, dp::fills)));
            if (in.hasProperty ("bars")) drummer::setValue (c, dp::bars, (float) intArg (in, "bars", 4, 1, 8));
            if ((bool) in["new_take"]) drummer::setValue (c, dp::take, (float) (((int) drummer::value (c, dp::take)) % 999 + 1));
            if ((bool) in["only_kit"]) return; // (Sk@H writes the notes itself)
            auto& pattern = in.hasProperty ("pattern") && requiredInt (in, "pattern") < (int) s.patterns.size() ? s.patterns[(std::size_t) requiredInt (in, "pattern")] : s.activePattern();
            const auto how = drummer::performanceOf (c);
            drummer::writeIntoPattern (pattern, how, at);
            for (const auto& n : pattern.notes) written += n.channel == at ? 1 : 0;
        });
        if (drums)
            return obj ({ { "channel", at }, { "kit", juce::String (engine.getSong().channels[(std::size_t) at].name) }, { "notes_written", written },
                          { "bars", drummer::performanceOf (engine.getSong().channels[(std::size_t) at]).bars }, { "tempo_it_likes", drummer::kitTempo (std::max (0, pick)) } });
        return obj ({ { "channel", at }, { "instrument", juce::String (world::instrumentName (pick)) }, { "good_note", music::noteName (world::comfortableKey (pick)) },
                      { "holds_notes", world::sustains (pick) } });
    }

    if (name == "find_sounds" || name == "set_sound")
    {
        // every preset of every built-in instrument, by words: "dark choir", "plucked santoor", "80s brass"
        struct Hit { InstrumentKind kind; int index; float gain; double score; const banks::Preset* preset; };
        struct Known { const char* id; int kind; const char* preset; float gain; };
        static const Known known[] {
#include "ui/SkahPalette.inc"
        };
        auto words = strArg (in, "sound").toLowerCase().trim();
        static const std::pair<const char*, const char*> same[] { { "electric piano", "rhodes" }, { "e-piano", "rhodes" }, { "keys", "rhodes" }, { "bells", "bell" }, { "glockenspiel", "bell" }, { "music box", "musicbox" },
            { "vibraphone", "vibes" }, { "steel drum", "steeldrum" }, { "steelpan", "steeldrum" }, { "horns", "brass" }, { "trumpet", "brass" }, { "violin", "strings" }, { "orchestra", "strings" }, { "vocals", "choir" },
            { "voices", "choir" }, { "bansuri", "flute" }, { "clavinet", "clav" }, { "santur", "santoor" }, { "baglama", "saz" }, { "synth lead", "lead" }, { "super saw", "supersaw" }, { "plucks", "pluck" }, { "pads", "pad" } };
        juce::String id;
        for (const auto& [a, b] : same)
            if (words.contains (a) && id.isEmpty()) id = b;
        for (const auto& k : known)
            if (id.isEmpty() && (" " + words + " ").contains (" " + juce::String (k.id) + " ")) id = k.id;
        std::vector<Hit> hits;
        const auto indexOf = [] (InstrumentKind kind, const juce::String& preset) {
            const auto& bank = banks::bankOf (kind);
            for (int i = 0; i < (int) bank.size(); ++i)
                if (preset.equalsIgnoreCase (juce::String (bank[(std::size_t) i].name))) return i;
            return -1;
        };
        juce::StringArray asked;
        asked.addTokens (words, " ,-", "");
        asked.removeEmptyStrings();
        for (const auto& k : known)
        {
            const auto kind = (InstrumentKind) k.kind;
            const auto i = indexOf (kind, k.preset);
            if (i < 0) continue;
            double score = id == k.id ? 6.0 : 0.0;
            const auto name = juce::String (k.preset).toLowerCase();
            for (const auto& w : asked) score += name.contains (w) ? 4.0 : 0.0;
            if (words == name) score += 20.0;
            for (const auto& t : banks::bankOf (kind)[(std::size_t) i].tags) // (0.9: "lead utopia", "pad 80s": the ones made for that sound first)
                for (const auto& w : asked) score += juce::String (t).equalsIgnoreCase (w) ? 3.0 : 0.0;
            if (kind == InstrumentKind::nova && asked.contains ("nova")) score += 8.0; // (0.10: Nova asked for by name)
            if (score > 0.0) hits.push_back ({ kind, i, k.gain, score, &banks::bankOf (kind)[(std::size_t) i] });
        }
        for (const auto kind : banks::kindsWithBanks()) // (all the others, by their names and tags)
        {
            if (kind == InstrumentKind::drummer) continue;
            const auto& bank = banks::bankOf (kind);
            for (int i = 0; i < (int) bank.size(); ++i)
            {
                if (std::any_of (hits.begin(), hits.end(), [&] (const Hit& h) { return h.kind == kind && h.index == i; })) continue;
                double score = 0.0;
                const auto label = juce::String (bank[(std::size_t) i].name).toLowerCase();
                for (const auto& w : asked)
                {
                    if (w.length() < 3) continue;
                    score += label.contains (w) ? 3.0 : 0.0;
                    for (const auto& t : bank[(std::size_t) i].tags) score += juce::String (t).equalsIgnoreCase (w) ? 1.0 : 0.0;
                }
                if (words == label) score += 12.0;
                if (score > 0.0) hits.push_back ({ kind, i, 0.0f, score, &bank[(std::size_t) i] });
            }
        }
        std::stable_sort (hits.begin(), hits.end(), [] (const Hit& a, const Hit& b) { return a.score > b.score; });
        if (name == "find_sounds")
        {
            juce::Array<juce::var> out;
            for (const auto& h : hits)
                if (out.size() < 24) out.add (juce::String (h.preset->name));
            return obj ({ { "sounds", out }, { "matches", (int) hits.size() } });
        }
        const auto at = requiredInt (in, "channel");
        if (at >= (int) engine.getSong().channels.size()) fail ("No channel " + juce::String (at));
        if (hits.empty()) fail ("No sound like \"" + words + "\". Try piano, rhodes, organ, bell, pad, choir, strings, lead, pluck, guitar, brass, harp, kalimba, marimba, santoor, oud, ney...");
        // the best ones are equals: `take` picks among them, so asking again gives another
        const auto best = hits.front().score;
        int equal = 0;
        while (equal < (int) hits.size() && hits[(std::size_t) equal].score >= best - 0.01) ++equal;
        const auto& h = hits[(std::size_t) (intArg (in, "take", 0, 0, 1000000) % juce::jmax (1, equal))];
        auto fresh = natives::makeChannel (h.kind, flStudioAccess());
        if (! fresh) fresh = banks::defaultChannel (h.kind, h.preset->name);
        if (! fresh) fail ("That sound can't load on this computer");
        const auto made = banks::withPreset (*fresh, h.index);
        if (! made) fail ("That sound can't load on this computer");
        const auto keepName = (bool) in["keep_name"];
        engine.editSong ([&] (Song& s) {
            auto& c = s.channels[(std::size_t) at];
            auto next = *made;
            next.name = keepName ? c.name : h.preset->name;
            next.mixerTrack = c.mixerTrack;
            next.pan = c.pan;
            next.muted = c.muted;
            next.colour = c.colour;
            // its level: the channel's fader as asked (or as it is) plus what brings this sound to the palette's loudness; what
            // the channel's fader can't give comes from its mixer track
            const auto base = in.hasProperty ("level") ? (float) numArg (in, "level", 0.7, 0.0, 1.0) : c.volume;
            const auto wanted = channelGain (base) * juce::Decibels::decibelsToGain (h.gain);
            float lo = 0.0f, hi = 1.0f;
            for (int k = 0; k < 24; ++k) (channelGain (0.5f * (lo + hi)) < wanted ? lo : hi) = 0.5f * (lo + hi);
            next.volume = juce::jlimit (0.03f, 1.0f, hi);
            if (const auto left = wanted / juce::jmax (1.0e-6f, channelGain (next.volume)); left > 1.06f && c.mixerTrack > 0 && c.mixerTrack < (int) s.mixer.size())
            {
                auto& track = s.mixer[(std::size_t) c.mixerTrack];
                lo = 0.0f, hi = 1.0f;
                for (int k = 0; k < 24; ++k) (faderGain (0.5f * (lo + hi)) < left ? lo : hi) = 0.5f * (lo + hi);
                track.volume = juce::jmax (track.volume, hi);
            }
            c = next;
        });
        return obj ({ { "channel", at }, { "sound", juce::String (h.preset->name) }, { "gain_db", h.gain }, { "others_like_it", juce::jmax (0, equal - 1) } });
    }

    if (name == "set_swing")
    {
        const auto amount = (float) numArg (in, "amount", 0.0, 0.0, 1.0);
        engine.editSong ([amount] (Song& s) { s.swing = amount; });
        return obj ({ { "swing", amount } });
    }

    if (name == "roll_hats" || name == "slide_bass") // 1.7: in any beat, also one that was opened (Sk@H didn't make it)
    {
        const auto hats = name == "roll_hats";
        std::set<int> parts;
        const auto& now = engine.getSong();
        for (int c = 0; c < (int) now.channels.size(); ++c)
        {
            const auto& called = now.channels[(std::size_t) c].name;
            if (mixanalysis::roleOf (called) == (hats ? "hats" : "bass") && ! juce::String (called).containsIgnoreCase ("open") && ! juce::String (called).containsIgnoreCase ("ride")) parts.insert (c);
        }
        if (parts.empty()) fail (hats ? "I don't find any hats in this project" : "I don't find an 808 or a bass in this project");
        int changed = 0;
        engine.editSong ([&parts, &changed, hats] (Song& s) {
            const auto bar = s.barTicks();
            for (auto& p : s.patterns)
            {
                std::vector<Note*> own;
                for (auto& n : p.notes)
                    if (parts.count (n.channel) && ! n.muted) own.push_back (&n);
                if (own.empty()) continue;
                if (hats)
                {
                    // the last beat of every second bar: four 32nds that climb, then two triplets
                    const auto length = p.effectiveLength (s.meter());
                    const auto proto = *own.front();
                    std::vector<Note> rolls;
                    for (std::int64_t end = bar * 2; end <= length; end += bar * 2)
                    {
                        const auto from = end - ppq;
                        auto played = false; // (hats that rest there stay resting)
                        for (const auto* n : own) played = played || (n->start >= from - ppq && n->start < end);
                        if (! played) continue;
                        p.notes.erase (std::remove_if (p.notes.begin(), p.notes.end(), [&] (const Note& n) { return n.channel == proto.channel && n.start >= from && n.start < end; }), p.notes.end());
                        const auto add = [&] (std::int64_t at, std::int64_t len, float v) { auto n = proto; n.start = at; n.length = len; n.velocity = v; n.repeat = 0; rolls.push_back (n); };
                        for (int k = 0; k < 4; ++k) add (from + k * ppq / 8, ppq / 8, 0.42f + 0.09f * (float) k);
                        for (int k = 0; k < 3; ++k) add (from + ppq / 2 + k * ppq / 6, ppq / 6, 0.76f - 0.08f * (float) k);
                        ++changed;
                    }
                    p.notes.insert (p.notes.end(), rolls.begin(), rolls.end());
                }
                else
                {
                    // the last long note of every second bar glides up a fifth or an octave at its end
                    std::map<std::int64_t, Note*> last;
                    for (auto* n : own)
                        if (! n->slide && n->length >= ppq / 2 && (n->start / bar) % 2 == 1) { auto& l = last[n->start / bar]; if (l == nullptr || n->start > l->start) l = n; }
                    std::vector<Note> glides;
                    for (const auto& [b, n] : last)
                    {
                        auto g = *n;
                        g.slide = true;
                        g.length = std::max<std::int64_t> (ppq / 4, n->length / 3);
                        g.start = n->start + n->length - g.length;
                        g.key = juce::jmin (108, n->key + ((b / 2) % 2 == 0 ? 12 : 7));
                        glides.push_back (g);
                        ++changed;
                    }
                    p.notes.insert (p.notes.end(), glides.begin(), glides.end());
                }
                std::stable_sort (p.notes.begin(), p.notes.end(), [] (const Note& a, const Note& b) { return a.start < b.start; });
            }
        });
        if (changed == 0) fail (hats ? "The hats rest at the end of every phrase, so there was nothing to roll" : "The 808's notes are too short to glide");
        return obj ({ { "changed", changed } });
    }

    if (name == "beat_key") // 0.11: the key of the beat Sk@H is making becomes the project's (its own; one the person chose stays)
    {
        std::vector<int> steps;
        if (const auto* list = in["steps"].getArray())
            for (const auto& v : *list) steps.push_back ((int) v);
        const auto have = projectkey::get (engine.getSong());
        const auto mine = in["last_root"].isInt() && have && have->root == (int) in["last_root"];
        if (have && ! mine) return obj ({ { "kept", true } });
        const auto& scales = notetools::flReferenceScales();
        for (int i = 0; i < (int) scales.size(); ++i)
            if (scales[(std::size_t) i].intervals == steps)
            {
                const auto root = intArg (in, "root", 0, 0, 11);
                engine.editSong ([root, i] (Song& s) { projectkey::set (s, projectkey::Key { root, i }); });
                return obj ({ { "root", root } });
            }
        return obj ({ { "kept", true } });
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
        // 1.7.5: played, not stamped: every hit a little louder or softer, offbeat 16ths a touch lighter than the beats
        // (the pulse a drummer's hand gives a hat line), and timing a hair early or late. Repeatable: the same pattern
        // and channel always come out the same. "humanize": 0 = exact grid, 1 = the default, up to 2
        const auto feel = (float) numArg (in, "humanize", 1.0, 0.0, 2.0);
        const auto jitter = (std::int64_t) std::llround (tpb * 0.012 * feel); // at most about 1/80 of a beat
        juce::Array<juce::var> notes;
        for (const auto& h : music::drumSteps (steps, total, true))
        {
            auto velocity = h.velocity * scale;
            auto start = offset + h.start;
            if (feel > 0.0f)
            {
                const auto seed = (std::uint32_t) ((h.start / std::max<std::int64_t> (1, music::ticksPerStep / 2)) * 2654435761u) ^ (std::uint32_t) (channel * 40503 + pattern * 97);
                const auto unit = [] (std::uint32_t x) { x ^= x >> 13; x *= 0x5bd1e995u; x ^= x >> 15; return (float) (x & 0xffff) / 65535.0f; };
                const auto stepIndex = h.start / std::max<std::int64_t> (1, music::ticksPerStep);
                const bool onBeat = stepIndex % 4 == 0, onEighth = stepIndex % 2 == 0;
                const auto pulse = onBeat ? 1.0f : onEighth ? 0.93f : 0.86f;
                velocity = juce::jlimit (0.05f, 1.0f, velocity * (1.0f - (1.0f - pulse) * feel * 0.8f) * (1.0f + (unit (seed) - 0.5f) * 0.10f * feel));
                if (jitter > 0 && ! onBeat) // (the beats stay on the grid, so the groove never drifts)
                    start = std::max<std::int64_t> (offset, start + (std::int64_t) std::llround ((unit (seed * 7u + 3u) - 0.5f) * 2.0f * (float) jitter));
            }
            notes.add (makeNote (start, h.length, channel, key, velocity, false));
        }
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
        const auto there = notesOf (pattern); // (0.8: kept alive while read)
        if (const auto* list = there.getArray())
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

    if (name == "drum_bus")
    {
        // 1.3: every drum part into one insert ("Drums Bus"), so an effect, a level or "dry" can go on "the drums" at once.
        // A drum channel with its own insert sends that insert to the bus (and not to the Master any more); one straight to
        // the Master plays through the bus itself. Asking again reuses the bus and adds parts made since.
        static const char* const drumWords[] { "kick", "snare", "clap", "hat", "hihat", "hi hat", "perc", "rim", "tom", "crash", "ride", "cymbal",
                                               "shaker", "drum", "conga", "bongo", "tabla", "dhol", "cowbell", "snap", "open hat", "tambourine" };
        int bus = -1;
        juce::StringArray parts;
        juce::Array<juce::var> indices;
        engine.editSong ([&] (Song& s) {
            for (int t = 1; t < (int) s.mixer.size() && bus < 0; ++t)
                if (juce::String (s.mixer[(std::size_t) t].name) == "Drums Bus") bus = t;
            if (bus < 0)
            {
                bus = s.claimFreeInsert();
                if (bus <= 0) return;
                s.mixer[(std::size_t) bus].name = "Drums Bus";
                s.mixer[(std::size_t) bus].toMaster = true;
            }
            for (int ci = 0; ci < (int) s.channels.size(); ++ci)
            {
                auto& c = s.channels[(std::size_t) ci];
                const auto low = juce::String (c.name).toLowerCase();
                bool drum = c.instrument == InstrumentKind::drummer;
                for (auto w : drumWords) drum = drum || low.contains (w);
                if (drum && ! low.contains ("808")) indices.add (ci);
                if (! drum || low.contains ("808") || c.mixerTrack == bus) { if (drum && c.mixerTrack == bus) parts.add (c.name); continue; }
                if (c.mixerTrack <= 0 || c.mixerTrack >= (int) s.mixer.size()) c.mixerTrack = bus;
                else
                {
                    auto& t = s.mixer[(std::size_t) c.mixerTrack];
                    t.toMaster = false;
                    if (std::none_of (t.sends.begin(), t.sends.end(), [bus] (const MixerSend& x) { return x.target == bus; }))
                    {
                        MixerSend send;
                        send.target = bus;
                        t.sends.push_back (send);
                    }
                }
                parts.addIfNotAlreadyThere (c.name);
            }
        });
        if (bus <= 0) fail ("The mixer is full: there's no free insert for a drum bus");
        if (parts.isEmpty()) fail ("There are no drums in this project yet");
        juce::Array<juce::var> names;
        for (const auto& p : parts) names.add (p);
        return obj ({ { "mixer_track", bus }, { "parts", names }, { "channels", indices } });
    }

    if (name == "master_gain")
    {
        // the master's limiter driven harder or softer: louder or quieter with the same ceiling
        double now = -1.0;
        const auto db = numArg (in, "db", 0.0, -24.0, 24.0);
        engine.editSong ([&] (Song& s) {
            if (s.mixer.empty()) return;
            auto& chain = s.mixer[0].effects;
            for (int i = (int) chain.size() - 1; i >= 0 && now < 0.0; --i)
                if (chain[(std::size_t) i].kind == EffectKind::apexLimiter)
                {
                    auto slot = chain[(std::size_t) i];
                    slot.params[apex::pGain] = juce::jlimit (0.0f, 24.0f / 30.0f, slot.params[apex::pGain] + (float) (db / 30.0));
                    now = 30.0 * slot.params[apex::pGain];
                    chain[(std::size_t) i] = slot;
                }
        });
        if (now < 0.0) fail ("There's no Apex Limiter on the master: master_it first");
        return obj ({ { "limiter_gain_db", std::round (now * 10.0) / 10.0 } });
    }

    if (name == "level_parts" || name == "clear_effects")
    {
        // levels in dB, shared between a channel's fader and its mixer track's when one alone can't give it
        if (name == "clear_effects")
        {
            const auto track = requiredInt (in, "mixer_track");
            if (track >= (int) engine.getSong().mixer.size()) fail ("Mixer track " + juce::String (track) + " doesn't exist");
            int gone = 0;
            engine.editSong ([&] (Song& s) {
                auto& chain = s.mixer[(std::size_t) track].effects;
                gone = (int) chain.size();
                chain.clear();
            });
            return obj ({ { "mixer_track", track }, { "removed", gone } });
        }
        const auto* list = in["parts"].getArray();
        if (list == nullptr || list->isEmpty()) fail ("parts must be a list of { channel, db }");
        juce::Array<juce::var> set;
        engine.editSong ([&] (Song& s) {
            for (const auto& p : *list)
            {
                const auto at = p.hasProperty ("channel") ? (int) p["channel"] : -1;
                if (at < 0 || at >= (int) s.channels.size()) continue;
                auto& c = s.channels[(std::size_t) at];
                const auto shared = std::count_if (s.channels.begin(), s.channels.end(), [&c] (const ChannelDef& o) { return o.mixerTrack == c.mixerTrack; }) > 1;
                const auto hasTrack = c.mixerTrack > 0 && c.mixerTrack < (int) s.mixer.size() && ! shared;
                const auto trackGain = hasTrack ? faderGain (s.mixer[(std::size_t) c.mixerTrack].volume) : 1.0f;
                const auto wanted = channelGain (c.volume) * trackGain * juce::Decibels::decibelsToGain ((float) juce::jlimit (-24.0, 18.0, (double) p["db"]));
                // the channel keeps its place while the mixer track can give it
                auto track = juce::jlimit (0.25f, maxFaderGain, wanted / juce::jmax (1.0e-4f, channelGain (c.volume)));
                if (! hasTrack) track = 1.0f;
                float lo = 0.0f, hi = 1.0f;
                for (int k = 0; k < 24; ++k) (channelGain (0.5f * (lo + hi)) * track < wanted ? lo : hi) = 0.5f * (lo + hi);
                c.volume = juce::jlimit (0.02f, 1.0f, hi);
                if (hasTrack) s.mixer[(std::size_t) c.mixerTrack].volume = faderPosition (track);
                set.add (obj ({ { "channel", at }, { "name", juce::String (c.name) }, { "short_by_db", std::round (10.0 * juce::Decibels::gainToDecibels (wanted / juce::jmax (1.0e-6f, channelGain (c.volume) * track))) / 10.0 } }));
            }
        });
        return obj ({ { "set", set } });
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


    // ---- Scattah Studio 0.5: the Sk@H Music Engine and Live-style audio tools ----------------------------------------

    if (name == "set_music_quality")
    {
        const auto want = strArg (in, "quality").toLowerCase().trim();
        if (want.isEmpty())
            return obj ({ { "quality", juce::String (acegen::qualityId (MusicGen::quality())) }, { "about", MusicGen::qualityText (MusicGen::quality()) },
                          { "ready", MusicGen::modelsInstalled() } });
        const auto q = acegen::qualityFromId (want.toStdString());
        if (! q) fail ("quality must be fast, high or best");
        MusicGen::setQuality (*q);
        return obj ({ { "quality", want }, { "about", MusicGen::qualityText (*q) }, { "ready", MusicGen::modelsInstalled() } });
    }

    if (name == "get_effects" || name == "set_effect")
    {
        // 0.7.5: Sk@H's hands on the plugins: every knob of a track's effects, read and set in real units
        const auto track = requiredInt (in, "mixer_track");
        const auto& song = engine.getSong();
        if (track < 0 || track >= (int) song.mixer.size()) fail ("Mixer track " + juce::String (track) + " doesn't exist");
        const auto& chain = song.mixer[(std::size_t) track].effects;
        auto slotOf = [&] () -> int {
            if (in.hasProperty ("slot")) return (int) in["slot"];
            const auto want = strArg (in, "effect").toLowerCase();
            if (want.isNotEmpty())
                for (int i = 0; i < (int) chain.size(); ++i)
                    if (skah::knobs::effectName (chain[(std::size_t) i]).toLowerCase().contains (want) || juce::String (chain[(std::size_t) i].title).toLowerCase().contains (want)) return i;
            return name == "get_effects" ? -1 : (chain.empty() ? -2 : 0);
        };
        const int at = slotOf();
        if (name == "get_effects")
        {
            juce::Array<juce::var> slots;
            for (int i = 0; i < (int) chain.size(); ++i)
            {
                if (at >= 0 && i != at) continue;
                const auto& e = chain[(std::size_t) i];
                auto o = obj ({ { "slot", i }, { "effect", skah::knobs::effectName (e) }, { "title", juce::String (e.title) }, { "on", e.enabled }, { "wet", std::round (e.mix * 100.0) / 100.0 } });
                if (e.kind != EffectKind::plugin) o.getDynamicObject()->setProperty ("knobs", skah::knobs::describe (e, song.bpm, at >= 0 ? 400 : 24, true));
                else o.getDynamicObject()->setProperty ("note", "An outside plugin: its knobs are in its own window");
                slots.add (o);
            }
            return obj ({ { "mixer_track", track }, { "name", juce::String (song.mixer[(std::size_t) track].name) }, { "slots", slots },
                          { "hint", at >= 0 ? juce::String() : juce::String ("Each slot lists its changed knobs first (24 at most); ask for one slot to see them all") } });
        }
        if (at < 0 || at >= (int) chain.size()) fail (chain.empty() ? "That track has no effects (add_effect first)" : "No such slot on that track");
        juce::Array<juce::var> set, errors;
        engine.editSong ([&] (Song& s) {
            auto& e = s.mixer[(std::size_t) track].effects[(std::size_t) at];
            if (in.hasProperty ("enabled")) e.enabled = (bool) in["enabled"];
            if (in.hasProperty ("mix")) e.mix = (float) juce::jlimit (0.0, 1.0, (double) in["mix"]);
            if (const auto* list = in["knobs"].getArray())
                for (const auto& k : *list)
                {
                    const auto pname = k["name"].toString();
                    const int p = skah::knobs::findParam (e.kind, pname);
                    juce::String error;
                    if (p < 0) { errors.add ("No knob called \"" + pname + "\" on " + skah::knobs::effectName (e)); continue; }
                    const auto got = skah::knobs::set (e, p, k["value"].toString(), s.bpm, error);
                    if (got.isEmpty()) errors.add (error);
                    else set.add (obj ({ { "knob", juce::String (effectInfo (e.kind).params[(std::size_t) p].name) }, { "now", got } }));
                }
        });
        return obj ({ { "mixer_track", track }, { "slot", at }, { "set", set }, { "errors", errors } });
    }

    if (name == "compare_mix") return skah::compareMix (engine, strArg (in, "which", "toggle"));

    if (name == "generate_song" || name == "sample_to_song" || name == "remix_sample" || name == "beat_around_sample" || name == "extend_song" || name == "replace_part" || name == "mix_like")
    {
        if (longTools == nullptr) fail ("That needs Sk@H's chat window open");
        return longTools (name, in);
    }

    // the audio clip a tool works on: "clip" (an index into the Playlist's clips), else the last audio clip
    auto audioClip = [&] () -> int {
        const auto& s = engine.getSong();
        int clip = in.hasProperty ("clip") ? intArg (in, "clip", -1, -1, 1000000) : skah::lastAudioClip (engine);
        if (clip < 0 || clip >= (int) s.playlist.size()) fail ("There's no audio clip on the Playlist (put a sample or a recording there first)");
        const auto& c = s.playlist[(std::size_t) clip];
        if (c.kind != ClipKind::audio || c.channel < 0 || c.channel >= (int) s.channels.size()) fail ("Clip " + juce::String (clip) + " isn't an audio clip");
        return clip;
    };

    if (name == "list_audio_clips")
    {
        const auto& s = engine.getSong();
        juce::Array<juce::var> out;
        const auto barTicks = (double) std::max<std::int64_t> (1, s.barTicks());
        for (int i = 0; i < (int) s.playlist.size(); ++i)
        {
            const auto& c = s.playlist[(std::size_t) i];
            if (c.kind != ClipKind::audio || c.channel < 0 || c.channel >= (int) s.channels.size()) continue;
            const auto& ch = s.channels[(std::size_t) c.channel];
            out.add (obj ({ { "clip", i }, { "name", juce::String (ch.name) }, { "track", c.track }, { "start_bar", (double) c.start / barTicks },
                            { "bars", (double) c.length / barTicks }, { "muted", c.muted || ch.muted }, { "warped", ! ch.sampler.warp.empty() } }));
        }
        return obj ({ { "audio_clips", out } });
    }

    // ---- Idea Lab: Inspire (a progression, melody and bass in a mood), and the window ---------------------------------
    if (name == "open_idea_lab")
    {
        const auto tab = strArg (in, "tab", "inspire").toLowerCase();
        IdeaLab::open (engine, tab.startsWith ("hum") || tab.startsWith ("beat") ? 0 : tab.startsWith ("pad") || tab.startsWith ("chord") ? 2 : 1);
        return obj ({ { "opened", tab } });
    }

    if (name == "inspire_idea")
    {
        const auto mood = strArg (in, "mood", "dark").toLowerCase();
        // the key: "A minor" / "F#" / "project" / empty (the project key, else the idea picks)
        int root = -1, minorFlag = -1;
        if (const auto keyText = strArg (in, "key").trim(); keyText.isNotEmpty() && ! keyText.equalsIgnoreCase ("auto"))
        {
            const auto first = keyText.upToFirstOccurrenceOf (" ", false, false);
            if (const auto k = music::parseNote (first + "4")) root = ((*k % 12) + 12) % 12;
            if (keyText.containsIgnoreCase ("min") || (first.endsWithIgnoreCase ("m") && first.length() <= 3)) minorFlag = 1;
            else if (keyText.containsIgnoreCase ("maj")) minorFlag = 0;
        }
        else if (const auto pk = projectkey::get (engine.getSong()))
        {
            root = pk->root;
            minorFlag = projectkey::isMinor (*pk) ? 1 : 0;
        }
        const auto bars = intArg (in, "bars", 4, 1, 16);
        const auto seed = (std::uint32_t) (in.hasProperty ("seed") ? intArg (in, "seed", 1, 0, 1 << 30) : juce::Random::getSystemRandom().nextInt (1 << 30));
        const auto idea = idealab::inspire (mood.toStdString(), root, minorFlag, seed, bars);
        const bool wantChords = ! in.hasProperty ("chords") || (bool) in["chords"];
        const bool wantMelody = ! in.hasProperty ("melody") || (bool) in["melody"];
        const bool wantBass = ! in.hasProperty ("bass") || (bool) in["bass"];

        // the pattern: the one given (another take of the same idea), else a new one
        auto pattern = in.hasProperty ("pattern") ? intArg (in, "pattern", -1, -1, 100000) : -1;
        if (pattern < 0 || pattern >= (int) engine.getSong().patterns.size())
            pattern = (int) runTool ("new_pattern", obj ({ { "name", "Idea" }, { "bars", bars } }))["pattern"];
        // the channels: reused when given and still there, else made with the sound asked for
        const auto sound = strArg (in, "sound", "piano").toLowerCase();
        auto instrumentFor = [&] (const juce::String& want, juce::String& preset) -> juce::String {
            const auto list = runTool ("find_instruments", obj ({ { "query", "" } }))["instruments"];
            auto idOf = [&] (const juce::String& n) -> juce::String {
                if (const auto* a = list.getArray())
                    for (const auto& e : *a)
                        if (e["name"].toString().equalsIgnoreCase (n)) return e["instrument_id"].toString();
                return {};
            };
            if (want == "piano" || want == "keys")
                if (auto id = idOf ("FL Keys"); id.isNotEmpty()) { preset = {}; return id; }
            preset = want == "bell" ? "Bell" : want == "lead" ? "Lead" : want == "pad" || want == "strings" ? "Pad" : want == "808" ? "808 Bass"
                   : want == "bass" ? "Reese Bass" : want == "supersaw" ? "Supersaw" : "Pluck";
            return idOf ("Synth");
        };
        auto channelFor = [&] (const char* role, const juce::String& want, const juce::String& label) -> int {
            const auto given = in["channels"][role];
            if (! given.isVoid() && (int) given >= 0 && (int) given < (int) engine.getSong().channels.size()) return (int) given;
            juce::String preset;
            const auto id = instrumentFor (want, preset);
            if (id.isEmpty()) fail ("No instrument to play the idea on");
            auto args = obj ({ { "instrument_id", id }, { "name", label } });
            if (preset.isNotEmpty()) args.getDynamicObject()->setProperty ("preset", preset);
            return (int) runTool ("add_instrument", args)["channel"];
        };
        auto toList = [] (const std::vector<idealab::IdeaNote>& notes) {
            juce::Array<juce::var> out;
            for (const auto& n : notes)
                out.add (obj ({ { "note", n.key }, { "start", n.start }, { "length", n.length }, { "velocity", (double) n.velocity } }));
            return out;
        };
        auto channels = obj ({});
        const auto melodySound = strArg (in, "melody_sound", sound == "piano" || sound == "keys" || sound == "pad" || sound == "strings" ? "bell" : "piano");
        const bool heavy = mood == "dark" || mood == "hype" || mood == "epic";
        if (wantChords)
        {
            const auto c = channelFor ("chords", sound, "Idea chords");
            runTool ("write_notes", obj ({ { "pattern", pattern }, { "channel", c }, { "notes", toList (idea.chords) }, { "mode", "replace" } }));
            channels.getDynamicObject()->setProperty ("chords", c);
        }
        if (wantMelody)
        {
            const auto c = channelFor ("melody", melodySound, "Idea melody");
            runTool ("write_notes", obj ({ { "pattern", pattern }, { "channel", c }, { "notes", toList (idea.melody) }, { "mode", "replace" } }));
            channels.getDynamicObject()->setProperty ("melody", c);
        }
        if (wantBass)
        {
            const auto c = channelFor ("bass", heavy ? "808" : "bass", heavy ? "Idea 808" : "Idea bass");
            runTool ("write_notes", obj ({ { "pattern", pattern }, { "channel", c }, { "notes", toList (idea.bass) }, { "mode", "replace" } }));
            channels.getDynamicObject()->setProperty ("bass", c);
        }
        if (! (bool) in["silent"]) runTool ("play", obj ({ { "what", "pattern" }, { "pattern", pattern } }));
        return obj ({ { "pattern", pattern }, { "key", juce::String (idealab::keyName (idea.root, idea.minor)) },
                      { "mood", juce::String (idealab::moodById (mood.toStdString()).name) }, { "progression", juce::String (idea.progression) },
                      { "channels", channels }, { "seed", (int) seed } });
    }

    if (name == "analyse_clip")
    {
        const auto clip = audioClip();
        const auto& s = engine.getSong();
        const auto& c = s.playlist[(std::size_t) clip];
        const auto& ch = s.channels[(std::size_t) c.channel];
        const auto path = juce::String::fromUTF8 (ch.samplePath.c_str());
        const auto data = engine.getSampleLibrary().load (path);
        if (data == nullptr || data->frames() < 2 || data->sampleRate <= 0.0) fail ("Can't read the clip's file");
        auto r = obj ({ { "clip", clip }, { "name", juce::String (ch.name) }, { "seconds", (double) data->frames() / data->sampleRate },
                        { "bars", (double) c.length / (double) std::max<std::int64_t> (1, s.barTicks()) }, { "start_bar", (double) c.start / (double) std::max<std::int64_t> (1, s.barTicks()) } });
        const auto t = tempodetect::detect (data->leftData(), data->isStereo() ? data->rightData() : nullptr, data->frames(), data->sampleRate);
        const auto named = autowarp::bpmInName (juce::File (path).getFileNameWithoutExtension().toStdString());
        if (named > 0.0) r.getDynamicObject()->setProperty ("bpm", named);
        else if (t.bpm > 0.0 && t.confidence >= 0.3) r.getDynamicObject()->setProperty ("bpm", std::round (t.bpm * 10.0) / 10.0);
        auto key = keyfollow::loopKeyOf (s, c.channel);
        if (! key) key = keyfollow::keyInName (juce::File (path).getFileNameWithoutExtension().toStdString());
        if (! key) key = keyfollow::detectKey (*data).key;
        if (key)
        {
            r.getDynamicObject()->setProperty ("key", juce::String (keyfollow::keyName (*key)));
            r.getDynamicObject()->setProperty ("root", key->root);
            r.getDynamicObject()->setProperty ("minor", key->minor);
        }
        return r;
    }

    if (name == "flip_sample")
    {
        // a producer's flip (core/SampleFlip): the sample's best bars at the beat's tempo, chopped for the hook and dark for
        // the verses, as two new audio channels. The original clip goes quiet; its file is not touched
        const auto clip = audioClip();
        const auto info = runTool ("analyse_clip", obj ({ { "clip", clip } }));
        const auto& s = engine.getSong();
        const auto from = s.playlist[(std::size_t) clip];
        const auto path = juce::String::fromUTF8 (s.channels[(std::size_t) from.channel].samplePath.c_str());
        const auto data = engine.getSampleLibrary().load (path);
        if (data == nullptr || data->frames() < 64) fail ("Can't read the clip's file");
        flip::Source src;
        src.left = data->leftData();
        src.right = data->isStereo() ? data->rightData() : nullptr;
        src.frames = (std::int64_t) data->frames();
        src.rate = data->sampleRate;
        src.bpm = info.hasProperty ("bpm") ? (double) info["bpm"] : 0.0;
        flip::Options o;
        o.bpm = numArg (in, "bpm", s.bpm, 40.0, 240.0);
        o.seed = intArg (in, "seed", 1, 0, 1000000);
        const auto style = strArg (in, "style", "chops").toLowerCase();
        o.style = style.startsWith ("stut") ? flip::Style::stutter : style.startsWith ("half") ? flip::Style::halftime : style.startsWith ("rev") ? flip::Style::reverse : flip::Style::chops;
        if (in.hasProperty ("semitones")) o.semitones = intArg (in, "semitones", 0, -12, 12);
        const auto folder = juce::File::getSpecialLocation (juce::File::userMusicDirectory).getChildFile ("Scattah Studio").getChildFile ("Flips");
        folder.createDirectory();
        const auto base = juce::File::createLegalFileName (juce::File (path).getFileNameWithoutExtension()).substring (0, 40).trim();
        juce::File files[2];
        flip::Flip made;
        for (int k = 0; k < 2; ++k)
        {
            auto how = o;
            if (k == 1) how.style = flip::Style::bed;
            const auto f = flip::make (src, how);
            if (k == 0) made = f;
            files[k] = folder.getNonexistentChildFile (base + (k == 0 ? " (Sk@H flip)" : " (Sk@H bed)"), ".wav", false);
            juce::AudioBuffer<float> b (2, (int) f.left.size());
            b.copyFrom (0, 0, f.left.data(), (int) f.left.size());
            b.copyFrom (1, 0, f.right.data(), (int) f.right.size());
            juce::WavAudioFormat wav;
            auto stream = std::make_unique<juce::FileOutputStream> (files[k]);
            std::unique_ptr<juce::AudioFormatWriter> w (stream->openedOk() ? wav.createWriterFor (stream.get(), how.outRate, 2u, 24, {}, 0) : nullptr);
            if (w == nullptr) fail ("Can't write " + files[k].getFullPathName());
            stream.release();
            if (! w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples())) fail ("Can't write " + files[k].getFullPathName());
        }
        int channels[2] { -1, -1 };
        engine.editSong ([&] (Song& song) {
            for (int k = 0; k < 2; ++k)
            {
                ChannelDef c;
                c.name = k == 0 ? "Flip" : "Flip (verse)";
                c.instrument = InstrumentKind::audioClip;
                c.sampler.declickMode = audioClipDeclickMode;
                c.samplePath = files[k].getFullPathName().toStdString();
                c.mixerTrack = song.claimFreeInsert();
                song.channels.push_back (c);
                channels[k] = (int) song.channels.size() - 1;
            }
            song.playlist[(std::size_t) clip].muted = true;
        });
        auto r = obj ({ { "flip_channel", channels[0] }, { "bed_channel", channels[1] }, { "bars", o.bars }, { "semitones", made.semitones }, { "bpm", o.bpm },
                        { "taken_from_seconds", made.from }, { "slices", made.slices } });
        if (info.hasProperty ("root"))
        {
            r.getDynamicObject()->setProperty ("root", (((int) info["root"] + made.semitones) % 12 + 12) % 12);
            r.getDynamicObject()->setProperty ("minor", info["minor"]);
        }
        return r;
    }

    if (name == "place_audio")
    {
        // an audio channel's file on the Playlist from a bar on, repeated to fill `bars`
        const auto channel = requiredInt (in, "channel");
        const auto& s = engine.getSong();
        if (channel >= (int) s.channels.size() || s.channels[(std::size_t) channel].instrument != InstrumentKind::audioClip) fail ("Channel " + juce::String (channel) + " isn't an audio channel");
        const auto data = engine.getSampleLibrary().load (juce::String::fromUTF8 (s.channels[(std::size_t) channel].samplePath.c_str()));
        if (data == nullptr || data->frames() < 2) fail ("Can't read the channel's file");
        const auto length = std::max<std::int64_t> (ppq / 4, (std::int64_t) std::llround ((double) data->frames() / data->sampleRate * s.bpm / 60.0 * ppq));
        const auto barTicks = std::max<std::int64_t> (1, s.barTicks());
        const auto start = (std::int64_t) std::llround (numArg (in, "start_bar", 0.0, 0.0, 100000.0) * (double) barTicks);
        const auto end = start + (std::int64_t) std::llround (numArg (in, "bars", 4.0, 0.25, 10000.0) * (double) barTicks);
        const auto track = intArg (in, "track", 0, 0, 499);
        int placed = 0;
        engine.editSong ([&] (Song& song) {
            for (auto at = start; at < end && placed < 512; at += length, ++placed)
            {
                Clip c;
                c.kind = ClipKind::audio;
                c.channel = channel;
                c.track = track;
                c.start = at;
                c.length = std::min (length, end - at);
                song.playlist.push_back (c);
            }
        });
        return obj ({ { "clips", placed } });
    }

    if (name == "loop_clip")
    {
        // copies of the clip back to back until `until_bar` (the sample under a whole arrangement)
        const auto clip = audioClip();
        const auto barTicks = std::max<std::int64_t> (1, engine.getSong().barTicks());
        const auto until = (std::int64_t) std::llround (numArg (in, "until_bar", 16.0, 1.0, 10000.0) * (double) barTicks);
        int added = 0;
        engine.editSong ([&] (Song& s) {
            const auto c = s.playlist[(std::size_t) clip];
            if (c.length <= 0) return;
            for (auto at = c.start + c.length; at < until && added < 512; at += c.length)
            {
                auto copy = c;
                copy.start = at;
                copy.length = std::min (c.length, until - at);
                s.playlist.push_back (copy);
                ++added;
            }
        });
        return obj ({ { "clip", clip }, { "copies", added } });
    }

    if (name == "warp_clip")
    {
        const auto clip = audioClip();
        const auto& s = engine.getSong();
        const auto path = juce::String::fromUTF8 (s.channels[(std::size_t) s.playlist[(std::size_t) clip].channel].samplePath.c_str());
        const auto data = engine.getSampleLibrary().load (path);
        if (data == nullptr) fail ("Can't read the clip's file");
        int markers = 0;
        const auto fileName = juce::File (path).getFileNameWithoutExtension().toStdString();
        engine.editSong ([&] (Song& song) { markers = clipwarp::autoWarp (song, clip, *data, fileName); });
        if (markers < 2) fail ("I couldn't find a steady beat in that clip to lock to the grid");
        return obj ({ { "clip", clip }, { "warp_markers", markers }, { "tempo", engine.getSong().bpm } });
    }

    if (name == "slice_clip")
    {
        const auto clip = audioClip();
        const auto per = strArg (in, "per", "transient").toLowerCase();
        const int perId = per.startsWith ("bar") ? 2 : per.contains ("16") ? 6 : per.contains ("8") ? 5 : (per.startsWith ("beat") || per.contains ("quarter") || per.contains ("4")) ? 4 : 1;
        const auto count = sliceClipToPads (engine, clip, perId, (bool) in["one_shot"]);
        if (count <= 0) fail ("That clip couldn't be sliced");
        return obj ({ { "clip", clip }, { "slices", count }, { "pattern", (int) engine.getSong().patterns.size() - 1 },
                      { "note", "One pad per slice from C1 in a new Drum Rack channel, and a pattern replaying them on a new track under the clip" } });
    }

    if (name == "audio_to_midi")
    {
        const auto clip = audioClip();
        const auto what = strArg (in, "what", "melody").toLowerCase();
        if (what.startsWith ("drum"))
            convertClipToMidi (engine, clip, a2m::Mode::drums, nullptr);
        else
        {
            a2m::ConvertOptions o;
            o.channel = -1;
            o.quantize = (bool) in["quantize"];
            o.polyphonic = what.startsWith ("harm") || what.startsWith ("chord");
            if (what.startsWith ("bass")) { o.polyphonic = false; o.maxKey = 64; }
            convertClipToMidi (engine, clip, o, nullptr);
        }
        return obj ({ { "started", true }, { "clip", clip }, { "note", "Converting in a progress window; the notes land in a new pattern on a new track under the clip" } });
    }

    if (name == "split_stems")
    {
        const auto clip = audioClip();
        extractStemsFromClip (engine, clip, nullptr);
        return obj ({ { "started", true }, { "clip", clip }, { "note", "The stem window is open: the stems land on new tracks under the clip" } });
    }

    if (name == "session_grid")
    {
        // Live's Session view from the arrangement: each distinct pattern of the Playlist becomes a scene (in the order
        // the song first plays them), on the track it plays on; audio clips play in every scene on their own track
        const auto& s0 = engine.getSong();
        std::vector<int> patternOrder;
        std::vector<Clip> byStart = s0.playlist;
        std::stable_sort (byStart.begin(), byStart.end(), [] (const Clip& a, const Clip& b) { return a.start < b.start; });
        for (const auto& c : byStart)
            if (c.kind == ClipKind::pattern && std::find (patternOrder.begin(), patternOrder.end(), c.pattern) == patternOrder.end())
                patternOrder.push_back (c.pattern);
        if (patternOrder.empty() && skah::lastAudioClip (engine) < 0) fail ("The Playlist is empty: make a beat or add a sample first");
        const auto scenes = std::max<int> (1, (int) patternOrder.size());
        int placed = 0;
        engine.editSong ([&] (Song& s) {
            auto& grid = launcher::ensureGrid (s);
            while ((int) grid.scenes.size() < scenes) launcher::insertScene (s, (int) grid.scenes.size());
            std::set<std::pair<int, int>> filled;
            for (const auto& c : byStart)
            {
                if (c.kind == ClipKind::pattern)
                {
                    const auto scene = (int) (std::find (patternOrder.begin(), patternOrder.end(), c.pattern) - patternOrder.begin());
                    if (! filled.insert ({ c.track, scene }).second) continue;
                    auto g = c;
                    g.start = 0;
                    if (launcher::setClip (s, c.track, scene, g) >= 0) ++placed;
                }
                else if (c.kind == ClipKind::audio)
                    for (int scene = 0; scene < scenes; ++scene)
                    {
                        if (! filled.insert ({ c.track, scene }).second) continue;
                        auto g = c;
                        g.start = 0;
                        if (launcher::setClip (s, c.track, scene, g) >= 0) ++placed;
                    }
            }
            auto& g2 = *s.clipGrid;
            for (int i = 0; i < scenes && i < (int) g2.scenes.size(); ++i)
                if (i < (int) patternOrder.size() && patternOrder[(std::size_t) i] >= 0 && patternOrder[(std::size_t) i] < (int) s.patterns.size()
                    && g2.scenes[(std::size_t) i].name.empty())
                    g2.scenes[(std::size_t) i].name = s.patterns[(std::size_t) patternOrder[(std::size_t) i]].name;
        });
        const bool shown = appHooks().showClipGrid != nullptr && appHooks().showClipGrid();
        return obj ({ { "scenes", scenes }, { "clips", placed }, { "grid_shown", shown } });
    }

    if (name == "launch_scene")
    {
        if (! engine.getSong().clipGrid) fail ("There's no clip grid yet: call session_grid first");
        const auto scene = intArg (in, "scene", 0, 0, launcher::maxScenes - 1);
        if (scene >= (int) engine.getSong().clipGrid->scenes.size()) fail ("There are only " + juce::String ((int) engine.getSong().clipGrid->scenes.size()) + " scenes");
        launcher::Command c;
        c.type = launcher::Command::Type::launchScene;
        c.scene = scene;
        engine.launcherCommand (c);
        return obj ({ { "launched", scene } });
    }

    if (name == "stop_clips" || name == "back_to_arrangement")
    {
        launcher::Command c;
        c.type = name == "stop_clips" ? launcher::Command::Type::stopAll : launcher::Command::Type::backToArrangement;
        engine.launcherCommand (c);
        return obj ({ { "done", true } });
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
    if (name == "session_drummer") return "The Session Drummer is playing" + (in.hasProperty ("kit") ? ": " + in["kit"].toString() : juce::String());
    if (name == "world_instrument") return "Bringing in the " + in["instrument"].toString();
    if (name == "set_instrument") return "Changing the sound on channel " + in["channel"].toString();
    if (name == "new_pattern") return "Making a new pattern" + (in.hasProperty ("name") ? ": " + in["name"].toString() : juce::String());
    if (name == "write_drums") return "Programming drums on channel " + in["channel"].toString() + pattern;
    if (name == "write_notes") return "Writing notes on channel " + in["channel"].toString() + pattern;
    if (name == "write_chords") return "Writing chords on channel " + in["channel"].toString() + pattern;
    if (name == "get_notes") return "Reading the notes" + pattern;
    if (name == "clear_notes") return "Clearing notes" + pattern;
    if (name == "mix") return "Mixing";
    if (name == "level_parts") return "Setting the levels";
    if (name == "drum_bus") return "Routing the drums into one bus";
    if (name == "master_gain") return "Setting the master's loudness";
    if (name == "clear_effects") return "Taking the effects off mixer track " + in["mixer_track"].toString();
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
    if (name == "generate_song") return "Making a song with the Sk@H music engine";
    if (name == "set_music_quality") return "Setting the music engine's quality";
    if (name == "extend_song") return "Making the song longer";
    if (name == "replace_part") return "Making a part of the song again" + (in.hasProperty ("part") ? ": " + in["part"].toString() : juce::String());
    if (name == "remix_sample") return "Remixing the sample with the Sk@H music engine";
    if (name == "beat_around_sample") return "Building a beat around the sample";
    if (name == "list_audio_clips") return "Looking at the audio clips";
    if (name == "analyse_clip") return "Finding the sample's tempo and key";
    if (name == "inspire_idea") return "Cooking up an idea (" + (in.hasProperty ("mood") ? in["mood"].toString() : juce::String ("dark")) + ")";
    if (name == "open_idea_lab") return "Opening the Idea Lab";
    if (name == "find_sounds") return "Looking for sounds: " + in["sound"].toString();
    if (name == "set_sound") return "Trying a " + in["sound"].toString() + " sound on channel " + in["channel"].toString();
    if (name == "flip_sample") return "Flipping the sample: chops for the hook, a dark bed for the verses";
    if (name == "loop_clip") return "Looping the sample under the beat";
    if (name == "warp_clip") return "Warping the clip to the tempo";
    if (name == "slice_clip") return "Slicing the clip to pads";
    if (name == "audio_to_midi") return "Turning the audio into MIDI";
    if (name == "split_stems") return "Splitting the audio into stems";
    if (name == "session_grid") return "Building the clip grid (Session view)";
    if (name == "launch_scene") return "Launching scene " + juce::String ((int) in["scene"] + 1);
    if (name == "stop_clips") return "Stopping the clips";
    if (name == "back_to_arrangement") return "Back to the arrangement";
    if (name == "sample_to_song") return "Building a whole song around the sample";
    if (name == "produce") return "Producing: " + in["request"].toString().substring (0, 80);
    if (name == "analyze_mix") return "Listening to the mix";
    if (name == "get_effects") return "Reading the knobs on insert " + in["mixer_track"].toString();
    if (name == "set_effect") return "Turning knobs on insert " + in["mixer_track"].toString();
    if (name == "mix_like") return "Mixing it" + (in["style"].toString().isEmpty() ? juce::String() : " like " + in["style"].toString());
    if (name == "compare_mix") return "A/B against the mix before";
    if (name == "music_knowledge") return "Checking my notes on " + in["query"].toString();
    if (name == "do_action") return "Doing \"" + in["query"].toString() + "\"";
    if (name == "find_action") return "Looking up \"" + in["query"].toString() + "\"";
    if (name == "run_action") return "Running " + in["id"].toString();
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
        tool ("session_drummer", "Scattah's Session Drummer: puts a synthesized drum kit on one channel and writes a whole drum part with fills into a pattern. The quickest way to real-sounding drums; call it again to change the part. Kits: Phonk, Plugg, Rage, UK Garage, Amapiano, Reggaeton, Drum & Bass, Hyperpop, Dhol & Tabla, Daf & Tombak, Toronto Dark, FX & Transitions, Boom Bap, West Coast, Melodic Trap, Mad World (psychedelic, Utopia-era), Space R&B, Midnight 80s, Deep House, Tech House, Afro House, Drill.",
              schema (obj ({ { "kit", prop ("string", "One of the kits (default: keep the one it has)") }, { "complexity", prop ("number", "0 simple to 1 busy") },
                             { "intensity", prop ("number", "0 soft to 1 hard") }, { "swing", prop ("number", "0 to 1") }, { "fills", prop ("number", "0 none to 1 often") },
                             { "bars", prop ("integer", "1 to 8 (default 4)") }, { "new_take", prop ("boolean", "Play it differently") },
                             { "pattern", prop ("integer", "Pattern index (default: the current one)") }, { "channel", prop ("integer", "An existing Session Drummer channel") } }), {})),
        tool ("world_instrument", "Scattah World: adds a modelled instrument on a channel (or changes one). Santoor, Setar, Tar, Oud, Rubab, Saz, Tumbi, Kora, Koto (plucked), Kamancheh, Sarangi Ensemble, Erhu (bowed), Ney, Duduk, Bansuri (winds), Harmonium, Tanpura, Throat Drone. Then write_notes on its channel.",
              schema (obj ({ { "instrument", prop ("string", "Which one") }, { "channel", prop ("integer", "An existing Scattah World channel to change (omit: a new channel)") } }), { "instrument" })),
        tool ("find_sounds", "Search all of the 700+ built-in sounds by words: 'dark choir', 'music box', '80s brass', 'santoor', 'growl bass'.",
              schema (obj ({ { "sound", prop ("string", "What it should sound like") } }), { "sound" })),
        tool ("set_sound", "Give a channel another sound by describing it ('soft upright piano', 'glass bell', 'oud', 'vocal pad'), keeping its notes and mix. Levels are matched.",
              schema (obj ({ { "channel", prop ("integer", "Channel index") }, { "sound", prop ("string", "What it should sound like") }, { "take", prop ("integer", "Another number: another one of the best matches") } }), { "channel", "sound" })),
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
                             { "humanize", prop ("number", "How played it feels: 0 exact grid, 1 natural (default), up to 2 loose") },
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
        tool ("vocal_preset", "Load a ready-made effect chain on a mixer track: vocal chains (Rap Vocal, Trap Vocal, R&B Vocal, Lo-fi Vocal, Clear Voice, Radio Booth, Big Chorus, Whisper Air), AutoPitch chains, chains for bass, drums, keys, guitar, lo-fi and space, and the One press chains (Lo-Fi Tape, 808 Grit, Drum Punch, Dub Echo, Dream Pad, Club Pump, Trance Chop, Phonk, Phone Call, Underwater, Robot, Spinning Organ, Ghost, Glitch Drops...). list_presets shows them all. It replaces the track's effects.",
              schema (obj ({ { "mixer_track", prop ("integer", "Mixer track index (not 0)") }, { "preset", prop ("string", "The preset's exact name") },
                             { "key", prop ("string", "Root note for presets with tuning (optional)") }, { "scale", prop ("string", "Scale for presets with tuning (optional)") } }),
                      { "mixer_track", "preset" })),
        tool ("list_presets", "List the ready-made effect chains (name, category, description). Categories: Voice, AutoPitch, Master, Guitar, Bass, Drums, Keys, Lo-fi, Space, One press.",
              schema (obj ({ { "category", prop ("string", "Only this category (optional)") } }), {})),
        tool ("master_it", "Master the beat: a glue compressor and a limiter into a -0.3 dB ceiling on the master track (replaces the master's effects). Styles: loud (ready to post), balanced (cleaner, a little louder), warm (full and warm).",
              schema (obj ({ { "style", prop ("string", "loud, balanced or warm") } }), {})),
        // ---- Scattah Studio 0.5 ----
        tool ("generate_song", "Sk@H Music Engine (Suno-style, runs on this computer): a whole song from a prompt, with sung vocals or instrumental, at the project's tempo and key, landing on the Playlist as an audio clip. Takes several minutes on a laptop; the person can keep working. The first time it asks to download its models (3 to 11 GB, by the quality chosen); set_music_quality picks fast, high or best.",
              schema (obj ({ { "prompt", prop ("string", "Style, mood, instruments, voice, e.g. 'dark trap, eerie piano, hard 808s, male rap vocal'") },
                             { "lyrics", prop ("string", "Lyrics to sing, with [Verse] / [Chorus] tags (omit: the engine writes them)") },
                             { "instrumental", prop ("boolean", "No vocals") }, { "seconds", prop ("number", "Length in seconds (default 60, max 600); rounded to whole bars") },
                             { "key", prop ("string", "e.g. 'A minor' (omit: the project key, or the engine picks)") },
                             { "language", prop ("string", "The vocals' language code (en, es, hi, ur...). Omit: English, unless the person named a language") } }), { "prompt" })),
        tool ("set_music_quality", "The Sk@H Music Engine's quality: fast (small models, quickest), high (the engine's recommended models: much better vocals, lyrics and structure; ~8 GB) or best (the XL model, richest sound, slowest; ~11 GB, 16 GB of RAM). Omit quality to read the current one. New models download the next time a song is made.",
              schema (obj ({ { "quality", prop ("string", "fast, high or best") } }), {})),
        tool ("extend_song", "Sk@H Studio: a song from the library (the newest, or the one named) goes on past its end, in the same sound. The new version lands in the library; the old one stays.",
              schema (obj ({ { "song", prop ("string", "Words from its title (omit: the newest)") }, { "seconds", prop ("number", "How much longer (default 30)") },
                             { "lyrics", prop ("string", "Words for the new part, with a [Verse] or [Chorus] tag (omit: instrumental)") }, { "style", prop ("string", "Only to change its sound") } }), {})),
        tool ("replace_part", "Sk@H Studio: makes one part of a library song again (new words, another performance or another sound); everything outside it stays the same recording.",
              schema (obj ({ { "song", prop ("string", "Words from its title (omit: the newest)") }, { "part", prop ("string", "'chorus', 'verse 2', 'intro'...") },
                             { "from", prop ("number", "or: where it starts, in seconds") }, { "to", prop ("number", "and where it ends") },
                             { "lyrics", prop ("string", "New words (omit: the part's own words again)") }, { "style", prop ("string", "Only to change its sound") } }), {})),
        tool ("remix_sample", "Sk@H Music Engine: an AI remix of an audio clip in a new style (it keeps the clip's timing, so it lines up). close = stays near the original; loose = a free reinterpretation. The original is muted.",
              schema (obj ({ { "clip", prop ("integer", "Playlist clip index (omit: the last audio clip)") }, { "style", prop ("string", "The new style, e.g. 'UK drill, sliding 808s'") },
                             { "loose", prop ("boolean", "A free reinterpretation instead of a close remix") }, { "amount", prop ("number", "0 to 1: how much of the original it follows (default 0.5)") } }),
                      { "style" })),
        tool ("beat_around_sample", "Keep the sample playing and build a beat around it: its tempo and key are detected, the sample is warped to the grid, and drums, 808 and (optionally) chords and a melody in its key are written and arranged under it.",
              schema (obj ({ { "clip", prop ("integer", "Playlist clip index (omit: the last audio clip)") }, { "style", prop ("string", "trap, drill, boom bap, lo-fi, R&B, afrobeats, house...") },
                             { "chords", prop ("boolean", "Add chords too (default false: the sample is the harmony)") } }), {})),
        tool ("list_audio_clips", "The Playlist's audio clips (samples, recordings, Sk@H songs) with their clip index, name, track, start bar, length and whether they're warped.",
              schema (obj ({}), {})),
        tool ("inspire_idea", "Inspire me: a ready 4-bar idea (chord progression, melody and bass) in a mood and key, written into a pattern and looped. Moods: dark, sad, dreamy, happy, hype, love (R&B), epic, chill (lo-fi). Pass pattern and channels from the last result to replace that idea with another take.",
              schema (obj ({ { "mood", prop ("string", "dark, sad, dreamy, happy, hype, love, epic or chill") }, { "sound", prop ("string", "The chords' sound: piano, keys, pluck, bell, pad, strings, lead or guitar") },
                             { "melody_sound", prop ("string", "The melody's sound (default: bell over piano / keys / pads, else piano)") },
                             { "key", prop ("string", "e.g. 'A minor' (omit: the project key, or one that fits the mood)") }, { "bars", prop ("integer", "4 (default) or 8") },
                             { "chords", prop ("boolean", "Include the chords (default true)") }, { "melody", prop ("boolean", "Include the melody (default true)") },
                             { "bass", prop ("boolean", "Include the bass (default true)") }, { "pattern", prop ("integer", "Replace the idea in this pattern") },
                             { "channels", prop ("object", "{chords, melody, bass} channel indexes to reuse") } }), {})),
        tool ("open_idea_lab", "Open the Idea Lab window: hum (sing a melody or beatbox into the mic: live and recorded to notes), inspire (one-click ideas) or pads (mood chord pads, one key = one chord).",
              schema (obj ({ { "tab", prop ("string", "hum, inspire or pads") } }), {})),
        tool ("analyse_clip", "An audio clip's tempo (BPM), key and length, detected from its file (or read from its name).",
              schema (obj ({ { "clip", prop ("integer", "Playlist clip index (omit: the last audio clip)") } }), {})),
        tool ("level_parts", "Turn channels up or down in dB (finer and further than mix): several at once to balance a beat.",
              schema (obj ({ { "parts", obj ({ { "type", "array" }, { "items", schema (obj ({ { "channel", prop ("integer", "Channel index") }, { "db", prop ("number", "-24 to 18") } }), { "channel", "db" }) } }) } }), { "parts" })),
        tool ("master_gain", "Make the whole song louder or quieter (dB) by driving the master's limiter; the ceiling stays. Needs master_it first.", schema (obj ({ { "db", prop ("number", "-24 to 24") } }), { "db" })),
        tool ("drum_bus", "Route every drum part (kick, snare, clap, hats, percussion, Session Drummer; not the 808) into one mixer insert named Drums Bus and return its mixer_track, for effects or levels on 'the drums' together. Safe to call again.", schema (obj ({}), {})),
        tool ("clear_effects", "Take every effect off a mixer track (0 = master).", schema (obj ({ { "mixer_track", prop ("integer", "Mixer track index") } }), { "mixer_track" })),
        tool ("flip_sample", "Flip a sample like a producer: finds its best bars, brings them to the beat's tempo (repitched, so the key moves: the result says the new root), chops and replays them in a new order for hooks, and makes a filtered version for verses. Two new audio channels; put them on the Playlist with place_audio. beat_around_sample does this and builds the whole beat.",
              schema (obj ({ { "clip", prop ("integer", "Clip index (omit: the last audio clip)") }, { "style", prop ("string", "chops, stutter, halftime or reverse") },
                             { "bpm", prop ("number", "The beat's tempo (omit: the project's)") }, { "seed", prop ("integer", "Another number is another flip") }, { "semitones", prop ("integer", "Force the pitch (omit: what fits the tempo)") } }), {})),
        tool ("place_audio", "Put an audio channel's file on the Playlist from a bar on, repeated to fill the bars.",
              schema (obj ({ { "channel", prop ("integer", "Audio channel index") }, { "start_bar", prop ("number", "0 = the first bar") }, { "bars", prop ("number", "How many bars to fill") },
                             { "track", prop ("integer", "Playlist track row") } }), { "channel", "start_bar", "bars" })),
        tool ("loop_clip", "Repeat an audio clip back to back on its track until a bar (e.g. a sample under the whole arrangement).",
              schema (obj ({ { "clip", prop ("integer", "Playlist clip index (omit: the last audio clip)") }, { "until_bar", prop ("number", "Bar to fill to (0 = bar 1)") } }), { "until_bar" })),
        tool ("warp_clip", "Live-style auto-warp: lock an audio clip to the project tempo with warp markers (it then follows tempo changes without changing pitch).",
              schema (obj ({ { "clip", prop ("integer", "Playlist clip index (omit: the last audio clip)") } }), {})),
        tool ("slice_clip", "Live's Slice to New MIDI Track: chop an audio clip into pads of a new Drum Rack (one pad per slice from C1) plus a pattern that replays them, ready to re-sequence.",
              schema (obj ({ { "clip", prop ("integer", "Playlist clip index (omit: the last audio clip)") },
                             { "per", prop ("string", "transient (default), bar, beat, 8th or 16th") }, { "one_shot", prop ("boolean", "Pads play to the slice's end instead of gated") } }), {})),
        tool ("audio_to_midi", "Live's Convert to MIDI: turn an audio clip's melody, harmony (chords), bass or drums into notes in a new pattern under it (opens a progress window).",
              schema (obj ({ { "clip", prop ("integer", "Playlist clip index (omit: the last audio clip)") }, { "what", prop ("string", "melody, harmony, bass or drums") },
                             { "quantize", prop ("boolean", "Snap the notes to the grid") } }), {})),
        tool ("split_stems", "Split an audio clip into drums, bass, instruments and vocals (HT-Demucs, on this computer); opens the stem window.",
              schema (obj ({ { "clip", prop ("integer", "Playlist clip index (omit: the last audio clip)") } }), {})),
        tool ("session_grid", "Ableton-style Session view: turn the arrangement into a clip grid (each section pattern becomes a scene, audio clips loop in every scene) and show it, to launch sections live.",
              schema (obj ({}), {})),
        tool ("launch_scene", "Launch a scene of the clip grid (0 = the first), in time with the music.", schema (obj ({ { "scene", prop ("integer", "Scene index") } }), { "scene" })),
        tool ("stop_clips", "Stop every clip playing in the clip grid.", schema (obj ({}), {})),
        tool ("back_to_arrangement", "Give the tracks back to the Playlist (the arrangement plays again).", schema (obj ({}), {})),
        tool ("sample_to_song", "Suno-style sample to song: a whole song (drums, bass, keys, vocals with lyrics...) built around an audio clip on the Playlist, at the sample's tempo and key, on the person's computer, then (stems true, default) split into stems on their own tracks. The heaviest job: 20+ minutes on a laptop; it reports by itself when done.",
              schema (obj ({ { "clip", prop ("integer", "Playlist clip index of the sample (omit: the last audio clip)") },
                             { "prompt", prop ("string", "The style and what to add, in the person's words, e.g. 'dark R&B, soft drums, female vocals'") },
                             { "lyrics", prop ("string", "Lyrics with [Verse] / [Chorus] tags; omit and the songwriter writes them") },
                             { "instrumental", prop ("boolean", "No vocals") },
                             { "seconds", prop ("number", "Song length (default 90)") },
                             { "stems", prop ("boolean", "Split the result into stems (default true)") },
                             { "language", prop ("string", "The vocals' language code (en, es, hi, ur...). Omit: English, unless the person named a language") } }), { "prompt" })),
        tool ("produce", "Sk@H's beat engine, in plain words: builds a whole beat or song in one go (channels, drums, 808, chords, melody, sections, mix, arrangement) and plays it; changes the beat it built ('hats busier', 'new melody', 'darker chords', 'louder 808', 'change the key to F minor', 'faster', 'switch to drill'); and does the audio jobs by name: 'warp it', 'chop it per bar', 'split stems', 'convert the melody to MIDI', 'session view', 'launch scene 2', 'flip a sample', 'inspire me (dark)', 'open the idea lab', 'hum a melody', 'chord pads'. Returns what it did.",
              schema (obj ({ { "request", prop ("string", "What the person asked, in their own words, with every detail they gave (artists, style, mood, BPM, key, sounds). For a change, just the change, as they said it.") },
                             { "structure", prop ("string", "Optional song plan: sections with bars, e.g. 'intro 8, hook 16, verse 16, hook 16, bridge 8, hook 16, outro 8' (sections: intro, hook, verse, bridge, breakdown, outro)") } }),
                     { "request" })),
        tool ("get_effects", "Read a mixer track's effects (0 = master): each slot's effect, title, on/off and wet, and its knobs in their real units (dB, Hz, ms, %, ratio, options), the changed ones first. Ask for one slot (slot or effect name) to see all its knobs. Read before you change a sound.",
              schema (obj ({ { "mixer_track", prop ("integer", "Mixer track index") }, { "slot", prop ("integer", "One slot (omit: all)") }, { "effect", prop ("string", "Or the slot by its effect's name, e.g. 'eq', 'compressor'") } }), { "mixer_track" })),
        tool ("set_effect", "Turn the knobs of one effect on a mixer track, by name, in real units: '-4.5 dB', '320 Hz', '2.4 kHz', '4:1', '12 ms', '35%', or an option's name ('Bell', 'Low Cut', 'On'). Facet EQ's bands are '1 Shape', '1 Freq', '1 Gain', '1 Q', '1 Slope' up to 8, with '1 Range' and '1 Threshold' for a dynamic band; Crest Compressor has Threshold, Ratio, Attack, Release, Knee, Mix. Also switches the slot on or off and sets its wet (mix 0..1).",
              schema (obj ({ { "mixer_track", prop ("integer", "Mixer track index") }, { "slot", prop ("integer", "Slot index (or give effect)") }, { "effect", prop ("string", "The slot by its effect's name") },
                             { "knobs", obj ({ { "type", "array" }, { "items", schema (obj ({ { "name", prop ("string", "The knob's name (get_effects shows them)") }, { "value", prop ("string", "In its real unit, e.g. '-3 dB' or '2.5 kHz'") } }), { "name", "value" }) } }) },
                             { "enabled", prop ("boolean", "The slot on (true) or bypassed") }, { "mix", prop ("number", "The slot's wet, 0..1") } }), { "mixer_track" })),
        tool ("mix_like", "Sk@H's mix engineer: listens to every part, then mixes the whole beat in a style or an artist's sound (UK drill, NY drill, trap, dark trap, rage, plugg, R&B, Toronto, afrobeats, amapiano, house, EDM, boom bap, lo-fi, pop, rap): each part on its own insert, EQ (high passes, cuts where one part masks another, dynamic dips under the vocal), compression, 808 saturation and a sidechain duck under the kick, de-essing, room and delay, the master at the style's loudness; then it listens again and reports before and after, with a graph. Its own slots are named Sk@H and replaced the next time; the person's effects stay. compare_mix A/Bs it. Takes about a minute.",
              schema (obj ({ { "style", prop ("string", "The style or artist, in the person's words (omit: a clean modern rap mix)") },
                             { "what", obj ({ { "type", "string" }, { "enum", juce::Array<juce::var> { "song", "pattern" } }, { "description", "song (default) or the current pattern" } }) } }), {})),
        tool ("compare_mix", "A/B Sk@H's last mix_like against the mix before it: 'before', 'after' or 'toggle'.",
              schema (obj ({ { "which", prop ("string", "before, after or toggle") } }), {})),
        tool ("analyze_mix", "Listen to the mix: renders the song (or the current pattern) offline and measures loudness (LUFS), peaks and clipping, each channel's level and frequency balance, the low end (kick vs 808 clash), stereo width, and what is too loud or buried. Returns findings with fixes. Takes a few seconds to a minute.",
              schema (obj ({ { "what", obj ({ { "type", "string" }, { "enum", juce::Array<juce::var> { "song", "pattern" } }, { "description", "song (default when the Playlist has clips) or the current pattern" } }) } }), {})),
        tool ("music_knowledge", "Sk@H's music notes for 2026: a genre's or an artist's sound (tempo, groove, drums, bass, harmony, sounds, vocals, mix, arrangement, references, where it stands in 2026, the tags for the music engine), or what's trending in 2026 (query 'trends'). Look it up before building a style you're unsure of, and when someone names an artist or a new genre (sexy drill, jerk, Afro house, speed garage, pluggnb, botanica...).",
              schema (obj ({ { "query", prop ("string", "A genre, an artist, or 'trends'") } }), { "query" })),
        tool ("do_action", "Do anything in Scattah Studio's menus, keys, switches and settings in one step: finds the best match for a few words and runs it (opens the window, flips the switch, runs the menu item). Actions that discard work (new, open, close, quit, delete, clear) need confirm true, after the person said yes.",
              schema (obj ({ { "query", prop ("string", "A few words: 'mixer', 'metronome', 'export mp3', 'piano roll', 'snap', 'browser'") },
                             { "confirm", prop ("boolean", "The person agreed to an action that discards work") } }), { "query" })),
        tool ("find_action", "Search everything Scattah Studio can do from its menus, keys, switches and settings (the command palette). Returns up to 8 matches with an id for run_action, where it lives, its keys and its state.",
              schema (obj ({ { "query", prop ("string", "A few words, e.g. 'metronome', 'export mp3', 'mixer', 'snap', 'browser', 'dark theme'") } }), { "query" })),
        tool ("run_action", "Run an action found with find_action (opens the window, flips the switch, runs the menu item). Actions that discard work (new, open, close, quit, delete, clear, revert) need confirm true, after the person said yes.",
              schema (obj ({ { "id", prop ("string", "The id from find_action") }, { "confirm", prop ("boolean", "The person agreed to an action that discards work") } }), { "id" })),
    };
    return tools;
}
} // namespace lynx::skah
