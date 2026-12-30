#include "core/NovaSynth.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <complex>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <optional>
#include <utility>

#include "core/HostSlide.h"
#include "core/Instruments.h"
#include "core/LynxBanks.h"
#include "core/ModelParams.h"

namespace lynx
{
namespace nova
{
namespace
{
constexpr double pi = 3.14159265358979323846;
constexpr int tableSize = 2048, mipCount = 20;

double bump (double x, double at, double wide) noexcept { const auto d = (x - at) / wide; return std::exp (-d * d); }

// how strong the h-th partial of each wave is (sine phases, so that neighbours morph without holes)
double partial (int wave, int h) noexcept
{
    const auto n = (double) h;
    const auto hz = n * 160.0; // (the voices: their formants where they lie for a note around E3)
    switch (wave)
    {
        case 0: return h == 1 ? 1.0 : 0.0;
        case 1: return h % 2 == 1 ? (h % 4 == 1 ? 1.0 : -1.0) / (n * n) : 0.0;
        case 2: return 0.6 / n;
        case 3: return h % 2 == 1 ? 0.8 / n : 0.0;
        case 4: return 0.8 / n * std::sin (pi * n * 0.25);
        case 5: return 0.9 / n * std::sin (pi * n * 0.09);
        case 6: return h == 1 ? 0.7 : h == 2 ? 0.55 : h == 3 ? 0.35 : h == 4 ? 0.3 : h == 6 ? 0.16 : h == 8 ? 0.2 : 0.0;
        case 7: return (h % 2 == 1 ? 1.0 : 0.12) * 0.7 / std::pow (n, 0.8) * std::exp (-n / 14.0);
        case 8: return h == 1 ? 0.8 : h == 4 ? 0.35 : h == 7 ? 0.22 : h == 11 ? 0.16 : h == 16 ? 0.1 : h == 23 ? 0.06 : 0.0;
        case 9: return 0.75 * (bump (hz, 700, 160) + 0.7 * bump (hz, 1150, 200) + 0.25 * bump (hz, 2600, 350) + 0.35 * bump (hz, 160, 120) + 0.02 / n);
        case 10: return 0.8 * (bump (hz, 430, 140) + 0.45 * bump (hz, 820, 160) + 0.08 * bump (hz, 2500, 350) + 0.4 * bump (hz, 160, 120) + 0.01 / n);
        case 11: return 0.75 * (bump (hz, 290, 130) + 0.3 * bump (hz, 2250, 260) + 0.25 * bump (hz, 3000, 350) + 0.4 * bump (hz, 160, 120) + 0.01 / n);
        case 12: return 0.7 / n * (0.35 + std::abs (std::sin (n * 1.7)) + 0.8 * bump (n, 6, 2.5));
        case 13: return 0.5 / std::pow (n, 0.55) * std::abs (std::sin (n * n * 0.37)) * std::exp (-n / 60.0);
        case 14: return h == 1 ? 0.6 : 0.55 * bump (n, 9, 3.2) + 0.18 * bump (n, 22, 5);
        default: return 0.55 / std::sqrt (n) * (h % 5 == 0 ? 1.0 : 0.22) * std::exp (-n / 40.0) + (h == 1 ? 0.4 : 0.0);
    }
}

struct Waves
{
    // [mip][wave][sample]; a mip holds 900 / 2^(m/2) partials
    std::vector<float> data;
    std::array<double, mipCount> top {};
    const float* table (int mip, int wave) const noexcept { return data.data() + ((std::size_t) mip * waveCount + (std::size_t) wave) * (tableSize + 1); }
    int mipFor (double partialsThatFit) const noexcept
    {
        for (int m = 0; m < mipCount; ++m)
            if (top[(std::size_t) m] <= partialsThatFit)
                return m;
        return mipCount - 1;
    }
    Waves()
    {
        data.resize ((std::size_t) mipCount * waveCount * (tableSize + 1));
        for (int m = 0; m < mipCount; ++m)
            top[(std::size_t) m] = std::max (1.0, std::floor (900.0 * std::pow (2.0, -0.5 * m)));
        std::vector<std::complex<double>> a ((std::size_t) tableSize);
        for (int w = 0; w < waveCount; ++w)
        {
            auto loud = 1.0; // every wave as loud as the others (their energy; the peaks are the filter's and the drive's business)
            for (int m = 0; m < mipCount; ++m)
            {
                std::fill (a.begin(), a.end(), 0.0);
                auto energy = 0.0;
                for (int h = 1; h <= (int) top[(std::size_t) m]; ++h)
                {
                    const auto v = partial (w, h) * (top[(std::size_t) m] > 8 && h > 0.8 * top[(std::size_t) m] ? 0.6 : 1.0);
                    energy += v * v;
                    a[(std::size_t) h] = { 0.0, -v }; // sum v·sin = Re (−i·v·e^{ihx})
                }
                if (m == 0)
                    loud = 0.62 / std::sqrt (energy);
                transform (a);
                auto* t = data.data() + ((std::size_t) m * waveCount + (std::size_t) w) * (tableSize + 1);
                for (int i = 0; i < tableSize; ++i)
                    t[i] = (float) (a[(std::size_t) i].real() * loud);
                t[tableSize] = t[0];
            }
        }
    }
    static void transform (std::vector<std::complex<double>>& a)
    {
        const auto n = a.size();
        for (std::size_t i = 1, j = 0; i < n; ++i)
        {
            auto bit = n >> 1;
            for (; j & bit; bit >>= 1) j ^= bit;
            j ^= bit;
            if (i < j) std::swap (a[i], a[j]);
        }
        for (std::size_t len = 2; len <= n; len <<= 1)
        {
            const auto step = std::polar (1.0, 2.0 * pi / (double) len);
            for (std::size_t i = 0; i < n; i += len)
            {
                std::complex<double> w (1.0);
                for (std::size_t j = 0; j < len / 2; ++j)
                {
                    const auto u = a[i + j], v = a[i + j + len / 2] * w;
                    a[i + j] = u + v;
                    a[i + j + len / 2] = u - v;
                    w *= step;
                }
            }
        }
    }
};
const Waves& waves()
{
    static const Waves w; // (made with the first Nova, on the UI thread)
    return w;
}

double milliseconds (double x) noexcept { return std::pow (8000.0, x / 100.0); } // 0 … 100: 1 ms … 8 s
double lfoHz (double x) noexcept { return 0.05 * std::pow (400.0, x / 100.0); }  // 0.05 … 20 Hz
constexpr const char* syncNames[] { "Free", "2 bars", "1 bar", "1/2", "1/4", "1/8 dotted", "1/8", "1/8 triplet", "1/16", "1/32" };
constexpr double syncBeats[] { 0, 8, 4, 2, 1, .75, .5, 1.0 / 3.0, .25, .125 };
constexpr const char* delayNames[] { "1/2", "1/4", "1/8 dotted", "1/8", "1/8 triplet", "1/16" };
constexpr double delayBeats[] { 2, 1, .75, .5, 1.0 / 3.0, .25 };
constexpr const char* shapeNames[] { "Sine", "Triangle", "Saw", "Square", "Random" };
constexpr const char* filterNames[] { "Low 24", "Low 12", "Band", "High", "Vowel" };

struct Row { const char* key; const char* name; float low, high, fresh; bool stepped; };
const std::array<Row, paramCount>& rows()
{
    // clang-format off
    static const std::array<Row, paramCount> list { {
        { "w", "Wave A", 0, waveCount - 1, 2, false }, { "u", "Unison", 1, 9, 1, true }, { "d", "Detune", 0, 100, 20, false },
        { "sp", "Spread", 0, 100, 70, false }, { "la", "Level A", 0, 100, 80, false }, { "wb", "Wave B", 0, waveCount - 1, 2, false },
        { "lb", "Level B", 0, 100, 0, false }, { "sb", "Tune B", -24, 48, 0, true }, { "fb", "Fine B", -50, 50, 0, false },
        { "fm", "FM", 0, 100, 0, false }, { "fe", "FM Envelope", 0, 100, 100, false }, { "su", "Sub", 0, 100, 0, false }, { "no", "Noise", 0, 100, 0, false },
        { "ft", "Filter", 0, 4, 0, true }, { "c", "Cutoff", 0, 100, 100, false }, { "r", "Resonance", 0, 100, 10, false },
        { "ce", "Filter Envelope", -100, 100, 0, false }, { "kt", "Key Track", 0, 100, 40, false },
        { "A", "Attack", 0, 100, 5, false }, { "D", "Decay", 0, 100, 70, false }, { "S", "Sustain", 0, 100, 100, false }, { "R", "Release", 0, 100, 55, false },
        { "fA", "Filter Attack", 0, 100, 0, false }, { "fD", "Filter Decay", 0, 100, 65, false }, { "fS", "Filter Sustain", 0, 100, 0, false }, { "fR", "Filter Release", 0, 100, 60, false },
        { "pe", "Pitch Envelope", -24, 24, 0, false }, { "pt", "Pitch Time", 0, 100, 45, false },
        { "lr", "LFO Rate", 0, 100, 78, false }, { "ls", "LFO Sync", 0, 9, 0, true }, { "lx", "LFO Shape", 0, 4, 0, true },
        { "lP", "LFO to Pitch", 0, 100, 0, false }, { "lC", "LFO to Filter", 0, 100, 0, false }, { "lA", "LFO to Level", 0, 100, 0, false }, { "lW", "LFO to Wave", 0, 100, 0, false },
        { "g", "Glide", 0, 100, 0, false }, { "m", "Mono", 0, 1, 0, true }, { "dr", "Drift", 0, 100, 15, false },
        { "dv", "Drive", 0, 100, 0, false }, { "ag", "Age", 0, 100, 0, false }, { "ch", "Chorus", 0, 100, 0, false },
        { "dl", "Delay", 0, 100, 0, false }, { "dt", "Delay Time", 0, 5, 2, true }, { "df", "Feedback", 0, 95, 38, false },
        { "rv", "Reverb", 0, 100, 18, false }, { "rs", "Reverb Size", 0, 100, 55, false }, { "to", "Tone", -100, 100, 0, false },
        { "wi", "Width", 0, 150, 100, false }, { "vo", "Volume", -36, 24, 0, false },
    } };
    // clang-format on
    return list;
}
} // namespace

const char* waveName (int i) noexcept
{
    static constexpr const char* n[waveCount] { "Sine", "Triangle", "Saw", "Square", "Pulse", "Needle", "Organ", "Reed", "Glass", "Voice Ah", "Voice Oh", "Voice Ee", "Digital", "Shard", "Air", "Metal" };
    return n[std::clamp (i, 0, waveCount - 1)];
}
float waveAt (float position, float phase) noexcept
{
    const auto pos = std::clamp (position, 0.0f, (float) (waveCount - 1));
    const auto w = std::min ((int) pos, waveCount - 2);
    const auto i = (std::size_t) ((phase - std::floor (phase)) * (float) tableSize);
    const auto& t = waves();
    const auto a = t.table (8, w)[i], b = t.table (8, w + 1)[i];
    return a + (b - a) * (pos - (float) w);
}

const std::vector<EngineParam>& params()
{
    static const std::vector<EngineParam> table = [] {
        std::vector<EngineParam> out;
        for (int i = 0; i < paramCount; ++i)
        {
            const auto& r = rows()[(std::size_t) i];
            out.push_back ({ i, r.name, r.low, r.high, r.stepped });
        }
        return out;
    }();
    return table;
}
float defaultValue (int index) noexcept { return index >= 0 && index < paramCount ? rows()[(std::size_t) index].fresh : 0.0f; }
float value (const ChannelDef& c, int index) noexcept
{
    if (index < 0 || index >= paramCount)
        return 0.0f;
    const auto v = index < (int) c.modelParams.size() ? c.modelParams[(std::size_t) index] : defaultValue (index);
    const auto& q = rows()[(std::size_t) index];
    return std::isfinite (v) ? std::clamp (v, q.low, q.high) : defaultValue (index);
}
bool setValue (ChannelDef& c, int index, float raw)
{
    if (index < 0 || index >= paramCount || ! std::isfinite (raw))
        return false;
    for (int i = (int) c.modelParams.size(); i < paramCount; ++i)
        c.modelParams.push_back (defaultValue (i));
    const auto& q = rows()[(std::size_t) index];
    c.modelParams[(std::size_t) index] = std::clamp (q.stepped ? std::round (raw) : raw, q.low, q.high);
    return true;
}
std::string paramText (int index, float raw)
{
    char t[48];
    const auto time = [&t] (double ms) { ms < 1000.0 ? std::snprintf (t, sizeof (t), ms < 10.0 ? "%.1f ms" : "%.0f ms", ms) : std::snprintf (t, sizeof (t), "%.1f s", ms / 1000.0); };
    const auto whole = (int) std::lround (raw);
    switch (index)
    {
        case p::waveA: case p::waveB:
        {
            const auto w = (int) raw;
            const auto between = raw - (float) w;
            if (between < 0.05f || between > 0.95f) return waveName (whole);
            std::snprintf (t, sizeof (t), "%s > %s", waveName (w), waveName (w + 1));
            break;
        }
        case p::unison: std::snprintf (t, sizeof (t), "%d", whole); break;
        case p::semiB: std::snprintf (t, sizeof (t), "%+d st", whole); break;
        case p::fineB: std::snprintf (t, sizeof (t), "%+.0f ct", raw); break;
        case p::pitchEnv: std::snprintf (t, sizeof (t), "%+.1f st", raw); break;
        case p::filterType: return filterNames[std::clamp (whole, 0, 4)];
        case p::lfoSync: return syncNames[std::clamp (whole, 0, 9)];
        case p::lfoShape: return shapeNames[std::clamp (whole, 0, 4)];
        case p::delayTime: return delayNames[std::clamp (whole, 0, 5)];
        case p::mono: return whole != 0 ? "Mono" : "Poly";
        case p::cutoff:
        {
            const auto hz = 20.0 * std::pow (1000.0, raw / 100.0);
            hz < 1000.0 ? std::snprintf (t, sizeof (t), "%.0f Hz", hz) : std::snprintf (t, sizeof (t), "%.1f kHz", hz / 1000.0);
            break;
        }
        case p::attack: case p::decay: case p::release: case p::fAttack: case p::fDecay: case p::fRelease: case p::pitchTime: time (milliseconds (raw)); break;
        case p::glide: if (raw < 0.5f) return "Off"; time (milliseconds (raw * 0.8)); break;
        case p::lfoRate: std::snprintf (t, sizeof (t), "%.2f Hz", lfoHz (raw)); break;
        case p::volume: std::snprintf (t, sizeof (t), "%+.1f dB", raw); break;
        case p::envCut: case p::tone: std::snprintf (t, sizeof (t), "%+.0f%%", raw); break;
        default: std::snprintf (t, sizeof (t), "%.0f%%", raw); break;
    }
    return t;
}

const std::vector<Sound>& sounds()
{
    static const std::vector<Sound> list {
#include "core/NovaPresets.inc"
    };
    return list;
}
const std::vector<std::string>& categories()
{
    static const std::vector<std::string> list = [] {
        std::vector<std::string> out;
        for (const auto& s : sounds())
            if (std::find (out.begin(), out.end(), s.category) == out.end())
                out.push_back (s.category);
        return out;
    }();
    return list;
}
namespace
{
// (measured: what brings each sound to the same loudness as the others)
float trimOf (int sound) noexcept
{
    static constexpr float list[] {
#include "core/NovaTrims.inc"
        0.0f
    };
    return sound >= 0 && sound < (int) std::size (list) - 1 ? list[sound] : 0.0f;
}
const std::vector<std::vector<float>>& recipes()
{
    static const std::vector<std::vector<float>> all = [] {
        std::vector<std::vector<float>> out;
        for (int s = 0; s < (int) sounds().size(); ++s)
        {
            std::vector<float> v;
            for (const auto& r : rows()) v.push_back (r.fresh);
            const auto* at = sounds()[(std::size_t) s].recipe;
            while (*at != 0)
            {
                while (*at == ' ') ++at;
                const auto* equals = std::strchr (at, '=');
                if (equals == nullptr) break;
                const std::string key (at, equals);
                char* end = nullptr;
                const auto x = std::strtof (equals + 1, &end);
                for (int i = 0; i < paramCount; ++i)
                    if (key == rows()[(std::size_t) i].key)
                        v[(std::size_t) i] = std::clamp (x, rows()[(std::size_t) i].low, rows()[(std::size_t) i].high);
                at = end;
            }
            v[p::volume] = std::clamp (v[p::volume] + trimOf (s), -36.0f, 24.0f);
            out.push_back (std::move (v));
        }
        return out;
    }();
    return all;
}
} // namespace
void apply (ChannelDef& c, int sound)
{
    if (sound >= 0 && sound < (int) sounds().size())
        c.modelParams = recipes()[(std::size_t) sound];
}
int soundOf (const ChannelDef& c) noexcept
{
    const auto& all = recipes();
    for (int s = 0; s < (int) all.size(); ++s)
        if (all[(std::size_t) s] == c.modelParams)
            return s;
    return -1;
}
int comfortableKey (int sound) noexcept
{
    if (sound < 0 || sound >= (int) sounds().size()) return 60;
    const std::string c (sounds()[(std::size_t) sound].category);
    return c == "Bass" ? 36 : c == "Bells" ? 72 : c == "Pads" || c == "Strings" || c == "Textures" ? 55 : 62;
}
} // namespace nova

namespace
{
namespace np = nova::p;
using nova::pi;

struct Line // a delay line with an interpolated read
{
    std::vector<float> data;
    std::size_t at = 0, mask = 0;
    void make (std::size_t least)
    {
        std::size_t n = 1;
        while (n < least + 4) n <<= 1;
        data.assign (n, 0.0f);
        mask = n - 1;
        at = 0;
    }
    void clear() noexcept { std::fill (data.begin(), data.end(), 0.0f); }
    void push (float x) noexcept { data[at = (at + 1) & mask] = x; }
    float read (float d) const noexcept
    {
        d = std::clamp (d, 0.0f, (float) mask - 2.0f);
        const auto i = (std::size_t) d;
        const auto f = d - (float) i;
        const auto a = data[(at - i) & mask], b = data[(at - i - 1) & mask];
        return a + (b - a) * f;
    }
};

class NovaEngine final : public Instrument
{
public:
    NovaEngine() : tables (nova::waves())
    {
        for (int i = 0; i < nova::paramCount; ++i)
            values[(std::size_t) i].store (nova::defaultValue (i));
        prepareLines();
    }
    void prepare (double sampleRate) noexcept override
    {
        const auto r = sampleRate > 0.0 ? sampleRate : 48000.0;
        if (std::abs (r - rate) > 0.5)
        {
            rate = r;
            prepareLines();
        }
        panic();
    }
    void configure (const ChannelDef& channel, double bpm) noexcept override
    {
        pitchCents.store (channel.sampler.pitch * 100.0f);
        if (bpm > 1.0) tempo.store ((float) bpm);
        for (int i = 0; i < nova::paramCount; ++i)
            values[(std::size_t) i].store (nova::value (channel, i));
    }
    void setSongTempo (double bpm) noexcept override { if (bpm > 1.0) tempo.store ((float) bpm); }
    void setParameter (int index, float v) noexcept override
    {
        if (index >= 0 && index < nova::paramCount && std::isfinite (v))
            values[(std::size_t) index].store (nova::params()[(std::size_t) index].raw (v));
    }
    void setNextNoteExpression (float pan, float cents, bool) noexcept override { nextPan = pan; nextCents = cents; }
    void setChannelPitchNow (float knob, float rest) noexcept override { live.set (knob, rest); }
    void controlChange (int cc, float v) noexcept override { if (cc == 1) modWheel = std::clamp (v, 0.0f, 1.0f); }

