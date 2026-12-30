// Scattah Studio 0.9: sample flips, song edits, the finish, Tune's harmonies, the new kits, artists, songs and plugins

#include "core/AceGen.h"
#include "core/ChainPresets.h"
#include "core/LynxTune.h"
#include "core/MusicKnowledge.h"
#include "core/PluginKnowledge.h"
#include "core/SampleFlip.h"
#include "core/SongFinish.h"

namespace scattah090
{
std::vector<float> tones (double seconds, double rate, double hz, double level)
{
    std::vector<float> x ((std::size_t) (seconds * rate));
    for (std::size_t i = 0; i < x.size(); ++i)
    {
        const auto t = (double) i / rate, beat = std::fmod (t, 0.5);
        x[i] = (float) (level * (std::sin (6.283185307 * hz * t) * 0.5 + std::sin (6.283185307 * 60.0 * t) * std::exp (-beat * 8.0)));
    }
    return x;
}
double partAt (const std::vector<float>& x, double rate, double hz)
{
    double a = 0.0, b = 0.0;
    const auto from = x.size() / 2, n = x.size() - from;
    for (std::size_t i = from; i < x.size(); ++i)
    {
        const auto w = 0.5 - 0.5 * std::cos (6.283185307 * (double) (i - from) / (double) n);
        a += w * x[i] * std::cos (6.283185307 * hz * (double) i / rate);
        b += w * x[i] * std::sin (6.283185307 * hz * (double) i / rate);
    }
    return 20.0 * std::log10 (4.0 * std::hypot (a, b) / (double) n + 1.0e-9);
}
} // namespace scattah090

TEST (scattah090_a_flip_is_exactly_its_bars_long_and_clean)
{
    const auto x = scattah090::tones (20.0, 44100.0, 220.0, 0.5);
    lynx::flip::Source s;
    s.left = s.right = x.data(), s.frames = (std::int64_t) x.size(), s.rate = 44100.0, s.bpm = 120.0;
    for (const auto style : { lynx::flip::Style::chops, lynx::flip::Style::stutter, lynx::flip::Style::halftime, lynx::flip::Style::reverse, lynx::flip::Style::bed })
    {
        lynx::flip::Options o;
        o.style = style, o.bpm = 140.0, o.bars = 4;
        const auto a = lynx::flip::make (s, o), b = lynx::flip::make (s, o);
        CHECK (std::abs ((double) a.left.size() - 4 * 4 * 60.0 / 140.0 * 48000.0) < 2.0);
        CHECK (a.left == b.left && a.right == b.right);
        double e = 0.0;
        bool clean = true;
        for (auto v : a.left) clean = clean && std::isfinite (v) && std::abs (v) <= 1.0f, e += (double) v * v;
        CHECK (clean);
        CHECK (e / (double) a.left.size() > 1.0e-5);
    }
    CHECK (lynx::flip::fitSemitones (120.0, 120.0) == 0 && lynx::flip::fitSemitones (70.0, 140.0) == 0);
}

TEST (scattah090_a_song_is_finished_loud_clean_and_the_same_length)
{
    auto l = scattah090::tones (8.0, 48000.0, 440.0, 0.12), r = scattah090::tones (8.0, 48000.0, 443.0, 0.10);
    const auto n = l.size();
    const auto report = lynx::songfinish::finish (l, r, 48000.0);
    CHECK (l.size() == n && r.size() == n);
    CHECK (std::abs (report.lufsAfter + 10.0) < 1.0);
    CHECK (report.truePeak < -0.8);
    std::vector<float> silentL (48000, 0.0f), silentR (48000, 0.0f);
    lynx::songfinish::finish (silentL, silentR, 48000.0);
    CHECK (std::all_of (silentL.begin(), silentL.end(), [] (float v) { return v == 0.0f; }));
}

