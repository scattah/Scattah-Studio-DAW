#include "core/WorldInstrument.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <utility>

#include "core/HostSlide.h"
#include "core/Instruments.h"
#include "core/LynxBanks.h"
#include "core/ModelParams.h"

namespace lynx
{
namespace world
{
namespace
{
constexpr double pi = 3.14159265358979323846;
struct Peak { double hz, width, amp; };
enum class How { plucked, blown, bowed, reed };
struct Spec
{
    const char* name;
    const char* family;
    const char* place;
    How how;
    int middle;            // a comfortable key
    // strings: the first partial's decay (1 / s at C4), how much faster the higher ones die, how many partials matter,
    // the plucking point, the stiffness, the second string's distance (0 = one string), the pick's noise
    double decay, spread, bright, point, stiff, pair, pick;
    // the body or the vowel: resonances
    std::array<Peak, 4> peaks;
    double floor;          // what the body lets through between them
    double slope;          // sustained: how the partials fall (1 / h^slope)
    double breathLow, breathHigh, breath; // the air: its band and level
    double attackMs, releaseMs, vibratoHz, vibratoCents;
    int voices;            // unison voices (cents apart: detune)
    double detune, level;
};
// clang-format off
const std::array<Spec, instrumentCount>& specs()
{
    static const std::array<Spec, instrumentCount> list { {
        { "Santoor", "Struck strings", "Iran", How::plucked, 67, 1.3, .16, 17, .11, .00012, .0022, .22, { { { 420, 300, .4 }, { 1500, 700, .5 } } }, .8, 0, 0, 0, 0, 0, 900, 5, 0, 1, 0, .95 },
        { "Setar", "Plucked strings", "Iran", How::plucked, 62, 1.8, .14, 26, .08, .0001, .0012, .18, { { { 500, 200, .8 }, { 1900, 500, .9 } } }, .5, 0, 0, 0, 0, 0, 260, 5.5, 5, 1, 0, .9 },
        { "Tar", "Plucked strings", "Iran", How::plucked, 60, 2.3, .18, 22, .1, .00015, .0016, .32, { { { 650, 180, 1.6 }, { 1250, 250, 1.1 } } }, .5, 0, 0, 0, 0, 0, 240, 5.5, 5, 1, 0, .85 },
        { "Oud", "Plucked strings", "Middle East", How::plucked, 53, 2.1, .36, 9, .22, .0001, .001, .13, { { { 180, 90, 1 }, { 400, 160, .7 } } }, .5, 0, 0, 0, 0, 0, 260, 5.2, 5, 1, 0, 1 },
        { "Rubab", "Plucked strings", "Afghanistan", How::plucked, 57, 3.0, .23, 15, .14, .0002, 0, .36, { { { 320, 110, 1.4 }, { 780, 160, 1.2 } } }, .5, 0, 0, 0, 0, 0, 220, 5.5, 5, 1, 0, .95 },
        { "Saz", "Plucked strings", "Turkey", How::plucked, 60, 1.7, .13, 30, .07, .0001, .003, .22, { { { 900, 500, .3 }, { 2600, 900, .3 } } }, .8, 0, 0, 0, 0, 0, 260, 5.5, 5, 1, 0, .8 },
        { "Tumbi", "Plucked strings", "Punjab", How::plucked, 72, 4.6, .11, 30, .1, .0006, 0, .45, { { { 1100, 400, 1 }, { 2300, 700, .8 } } }, .5, 0, 0, 0, 0, 0, 160, 6, 6, 1, 0, 1.2 },
        { "Kora", "Plucked strings", "West Africa", How::plucked, 62, 1.5, .4, 10, .3, .0001, 0, .12, { { { 260, 120, .7 }, { 1200, 500, .2 } } }, .6, 0, 0, 0, 0, 0, 700, 5, 0, 1, 0, 1 },
        { "Koto", "Plucked strings", "Japan", How::plucked, 64, 1.5, .26, 18, .16, .0002, 0, .26, { { { 500, 300, .4 }, { 1700, 700, .3 } } }, .7, 0, 0, 0, 0, 0, 700, 5, 6, 1, 0, .95 },
        { "Kamancheh", "Bowed strings", "Iran", How::bowed, 69, 0, 0, 0, 0, 0, 0, 0, { { { 420, 150, 1 }, { 900, 180, .7 }, { 2200, 350, .6 }, { 3600, 500, .3 } } }, .03, .6, 2500, 6500, .05, 70, 160, 5.8, 16, 2, 3, .8 },
        { "Sarangi Ensemble", "Bowed strings", "North India", How::bowed, 62, 0, 0, 0, 0, 0, 0, 0, { { { 620, 180, 1 }, { 1350, 220, .9 }, { 2900, 400, .5 } } }, .03, .45, 2500, 6000, .03, 80, 200, 5.4, 12, 3, 7, .8 },
        { "Ney", "Winds", "Iran", How::blown, 69, 0, 0, 0, 0, 0, 0, 0, { { { 700, 500, 1 }, { 1700, 700, .5 } } }, .25, 1.3, 900, 5500, .30, 75, 130, 4.8, 12, 1, 0, .9 },
        { "Duduk", "Winds", "Armenia", How::blown, 60, 0, 0, 0, 0, 0, 0, 0, { { { 480, 220, 1 }, { 1150, 200, .5 }, { 2500, 300, .1 } } }, .02, .7, 700, 2800, .09, 90, 160, 5.0, 16, 1, 0, .9 },
        { "Bansuri", "Winds", "India", How::blown, 72, 0, 0, 0, 0, 0, 0, 0, { { { 800, 700, 1 }, { 2000, 900, .3 } } }, .3, 1.9, 1500, 7000, .16, 65, 120, 5.2, 14, 1, 0, .95 },
        { "Harmonium", "Reeds", "India", How::reed, 62, 0, 0, 0, 0, 0, 0, 0, { { { 700, 500, 1 }, { 1800, 700, .6 }, { 3200, 900, .3 } } }, .04, .75, 0, 0, 0, 35, 80, 0, 0, 2, 5, .75 },
        { "Tanpura", "Drones", "India", How::reed, 48, 0, 0, 0, 0, 0, 0, 0, { { { 600, 500, 1 }, { 2200, 900, 1 }, { 4200, 900, .5 } } }, .25, .55, 0, 0, 0, 260, 900, .35, 0, 3, 4, 1.05 },
        { "Throat Drone", "Drones", "Tuva", How::reed, 41, 0, 0, 0, 0, 0, 0, 0, { { { 420, 90, 1 }, { 1500, 70, 1.3 }, { 2700, 200, .2 } } }, .02, .35, 0, 0, 0, 180, 400, .5, 0, 2, 5, .8 },
        { "Erhu", "Bowed strings", "China", How::bowed, 69, 0, 0, 0, 0, 0, 0, 0, { { { 520, 160, .8 }, { 1150, 200, 1.1 }, { 2700, 450, .8 }, { 3900, 500, .2 } } }, .03, .5, 2500, 6500, .025, 55, 140, 6.2, 20, 1, 0, .85 },
    } };
    return list;
}
// clang-format on
int clampIndex (int i) noexcept { return std::clamp (i, 0, instrumentCount - 1); }
const Spec& spec (int i) noexcept { return specs()[(std::size_t) clampIndex (i)]; }
} // namespace

const char* instrumentName (int i) noexcept { return spec (i).name; }
const char* instrumentFamily (int i) noexcept { return spec (i).family; }
const char* instrumentPlace (int i) noexcept { return spec (i).place; }
bool sustains (int i) noexcept { return spec (i).how != How::plucked; }
int comfortableKey (int i) noexcept { return spec (i).middle; }

const std::vector<EngineParam>& params()
{
    static const std::vector<EngineParam> table {
        { p::instrument, "Instrument", 0, instrumentCount - 1, true }, { p::tone, "Tone", -100, 100 }, { p::decay, "Decay", 10, 300 },
        { p::body, "Body", 0, 200 }, { p::attack, "Attack", 0, 200 }, { p::vibrato, "Vibrato", 0, 200 }, { p::breath, "Breath", 0, 200 },
        { p::glide, "Glide", 0, 500 }, { p::width, "Width", 0, 100 }, { p::volume, "Volume", -36, 6 },
    };
    return table;
}
float defaultValue (int index) noexcept
{
    static constexpr float d[paramCount] { 0, 0, 100, 100, 100, 100, 100, 0, 50, 0 };
    return index >= 0 && index < paramCount ? d[index] : 0.0f;
}
float value (const ChannelDef& c, int index) noexcept
{
    if (index < 0 || index >= paramCount)
        return 0.0f;
    const auto v = index < (int) c.modelParams.size() ? c.modelParams[(std::size_t) index] : defaultValue (index);
    const auto& q = params()[(std::size_t) index];
    return std::isfinite (v) ? std::clamp (v, q.low, q.high) : defaultValue (index);
}
bool setValue (ChannelDef& c, int index, float raw)
{
    if (index < 0 || index >= paramCount || ! std::isfinite (raw))
        return false;
    for (int i = (int) c.modelParams.size(); i < paramCount; ++i)
        c.modelParams.push_back (defaultValue (i));
    const auto& q = params()[(std::size_t) index];
    c.modelParams[(std::size_t) index] = std::clamp (q.stepped ? std::round (raw) : raw, q.low, q.high);
    return true;
}
std::string paramText (int index, float raw)
{
    char t[40];
    switch (index)
    {
        case p::instrument: return instrumentName ((int) std::lround (raw));
        case p::tone: std::snprintf (t, sizeof (t), "%+.0f%%", raw); break;
        case p::glide: std::snprintf (t, sizeof (t), "%.0f ms", raw); break;
        case p::volume: std::snprintf (t, sizeof (t), "%+.1f dB", raw); break;
        default: std::snprintf (t, sizeof (t), "%.0f%%", raw); break;
    }
    return t;
}
} // namespace world

namespace
{
namespace wp = world::p;
using world::How;
using world::Spec;
using world::pi;

class WorldEngine final : public Instrument
{
public:
    WorldEngine()
    {
        for (int i = 0; i < world::paramCount; ++i)
            values[(std::size_t) i].store (world::defaultValue (i));
    }
    void prepare (double sampleRate) noexcept override
    {
        rate = sampleRate > 0.0 ? sampleRate : 48000.0;
        for (auto& v : voices) v.on = false;
    }
    void configure (const ChannelDef& channel, double) noexcept override
    {
        pitchCents.store (channel.sampler.pitch * 100.0f);
        for (int i = 0; i < world::paramCount; ++i)
            values[(std::size_t) i].store (world::value (channel, i));
    }
    void setParameter (int index, float v) noexcept override
    {
        if (index >= 0 && index < world::paramCount && std::isfinite (v))
            values[(std::size_t) index].store (world::params()[(std::size_t) index].raw (v));
    }
    void setNextNoteExpression (float pan, float cents, bool) noexcept override { nextPan = pan; nextCents = cents; }
    void setChannelPitchNow (float knob, float rest) noexcept override { live.set (knob, rest); }
    void controlChange (int cc, float v) noexcept override
    {
        if (cc == 1) modWheel = std::clamp (v, 0.0f, 1.0f);
    }