    void noteOn (int key, float velocity) noexcept override
    {
        const auto pan = std::exchange (nextPan, 0.0f), cents = std::exchange (nextCents, 0.0f);
        const auto semis = key + cents * 0.01;
        velocity = std::clamp (velocity, 0.02f, 1.0f);
        if (val (np::mono) > 0.5f)
        {
            Voice* playing = nullptr;
            for (auto& v : voices)
                if (v.on && ! v.released && ! v.stolen) playing = &v;
            if (playing != nullptr)
            {
                playing->key = key;
                playing->id = startingNoteId();
                playing->target = semis;
                playing->velocity = velocity;
                lastSemis = semis;
                return;
            }
            for (auto& v : voices)
                if (v.on) v.stolen = true; // (one note at a time: what still rings steps back quickly)
        }
        auto* use = &voices[0];
        for (auto& v : voices)
        {
            if (! v.on) { use = &v; break; }
            if ((v.released && ! use->released) || (v.released == use->released && v.age > use->age)) use = &v;
        }
        auto& v = *use;
        v = {};
        v.on = true;
        v.key = key;
        v.id = startingNoteId();
        v.target = semis;
        v.semis = val (np::glide) > 0.5f && lastSemis > 0.0 ? lastSemis : semis;
        lastSemis = semis;
        v.velocity = velocity;
        v.gainL = std::min (1.0f, 1.0f - pan);
        v.gainR = std::min (1.0f, 1.0f + pan);
        v.lfo = 0.0;
        v.slow = uniform() * 6.28f;
        v.random = uniform() * 2.0f - 1.0f;
        for (auto& x : v.phaseA) x = uniform();
        v.phaseA[0] = 0.0f; // (one voice alone always starts the same: a pluck or a bass keeps its punch)
        v.phaseB = 0.0f;
        v.phaseSub = 0.0f;
        quiet = 0;
    }
    void noteOff (int key) noexcept override
    {
        for (auto& v : voices)
            if (v.on && endsVoice (v.key, v.id, key))
                v.released = true;
    }
    void allNotesOff() noexcept override { for (auto& v : voices) v.released = true; }
    void panic() noexcept override
    {
        for (auto& v : voices) v.on = false;
        if (quiet < silence())
        {
            for (auto* l : { &wowL, &wowR, &chorusL, &chorusR, &delayL, &delayR }) l->clear();
            for (auto& l : tank) l.clear();
        }
        damp = {};
        tapeL = tapeR = echoL = echoR = tiltL = tiltR = hissLow = 0.0f;
        dcXL = dcYL = dcXR = dcYR = 0.0f;
        quiet = silence();
        lastSemis = -1.0;
    }
    bool idle() const noexcept override
    {
        return quiet >= silence() && std::none_of (voices.begin(), voices.end(), [] (const Voice& v) { return v.on; });
    }

