#include "core/MixEngineer.h"

#include <algorithm>
#include <cstdio>
#include <map>

namespace lynx::mixeng
{
namespace
{
std::string lower (std::string s)
{
    for (auto& c : s) c = (char) std::tolower ((unsigned char) c);
    return s;
}

std::string dbText (double db)
{
    char b[32];
    std::snprintf (b, sizeof b, "%s%.1f dB", db > 0 ? "+" : "", db);
    return b;
}

Style make (const char* id, const char* name, double lufs, double vocal, double bass, double snare, double hats, double lead, double keys, double pad,
            double vRev, double vDel, double mRev, double sat, double air, double ratio, double duck, const char* master, const char* sound)
{
    Style s;
    s.id = id; s.name = name; s.targetLufs = lufs;
    s.vocal = vocal; s.bass = bass; s.snare = snare; s.hats = hats; s.lead = lead; s.keys = keys; s.pad = pad;
    s.vocalReverb = vRev; s.vocalDelay = vDel; s.melodicReverb = mRev; s.bassSaturation = sat; s.vocalAirDb = air; s.vocalRatio = ratio;
    s.bassUnderKickDuck = duck; s.master = master; s.sound = sound;
    return s;
}
} // namespace

std::string hzText (double hz)
{
    char b[32];
    if (hz >= 1000.0) std::snprintf (b, sizeof b, "%.1f kHz", hz / 1000.0);
    else std::snprintf (b, sizeof b, "%.0f Hz", hz);
    return b;
}

const std::vector<Style>& styles()
{
    //                     id          name             LUFS  vocal  808  snare  hats  lead  keys   pad   vRev  vDel  mRev  sat   air  ratio duck  master
    static const std::vector<Style> all {
        make ("rap",       "Modern rap",     -9.0,  2.0, 0.5,  0.0, -7.0, -3.0, -4.0, -8.0, 0.12, 0.12, 0.18, 0.35, 2.0, 4.0, 0.8, "Master Loud",
              "vocal on top and dry-ish, kick and 808 locked, melody under the vocal"),
        make ("ukdrill",   "UK drill",       -8.0,  2.5, 1.5, -0.5, -6.0, -2.5, -4.0, -8.0, 0.10, 0.16, 0.22, 0.5,  2.5, 4.0, 1.0, "Master Loud",
              "sliding 808 up front and saturated, crisp snares, dark melody wide behind a tight, forward vocal with a short slap delay"),
        make ("nydrill",   "NY drill",       -7.5,  2.5, 1.5,  0.0, -6.0, -3.0, -4.0, -8.0, 0.10, 0.14, 0.2,  0.6,  2.5, 4.5, 1.0, "Master Loud",
              "aggressive gliding 808, loud snares and claps, choir and strings wide, a hard, in-your-face vocal"),
        make ("trap",      "Trap",           -8.0,  2.0, 1.0,  0.0, -6.5, -3.0, -4.0, -8.0, 0.14, 0.14, 0.2,  0.4,  2.0, 4.0, 0.9, "Master Loud",
              "big 808 and kick together, bright busy hats sitting back, bells and keys wide, the vocal on top"),
        make ("darktrap",  "Dark trap",      -8.0,  1.5, 1.5,  0.0, -7.0, -2.5, -3.5, -7.0, 0.18, 0.15, 0.28, 0.45, 1.5, 4.0, 0.9, "Master Loud",
              "heavy, distorted 808, eerie keys with long reverb, a darker top end"),
        make ("rage",      "Rage",           -7.0,  1.0, 1.5,  0.0, -6.0, -1.5, -4.0, -6.0, 0.15, 0.12, 0.2,  0.7,  2.5, 5.0, 1.0, "Master Loud",
              "a loud, distorted 808, a huge supersaw lead almost as loud as the vocal, squashed and bright"),
        make ("plugg",     "Plugg",          -9.0,  2.0, 0.5,  0.0, -7.0, -2.0, -4.0, -7.0, 0.2,  0.15, 0.3,  0.3,  2.0, 3.5, 0.8, "Master Balanced",
              "soft, dreamy synths and music box up front, a round 808, gentle hats"),
        make ("rnb",       "R&B",            -10.0, 3.0, 0.0,  0.0, -8.0, -4.0, -3.0, -6.0, 0.25, 0.2,  0.3,  0.15, 1.5, 3.0, 0.6, "Master Warm",
              "a warm, close, lush vocal with long reverb and delay throws, soft drums, warm keys"),
        make ("toronto",   "Toronto dark",   -10.0, 2.5, 1.0, -1.0, -8.0, -4.0, -3.5, -6.0, 0.22, 0.2,  0.35, 0.25, 1.5, 3.0, 0.7, "Master Warm",
              "moody and spacious: a filtered, warm low end, the vocal intimate and up front, everything else in a haze"),
        make ("afro",      "Afrobeats",      -9.0,  2.0, -1.0, -1.0, -6.0, -3.0, -3.0, -6.0, 0.2,  0.15, 0.25, 0.15, 2.0, 3.0, 0.5, "Master Balanced",
              "bouncy percussion and shakers present, a round bass, a bright, sweet vocal"),
        make ("amapiano",  "Amapiano",       -9.0,  1.5, 1.0, -2.0, -6.0, -3.0, -2.5, -6.0, 0.2,  0.15, 0.3,  0.2,  1.5, 3.0, 0.6, "Master Balanced",
              "the log drum big and bouncy, airy shakers, warm keys and pads"),
        make ("house",     "House",          -8.0,  1.0, -2.0, -2.0, -6.0, -3.0, -3.0, -6.0, 0.2,  0.15, 0.3,  0.2,  2.0, 3.0, 1.0, "Master Loud",
              "the four-on-the-floor kick leads, the bass ducks under it, wide stabs and pads"),
        make ("edm",       "EDM",            -7.0,  1.0, -2.0, -1.0, -6.0, -1.0, -3.0, -5.0, 0.18, 0.15, 0.3,  0.25, 2.5, 3.5, 1.0, "Master Loud",
              "a punchy kick with everything pumping under it, a huge, bright lead"),
        make ("boombap",   "Boom bap",       -10.0, 2.0, -1.0, 1.0, -6.0, -4.0, -3.0, -7.0, 0.12, 0.08, 0.18, 0.2,  1.0, 3.5, 0.5, "Master Warm",
              "dusty, punchy kick and snare at the front, the sample warm and a little darker, the vocal clear and dry"),
        make ("lofi",      "Lo-fi",          -12.0, 1.0, -1.0, 0.0, -6.0, -3.0, -2.0, -6.0, 0.2,  0.1,  0.3,  0.15, 0.0, 3.0, 0.4, "Master Warm",
              "soft and warm: dulled highs, gentle drums, keys and the sample up front"),
        make ("pop",       "Pop",            -9.0,  3.0, -1.0, 0.0, -7.0, -3.0, -3.0, -6.0, 0.18, 0.15, 0.25, 0.2,  2.5, 3.5, 0.6, "Master Balanced",
              "the vocal clearly on top and bright, a tight low end, everything polished") };
    return all;
}

const Style& findStyle (const std::string& request)
{
    const auto r = lower (request);
    const auto& all = styles();
    auto by = [&] (const char* id) -> const Style& { for (const auto& s : all) if (s.id == id) return s; return all.front(); };
    // the words (genres, aliases, and artists' sounds people ask for) to a style
    static const std::vector<std::pair<const char*, const char*>> words {
        { "uk drill", "ukdrill" }, { "ny drill", "nydrill" }, { "brooklyn", "nydrill" }, { "bronx", "nydrill" }, { "drill", "ukdrill" },
        { "central cee", "ukdrill" }, { "digga d", "ukdrill" }, { "headie", "ukdrill" }, { "pop smoke", "nydrill" }, { "kay flock", "nydrill" },
        { "dark trap", "darktrap" }, { "metro", "darktrap" }, { "21 savage", "darktrap" }, { "rage", "rage" }, { "playboi", "rage" }, { "carti", "rage" },
        { "ken carson", "rage" }, { "destroy lonely", "rage" }, { "travis", "rage" }, { "pluggnb", "plugg" }, { "plugg", "plugg" },
        { "r&b", "rnb" }, { "rnb", "rnb" }, { "sza", "rnb" }, { "brent", "rnb" }, { "summer walker", "rnb" },
        { "toronto", "toronto" }, { "drake", "toronto" }, { "ovo", "toronto" }, { "partynextdoor", "toronto" }, { "the weeknd", "toronto" },
        { "amapiano", "amapiano" }, { "afro", "afro" }, { "burna", "afro" }, { "wizkid", "afro" }, { "rema", "afro" }, { "tems", "afro" },
        { "house", "house" }, { "fred again", "house" }, { "edm", "edm" }, { "festival", "edm" }, { "future bass", "edm" }, { "dubstep", "edm" },
        { "boom bap", "boombap" }, { "boombap", "boombap" }, { "90s", "boombap" }, { "lo-fi", "lofi" }, { "lofi", "lofi" }, { "lo fi", "lofi" },
        { "pop", "pop" }, { "trap", "trap" }, { "future", "trap" }, { "lil baby", "trap" }, { "gunna", "trap" }, { "young thug", "trap" },
        { "rap", "rap" }, { "hip hop", "rap" }, { "hip-hop", "rap" } };
    for (const auto& [w, id] : words)
        if (r.find (w) != std::string::npos) return by (id);
    return all.front();
}

double placeOf (const Style& style, const std::string& role, bool voice)
{
    if (role == "kick") return 0.0;
    if (role == "bass") return std::min (style.bass, 1.0);
    if (role == "vocal") return style.vocal;
    if (role == "snare") return style.snare - 1.0;
    if (role == "hats") return style.hats - 3.0;
    if (role == "perc" || role == "fx") return -9.0;
    if (voice) return role == "lead" ? style.lead : role == "keys" ? style.keys : role == "pad" ? style.pad : -5.0;
    // a beat on its own: the melody next to the kick, the chords right behind it
    if (role == "lead") return std::max (style.lead + 3.0, -0.5);
    if (role == "keys") return std::max (style.keys + 2.5, -1.5);
    if (role == "pad") return std::max (style.pad + 5.0, -3.0);
    return -4.0;
}

std::vector<std::pair<std::string, double>> settle (const mixanalysis::Report& report, const Style& style)
{
    using namespace mixanalysis;
    std::vector<std::pair<std::string, double>> out;
    const Measures* kick = nullptr;
    bool voice = false;
    for (const auto& m : report.stems)
    {
        const auto role = roleOf (m.name);
        if (role == "kick" && (kick == nullptr || m.lufs > kick->lufs)) kick = &m;
        voice = voice || (role == "vocal" && m.lufs > -50.0);
    }
    if (kick == nullptr) return out;
    for (const auto& m : report.stems)
    {
        if (&m == kick || m.lufs < -50.0) continue;
        const double d = std::clamp (kick->lufs + placeOf (style, roleOf (m.name), voice) - m.lufs, -14.0, 10.0);
        if (std::abs (d) >= 0.7) out.push_back ({ m.name, std::round (d * 2.0) / 2.0 });
    }
    return out;
}

Plan plan (const mixanalysis::Report& report, const Style& style)
{
    using namespace mixanalysis;
    Plan p;
    p.style = style;
    p.masterPreset = style.master;
    p.targetLufs = std::min (style.targetLufs, -8.5); // (1.4: louder than this the limiter is heard before the beat is)

    // the anchor: the kick (else the 808, else the mix)
    const Measures* kick = nullptr;
    const Measures* bass = nullptr;
    for (const auto& m : report.stems)
    {
        const auto role = roleOf (m.name);
        if (role == "kick" && (kick == nullptr || m.lufs > kick->lufs)) kick = &m;
        if (role == "bass" && (bass == nullptr || m.lufs > bass->lufs)) bass = &m;
    }
    const auto* anchor = kick != nullptr ? kick : bass;
    const double anchorLufs = anchor != nullptr ? anchor->lufs : report.mix.lufs - 4.0;
    p.anchor = anchor != nullptr ? anchor->name : "the mix";
    const double anchorOffset = anchor == nullptr ? 0.0 : anchor == bass ? -style.bass : 0.0; // the 808 as anchor: where the kick would be

    bool voice = false;
    for (const auto& m : report.stems) voice = voice || (roleOf (m.name) == "vocal" && m.lufs > -50.0);
    auto wantFor = [&] (const std::string& role) -> double { return placeOf (style, role, voice); };

    const bool hasBass = bass != nullptr;
    for (const auto& m : report.stems)
    {
        StemMove s;
        s.name = m.name;
        s.role = roleOf (m.name);
        const auto& role = s.role;

        // --- level against the anchor (at most 6 dB a pass; small moves are left alone)
        if (&m != anchor)
        {
            const double want = anchorLufs + anchorOffset + wantFor (role);
            const double d = std::clamp (want - m.lufs, -6.0, 6.0);
            if (std::abs (d) >= 1.0)
            {
                s.levelDb = std::round (d * 2.0) / 2.0;
                s.why.push_back ((s.levelDb > 0 ? "Up " : "Down ") + dbText (std::abs (s.levelDb)).substr (1) + " to sit " + (wantFor (role) >= 0 ? "level with or over" : "behind")
                                 + " the " + (anchor != nullptr ? roleOf (anchor->name) : std::string ("mix")) + ", as " + style.name + " mixes do");
            }
        }

        // --- the clean-up EQ every role gets
        auto cut = [&] (double hz, const std::string& why) { s.eq.push_back ({ EqBand::lowCut, hz, 0.0, 0.7, 24, 0.0, -30.0, why }); };
        if (role == "kick") cut (28.0, "High pass at 28 Hz: rumble only eats headroom");
        else if (role == "bass") cut (24.0, "High pass at 24 Hz: the sub stays, the rumble goes");
        else if (role == "vocal") cut (style.id == "rnb" ? 75.0 : 95.0, "High pass on the vocal: no boom from the mic");
        else if (role == "snare") cut (90.0, "High pass on the snare at 90 Hz: its body stays, the low end is the kick's");
        else if (role == "hats") cut (320.0, "High pass on the hats at 320 Hz");
        else if (role == "perc") cut (160.0, "High pass on the percussion at 160 Hz");
        else if (role == "pad") cut (hasBass ? 200.0 : 120.0, "High pass on the pad so it doesn't cloud the 808");
        else if (role == "lead" || role == "keys" || role == "other") cut (hasBass ? 140.0 : 90.0, "High pass under the melody: the low end is the kick's and the 808's");

        // the low mids: boxy parts get a gentle dip
        if ((role == "keys" || role == "pad" || role == "lead") && m.regionShare[1] > 0.35)
            s.eq.push_back ({ EqBand::bell, 380.0, -2.5, 1.2, 24, 0.0, -30.0, "Dip at 380 Hz: the chords were boxy (" + std::to_string ((int) std::lround (m.regionShare[1] * 100.0)) + "% of their energy in the low mids)" });
        if (role == "vocal")
        {
            if (m.regionShare[1] > 0.3) s.eq.push_back ({ EqBand::bell, 300.0, -2.0, 1.2, 24, 0.0, -30.0, "Dip at 300 Hz on the vocal: it was muddy" });
            s.eq.push_back ({ EqBand::bell, 3200.0, 1.5, 0.8, 24, 0.0, -30.0, "Presence +1.5 dB at 3.2 kHz: the words come forward" });
            if (style.vocalAirDb > 0.1) s.eq.push_back ({ EqBand::highShelf, 10000.0, style.vocalAirDb, 0.7, 24, 0.0, -30.0, "Air " + dbText (style.vocalAirDb) + " above 10 kHz, the " + style.name + " sheen" });
            // harshness: a dynamic dip that only acts on the loud, sharp words
            if (m.regionShare[3] > 0.2)
                s.eq.push_back ({ EqBand::bell, 4200.0, 0.0, 1.6, 24, -3.5, m.spectrumDb[19] - 4.0, "A dynamic dip at 4.2 kHz: it only bites on the harsh, loud syllables" });
            s.deess = true;
            s.why.push_back ("De-esser around 6.5 kHz: the S's stop spitting");
            s.comp = { true, m.rmsDb + 3.0, style.vocalRatio, 4.0, 60.0, false, "Compression " + std::to_string ((int) style.vocalRatio) + ":1 so every word sits at the same level" };
            s.reverb = style.vocalReverb;
            s.delay = style.vocalDelay;
        }
        if (role == "bass")
        {
            if (style.bassSaturation > 0.05)
            {
                s.saturation = style.bassSaturation;
                s.why.push_back ("Saturation on the 808 (" + std::to_string ((int) std::lround (style.bassSaturation * 100)) + "%): harmonics so it's heard on phones and laptops");
            }
            s.comp = { true, m.rmsDb + 4.0, 3.0, 15.0, 120.0, false, "Light compression on the 808: every note the same weight" };
        }
        if (role == "kick")
            s.eq.push_back ({ EqBand::bell, 3500.0, 1.5, 1.0, 24, 0.0, -30.0, "Click +1.5 dB at 3.5 kHz: the kick cuts through the 808" });
        if (role == "snare")
            s.comp = { true, m.rmsDb + 6.0, 3.0, 8.0, 80.0, false, "Compression on the snare: a tighter crack" };
        if (role == "lead" || role == "keys" || role == "pad") s.reverb = style.melodicReverb;

        p.stems.push_back (std::move (s));
    }

    // --- the clashes: the part that should lead keeps its band; the other makes room
    auto find = [&] (const std::string& name) -> StemMove* { for (auto& s : p.stems) if (s.name == name) return &s; return nullptr; };
    for (const auto& c : report.spots)
    {
        auto* room = find (c.b);
        auto* lead = find (c.a);
        if (room == nullptr || lead == nullptr) continue;
        const auto pct = std::to_string ((int) std::lround (c.overlap * 100.0)) + "%";
        if (c.region == 0)
        {
            const bool kickBass = (lead->role == "kick" && room->role == "bass") || (lead->role == "bass" && room->role == "kick");
            if (kickBass)
            {
                auto* b = lead->role == "bass" ? lead : room;
                if (style.bassUnderKickDuck > 0.05)
                {
                    b->comp = { true, -30.0, 4.0 + 4.0 * style.bassUnderKickDuck, 1.0, 90.0, true,
                                "The 808 ducks under every kick (sidechain): they shared the low end " + pct + " of the time" };
                }
                continue;
            }
            // something else in the low end: it gets a higher high pass
            for (auto& e : room->eq)
                if (e.type == EqBand::lowCut) { e.hz = std::max (e.hz, 160.0); e.why = "High pass at 160 Hz on \"" + room->name + "\": it was loud in the low end with \"" + lead->name + "\" " + pct + " of the time"; }
            continue;
        }
        const double depth = -std::clamp (2.0 + 3.0 * (c.overlap - 0.4) / 0.6, 2.0, 5.0);
        const bool dynamicDip = lead->role == "vocal" && (room->role == "lead" || room->role == "keys" || room->role == "pad" || room->role == "other");
        EqBand b { EqBand::bell, c.centreHz, dynamicDip ? 0.0 : depth, 1.4, 24, dynamicDip ? depth : 0.0, c.bDb - 3.0, "" };
        b.why = std::string (dynamicDip ? "A dynamic dip of " : "A cut of ") + dbText (depth).substr (1) + " at " + hzText (c.centreHz) + " on \"" + room->name + "\": it was masking \""
                + lead->name + "\" in the " + regionName (c.region) + " " + pct + " of the time" + (dynamicDip ? " (it only dips while the band is loud)" : "");
        room->eq.push_back (b);
    }

    // --- the master
    p.notes.push_back ("The " + style.name + " sound: " + style.sound + ".");
    p.notes.push_back ("The master gets " + style.master + " and goes for about " + std::to_string ((int) std::lround (style.targetLufs)) + " LUFS.");
    return p;
}
} // namespace lynx::mixeng