    void noteOn (int key, float velocity) noexcept override
    {
        const auto which = (int) std::lround (values[wp::instrument].load());
        const auto& s = world::spec (which);
        const auto pan = std::exchange (nextPan, 0.0f), cents = std::exchange (nextCents, 0.0f);
        const auto glideMs = values[wp::glide].load();
        // a legato note on a wind or a bowed string slides from the one before it
        if (s.how != How::plucked && glideMs > 1.0f)
            for (auto& v : voices)
                if (v.on && ! v.released && v.which == which)
                {
                    v.key = key;
                    v.id = startingNoteId();
                    v.targetSemis = key + cents * 0.01;
                    v.glideK = 1.0 - std::exp (-(double) controlStep / (glideMs * 0.001 * 0.35 * rate));
                    v.vibGrow = std::min (v.vibGrow, 0.2);
                    return;
                }
        auto* use = &voices[0];
        for (auto& v : voices)
        {
            if (! v.on) { use = &v; break; }
            if ((v.released && ! use->released) || (v.released == use->released && v.age > use->age)) use = &v;
        }
        start (*use, which, s, key, std::clamp (velocity, 0.02f, 1.0f), pan, cents);
    }
    void noteOff (int key) noexcept override
    {
        for (auto& v : voices)
            if (v.on && endsVoice (v.key, v.id, key))
                v.released = true;
    }
    void allNotesOff() noexcept override { for (auto& v : voices) v.released = true; }
    void panic() noexcept override { for (auto& v : voices) v.on = false; }
    bool idle() const noexcept override { return std::none_of (voices.begin(), voices.end(), [] (const Voice& v) { return v.on; }); }