    void render (float* left, float* right, int n, float gainLeft, float gainRight) noexcept override
    {
        for (int pos = 0; pos < n;)
        {
            if (untilControl <= 0) control();
            const auto c = std::min (n - pos, untilControl);
            float l[step] {}, r[step] {};
            for (auto& v : voices)
                if (v.on) voice (v, l, r, c);
            finish (l, r, c);
            for (int i = 0; i < c; ++i)
            {
                left[pos + i] += l[i] * gainLeft;
                right[pos + i] += r[i] * gainRight;
            }
            untilControl -= c;
            pos += c;
        }
    }

private:
    static constexpr int step = 16, maxUnison = 9;
    struct Voice
    {
        bool on = false, released = false, stolen = false;
        int key = 60, stage = 0, fStage = 0, uni = 1, mipA = 0, mipB = 0, waveA = 0, waveB = 0;
        std::uint32_t id = 0;
        double semis = 60.0, target = 60.0, age = 0.0, lfo = 0.0;
        float velocity = 1.0f, gainL = 1.0f, gainR = 1.0f, slow = 0.0f, random = 0.0f;
        float env = 0.0f, fEnv = 0.0f, level = 0.0f, levelStep = 0.0f, mixA = 0.0f, mixB = 0.0f, fm = 0.0f, fmStep = 0.0f;
        std::array<float, maxUnison> phaseA {}, turnA {}, panL {}, panR {};
        float phaseB = 0.0f, turnB = 0.0f, phaseSub = 0.0f, turnSub = 0.0f, noiseLow = 0.0f;
        // the filter: up to three state-variable stages a side
        std::array<std::array<float, 2>, 3> s1 {}, s2 {};
        std::array<float, 3> g {}, k {}, peak {};
    };

