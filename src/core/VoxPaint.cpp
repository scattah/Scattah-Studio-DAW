#include "core/VoxPaint.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace lynx::audioedit
{
const char* voxEffectName (VoxEffect e)
{
    switch (e)
    {
        case VoxEffect::echoThrow: return "Echo throw";
        case VoxEffect::reverbWash: return "Reverb wash";
        case VoxEffect::telephone: return "Telephone";
        case VoxEffect::tapeStop: return "Tape stop";
        case VoxEffect::stutter: return "Stutter";
        case VoxEffect::reverse: return "Reverse";
        case VoxEffect::filterSweep: return "Filter sweep";
        case VoxEffect::crush: return "Lo-fi crush";
        case VoxEffect::count: break;
    }
    return "";
}

namespace
{
constexpr double twoPi = 6.283185307179586;

struct Biquad
{
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    void set (double sr, double hz, double q, bool high)
    {
        hz = std::clamp (hz, 10.0, sr * 0.45);
        const auto w = twoPi * hz / sr, alpha = std::sin (w) / (2.0 * q), c = std::cos (w), a0 = 1.0 + alpha;
        if (high) { b0 = (1.0 + c) * 0.5 / a0; b1 = -(1.0 + c) / a0; }
        else { b0 = (1.0 - c) * 0.5 / a0; b1 = (1.0 - c) / a0; }
        b2 = b0; a1 = -2.0 * c / a0; a2 = (1.0 - alpha) / a0;
    }
    float tick (float x) noexcept
    {
        const auto y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return (float) y;
    }
};

// a compact Schroeder / Moorer reverb (4 combs, 2 all-passes per side, spread)
struct Reverb
{
    struct Comb { std::vector<float> b; std::size_t i = 0; float fb = 0.84f, damp = 0.25f, z = 0.0f;
        float tick (float x) { const auto y = b[i]; z = y * (1.0f - damp) + z * damp; b[i] = x + z * fb; if (++i >= b.size()) i = 0; return y; } };
    struct All { std::vector<float> b; std::size_t i = 0;
        float tick (float x) { const auto y = b[i]; b[i] = x + y * 0.5f; if (++i >= b.size()) i = 0; return y - x; } };
    Comb c[2][4]; All a[2][2];
    explicit Reverb (double sr)
    {
        static const int cl[4] = { 1116, 1188, 1277, 1356 }, al[2] = { 556, 441 };
        for (int s = 0; s < 2; ++s)
        {
            for (int k = 0; k < 4; ++k) c[s][k].b.assign ((std::size_t) ((cl[k] + 23 * s) * sr / 44100.0), 0.0f);
            for (int k = 0; k < 2; ++k) a[s][k].b.assign ((std::size_t) ((al[k] + 23 * s) * sr / 44100.0), 0.0f);
        }
    }
    float tick (int side, float x)
    {
        auto y = 0.0f;
        for (auto& k : c[side]) y += k.tick (x * 0.25f);
        for (auto& k : a[side]) y = k.tick (y);
        return y;
    }
};

// short raised-cosine crossfades between the original and the processed sound at the range's edges
void blendInto (Audio& audio, Range r, const std::vector<std::vector<float>>& processed, std::int64_t fade)
{
    for (int ch = 0; ch < audio.numChannels(); ++ch)
    {
        auto& dst = audio.channels[(std::size_t) ch];
        const auto& src = processed[(std::size_t) std::min (ch, (int) processed.size() - 1)];
        for (std::int64_t i = 0; i < (std::int64_t) src.size() && r.start + i < (std::int64_t) dst.size(); ++i)
        {
            const auto at = r.start + i;
            auto w = 1.0;
            if (i < fade) w = 0.5 - 0.5 * std::cos (3.141592653589793 * (double) i / (double) fade);
            const auto fromEnd = r.length() - i;
            if (fromEnd < fade && fromEnd >= 0) w = std::min (w, 0.5 - 0.5 * std::cos (3.141592653589793 * (double) fromEnd / (double) fade));
            if (i >= r.length()) w = 1.0; // (a tail: already mixed in)
            dst[(std::size_t) at] = (float) (dst[(std::size_t) at] * (1.0 - w) + src[(std::size_t) i] * w);
        }
    }
}
} // namespace

void voxPaint (Document& doc, Range r, const VoxPaintSettings& s, Progress* progress)
{
    auto& audio = doc.audio;
    if (audio.empty())
        return;
    r = orAll (doc, r);
    if (r.empty())
        return;
    const auto sr = audio.sampleRate;
    const auto n = r.length();
    const auto amount = std::clamp (s.amount, 0.0, 1.0);
    const auto fade = std::min<std::int64_t> (n / 4, (std::int64_t) (0.008 * sr));
    const auto chans = audio.numChannels();
    const auto total = audio.frames();

    // the time effects: their wet signal is added from the range on, its tail running into what follows
    if (s.effect == VoxEffect::echoThrow || s.effect == VoxEffect::reverbWash)
    {
        const auto tailSeconds = s.effect == VoxEffect::echoThrow ? 4.0 : 6.0;
        // (the file keeps its length, so a clip on the Playlist stays as it is: a tail past the end is cut there)
        const auto stop = std::min (total, r.end + (std::int64_t) (tailSeconds * sr));
        const auto delay = std::max<std::int64_t> (1, (std::int64_t) (s.timeMs / 1000.0 * sr));
        Reverb verb (sr);
        Biquad hp[2], lp[2];
        for (int k = 0; k < 2; ++k) { hp[k].set (sr, 250.0, 0.7, true); lp[k].set (sr, 6000.0, 0.7, false); }
        std::vector<std::vector<float>> line (2, std::vector<float> ((std::size_t) delay, 0.0f));
        std::size_t w = 0;
        for (std::int64_t at = r.start; at < stop; ++at)
        {
            for (int ch = 0; ch < 2; ++ch)
            {
                auto& c = audio.channels[(std::size_t) std::min (ch, chans - 1)];
                const auto dry = at < r.end ? c[(std::size_t) at] : 0.0f; // (only the painted part feeds it)
                const auto in = hp[ch].tick (lp[ch].tick (dry));
                float wet;
                if (s.effect == VoxEffect::echoThrow)
                {
                    auto& l = line[(std::size_t) ch];
                    const auto y = l[w];
                    // ping-pong: each side feeds the other, so the repeats bounce left and right
                    const auto other = line[(std::size_t) (1 - ch)][w];
                    l[w] = in + 0.55f * other;
                    wet = y;
                }
                else
                    wet = verb.tick (ch, in) * 1.6f;
                if (chans == 1 && ch == 1)
                    continue;
                c[(std::size_t) at] += (float) amount * wet;
            }
            if (++w >= (std::size_t) delay) w = 0;
            if (progress != nullptr && (at & 4095) == 0) progress->set ((float) (at - r.start) / (float) (stop - r.start));
        }
        return;
    }

    std::vector<std::vector<float>> out ((std::size_t) chans, std::vector<float> ((std::size_t) n, 0.0f));
    for (int ch = 0; ch < chans; ++ch)
    {
        const auto& src = audio.channels[(std::size_t) ch];
        auto& o = out[(std::size_t) ch];
        switch (s.effect)
        {
            case VoxEffect::telephone:
            {
                Biquad h, l, h2, l2;
                h.set (sr, 450.0, 0.8, true); h2.set (sr, 450.0, 0.8, true); l.set (sr, 3000.0, 0.8, false); l2.set (sr, 3000.0, 0.8, false);
                for (std::int64_t i = 0; i < n; ++i)
                {
                    const auto x = src[(std::size_t) (r.start + i)];
                    const auto y = std::tanh (3.0f * l2.tick (l.tick (h2.tick (h.tick (x))))) * 0.6f;
                    o[(std::size_t) i] = (float) (x * (1.0 - amount) + y * amount);
                }
                break;
            }
            case VoxEffect::tapeStop:
            {
                // the read position slows from normal speed to a stop over the range: speed = 1 - t (a square-law run-down)
                double pos = 0.0;
                for (std::int64_t i = 0; i < n; ++i)
                {
                    const auto t = (double) i / (double) n;
                    const auto speed = std::pow (1.0 - t, 1.0 + amount);
                    const auto at = (std::int64_t) pos;
                    const auto frac = (float) (pos - (double) at);
                    const auto a = src[(std::size_t) std::min (total - 1, r.start + at)];
                    const auto b = src[(std::size_t) std::min (total - 1, r.start + at + 1)];
                    o[(std::size_t) i] = (a + (b - a) * frac) * (float) std::min (1.0, (1.0 - t) * 4.0);
                    pos += speed;
                }
                break;
            }
            case VoxEffect::stutter:
            {
                const auto slice = std::clamp<std::int64_t> ((std::int64_t) (s.timeMs / 4000.0 * sr), 64, n);
                const auto edge = std::min<std::int64_t> (slice / 8, (std::int64_t) (0.003 * sr));
                for (std::int64_t i = 0; i < n; ++i)
                {
                    const auto k = i % slice;
                    auto g = 1.0f;
                    if (k < edge) g = (float) k / (float) edge;
                    if (slice - k < edge) g = std::min (g, (float) (slice - k) / (float) edge);
                    const auto x = src[(std::size_t) (r.start + i)];
                    o[(std::size_t) i] = (float) (x * (1.0 - amount) + src[(std::size_t) (r.start + k)] * g * amount);
                }
                break;
            }
            case VoxEffect::reverse:
                for (std::int64_t i = 0; i < n; ++i)
                {
                    const auto x = src[(std::size_t) (r.start + i)];
                    o[(std::size_t) i] = (float) (x * (1.0 - amount) + src[(std::size_t) (r.end - 1 - i)] * amount);
                }
                break;
            case VoxEffect::filterSweep:
            {
                Biquad f1, f2;
                for (std::int64_t i = 0; i < n; ++i)
                {
                    if ((i & 31) == 0)
                    {
                        const auto t = (double) i / (double) n;
                        const auto hz = 18000.0 * std::pow (300.0 / 18000.0, t * (0.4 + 0.6 * amount));
                        f1.set (sr, hz, 1.1, false);
                        f2.b0 = f1.b0; f2.b1 = f1.b1; f2.b2 = f1.b2; f2.a1 = f1.a1; f2.a2 = f1.a2;
                    }
                    o[(std::size_t) i] = f2.tick (f1.tick (src[(std::size_t) (r.start + i)]));
                }
                break;
            }
            case VoxEffect::crush:
            {
                const auto hold = std::max (1, (int) std::round (1.0 + 11.0 * amount));
                const auto levels = std::pow (2.0, 12.0 - 8.0 * amount);
                float held = 0.0f;
                for (std::int64_t i = 0; i < n; ++i)
                {
                    if (i % hold == 0) held = (float) (std::round (src[(std::size_t) (r.start + i)] * levels) / levels);
                    const auto x = src[(std::size_t) (r.start + i)];
                    o[(std::size_t) i] = (float) (x * (1.0 - amount) + held * amount);
                }
                break;
            }
            default:
                break;
        }
        if (progress != nullptr) progress->set ((float) (ch + 1) / (float) chans);
    }
    blendInto (audio, r, out, fade);
}
} // namespace lynx::audioedit