    void render (float* left, float* right, int n, float gainLeft, float gainRight) noexcept override
    {
        const auto level = std::pow (10.0f, values[wp::volume].load() / 20.0f) * 0.42f;
        const auto channelCents = (std::isnan (live.knob) ? (double) pitchCents.load() : (double) live.knob) + wheelCents();
        for (auto& v : voices)
        {
            if (! v.on)
                continue;
            for (int pos = 0; pos < n && v.on;)
            {
                if (v.untilControl <= 0)
                    control (v, channelCents);
                const auto c = std::min (n - pos, v.untilControl);
                voice (v, left + pos, right + pos, c, gainLeft * level, gainRight * level);
                v.untilControl -= c;
                pos += c;
            }
        }
    }

private:
    static constexpr int maxPartials = 56, controlStep = 32;
    struct Voice
    {
        bool on = false, released = false;
        int which = 0, key = 60, partials = 0, untilControl = 0;
        std::uint32_t id = 0;
        double semis = 60.0, targetSemis = 60.0, glideK = 1.0, age = 0.0, env = 0.0, vibPhase = 0.0, vibGrow = 0.0, wander = 0.0;
        float velocity = 1.0f, gainL = 1.0f, gainR = 1.0f, pickEnv = 0.0f, pickLow = 0.0f, airL = 0.0f, airH = 0.0f, airL2 = 0.0f, airH2 = 0.0f;
        // each partial: a rotating vector per side, its turn per sample, its level now and the level's change
        alignas (32) std::array<float, maxPartials> reL {}, imL {}, reR {}, imR {}, cL {}, sL {}, cR {}, sR {}, amp {}, ampStep {};
        std::array<float, maxPartials> ratio {}, detuneL {}, detuneR {}, base {}, die {};
    };