    float val (int i) const noexcept { return values[(std::size_t) i].load (std::memory_order_relaxed); }
    float uniform() noexcept
    {
        seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5;
        return (float) ((double) seed / 4294967296.0);
    }
    int silence() const noexcept { return (int) (rate * 2.2); }
    void prepareLines()
    {
        for (auto* l : { &wowL, &wowR, &chorusL, &chorusR }) l->make ((std::size_t) (rate * 0.06));
        for (auto* l : { &delayL, &delayR }) l->make ((std::size_t) (rate * 2.1));
        for (auto& l : tank) l.make ((std::size_t) (rate * 0.2));
        quiet = silence();
    }
    static float shape (int kind, double phase, float random) noexcept
    {
        switch (kind)
        {
            case 0: return (float) std::sin (2.0 * pi * phase);
            case 1: return (float) (phase < 0.25 ? 4.0 * phase : phase < 0.75 ? 2.0 - 4.0 * phase : 4.0 * phase - 4.0);
            case 2: return (float) (1.0 - 2.0 * phase);
            case 3: return phase < 0.5 ? 1.0f : -1.0f;
            default: return random;
        }
    }
    static float toward (float now, float target, double ms, double dt) noexcept
    {
        return now + (target - now) * (float) (1.0 - std::exp (-dt * 3000.0 / std::max (0.3, ms)));
    }