TEST (scattah090_tune_sings_harmonies_in_the_key_and_off_is_the_old_sound)
{
    using namespace lynx;
    constexpr double rate = 48000.0;
    std::vector<float> in ((std::size_t) (rate * 3.0));
    double phase = 0.0;
    for (std::size_t i = 0; i < in.size(); ++i)
    {
        phase += 261.63 * std::exp2 (0.2 * std::sin (6.283185307 * 5.0 * (double) i / rate) / 12.0) / rate;
        double s = 0.0;
        for (int h = 1; h < 20; ++h) s += std::sin (6.283185307 * h * phase) / h;
        in[i] = (float) (0.1 * s);
    }
    const auto sung = [&] (int mode, float level) {
        auto slot = makeEffectSlot (EffectKind::lynxTune); // (C major)
        slot.params[lynxtune::retune] = 0.0f;
        slot.params[lynxtune::harmony] = (float) mode / (float) (lynxtune::harmonyModes - 1);
        slot.params[lynxtune::harmonyLevel] = level;
        auto fx = makeEffect (EffectKind::lynxTune);
        fx->prepare (rate);
        auto l = in, r = in;
        for (std::size_t i = 0; i + 256 <= in.size(); i += 256) fx->process (l.data() + i, r.data() + i, 256, slot.params, 120.0);
        return std::pair { l, r };
    };
    const auto off = sung (0, 1.0f), silent = sung (3, 0.0f), thirds = sung (3, 1.0f), fifth = sung (4, 1.0f);
    CHECK (off.first == silent.first);
    const auto e4 = 329.63, a3 = 220.0, g4 = 392.0, dSharp = 311.13;
    CHECK (scattah090::partAt (off.first, rate, e4) < -80.0);
    CHECK (scattah090::partAt (thirds.first, rate, e4) > -50.0);  // a third up in C major is E
    CHECK (scattah090::partAt (thirds.second, rate, a3) > -50.0); // ... a third down is A
    CHECK (scattah090::partAt (thirds.first, rate, dSharp) < -80.0);
    CHECK (scattah090::partAt (fifth.first, rate, g4) > -50.0);
    CHECK (thirds.first != thirds.second);
    // the note under each in A minor
    const auto minor = vocal::scaleMask (vocal::Scale::minor, 9, 0xfff);
    CHECK (lynxtune::harmonyOffsets (1, 69, minor).first == 3 && lynxtune::harmonyOffsets (1, 72, minor).first == 4);
    CHECK (lynxtune::wavesLaw == lynxtune::breathiness + 1); // (projects saved before keep their meaning)
}

TEST (scattah090_vocal_chains_plugins_and_songs_are_all_there)
{
    using namespace lynx;
    for (const auto* name : { "Icy Melodic", "Low Haze Vocal", "Night Falsetto", "Silk Runs", "Psychedelic Rap", "Space Croon", "Melodic Rap", "Baby Voice", "Gospel Stack", "80s Night Vocal", "Slowed Vocal" })
        CHECK (chains::find (name) != nullptr);
    std::set<std::string> names;
    for (const auto& p : plugins::all())
    {
        CHECK (names.insert (p.name).second);
        CHECK (p.instrument ? ! p.sounds.empty() : (*p.chain != 0 || *p.effect != 0));
        if (*p.chain != 0) CHECK (chains::find (p.chain) != nullptr);
    }
    CHECK (std::string (plugins::find ("put RC-20 on the piano")->name) == "RC-20 Retro Color");
    CHECK (std::string (plugins::find ("load analog lab 5")->name) == "Analog Lab V");
    CHECK (plugins::find ("vital drums for the hook") == nullptr);
    std::set<std::string> artists;
    for (const auto& a : knowledge::artists())
    {
        CHECK (artists.insert (a.name).second);
        CHECK (knowledge::genreById (a.genre) != nullptr);
    }
    for (const auto& t : knowledge::tracks()) CHECK (artists.count (t.artist) == 1);
    const auto m = knowledge::mentions ("something like Nav and M Huncho");
    CHECK (m.artists.size() == 2);
    CHECK (knowledge::mentions ("The Weeknd Blinding Lights type beat").tracks.size() == 1);
}