    float uniform() noexcept
    {
        seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5;
        return (float) ((double) seed / 4294967296.0);
    }
    static double bodyAt (const Spec& s, double hz, double amount) noexcept
    {
        auto g = 0.0;
        for (const auto& q : s.peaks)
            if (q.amp > 0.0) { const auto d = (hz - q.hz) / q.width; g += q.amp / (1.0 + d * d); }
        // amount 0 = no body at all (flat), 1 = its own, 2 = twice as marked
        return std::pow (s.floor + g, amount);
    }

    void start (Voice& v, int which, const Spec& s, int key, float velocity, float pan, float cents) noexcept
    {
        v = {};
        v.on = true;
        v.which = which;
        v.key = key;
        v.id = startingNoteId();
        v.semis = v.targetSemis = key + cents * 0.01;
        v.velocity = velocity;
        v.gainL = std::min (1.0f, 1.0f - pan);
        v.gainR = std::min (1.0f, 1.0f + pan);
        v.vibPhase = uniform();
        const auto f = 440.0 * std::exp2 ((v.semis - 69.0) / 12.0);
        const auto tone = values[wp::tone].load() / 100.0, body = values[wp::body].load() / 100.0, wide = values[wp::width].load() / 100.0;
        const auto top = std::min (0.46 * rate, 19000.0);
        auto energy = 0.0;
        for (int h = 1; h <= maxPartials; ++h)
        {
            const auto stretch = std::sqrt (1.0 + s.stiff * h * h);
            const auto hz = f * h * stretch;
            if (hz >= top)
                break;
            const auto k = (std::size_t) (h - 1);
            auto a = 0.0;
            if (s.how == How::plucked)
            {
                // a harder stroke is a brighter one; the plucking point silences the partials that have a node there
                const auto bright = s.bright * std::exp2 (tone * 1.4) * (0.55 + 0.6 * velocity) * std::pow (262.0 / f, 0.25);
                a = std::abs (std::sin (pi * h * s.point)) / std::pow (h, 0.8) * std::exp (-h / bright);
                v.die[k] = (float) (s.decay * std::pow (f / 262.0, 0.45) * (1.0 + s.spread * (h - 1)) / (values[wp::decay].load() / 100.0));
            }
            else
            {
                a = 1.0 / std::pow (h, s.slope + 0.35 * (1.0 - velocity) - tone * 0.6);
                if (s.how == How::blown && s.breath > 0.2) a *= h % 2 == 0 ? 0.75 : 1.0; // (an open flute, its even partials a little weaker)
                v.die[k] = 0.0f;
            }
            a *= bodyAt (s, hz, body);
            v.ratio[k] = (float) (h * stretch);
            v.base[k] = (float) a;
            energy += a * a;
            // left and right: the two strings (or the players) sit a hair apart
            const auto apart = s.pair > 0.0 ? s.pair * 1200.0 / 0.6931 : s.voices > 1 ? s.detune * (1.0 + 0.4 * uniform()) : 1.2;
            v.detuneL[k] = (float) std::exp2 (-apart * (0.15 + 0.85 * wide) * 0.5 / 1200.0);
            v.detuneR[k] = (float) std::exp2 (apart * (0.15 + 0.85 * wide) * 0.5 / 1200.0);
            const auto ph = s.how == How::plucked ? 0.7 * h : 2.0 * pi * uniform();
            v.reL[k] = (float) std::cos (ph); v.imL[k] = (float) std::sin (ph);
            const auto ph2 = ph + (s.how == How::plucked ? 0.5 * wide : 1.6 * wide * uniform());
            v.reR[k] = (float) std::cos (ph2); v.imR[k] = (float) std::sin (ph2);
            v.partials = h;
        }
        const auto norm = energy > 0.0 ? 1.0 / std::sqrt (energy) : 0.0;
        const auto loud = (0.15 + 0.85 * std::pow ((double) velocity, 1.3)) * s.level;
        for (int k = 0; k < v.partials; ++k)
            v.base[(std::size_t) k] *= (float) (norm * loud);
        v.pickEnv = s.how == How::plucked ? (float) (s.pick * loud * (values[wp::breath].load() / 100.0) * (0.4 + 0.6 * velocity)) : 0.0f;
        v.env = s.how == How::plucked ? 1.0 : 0.0;
        v.untilControl = 0;
    }