    void control() noexcept
    {
        untilControl = step;
        const auto dt = step / rate;
        const auto bpm = (double) tempo.load();
        // what the whole sound shares
        const auto unison = std::clamp ((int) std::lround (val (np::unison)), 1, maxUnison);
        const auto detune = std::pow (val (np::detune) / 100.0, 1.6) * 90.0; // cents each way
        const auto spread = val (np::spread) / 100.0f;
        const auto sync = std::clamp ((int) std::lround (val (np::lfoSync)), 0, 9);
        const auto lfoTurn = (sync == 0 ? nova::lfoHz (val (np::lfoRate)) : bpm / 60.0 / nova::syncBeats[sync]) * dt;
        const auto lfoKind = std::clamp ((int) std::lround (val (np::lfoShape)), 0, 4);
        const auto channelCents = (std::isnan (live.knob) ? (double) pitchCents.load() : (double) live.knob) + wheelCents();
        const auto drift = val (np::drift) / 100.0f, wide = 1.0f / std::sqrt ((float) unison);
        const auto type = std::clamp ((int) std::lround (val (np::filterType)), 0, 4);
        filter = type;
        gainA = val (np::levelA) / 100.0f; gainA *= gainA;
        gainB = val (np::levelB) / 100.0f; gainB *= gainB;
        gainSub = val (np::sub) / 100.0f; gainSub *= gainSub * 0.9f;
        gainNoise = val (np::noise) / 100.0f; gainNoise *= gainNoise * 0.7f;
        for (auto& v : voices)
        {
            if (! v.on) continue;
            v.age += dt;
            v.uni = unison;
            // the envelopes: attack, then decay to the sustain, then release
            const auto run = [&] (float& env, int& stage, int a, int d, int s, int r, double after) {
                if (v.stolen) env = toward (env, 0.0f, 8.0, dt);
                else if (v.released) env = toward (env, 0.0f, nova::milliseconds (val (r)) + after, dt);
                else if (stage == 0)
                {
                    env += (float) (dt * 1000.0 / nova::milliseconds (val (a)));
                    if (env >= 1.0f) { env = 1.0f; stage = 1; }
                }
                else env = toward (env, val (s) / 100.0f, nova::milliseconds (val (d)), dt);
            };
            run (v.env, v.stage, np::attack, np::decay, np::sustain, np::release, 3.0);
            run (v.fEnv, v.fStage, np::fAttack, np::fDecay, np::fSustain, np::fRelease, 3.0);
            // (a sound that has died away on a held key is over too)
            if ((v.released || v.stolen || (v.stage == 1 && val (np::sustain) < 0.5f)) && v.env < 1.5e-4f && v.level < 3.0e-4f)
            {
                v.on = false;
                continue;
            }
            const auto before = v.lfo;
            v.lfo += lfoTurn;
            v.lfo -= std::floor (v.lfo);
            if (v.lfo < before) v.random = uniform() * 2.0f - 1.0f;
            const auto lfo = shape (lfoKind, v.lfo, v.random);
            v.slow += (float) (dt * (0.7 + 0.13 * (double) (v.key % 7)));
            const auto grown = (float) std::min (1.0, v.age / 0.45); // (vibrato arrives a moment after the note)
            const auto glide = val (np::glide);
            if (glide > 0.5f) v.semis += (v.target - v.semis) * (1.0 - std::exp (-dt * 3000.0 / nova::milliseconds (glide * 0.8)));
            else v.semis = v.target;
            auto semis = v.semis + channelCents * 0.01 + drift * 0.10 * (std::sin (v.slow) + 0.5 * std::sin (v.slow * 2.7f + 1.0f));
            const auto lp = val (np::lfoPitch) / 100.0;
            semis += lfo * (lp * lp * 12.0 * (lp < 0.5 ? grown : 1.0) + 0.5 * modWheel);
            semis += val (np::pitchEnv) * std::exp (-v.age * 3000.0 / nova::milliseconds (val (np::pitchTime)));
            const auto f = 440.0 * std::exp2 ((semis - 69.0) / 12.0);
            const auto turn = f / rate;
            for (int u = 0; u < unison; ++u)
            {
                const auto x = unison == 1 ? 0.0 : 2.0 * u / (unison - 1) - 1.0;
                const auto uneven = unison == 1 ? 0.0 : x * (0.72 + 0.28 * std::abs (x)) + 0.05 * std::sin (u * 2.4); // (evenly spaced ones would beat)
                v.turnA[(std::size_t) u] = (float) std::min (0.45, turn * std::exp2 (uneven * detune / 1200.0));
                const auto side = (float) ((u % 2 == 0 ? 1.0 : -1.0) * std::abs (x)) * spread;
                const auto a = (side + 1.0f) * 0.25f * (float) pi;
                v.panL[(std::size_t) u] = std::cos (a) * 1.41421f * wide;
                v.panR[(std::size_t) u] = std::sin (a) * 1.41421f * wide;
            }
            const auto turnB = turn * std::exp2 ((val (np::semiB) + val (np::fineB) * 0.01) / 12.0);
            v.turnB = (float) std::min (0.45, turnB);
            v.turnSub = (float) (turn * 0.5);
            // FM makes new partials: the bent wave is read from a table with room for them
            const auto force = v.velocity * 0.65f + 0.35f;
            const auto amount = val (np::fm) / 100.0f, byEnv = val (np::fmEnv) / 100.0f;
            const auto fm = amount * amount * 1.6f * force * (1.0f - byEnv + byEnv * v.fEnv);
            v.fmStep = (fm - v.fm) / (float) step;
            v.mipA = tables.mipFor (0.47 / (turn * (1.0 + 4.0 * amount * amount)));
            v.mipB = tables.mipFor (0.47 / std::max (1.0e-6, turnB));
            const auto place = [&] (float at, int& w, float& mix) {
                at = std::clamp (at, 0.0f, (float) nova::waveCount - 1.001f);
                w = (int) at;
                mix = at - (float) w;
            };
            place (val (np::waveA) + lfo * val (np::lfoWave) * 0.03f, v.waveA, v.mixA);
            place (val (np::waveB), v.waveB, v.mixB);
            const auto tremble = val (np::lfoAmp) / 100.0f;
            const auto level = v.env * v.env * (0.12f + 0.88f * std::pow (v.velocity, 1.4f)) * (1.0f - tremble * (0.5f - 0.5f * lfo));
            v.levelStep = (level - v.level) / (float) step;
            // the filter
            auto at = val (np::cutoff) + val (np::envCut) * v.fEnv * (0.55f + 0.45f * v.velocity) + lfo * val (np::lfoCut) * 0.4f
                      + (float) ((v.semis - 60.0) * 0.8333 * val (np::keyTrack) / 100.0) + (v.velocity - 0.8f) * 10.0f + 25.0f * modWheel;
            const auto res = val (np::reso) / 100.0f;
            const auto set = [&] (int i, double hz, double q) {
                v.g[(std::size_t) i] = (float) std::tan (pi * std::clamp (hz, 18.0, rate * 0.45) / rate);
                v.k[(std::size_t) i] = (float) (1.0 / q);
            };
            if (type == 4)
            {
                // the cutoff walks from Oo to Oh, Ah, Eh and Ee
                static constexpr double vowels[5][3] { { 320, 800, 2300 }, { 460, 850, 2500 }, { 760, 1200, 2600 }, { 560, 1800, 2550 }, { 300, 2250, 3000 } };
                static constexpr float strength[3] { 1.0f, 0.62f, 0.35f };
                const auto x = std::clamp (at / 100.0f, 0.0f, 1.0f) * 3.999f;
                const auto i = (int) x;
                for (int b = 0; b < 3; ++b)
                {
                    set (b, vowels[i][b] + (vowels[i + 1][b] - vowels[i][b]) * (x - (float) i), 3.0 + 9.0 * res);
                    v.peak[(std::size_t) b] = strength[b] * 1.7f;
                }
            }
            else
            {
                const auto hz = 20.0 * std::pow (1000.0, std::clamp (at, 0.0f, 100.0f) / 100.0);
                const auto q = 0.55 + 11.0 * res * res;
                set (0, hz, type == 0 ? 0.54 + 0.2 * res : q);
                set (1, hz, q);
            }
        }
        // the finish
        const auto tone = val (np::tone) / 100.0f;
        tiltLow = std::pow (10.0f, -tone * 0.35f);
        tiltHigh = std::pow (10.0f, tone * 0.35f);
        tiltK = 1.0f - (float) std::exp (-2.0 * pi * 900.0 / rate);
        drive = val (np::drive) / 100.0f;
        worn = val (np::age) / 100.0f;
        wetChorus = val (np::chorus) / 100.0f;
        wetDelay = val (np::delay) / 100.0f; wetDelay *= wetDelay;
        back = val (np::feedback) / 100.0f;
        wetVerb = val (np::reverb) / 100.0f; wetVerb *= wetVerb;
        const auto size = val (np::size) / 100.0;
        const auto want = (float) std::min (60.0 / bpm * nova::delayBeats[std::clamp ((int) std::lround (val (np::delayTime)), 0, 5)] * rate, 2.0 * rate);
        delayNow += (want - delayNow) * (delayNow < 1.0f ? 1.0f : 0.02f);
        const auto seconds = 0.5 * std::pow (16.0, size); // 0.5 … 8 s
        static constexpr double lengths[8] { .0297, .0371, .0411, .0437, .0533, .0617, .0719, .0793 };
        for (int i = 0; i < 8; ++i)
        {
            tankLength[(std::size_t) i] = (float) (lengths[i] * (0.75 + 0.75 * size) * rate);
            tankGain[(std::size_t) i] = (float) std::pow (10.0, -3.0 * tankLength[(std::size_t) i] / (seconds * rate));
        }
        dampK = 1.0f - (float) std::exp (-2.0 * pi * (4200.0 + 2500.0 * tone) / rate);
        tapeK = 1.0f - (float) std::exp (-2.0 * pi * (16000.0 * std::pow (0.16, worn)) / rate);
        width = val (np::width) / 100.0f;
        level = std::pow (10.0f, val (np::volume) / 20.0f) * 0.34f;
        const auto spin = [dt] (double& phase, double hz) { phase += hz * dt; phase -= std::floor (phase); };
        spin (wowPhase, 0.55);
        spin (flutterPhase, 6.3);
        spin (chorusPhase, 0.42);
        spin (tankPhase, 0.31);
        const auto smooth = [] (float& now, float& change, double to) { change = ((float) to - now) / (float) step; };
        smooth (wowNow, wowStep, rate * (0.012 + worn * (0.0022 * std::sin (2.0 * pi * wowPhase) + 0.00012 * std::sin (2.0 * pi * flutterPhase))));
        smooth (chNow[0], chStep[0], rate * (0.0085 + 0.0032 * std::sin (2.0 * pi * chorusPhase)));
        smooth (chNow[1], chStep[1], rate * (0.0112 - 0.0034 * std::sin (2.0 * pi * chorusPhase + 1.1)));
    }

