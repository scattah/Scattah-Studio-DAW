#include "core/SampleFlip.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <set>

namespace lynx::flip
{
namespace
{
struct Dice
{
    std::uint32_t s;
    explicit Dice (int seed) : s ((std::uint32_t) seed * 2654435761u + 12345u) {}
    std::uint32_t next()
    {
        s ^= s << 13;
        s ^= s >> 17;
        s ^= s << 5;
        return s;
    }
    int upTo (int n) { return n > 0 ? (int) ((next() >> 8) % (std::uint32_t) n) : 0; }
};

// one cut: at `step` (eighths of the beat's bar line) for `length` eighths, the sample from its eighth `slice`
struct Cut
{
    double step, length;
    int slice;
    bool backwards = false;
    float level = 1.0f;
};
using Bar = std::vector<Cut>;

// Two-bar phrases as producers cut them: a phrase that is held, called back and answered. Slices count eighths from the
// start of the phrase's two source bars.
const std::vector<std::array<Bar, 2>>& phrases()
{
    static const std::vector<std::array<Bar, 2>> list {
        { { { { 0, 3, 0 }, { 3, 1, 3 }, { 4, 2, 0 }, { 6, 2, 6 } }, { { 0, 3, 8 }, { 3, 3, 11 }, { 6, 1, 8 }, { 7, 1, 8 } } } },
        { { { { 0, 2, 0 }, { 2, 1, 0 }, { 3, 3, 4 }, { 6, 2, 2 } }, { { 0, 4, 8 }, { 4, 1, 12 }, { 5, 1, 12 }, { 6, 2, 14 } } } },
        { { { { 0, 1.5, 4 }, { 1.5, 1.5, 4 }, { 3, 3, 6 }, { 6, 2, 0 } }, { { 0, 1.5, 4 }, { 1.5, 2.5, 5 }, { 4, 4, 12 } } } },
        { { { { 0, 4, 0 }, { 4, 1, 0 }, { 5, 3, 5 } }, { { 0, 2, 8 }, { 2, 2, 8 }, { 4, 3, 10 }, { 7, 1, 15 } } } },
        { { { { 0, 2.5, 2 }, { 2.5, 0.5, 2 }, { 3, 2, 3 }, { 5, 3, 0 } }, { { 0, 2.5, 10 }, { 2.5, 0.5, 10 }, { 3, 1, 11 }, { 4, 4, 8 } } } },
    };
    return list;
}

std::vector<Cut> plan (const Options& o, int slices)
{
    std::vector<Cut> out;
    Dice dice (o.seed);
    dice.next();
    const auto& all = phrases();
    const auto first = dice.upTo ((int) all.size());
    const auto second = (first + 1 + dice.upTo ((int) all.size() - 1)) % (int) all.size();
    for (int bar = 0; bar < o.bars; ++bar)
    {
        const auto at = bar * 8.0;
        const auto last = bar % 4 == 3;
        switch (o.style)
        {
            case Style::bed:
                for (int beat = 0; beat < 4; ++beat) out.push_back ({ at + beat * 2, 2, bar * 8 + beat * 2 });
                break;
            case Style::halftime: // long held phrases, the room left open
            {
                const auto a = 4 * dice.upTo (std::max (1, slices / 4));
                if (bar % 2 == 0) out.push_back ({ at, 7, a }), out.push_back ({ at + 7, 1, a });
                else out.push_back ({ at, 4, a + 4 }), out.push_back ({ at + 4, 4, a, last });
                break;
            }
            case Style::chops:
            case Style::stutter:
            case Style::reverse:
            {
                const auto& phrase = all[(std::size_t) (last || bar % 4 == 2 ? (bar % 4 == 2 ? first : second) : first)][(std::size_t) (bar % 2)];
                for (auto c : phrase)
                {
                    c.step += at;
                    c.slice += (bar / 2) % 2 == 1 ? 16 : 0; // (the second phrase looks further into the sample)
                    if (o.style == Style::stutter && c.length >= 2.0 && dice.upTo (3) == 0)
                    {
                        // the start of the cut again and again, shorter and shorter
                        const auto n = c.length >= 3.0 ? 4 : 2;
                        for (int k = 0; k < n; ++k) out.push_back ({ c.step + k * 0.5, 0.5, c.slice, false, 0.75f + 0.25f * (float) k / (float) n });
                        if (c.length > n * 0.5) out.push_back ({ c.step + n * 0.5, c.length - n * 0.5, c.slice });
                        continue;
                    }
                    if (o.style == Style::reverse && c.step - at >= 5.0 && dice.upTo (3) != 0) c.backwards = true;
                    out.push_back (c);
                }
                if (last && o.style != Style::reverse) // the turnaround: the last beat pulls back into the first
                {
                    while (! out.empty() && out.back().step >= at + 6.0) out.pop_back();
                    if (! out.empty() && out.back().step + out.back().length > at + 6.0) out.back().length = at + 6.0 - out.back().step;
                    if (dice.upTo (2) == 0) out.push_back ({ at + 6, 2, out.front().slice, true });
                    else
                        for (int k = 0; k < 4; ++k) out.push_back ({ at + 6 + k * 0.5, 0.5, out.front().slice, false, 0.7f + 0.1f * (float) k });
                }
                break;
            }
        }
    }
    for (auto& c : out) c.slice = slices > 0 ? c.slice % slices : 0;
    return out;
}

double energy (const Source& s, std::int64_t from, std::int64_t to)
{
    from = std::clamp<std::int64_t> (from, 0, s.frames);
    to = std::clamp<std::int64_t> (to, from, s.frames);
    if (to <= from) return 0.0;
    double e = 0.0;
    std::int64_t n = 0;
    // (the bass alone doesn't make a good chop: the difference signal counts the body and the top)
    for (auto i = std::max<std::int64_t> (from, 1); i < to; i += 5, ++n)
    {
        const double x = s.left[i], d = x - s.left[i - 1];
        e += x * x + 24.0 * d * d;
    }
    return n > 0 ? std::sqrt (e / (double) n) : 0.0;
}

// the hit nearest to `at`: the steepest rise within 45 ms, a little before it so its attack is whole
std::int64_t onHit (const Source& s, std::int64_t at)
{
    const auto w = (std::int64_t) (0.004 * s.rate), reach = (std::int64_t) (0.045 * s.rate);
    if (at - reach - w < 0 || at + reach + w >= s.frames) return std::clamp<std::int64_t> (at, 0, std::max<std::int64_t> (0, s.frames - 1));
    double best = 0.0, all = 0.0;
    std::int64_t where = at;
    auto before = energy (s, at - reach - w, at - reach);
    for (auto p = at - reach; p < at + reach; p += w)
    {
        const auto now = energy (s, p, p + w);
        const auto rise = now - before;
        all += now;
        if (rise > best) best = rise, where = p;
        before = now;
    }
    all /= (double) (2 * reach / w);
    return best > all * 0.6 ? std::max<std::int64_t> (0, where - w / 2) : at;
}

struct OnePole
{
    double a = 0.0, z = 0.0;
    void set (double hz, double rate) { a = 1.0 - std::exp (-6.283185307 * hz / rate); }
    double low (double x) { return z += a * (x - z); }
};
} // namespace

const char* styleName (Style s)
{
    switch (s)
    {
        case Style::stutter: return "Stutter";
        case Style::halftime: return "Half-time";
        case Style::reverse: return "Reverse";
        case Style::bed: return "Bed";
        case Style::chops: break;
    }
    return "Chops";
}

int fitSemitones (double sourceBpm, double bpm)
{
    if (! (sourceBpm > 0.0) || ! (bpm > 0.0)) return 0;
    auto semis = 12.0 * std::log2 (bpm / sourceBpm);
    while (semis > 6.0) semis -= 12.0;
    while (semis < -6.0) semis += 12.0;
    return std::clamp ((int) std::lround (semis), -5, 4);
}

double bestStart (const Source& s, double seconds)
{
    const auto total = (double) s.frames / s.rate;
    const auto bar = s.bpm > 0.0 ? 240.0 / s.bpm : 2.0;
    if (total <= seconds + 0.05) return std::clamp (s.firstBeat, 0.0, std::max (0.0, total - bar));
    const auto bars = std::max (1, (int) std::lround (seconds / bar));
    double best = -1.0, where = 0.0;
    for (auto at = std::fmod (s.firstBeat, bar); at + bars * bar <= total + 0.02; at += bar)
    {
        double sum = 0.0, least = 1.0e9, most = 0.0;
        for (int b = 0; b < bars; ++b)
        {
            const auto e = energy (s, (std::int64_t) ((at + b * bar) * s.rate), (std::int64_t) ((at + (b + 1) * bar) * s.rate));
            sum += e;
            least = std::min (least, e);
            most = std::max (most, e);
        }
        const auto score = sum / bars * (0.35 + 0.65 * (most > 0.0 ? least / most : 0.0));
        if (score > best * 1.02) best = score, where = at; // (an equal one later doesn't win)
    }
    return where;
}

Flip make (const Source& s, const Options& o)
{
    Flip out;
    const auto rate = o.outRate > 0.0 ? o.outRate : 48000.0;
    const auto bpm = o.bpm > 0.0 ? o.bpm : 120.0;
    const auto eighth = 30.0 / bpm; // seconds of the beat
    const auto length = (std::int64_t) std::llround (o.bars * 240.0 / bpm * rate);
    out.left.assign ((std::size_t) std::max<std::int64_t> (length, 0), 0.0f);
    out.right = out.left;
    if (s.left == nullptr || s.frames < 64 || length < 64) return out;
    out.semitones = o.semitones >= 100 ? fitSemitones (s.bpm, bpm) : std::clamp (o.semitones, -12, 12);
    const auto speed = std::exp2 (out.semitones / 12.0);

    // the sample's own eighths (half or double time when that is what the tempi are)
    auto own = s.bpm > 0.0 ? s.bpm : bpm / speed;
    while (own * speed > bpm * 1.42) own *= 0.5;
    while (own * speed < bpm / 1.42) own *= 2.0;
    const auto step = 30.0 / own;
    out.from = bestStart (s, std::min (o.bars, 4) * 8.0 * step);
    const auto left = (double) s.frames / s.rate - out.from;
    const auto slices = std::clamp ((int) std::floor (left / step + 0.02), 1, 32);

    std::set<int> heard;
    for (const auto& c : plan (o, slices))
    {
        heard.insert (c.slice);
        const auto start = onHit (s, (std::int64_t) ((out.from + c.slice * step) * s.rate));
        const auto at = (std::int64_t) std::llround (c.step * eighth * rate);
        const auto frames = std::min<std::int64_t> ((std::int64_t) std::llround (c.length * eighth * rate), length - at);
        if (frames <= 8) continue;
        const auto perFrame = speed * s.rate / rate;
        const auto in = std::min<double> (0.003 * rate, frames * 0.25), away = std::min<double> (0.014 * rate, frames * 0.25);
        for (std::int64_t i = 0; i < frames; ++i)
        {
            const auto read = (double) start + (c.backwards ? (double) (frames - 1 - i) : (double) i) * perFrame;
            const auto k = (std::int64_t) read;
            if (k < 1 || k + 2 >= s.frames) continue;
            const auto t = read - (double) k;
            auto env = std::min ({ 1.0, (double) (i + 1) / in, (double) (frames - i) / away });
            if (c.backwards) env *= 0.25 + 0.75 * (double) i / (double) frames; // (it swells in)
            // cubic: a sample brought down a few semitones keeps its top clean
            const auto cubic = [k, t] (const float* x) {
                const double a = x[k - 1], b = x[k], d = x[k + 1], e = x[k + 2];
                return b + 0.5 * t * (d - a + t * (2.0 * a - 5.0 * b + 4.0 * d - e + t * (3.0 * (b - d) + e - a)));
            };
            out.left[(std::size_t) (at + i)] += (float) (cubic (s.left) * env * c.level);
            out.right[(std::size_t) (at + i)] += (float) (cubic (s.right != nullptr ? s.right : s.left) * env * c.level);
        }
    }
    out.slices = (int) heard.size();

    // the colour: room left for the 808, the top of an old sampler, a little warmth. The bed is darker. It runs twice so
    // the loop's start is coloured by its own end.
    for (auto* x : { &out.left, &out.right })
    {
        OnePole cut, cut2, top, top2;
        cut.set (o.style == Style::bed ? 90.0 : 130.0, rate);
        cut2.set (o.style == Style::bed ? 90.0 : 130.0, rate);
        top.set (o.style == Style::bed ? 1500.0 : 11000.0, rate);
        top2.set (o.style == Style::bed ? 1900.0 : 13000.0, rate);
        for (int round = 0; round < 2; ++round)
            for (auto& v : *x)
            {
                double y = v;
                y -= cut.low (y);
                y -= cut2.low (y);
                y = top2.low (top.low (y));
                if (round == 1) v = (float) y;
            }
    }
    float peak = 1.0e-9f;
    double sum = 0.0;
    for (const auto* x : { &out.left, &out.right })
        for (auto v : *x) peak = std::max (peak, std::abs (v)), sum += (double) v * v;
    const auto rms = std::sqrt (sum / (2.0 * (double) length));
    if (rms < 1.0e-7) return out;
    // one loudness for every sample (-17 dB), its peaks rounded, never over
    const auto gain = std::min (0.141 / rms, 4.0 / peak);
    for (auto* x : { &out.left, &out.right })
        for (auto& v : *x) v = (float) (0.89 * std::tanh (v * gain / 0.89));
    return out;
}
} // namespace lynx::flip