    // every 32 samples: the pitch (glide, vibrato, the wheel), each partial's level, the envelope
    void control (Voice& v, double channelCents) noexcept
    {
        v.untilControl = controlStep;
        const auto& s = world::spec (v.which);
        const auto dt = controlStep / rate;
        v.age += dt;
        v.semis += (v.targetSemis - v.semis) * (v.glideK < 1.0 ? v.glideK : 1.0);
        v.vibGrow = std::min (1.0, v.vibGrow + dt / 0.7);
        v.vibPhase += s.vibratoHz * dt;
        if (v.vibPhase >= 1.0) v.vibPhase -= 1.0;
        const auto depth = values[wp::vibrato].load() / 100.0;
        const auto grown = v.age < 0.3 ? 0.0 : v.vibGrow * v.vibGrow;
        const auto vib = std::sin (2.0 * pi * v.vibPhase);
        const auto cents = channelCents + vib * (s.vibratoCents * depth * grown + 60.0 * modWheel);
        v.wander += (uniform() - 0.5f - v.wander) * 0.02; // (nobody holds a note perfectly still)
        const auto f = 440.0 * std::exp2 ((v.semis - 69.0 + (cents + (s.how == How::plucked ? 0.0 : v.wander * 9.0)) * 0.01) / 12.0);

        const auto attack = std::max (0.0015, s.attackMs * 0.001 * (values[wp::attack].load() / 100.0));
        const auto release = std::max (0.004, s.releaseMs * 0.001);
        const auto target = v.released ? 0.0 : 1.0;
        const auto before = v.env;
        v.env += (target - v.env) * (1.0 - std::exp (-dt / (v.released ? release * 0.3 : attack * 0.4)));
        if (v.released && v.env < 1.0e-4)
        {
            v.on = false;
            return;
        }
        (void) before;
        const auto shimmer = s.how == How::reed && s.vibratoHz > 0.0 && s.vibratoHz < 1.0; // a drone's harmonics rise and fall one after another
        auto loudest = 0.0f;
        const auto turn = 2.0 * pi * f / rate;
        int alive = 0;
        for (int k = 0; k < v.partials; ++k)
        {
            const auto i = (std::size_t) k;
            const auto wL = std::min (turn * v.ratio[i] * v.detuneL[i], 3.05), wR = std::min (turn * v.ratio[i] * v.detuneR[i], 3.05);
            v.cL[i] = (float) std::cos (wL); v.sL[i] = (float) std::sin (wL);
            v.cR[i] = (float) std::cos (wR); v.sR[i] = (float) std::sin (wR);
            // keep the vectors at length 1 (rounding drifts them)
            const auto mL = 1.5f - 0.5f * (v.reL[i] * v.reL[i] + v.imL[i] * v.imL[i]), mR = 1.5f - 0.5f * (v.reR[i] * v.reR[i] + v.imR[i] * v.imR[i]);
            v.reL[i] *= mL; v.imL[i] *= mL; v.reR[i] *= mR; v.imR[i] *= mR;
            auto a = v.base[i] * (float) v.env;
            if (v.die[i] > 0.0f)
                a *= (float) std::exp (-v.age * v.die[i]);
            else if (s.how == How::blown || s.how == How::bowed)
                a *= (float) std::pow (v.env, 0.35 * std::min (k, 8)) * (float) (1.0 + 0.10 * vib * grown * depth * (k > 0 ? 1.5 : 0.5)); // (a note opens as it swells)
            if (shimmer)
                a *= (float) (0.55 + 0.45 * std::sin (2.0 * pi * v.vibPhase - 0.55 * k));
            v.ampStep[i] = (a - v.amp[i]) / (float) controlStep;
            loudest = std::max (loudest, std::max (a, v.amp[i]));
            if (std::max (a, v.amp[i]) > 2.0e-6f) alive = k + 1;
        }
        v.partials = std::max (alive, 1);
        if (loudest < 4.0e-6f && v.age > 0.05 && v.env > 0.0 && s.how == How::plucked)
            v.on = false;
    }