    static float look (const float* a, const float* b, float mix, float phase) noexcept
    {
        phase -= std::floor (phase);
        const auto x = phase * (float) nova::tableSize;
        const auto i = std::min ((int) x, nova::tableSize - 1);
        const auto f = x - (float) i;
        const auto u = a[i] + (a[i + 1] - a[i]) * f, w = b[i] + (b[i + 1] - b[i]) * f;
        return u + (w - u) * mix;
    }

    void voice (Voice& v, float* left, float* right, int n) noexcept
    {
        const auto *a0 = tables.table (v.mipA, v.waveA), *a1 = tables.table (v.mipA, v.waveA + 1);
        const auto *b0 = tables.table (v.mipB, v.waveB), *b1 = tables.table (v.mipB, v.waveB + 1);
        float x[2][step];
        const auto needB = gainB > 1.0e-5f || v.fm > 1.0e-5f || v.fmStep > 0.0f;
        for (int j = 0; j < n; ++j)
        {
            const auto b = needB ? look (b0, b1, v.mixB, v.phaseB) : 0.0f;
            v.phaseB += v.turnB;
            if (v.phaseB >= 1.0f) v.phaseB -= 1.0f;
            v.fm += v.fmStep;
            const auto bend = b * v.fm;
            auto l = 0.0f, r = 0.0f;
            for (int u = 0; u < v.uni; ++u)
            {
                const auto i = (std::size_t) u;
                const auto y = look (a0, a1, v.mixA, v.phaseA[i] + bend);
                v.phaseA[i] += v.turnA[i];
                if (v.phaseA[i] >= 1.0f) v.phaseA[i] -= 1.0f;
                l += y * v.panL[i];
                r += y * v.panR[i];
            }
            auto both = b * gainB;
            if (gainSub > 1.0e-5f)
            {
                v.phaseSub += v.turnSub;
                if (v.phaseSub >= 1.0f) v.phaseSub -= 1.0f;
                both += std::sin (6.2831853f * v.phaseSub) * gainSub;
            }
            x[0][j] = l * gainA + both;
            x[1][j] = r * gainA + both;
            if (gainNoise > 1.0e-5f)
            {
                x[0][j] += (uniform() * 2.0f - 1.0f) * gainNoise;
                x[1][j] += (uniform() * 2.0f - 1.0f) * gainNoise;
            }
        }
        for (int side = 0; side < 2; ++side)
        {
            const auto s = (std::size_t) side;
            const auto stage = [&] (int i, float in, float& low, float& band, float& high) {
                const auto q = (std::size_t) i;
                const auto g = v.g[q], k = v.k[q];
                high = (in - (k + g) * v.s1[q][s] - v.s2[q][s]) / (1.0f + g * (g + k));
                const auto t = g * high;
                band = t + v.s1[q][s];
                v.s1[q][s] = band + t;
                const auto w = g * band;
                low = w + v.s2[q][s];
                v.s2[q][s] = low + w;
            };
            auto level0 = v.level;
            const auto pan = side == 0 ? v.gainL : v.gainR;
            auto* out = side == 0 ? left : right;
            for (int j = 0; j < n; ++j)
            {
                float low = 0.0f, band = 0.0f, high = 0.0f, y = 0.0f;
                if (filter == 4)
                {
                    for (int b = 0; b < 3; ++b)
                    {
                        stage (b, x[side][j], low, band, high);
                        y += band * v.k[(std::size_t) b] * v.peak[(std::size_t) b];
                    }
                    y += x[side][j] * 0.06f;
                }
                else
                {
                    stage (0, x[side][j], low, band, high);
                    y = filter == 2 ? band * v.k[0] * 1.3f : filter == 3 ? high : low;
                    if (filter == 0)
                    {
                        stage (1, y, low, band, high);
                        y = low;
                    }
                    if (filter < 2) y = y / (1.0f + 0.12f * std::abs (y)); // (a loud resonance bends instead of leaping out)
                }
                level0 += v.levelStep;
                out[j] += y * level0 * pan;
            }
            if (side == 1) v.level = level0;
        }
    }

