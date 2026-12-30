#include "core/SongFinish.h"

#include <algorithm>
#include <cmath>

#include "core/Biquad.h"
#include "core/Loudness.h"
#include "core/Mastering.h"

namespace lynx::songfinish
{
namespace
{
double energy (const std::vector<float>& x)
{
    double e = 0.0;
    for (auto v : x) e += (double) v * v;
    return e / (double) std::max<std::size_t> (1, x.size());
}
double db (double power) { return 10.0 * std::log10 (std::max (power, 1.0e-12)); }

void run (Biquad f, std::vector<float>& l, std::vector<float>& r)
{
    f.reset();
    for (std::size_t i = 0; i < l.size(); i += 4096) f.processBlock (l.data() + i, r.data() + i, (int) std::min<std::size_t> (4096, l.size() - i));
}

// the mid signal's energy in four bands: under 120 Hz, 120 to 500, 500 to 5000, over 5000
struct Bands { double low, lowMid, mid, high; };
Bands bandsOf (const std::vector<float>& m, double rate)
{
    // one-pole pairs are enough to weigh a tone
    const auto split = [rate] (double hz) { return 1.0 - std::exp (-2.0 * 3.141592653589793 * hz / rate); };
    const double k[3] { split (120.0), split (500.0), split (5000.0) };
    double a[3] {}, b[3] {}, e[4] {};
    for (auto v : m)
    {
        double below[3];
        for (int i = 0; i < 3; ++i)
        {
            a[i] += k[i] * (v - a[i]);
            b[i] += k[i] * (a[i] - b[i]);
            below[i] = b[i];
        }
        const double part[4] { below[0], below[1] - below[0], below[2] - below[1], v - below[2] };
        for (int i = 0; i < 4; ++i) e[i] += part[i] * part[i];
    }
    const auto n = (double) std::max<std::size_t> (1, m.size());
    return { e[0] / n, e[1] / n, e[2] / n, e[3] / n };
}
} // namespace

Report finish (std::vector<float>& left, std::vector<float>& right, double rate, double target)
{
    Report r;
    const auto n = std::min (left.size(), right.size());
    left.resize (n);
    right.resize (n);
    if (n < 1024 || rate < 8000.0 || energy (left) + energy (right) < 1.0e-9) return r;
    for (auto* x : { &left, &right })
        for (auto& v : *x)
            if (! std::isfinite (v)) v = 0.0f;

    // rumble
    Biquad f;
    f.filter (rate, 1, 26.0, 0.707);
    run (f, left, right);

    // tone: against the middle band, finished rap / R&B / pop has about +7 dB under 120 Hz, +1 dB in the low mids, -9 dB
    // over 5 kHz. Half of the way there, 3 dB at most: the song keeps its own character
    std::vector<float> mid (n), side (n);
    for (std::size_t i = 0; i < n; ++i) mid[i] = 0.5f * (left[i] + right[i]);
    const auto b = bandsOf (mid, rate);
    const auto toward = [] (double is, double want, double least, double most) { return std::clamp (0.5 * (want - is), least, most); };
    r.lowDb = toward (db (b.low) - db (b.mid), 7.0, -3.0, 2.5);
    r.midDb = toward (db (b.lowMid) - db (b.mid), 1.0, -2.5, 0.0);
    r.highDb = toward (db (b.high) - db (b.mid), -9.0, -2.0, 3.0);
    if (std::abs (r.lowDb) > 0.2) { f.shelf (rate, 95.0, r.lowDb, false, 0.8); run (f, left, right); }
    if (std::abs (r.midDb) > 0.2) { f.peaking (rate, 280.0, 0.8, r.midDb); run (f, left, right); }
    if (std::abs (r.highDb) > 0.2) { f.shelf (rate, 7000.0, r.highDb, true, 0.8); run (f, left, right); }

    // width: the low end in the centre, narrow sides opened (a mono song stays mono: there is nothing to open)
    for (std::size_t i = 0; i < n; ++i)
    {
        mid[i] = 0.5f * (left[i] + right[i]);
        side[i] = 0.5f * (left[i] - right[i]);
    }
    if (const auto s = db (energy (side)) - db (energy (mid)); s > -40.0)
    {
        r.sideDb = std::clamp (0.5 * (-9.0 - s), 0.0, 3.0);
        const auto g = std::pow (10.0, r.sideDb / 20.0);
        const auto k = 1.0 - std::exp (-2.0 * 3.141592653589793 * 110.0 / rate);
        double low = 0.0;
        for (std::size_t i = 0; i < n; ++i)
        {
            low += k * (side[i] - low);
            const auto wide = (float) ((side[i] - low) * g);
            left[i] = mid[i] + wide;
            right[i] = mid[i] - wide;
        }
    }

    const auto done = mastering::process (left, right, rate, { target, -1.0 });
    r.lufsBefore = done.inputLufs;
    r.lufsAfter = done.outputLufs;
    r.truePeak = done.outputTruePeakDb;
    return r;
}
} // namespace lynx::songfinish