    void voice (Voice& v, float* left, float* right, int n, float gl, float gr) noexcept
    {
        float bl[controlStep] {}, br[controlStep] {};
        // eight partials at a time, each in its own lane (the compiler turns the lanes into vector registers)
        constexpr int lanes = 8;
        alignas (32) float sumL[controlStep][lanes] {}, sumR[controlStep][lanes] {};
        for (int first = 0; first < v.partials; first += lanes)
        {
            alignas (32) float reL[lanes], imL[lanes], reR[lanes], imR[lanes], a[lanes], d[lanes], cL[lanes], sL[lanes], cR[lanes], sR[lanes];
            for (int k = 0; k < lanes; ++k)
            {
                const auto i = (std::size_t) (first + k);
                const auto on = first + k < v.partials;
                reL[k] = v.reL[i]; imL[k] = v.imL[i]; reR[k] = v.reR[i]; imR[k] = v.imR[i];
                cL[k] = v.cL[i]; sL[k] = v.sL[i]; cR[k] = v.cR[i]; sR[k] = v.sR[i];
                a[k] = on ? v.amp[i] : 0.0f;
                d[k] = on ? v.ampStep[i] : 0.0f;
            }
            for (int j = 0; j < n; ++j)
                for (int k = 0; k < lanes; ++k)
                {
                    const auto nL = reL[k] * cL[k] - imL[k] * sL[k];
                    imL[k] = imL[k] * cL[k] + reL[k] * sL[k];
                    reL[k] = nL;
                    const auto nR = reR[k] * cR[k] - imR[k] * sR[k];
                    imR[k] = imR[k] * cR[k] + reR[k] * sR[k];
                    reR[k] = nR;
                    a[k] += d[k];
                    sumL[j][k] += imL[k] * a[k];
                    sumR[j][k] += imR[k] * a[k];
                }
            for (int k = 0; k < lanes && first + k < v.partials; ++k)
            {
                const auto i = (std::size_t) (first + k);
                v.reL[i] = reL[k]; v.imL[i] = imL[k]; v.reR[i] = reR[k]; v.imR[i] = imR[k]; v.amp[i] = a[k];
            }
        }
        for (int j = 0; j < n; ++j)
            for (int k = 0; k < lanes; ++k)
            {
                bl[j] += sumL[j][k];
                br[j] += sumR[j][k];
            }
        const auto& s = world::spec (v.which);
        if (v.pickEnv > 1.0e-5f) // the plectrum's or the hammer's tick
        {
            const auto fall = (float) std::exp (-220.0 / rate), low = 1.0f - (float) std::exp (-2.0 * pi * 1800.0 / rate);
            for (int j = 0; j < n; ++j)
            {
                const auto x = uniform() * 2.0f - 1.0f;
                v.pickLow += (x - v.pickLow) * low;
                const auto y = (x - v.pickLow) * v.pickEnv;
                bl[j] += y; br[j] += y;
                v.pickEnv *= fall;
            }
        }
        if (s.breath > 0.0) // the air: noise in its band, strongest as the note speaks
        {
            const auto amount = (float) (s.breath * values[wp::breath].load() / 100.0 * v.env * (0.5 + 0.5 * v.velocity) * (1.0 + 1.6 * std::exp (-v.age * 14.0)) * s.level * 0.5);
            const auto kH = 1.0f - (float) std::exp (-2.0 * pi * s.breathHigh / rate), kL = 1.0f - (float) std::exp (-2.0 * pi * s.breathLow / rate);
            for (int j = 0; j < n; ++j)
            {
                v.airH += (uniform() * 2.0f - 1.0f - v.airH) * kH; v.airL += (v.airH - v.airL) * kL;
                v.airH2 += (uniform() * 2.0f - 1.0f - v.airH2) * kH; v.airL2 += (v.airH2 - v.airL2) * kL;
                const auto a = v.airH - v.airL, b = v.airH2 - v.airL2;
                bl[j] += (a * 0.8f + b * 0.2f) * amount;
                br[j] += (b * 0.8f + a * 0.2f) * amount;
            }
        }
        for (int j = 0; j < n; ++j)
        {
            left[j] += bl[j] * v.gainL * gl;
            right[j] += br[j] * v.gainR * gr;
        }
    }