    void finish (float* l, float* r, int n) noexcept
    {
        auto loudest = 0.0f;
        const auto push = 1.0f + 14.0f * drive * drive + 2.0f * drive, hold = 1.0f / (1.0f + 1.9f * drive + 1.6f * drive * drive);
        for (int i = 0; i < n; ++i)
        {
            auto a = l[i], b = r[i];
            if (drive > 0.001f)
            {
                // a little uneven, as a tube is: even harmonics too
                const auto bite = [&] (float x) { x = x * push + 0.12f * drive; return x / std::sqrt (1.0f + x * x) * (1.0f + 1.4f * drive) * hold * (1.0f + 0.5f * drive); };
                a = bite (a), b = bite (b);
                const auto ya = a - dcXL + 0.9985f * dcYL, yb = b - dcXR + 0.9985f * dcYR; // (and no DC from it)
                dcXL = a, dcYL = ya, dcXR = b, dcYR = yb;
                a = ya, b = yb;
            }
            wowNow += wowStep;
            if (worn > 0.001f)
            {
                wowL.push (a), wowR.push (b);
                a = wowL.read (wowNow);
                b = wowR.read (wowNow * (1.0f + 0.004f * worn));
                a = a / (1.0f + worn * 0.5f * std::abs (a)), b = b / (1.0f + worn * 0.5f * std::abs (b));
                follow += (std::max (std::abs (a), std::abs (b)) - follow) * 0.0006f;
                const auto h = uniform() * 2.0f - 1.0f;
                hissLow += (h - hissLow) * 0.4f;
                a += hissLow * worn * worn * std::min (0.02f, follow * 0.06f);
                b += (h - hissLow) * worn * worn * std::min (0.02f, follow * 0.06f);
                tapeL += (a - tapeL) * tapeK, tapeR += (b - tapeR) * tapeK;
                a = tapeL, b = tapeR;
            }
            tiltL += (a - tiltL) * tiltK, tiltR += (b - tiltR) * tiltK;
            a = tiltL * tiltLow + (a - tiltL) * tiltHigh;
            b = tiltR * tiltLow + (b - tiltR) * tiltHigh;
            chorusL.push (a), chorusR.push (b);
            chNow[0] += chStep[0], chNow[1] += chStep[1];
            if (wetChorus > 0.001f)
            {
                const auto x = chorusL.read (chNow[0]), y = chorusR.read (chNow[1]);
                const auto dry = 1.0f - 0.35f * wetChorus;
                a = a * dry + (x * 0.85f + y * 0.15f) * 0.75f * wetChorus;
                b = b * dry + (y * 0.85f - x * 0.15f) * 0.75f * wetChorus;
            }
            // echoes from side to side, each darker than the one before
            const auto eL = delayL.read (delayNow), eR = delayR.read (delayNow);
            echoL += (eR - echoL) * 0.42f, echoR += (eL - echoR) * 0.42f;
            delayL.push ((a + b) * 0.5f + echoL * back + 1.0e-20f);
            delayR.push (echoR * std::max (back, 0.35f) + 1.0e-20f);
            const auto wetL = eL * wetDelay, wetR = eR * wetDelay;
            // the room: eight lines that feed one another
            float tankOut[8], sum = 0.0f;
            for (int k = 0; k < 8; ++k)
            {
                const auto q = (std::size_t) k;
                const auto move = k < 2 ? (float) (6.0 * std::sin (2.0 * pi * (tankPhase + 0.4 * k))) : 0.0f;
                damp[q] += (tank[q].read (tankLength[q] + move) - damp[q]) * dampK;
                tankOut[k] = damp[q] * tankGain[q];
                sum += tankOut[k];
            }
            sum *= 0.25f;
            const auto inL = (a + wetL) * 0.35f, inR = (b + wetR) * 0.35f;
            for (int k = 0; k < 8; ++k)
                tank[(std::size_t) k].push ((k % 2 == 0 ? inL : inR) * (k % 4 < 2 ? 1.0f : -1.0f) + tankOut[k] - sum + 1.0e-20f);
            const auto vL = tankOut[0] + tankOut[2] - tankOut[4] + tankOut[6], vR = tankOut[1] - tankOut[3] + tankOut[5] + tankOut[7];
            a += wetL + vL * wetVerb * 1.3f;
            b += wetR + vR * wetVerb * 1.3f;
            const auto mid = (a + b) * 0.5f, side = (a - b) * 0.5f * width;
            l[i] = (mid + side) * level;
            r[i] = (mid - side) * level;
            loudest = std::max (loudest, std::max (std::abs (l[i]), std::abs (r[i])));
        }
        quiet = loudest > 1.5e-5f ? 0 : std::min (quiet + n, silence() + 1);
    }

