// Scattah Studio 0.8: the Session Drummer (core/SessionDrummer.h), Scattah World (core/WorldInstrument.h), Beat Repeat
// (core/BeatRepeat.h), the Rotary Speaker (core/Rotary.h) and the One press chains (core/ChainPresets.h).

#include "core/ChainPresets.h"
#include "core/LynxBanks.h"
#include "core/SessionDrummer.h"
#include "core/WorldInstrument.h"

namespace scattah080
{
struct Level
{
    float peak = 0.0f;
    double energy = 0.0;
    bool finite = true;
};
inline Level levelOf (const std::vector<float>& l, const std::vector<float>& r)
{
    Level out;
    for (const auto* side : { &l, &r })
        for (const auto v : *side)
        {
            out.finite = out.finite && std::isfinite (v);
            out.peak = std::max (out.peak, std::abs (v));
            out.energy += (double) v * v;
        }
    return out;
}
} // namespace scattah080

TEST (scattah080_every_pad_makes_a_clean_finite_sound_on_its_own_key)
{
    for (int kit = 0; kit < lynx::drummer::kitCount; ++kit)
    {
        std::set<int> keys;
        for (int pad = 0; pad < lynx::drummer::padCount; ++pad)
        {
            const auto s = lynx::drummer::renderPad (kit, pad, 44100.0);
            const auto level = scattah080::levelOf (s.left, s.right);
            CHECK (level.finite && level.peak > 0.02f && level.peak <= 1.0001f);
            const auto key = lynx::drummer::padKey (kit, pad);
            CHECK (keys.insert (key).second);
            CHECK (lynx::drummer::padOfKey (kit, key) == pad);
        }
    }
}

TEST (scattah080_the_drummer_writes_the_same_part_twice_and_a_new_take_differs)
{
    lynx::drummer::Performance how;
    for (int kit = 0; kit < lynx::drummer::kitCount; ++kit)
    {
        how.kit = kit;
        how.take = 1;
        const auto a = lynx::drummer::writePart (how, 3), b = lynx::drummer::writePart (how, 3);
        how.take = 2;
        const auto c = lynx::drummer::writePart (how, 3);
        CHECK (! a.empty() && a.size() == b.size());
        bool same = a.size() == b.size(), differs = a.size() != c.size();
        for (std::size_t i = 0; i < a.size(); ++i)
        {
            same = same && a[i].start == b[i].start && a[i].key == b[i].key && a[i].velocity == b[i].velocity;
            differs = differs || (i < c.size() && (a[i].start != c[i].start || a[i].key != c[i].key || a[i].velocity != c[i].velocity));
            CHECK (a[i].channel == 3 && a[i].start >= 0 && a[i].start < 4 * 4 * 960);
        }
        CHECK (same);
        CHECK (differs);
    }
    // the channel's own notes are replaced, the others stay
    lynx::Pattern pattern;
    lynx::Note other;
    other.channel = 1;
    pattern.notes = { other };
    lynx::drummer::writeIntoPattern (pattern, how, 0);
    const auto once = pattern.notes.size();
    lynx::drummer::writeIntoPattern (pattern, how, 0);
    CHECK (pattern.notes.size() == once);
    CHECK (std::count_if (pattern.notes.begin(), pattern.notes.end(), [] (const lynx::Note& n) { return n.channel == 1; }) == 1);
}