    std::array<std::atomic<float>, world::paramCount> values {};
    std::atomic<float> pitchCents { 0.0f };
    std::array<Voice, 16> voices {};
    LiveChannelPitch live;
    float nextPan = 0.0f, nextCents = 0.0f, modWheel = 0.0f;
    double rate = 48000.0;
    std::uint32_t seed = 0x5CA77A40u;
};

std::optional<float> getWorld (const ChannelDef& c, const EngineParam& q) { return world::value (c, q.index); }
bool setWorld (ChannelDef& c, const EngineParam& q, float raw) { return world::setValue (c, q.index, raw); }
} // namespace

std::unique_ptr<Instrument> makeWorldInstrument() { return std::make_unique<WorldEngine>(); }

namespace modelparams
{
Table worldModelTable() { return { &world::params(), &getWorld, &setWorld }; }
} // namespace modelparams

namespace banks
{
std::vector<Preset> worldBank();
std::vector<Preset> worldBank()
{
    const auto make = [] (const char* name, int which, std::vector<std::pair<int, float>> changes = {}) {
        return Preset { name, world::instrumentFamily (which), { "world", world::instrumentPlace (which) }, [which, changes] (ChannelDef& c) {
                           for (int i = 0; i < world::paramCount; ++i)
                               world::setValue (c, i, world::defaultValue (i));
                           world::setValue (c, wp::instrument, (float) which);
                           for (const auto& [index, v] : changes)
                               world::setValue (c, index, v);
                       } };
    };
    std::vector<Preset> out;
    for (int i = 0; i < world::instrumentCount; ++i)
        out.push_back (make (world::instrumentName (i), i));
    out.push_back (make ("Santoor Cinematic", 0, { { wp::decay, 220.0f }, { wp::tone, -25.0f }, { wp::width, 100.0f } }));
    out.push_back (make ("Setar Trap Pluck", 1, { { wp::decay, 45.0f }, { wp::tone, 30.0f }, { wp::volume, 2.5f } }));
    out.push_back (make ("Oud 808 Partner", 3, { { wp::decay, 150.0f }, { wp::tone, -40.0f }, { wp::body, 140.0f } }));
    out.push_back (make ("Tumbi Bhangra", 6, { { wp::decay, 70.0f }, { wp::tone, 35.0f }, { wp::volume, 1.0f } }));
    out.push_back (make ("Kamancheh Slides", 9, { { wp::glide, 160.0f }, { wp::vibrato, 130.0f } }));
    out.push_back (make ("Ney Breath", 11, { { wp::breath, 190.0f }, { wp::attack, 160.0f }, { wp::glide, 90.0f } }));
    out.push_back (make ("Duduk Lament", 12, { { wp::glide, 180.0f }, { wp::vibrato, 140.0f }, { wp::attack, 150.0f } }));
    out.push_back (make ("Koto Lo-Fi", 8, { { wp::decay, 60.0f }, { wp::tone, -45.0f }, { wp::width, 20.0f } }));
    out.push_back (make ("Kora Rain", 7, { { wp::decay, 200.0f }, { wp::tone, 20.0f }, { wp::width, 100.0f } }));
    out.push_back (make ("Rubab Drill", 4, { { wp::decay, 60.0f }, { wp::tone, 25.0f }, { wp::body, 130.0f }, { wp::volume, 2.5f } }));
    out.push_back (make ("Saz Electric", 5, { { wp::decay, 170.0f }, { wp::tone, 55.0f }, { wp::vibrato, 150.0f } }));
    out.push_back (make ("Tar Midnight", 2, { { wp::decay, 140.0f }, { wp::tone, -35.0f }, { wp::width, 80.0f } }));
    out.push_back (make ("Sarangi Swell", 10, { { wp::attack, 200.0f }, { wp::width, 100.0f }, { wp::glide, 120.0f } }));
    out.push_back (make ("Bansuri Cloud", 13, { { wp::breath, 170.0f }, { wp::tone, -30.0f }, { wp::attack, 170.0f }, { wp::width, 100.0f } }));
    out.push_back (make ("Harmonium Hymn", 14, { { wp::tone, -30.0f }, { wp::attack, 160.0f }, { wp::width, 90.0f } }));
    out.push_back (make ("Tanpura Bed", 15, { { wp::attack, 200.0f }, { wp::width, 100.0f }, { wp::tone, -15.0f }, { wp::volume, 2.5f } }));
    out.push_back (make ("Throat Sub", 16, { { wp::tone, -50.0f }, { wp::body, 160.0f } }));
    out.push_back (make ("Erhu Cry", 17, { { wp::glide, 140.0f }, { wp::vibrato, 170.0f }, { wp::attack, 120.0f } }));
    return out;
}
} // namespace banks
} // namespace lynx