    const nova::Waves& tables;
    std::array<std::atomic<float>, nova::paramCount> values {};
    std::atomic<float> pitchCents { 0.0f }, tempo { 120.0f };
    std::array<Voice, 12> voices {};
    LiveChannelPitch live;
    float nextPan = 0.0f, nextCents = 0.0f, modWheel = 0.0f;
    double rate = 48000.0, lastSemis = -1.0;
    int untilControl = 0, filter = 0, quiet = 0;
    float gainA = 0.0f, gainB = 0.0f, gainSub = 0.0f, gainNoise = 0.0f;
    // the finish
    Line wowL, wowR, chorusL, chorusR, delayL, delayR;
    std::array<Line, 8> tank;
    std::array<float, 8> tankLength {}, tankGain {}, damp {};
    std::array<float, 2> chNow {}, chStep {};
    float wowNow = 0.0f, wowStep = 0.0f, tapeL = 0.0f, tapeR = 0.0f, tapeK = 1.0f, hissLow = 0.0f, follow = 0.0f;
    float dcXL = 0.0f, dcYL = 0.0f, dcXR = 0.0f, dcYR = 0.0f, tiltL = 0.0f, tiltR = 0.0f, tiltK = 0.1f, tiltLow = 1.0f, tiltHigh = 1.0f;
    float drive = 0.0f, worn = 0.0f, wetChorus = 0.0f, wetDelay = 0.0f, wetVerb = 0.0f, back = 0.0f, delayNow = 0.0f, echoL = 0.0f, echoR = 0.0f, dampK = 0.5f, width = 1.0f, level = 1.0f;
    double wowPhase = 0.0, flutterPhase = 0.0, chorusPhase = 0.0, tankPhase = 0.0;
    std::uint32_t seed = 0x5CA77A41u;
};

std::optional<float> getNova (const ChannelDef& c, const EngineParam& q) { return nova::value (c, q.index); }
bool setNova (ChannelDef& c, const EngineParam& q, float raw) { return nova::setValue (c, q.index, raw); }
} // namespace

std::unique_ptr<Instrument> makeNovaInstrument() { return std::make_unique<NovaEngine>(); }

namespace modelparams
{
Table novaModelTable() { return { &nova::params(), &getNova, &setNova }; }
} // namespace modelparams

namespace banks
{
std::vector<Preset> novaBank();
std::vector<Preset> novaBank()
{
    std::vector<Preset> out;
    for (int i = 0; i < (int) nova::sounds().size(); ++i)
    {
        const auto& s = nova::sounds()[(std::size_t) i];
        std::vector<std::string> tags { "nova" };
        std::string word;
        for (const auto* c = s.tags;; ++c)
        {
            if (*c != ' ' && *c != 0) { word += *c; continue; }
            if (! word.empty()) tags.push_back (std::exchange (word, {}));
            if (*c == 0) break;
        }
        out.push_back ({ s.name, s.category, tags, [i] (ChannelDef& c) { nova::apply (c, i); } });
    }
    return out;
}
} // namespace banks
} // namespace lynx