TEST (scattah080_every_world_instrument_and_bank_preset_plays_and_ends)
{
    const auto play = [] (const lynx::ChannelDef& c, int key) {
        auto voice = c.instrument == lynx::InstrumentKind::world ? lynx::makeWorldInstrument() : lynx::makeDrummerInstrument();
        voice->prepare (44100.0);
        voice->configure (c, 140.0);
        voice->noteOn (key, 0.8f);
        std::vector<float> l (44100, 0.0f), r (44100, 0.0f);
        for (int at = 0; at + 441 <= 44100; at += 441)
        {
            if (at == 22050) voice->noteOff (key);
            voice->render (l.data() + at, r.data() + at, 441, 1.0f, 1.0f);
        }
        return scattah080::levelOf (l, r);
    };
    for (int i = 0; i < lynx::world::instrumentCount; ++i)
    {
        lynx::ChannelDef c;
        c.instrument = lynx::InstrumentKind::world;
        CHECK (lynx::world::setValue (c, lynx::world::p::instrument, (float) i));
        const auto level = play (c, lynx::world::comfortableKey (i));
        CHECK (level.finite && level.peak > 0.02f && level.peak < 1.6f);
    }
    for (const auto kind : { lynx::InstrumentKind::world, lynx::InstrumentKind::drummer })
    {
        std::set<std::string> names;
        for (const auto& preset : lynx::banks::bankOf (kind))
        {
            CHECK (names.insert (preset.name).second);
            lynx::ChannelDef c;
            c.instrument = kind;
            preset.apply (c);
            const auto key = kind == lynx::InstrumentKind::world ? lynx::world::comfortableKey ((int) lynx::world::value (c, lynx::world::p::instrument)) : 36;
            const auto pad = kind == lynx::InstrumentKind::world ? key : lynx::drummer::padKey ((int) lynx::drummer::value (c, lynx::drummer::p::kit), 0);
            const auto level = play (c, pad);
            CHECK (level.finite && level.peak > 0.02f && level.peak < 1.6f);
        }
        CHECK (names.size() >= 26);
    }
    lynx::ChannelDef d;
    d.instrument = lynx::InstrumentKind::drummer;
    for (int kit = 0; kit < lynx::drummer::kitCount; ++kit)
    {
        CHECK (lynx::drummer::setValue (d, lynx::drummer::p::kit, (float) kit));
        CHECK (play (d, lynx::drummer::padKey (kit, 0)).peak > 0.02f);
        CHECK (play (d, lynx::drummer::bassKey).peak > 0.02f);
    }
}

TEST (scattah080_both_effects_stay_finite_at_every_setting_corner)
{
    for (const auto kind : { lynx::EffectKind::beatRepeat, lynx::EffectKind::rotary, lynx::EffectKind::howl, lynx::EffectKind::bassbox, lynx::EffectKind::sieve, lynx::EffectKind::stepper })
    {
        const auto count = lynx::effectInfo (kind).params.size();
        CHECK (count >= 10);
        for (std::size_t p = 0; p <= count; ++p)
            for (const auto v : { 0.0f, 1.0f })
            {
                auto slot = lynx::makeEffectSlot (kind);
                if (p < count) slot.params[p] = v;
                auto fx = lynx::makeEffect (kind);
                fx->prepare (44100.0);
                fx->setPlaying (true);
                std::vector<float> l (44100), r (44100);
                for (int i = 0; i < 44100; ++i)
                    l[(std::size_t) i] = r[(std::size_t) i] = 0.5f * std::sin (0.031f * (float) i);
                for (int at = 0; at + 441 <= 44100; at += 441)
                {
                    fx->setSongPosition ((double) at / 44100.0 * 140.0 / 60.0 * 960.0);
                    fx->process (l.data() + at, r.data() + at, 441, slot.params, 140.0);
                }
                const auto level = scattah080::levelOf (l, r);
                CHECK (level.finite && level.peak < 4.0f);
            }
    }
}

TEST (scattah080_the_one_press_chains_name_real_parameters)
{
    int found = 0;
    for (const auto& preset : lynx::chains::factory())
        if (std::string (preset.category) == "One press")
        {
            ++found;
            CHECK (lynx::chains::find (preset.name) == &preset);
            for (const auto& step : preset.steps)
                for (const auto& [name, value] : step.params)
                {
                    const auto& info = lynx::effectInfo (step.kind).params;
                    CHECK (std::any_of (info.begin(), info.end(), [&, n = name] (const auto& p) { return std::string (p.name) == n; }));
                    CHECK (value >= 0.0f && value <= 1.0f);
                }
        }
    CHECK (found == 16);
}
