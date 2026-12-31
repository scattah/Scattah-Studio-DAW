// Scattah Studio 0.10: Scattah Nova (core/NovaSynth.h)

#include "core/NovaSynth.h"

namespace scattah100
{
std::pair<std::vector<float>, std::vector<float>> play (const lynx::ChannelDef& c, std::vector<int> keys, double hold, double seconds, int block, bool* over = nullptr)
{
    const auto n = (int) (seconds * 48000.0);
    std::vector<float> l ((std::size_t) n), r ((std::size_t) n);
    auto e = lynx::makeInstrument (lynx::InstrumentKind::nova);
    e->prepare (48000.0);
    e->configure (c, 140.0);
    for (auto k : keys) e->noteOn (k, 0.8f);
    auto down = true;
    for (int at = 0; at < n;)
    {
        const auto release = (int) (hold * 48000.0);
        if (down && at >= release) { for (auto k : keys) e->noteOff (k); down = false; }
        const auto m = std::min ({ block, n - at, down ? release - at : n });
        e->render (l.data() + at, r.data() + at, m, 1.0f, 1.0f);
        at += m;
    }
    if (over != nullptr) *over = e->idle();
    return { l, r };
}
double pitchOf (const std::vector<float>& x, std::size_t from, std::size_t n) // rising zero crossings
{
    int count = 0;
    double first = -1.0, last = 0.0;
    for (auto i = from + 1; i < from + n; ++i)
        if (x[i - 1] < 0.0f && x[i] >= 0.0f)
        {
            const auto at = (double) i - x[i] / (x[i] - x[i - 1]);
            if (first < 0.0) first = at; else ++count;
            last = at;
        }
    return count > 0 ? 48000.0 * count / (last - first) : 0.0;
}
} // namespace scattah100

TEST (scattah100_nova_plays_in_tune_and_every_sound_is_clean)
{
    namespace np = lynx::nova::p;
    CHECK (lynx::nova::sounds().size() >= 130);
    auto c = *lynx::banks::defaultChannel (lynx::InstrumentKind::nova, "Nova");
    for (int i = 0; i < lynx::nova::paramCount; ++i) lynx::nova::setValue (c, i, lynx::nova::defaultValue (i));
    lynx::nova::setValue (c, np::waveA, 0.0f);
    lynx::nova::setValue (c, np::drift, 0.0f);
    lynx::nova::setValue (c, np::reverb, 0.0f);
    for (const auto key : { 33, 57, 69, 93 })
    {
        const auto x = scattah100::play (c, { key }, 1.0, 1.2, 512).first;
        const auto want = 440.0 * std::exp2 ((key - 69) / 12.0);
        CHECK (std::abs (1200.0 * std::log2 (scattah100::pitchOf (x, 9600, 28800) / want)) < 1.5);
    }
    std::set<std::string> names;
    for (int s = 0; s < (int) lynx::nova::sounds().size(); ++s)
    {
        lynx::nova::apply (c, s);
        CHECK (names.insert (lynx::nova::sounds()[(std::size_t) s].name).second);
        CHECK (lynx::nova::soundOf (c) == s);
        const auto [l, r] = scattah100::play (c, { lynx::nova::comfortableKey (s) }, 0.6, 0.8, 256);
        float peak = 0.0f;
        bool finite = true;
        for (std::size_t i = 0; i < l.size(); ++i)
        {
            finite = finite && std::isfinite (l[i]) && std::isfinite (r[i]);
            peak = std::max ({ peak, std::abs (l[i]), std::abs (r[i]) });
        }
        CHECK (finite);
        CHECK (peak > 0.002f && peak < 1.0f);
    }
}

// Every sound has its own line in core/NovaTrims.inc, in the same order: one sound added without its line gives every
// sound after it another sound's loudness (1.3 did that to 106 of them).
TEST (scattah140_every_nova_sound_has_its_own_loudness_line)
{
    static const char* const lines =
#include "core/NovaTrimNames.inc"
        ;
    std::string want;
    for (const auto& s : lynx::nova::sounds()) want += std::string (s.name) + "\n";
    CHECK (want == lines);
}

TEST (scattah100_nova_is_the_same_in_any_block_size_and_ends)
{
    auto c = *lynx::banks::defaultChannel (lynx::InstrumentKind::nova, "Nova");
    for (const auto s : { 0, 40, 60, 100 })
    {
        lynx::nova::apply (c, s);
        const auto a = scattah100::play (c, { 60, 67 }, 0.512, 1.0, 512), b = scattah100::play (c, { 60, 67 }, 0.512, 1.0, 512);
        CHECK (a.first == b.first && a.second == b.second);
        const auto d = scattah100::play (c, { 60, 67 }, 0.512, 1.0, 37);
        double apart = 0.0;
        for (std::size_t i = 0; i < a.first.size(); ++i) apart = std::max (apart, (double) std::abs (a.first[i] - d.first[i]));
        CHECK (apart < 1.0e-4);
        bool over = false;
        scattah100::play (c, { 60 }, 0.3, 25.0, 512, &over);
        CHECK (over);
    }
}

TEST (scattah100_the_music_engine_fits_the_computer)
{
    using namespace lynx::acegen;
    // a processor alone: always the light set, however much memory there is
    for (const auto gb : { 4, 8, 16, 64 }) CHECK (defaultQuality ((std::int64_t) gb * 1024, false) == Quality::fast);
    CHECK (defaultQuality (16 * 1024, true) == Quality::best);
    CHECK (defaultQuality (8 * 1024, true) == Quality::high);
    CHECK (stemSteps (Quality::fast) < stemSteps (Quality::best));
}

TEST (scattah100_time_left_is_told_plainly)
{
    using lynx::acegen::timeLeft;
    CHECK (timeLeft (0.01, 100.0).empty());
    CHECK (timeLeft (0.5, 3.0).empty());
    CHECK (timeLeft (1.0, 300.0).empty());
    CHECK (timeLeft (0.5, 300.0) == "about 5 min left");
    CHECK (timeLeft (0.9, 120.0) == "under a minute left");
    CHECK (timeLeft (0.1, 1200.0) == "about 3 hours left");
    CHECK (timeLeft (0.25, 1800.0) == "about 1.5 hours left");
}
