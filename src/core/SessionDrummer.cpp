#include "core/SessionDrummer.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <complex>
#include <cstdio>
#include <map>
#include <mutex>

#include "core/HostSlide.h"
#include "core/Instruments.h"
#include "core/LynxBanks.h"
#include "core/ModelParams.h"

namespace lynx
{
namespace drummer
{
namespace
{
constexpr double pi = 3.14159265358979323846;
using Wave = std::vector<double>;

// ---- the workshop: small building blocks every sound is made from ---------------------------------------------------------
struct Shop
{
    double sr;
    std::uint64_t seed;

    std::uint64_t next() noexcept
    {
        seed += 0x9E3779B97F4A7C15ull;
        auto z = seed;
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
        return z ^ (z >> 31);
    }
    double uniform() noexcept { return (double) (next() >> 11) / 9007199254740992.0; }
    double between (double a, double b) noexcept { return a + (b - a) * uniform(); }
    double normal() noexcept { return std::sqrt (-2.0 * std::log (1.0 - uniform())) * std::cos (2.0 * pi * uniform()); }

    std::size_t len (double sec) const { return (std::size_t) std::max (1.0, sec * sr); }
    template <typename F> Wave make (double sec, F&& f) const // f (time in seconds)
    {
        Wave x (len (sec));
        for (std::size_t i = 0; i < x.size(); ++i) x[i] = f ((double) i / sr);
        return x;
    }
    // f (time, phase in cycles) with the phase running at hz (time)
    template <typename H, typename F> Wave tone (double sec, H&& hz, F&& f) const
    {
        Wave x (len (sec));
        double phase = 0.0;
        for (std::size_t i = 0; i < x.size(); ++i)
        {
            const auto t = (double) i / sr;
            phase += hz (t) / sr;
            x[i] = f (t, phase);
        }
        return x;
    }
    Wave noise (double sec) { Wave x (len (sec)); for (auto& v : x) v = normal(); return x; }

    static Wave norm (Wave x, double peak = 0.95)
    {
        double m = 0.0;
        for (auto v : x) m = std::max (m, std::abs (v));
        if (m > 0.0) for (auto& v : x) v *= peak / m;
        return x;
    }
    Wave fade (Wave x, double ms = 6.0) const
    {
        const auto n = std::min (x.size(), len (ms * 0.001));
        for (std::size_t i = 0; i < n; ++i) x[x.size() - 1 - i] *= (double) i / (double) n;
        return x;
    }
    Wave lp (Wave x, double fc) const
    {
        const auto a = std::exp (-2.0 * pi * std::min (fc, 0.49 * sr) / sr);
        double s = 0.0;
        for (auto& v : x) v = s = (1.0 - a) * v + a * s;
        return x;
    }
    Wave hp (Wave x, double fc) const { const auto low = lp (x, fc); for (std::size_t i = 0; i < x.size(); ++i) x[i] -= low[i]; return x; }
    Wave bp (Wave x, double lo, double hi) const { return lp (hp (std::move (x), lo), hi); }
    static Wave drive (Wave x, double k) { const auto g = 1.0 / std::tanh (k); for (auto& v : x) v = std::tanh (v * k) * g; return x; }
    static Wave clip (Wave x, double k) { for (auto& v : x) v = std::clamp (v * k, -1.0, 1.0); return x; }
    static Wave add (Wave a, const Wave& b, double gain = 1.0, std::size_t at = 0)
    {
        if (a.size() < b.size() + at) a.resize (b.size() + at, 0.0);
        for (std::size_t i = 0; i < b.size(); ++i) a[i + at] += b[i] * gain;
        return a;
    }
    template <typename F> Wave shape (Wave x, F&& env) const { for (std::size_t i = 0; i < x.size(); ++i) x[i] *= env ((double) i / sr); return x; }
    Wave reverse (Wave x) const { std::reverse (x.begin(), x.end()); const auto n = std::min (x.size(), len (0.009)); for (std::size_t i = 0; i < n; ++i) x[i] *= (double) i / (double) n; return fade (norm (x)); }
    // an old sampler: held samples and few bits (`hold` in 22 kHz samples)
    Wave crush (Wave x, double hold, int bits) const
    {
        const auto step = hold * sr / 22050.0, q = std::exp2 (bits - 1);
        double next = 0.0, held = 0.0;
        for (std::size_t i = 0; i < x.size(); ++i)
        {
            if ((double) i >= next) { held = std::round (x[i] * q) / q; next += step; }
            x[i] = held;
        }
        return norm (std::move (x));
    }

    static void fft (std::vector<std::complex<double>>& a, bool inverse)
    {
        const auto n = a.size();
        for (std::size_t i = 1, j = 0; i < n; ++i)
        {
            auto bit = n >> 1;
            for (; j & bit; bit >>= 1) j ^= bit;
            j ^= bit;
            if (i < j) std::swap (a[i], a[j]);
        }
        for (std::size_t size = 2; size <= n; size <<= 1)
        {
            const auto w = std::polar (1.0, (inverse ? 2.0 : -2.0) * pi / (double) size);
            for (std::size_t i = 0; i < n; i += size)
            {
                std::complex<double> k { 1.0, 0.0 };
                for (std::size_t j = 0; j < size / 2; ++j, k *= w)
                {
                    const auto u = a[i + j], v = a[i + j + size / 2] * k;
                    a[i + j] = u + v;
                    a[i + j + size / 2] = u - v;
                }
            }
        }
        if (inverse) for (auto& v : a) v /= (double) n;
    }
    // the sound in a room (a burst of dying noise as the room's answer)
    Wave room (Wave x, double sec = 0.5, double amount = 0.35, double lo = 400.0, double hi = 6000.0)
    {
        auto ir = shape (bp (noise (sec), lo, hi), [sec] (double t) { return std::exp (-t * 6.0 / sec); });
        std::size_t n = 1;
        while (n < x.size() + ir.size()) n <<= 1;
        std::vector<std::complex<double>> a (n), b (n);
        for (std::size_t i = 0; i < x.size(); ++i) a[i] = x[i];
        for (std::size_t i = 0; i < ir.size(); ++i) b[i] = ir[i];
        fft (a, false); fft (b, false);
        for (std::size_t i = 0; i < n; ++i) a[i] *= b[i];
        fft (a, true);
        Wave wet (x.size() + ir.size());
        for (std::size_t i = 0; i < wet.size(); ++i) wet[i] = a[i].real();
        return fade (norm (add (std::move (x), norm (std::move (wet), 1.0), amount)), 20.0);
    }

    // ---- the drums --------------------------------------------------------------------------------------------------------
    Wave kick (double f0 = 50, double f1 = 170, double sweep = 30, double decay = 7, double click = 0.25, double sec = 0.5, double dr = 1.6)
    {
        auto x = tone (sec, [=] (double t) { return f0 + (f1 - f0) * std::exp (-t * sweep); }, [=] (double t, double ph) { return std::sin (2 * pi * ph) * std::exp (-t * decay); });
        x = add (std::move (x), shape (hp (noise (sec), 2000), [] (double t) { return std::exp (-t * 400); }), click);
        return fade (norm (drive (std::move (x), dr)));
    }
    Wave eight08 (double sec = 1.8, double decay = 1.7, double punch = 0.7, double dr = 2.0) const // (tuned to C)
    {
        auto x = tone (sec, [=] (double t) { return 65.40639132514966 * (1 + punch * std::exp (-t * 45)); },
                       [=] (double t, double ph) { return std::sin (2 * pi * ph) * std::exp (-t * decay) * std::min (1.0, t / 0.002); });
        return fade (norm (drive (std::move (x), dr)), 30);
    }
    Wave snare (double tn = 190, double sec = 0.35, double nd = 18, double td = 28, double lo = 1200, double hi = 9000, double mixing = 0.65, double crack = 0.0)
    {
        auto body = make (sec, [=] (double t) { return (std::sin (2 * pi * tn * t * (1 + 0.3 * std::exp (-t * 60))) + 0.5 * std::sin (2 * pi * tn * 1.78 * t)) * std::exp (-t * td); });
        auto rattle = norm (shape (bp (noise (sec), lo, hi), [=] (double t) { return std::exp (-t * nd); }), 1.0);
        for (auto& v : body) v *= 1.0 - mixing;
        auto x = add (std::move (body), rattle, mixing);
        if (crack > 0) x = add (std::move (x), norm (shape (hp (noise (sec), 4000), [] (double t) { return std::exp (-t * 220); }), 1.0), crack);
        return fade (norm (drive (std::move (x), 1.5)));
    }
    Wave clap (double sec = 0.4, std::vector<double> bursts = { 0, 0.009, 0.019, 0.03 }, double decay = 16, double lo = 900, double hi = 6000)
    {
        const auto last = bursts.back();
        return fade (norm (drive (shape (bp (noise (sec), lo, hi), [=] (double t) {
            double e = 0.0;
            for (auto b : bursts) if (t >= b) e += std::exp (-(t - b) * (b == last ? decay : 180.0)) * (b == last ? 1.0 : 0.8);
            return e;
        }), 1.4)));
    }
    Wave hat (double sec = 0.07, double decay = 60, double lo = 7000, double metal = 0.6)
    {
        static const double ratios[] { 2.0, 3.0, 4.16, 5.43, 6.79, 8.21 };
        const auto base = 540.0 * (1.0 + 0.01 * normal());
        auto x = make (sec, [=] (double t) { double s = 0; for (auto r : ratios) s += std::sin (2 * pi * base * r * t + r) > 0 ? 1.0 : -1.0; return s / 6.0; });
        for (auto& v : x) v *= metal;
        x = add (std::move (x), noise (sec), (1.0 - metal) * 0.6);
        return fade (norm (shape (hp (hp (std::move (x), lo), lo * 0.6), [=] (double t) { return std::exp (-t * decay); })), 3);
    }
    Wave openhat (double sec = 0.5, double decay = 6, double lo = 6500) { return hat (sec, decay, lo, 0.7); }
    Wave crash (double sec = 1.6, double decay = 2.2)
    {
        auto x = noise (sec);
        for (int k = 0; k < 24; ++k)
        {
            const auto f = between (1800, 11000), ph = between (0, 6.28), d = between (1.5, 6.0);
            x = add (std::move (x), make (sec, [=] (double t) { return std::sin (2 * pi * f * t + ph) * std::exp (-t * d); }), 0.45);
        }
        return fade (norm (shape (hp (std::move (x), 3500), [=] (double t) { return std::exp (-t * decay) * (1 + 1.5 * std::exp (-t * 60)); })), 40);
    }
    Wave rim() { return fade (norm (add (make (0.12, [] (double t) { return (std::sin (2 * pi * 1700 * t) + 0.6 * std::sin (2 * pi * 480 * t)) * std::exp (-t * 70); }), shape (hp (noise (0.12), 3000), [] (double t) { return std::exp (-t * 260); }), 0.35))); }
    Wave conga (double f = 320, double sec = 0.35)
    {
        return fade (norm (add (tone (sec, [=] (double t) { return f * (1 + 0.25 * std::exp (-t * 60)); }, [] (double t, double ph) { return (std::sin (2 * pi * ph) + 0.3 * std::sin (2 * pi * ph * 1.62)) * std::exp (-t * 13); }),
                                shape (hp (noise (sec), 1500), [] (double t) { return std::exp (-t * 160); }), 0.18)));
    }
    Wave cowbell (double sec = 0.45) { return fade (norm (shape (bp (make (sec, [] (double t) { return (std::sin (2 * pi * 562 * t) > 0 ? 0.55 : -0.55) + (std::sin (2 * pi * 845 * t) > 0 ? 0.45 : -0.45); }), 500, 6000), [] (double t) { return 0.4 * std::exp (-t * 9) + 0.6 * std::exp (-t * 40); }))); }
    Wave shaker (double sec = 0.16) { return fade (norm (shape (hp (noise (sec), 5500), [=] (double t) { return std::pow (std::sin (pi * std::min (1.0, t / sec)), 1.6); }))); }
    Wave snap (double sec = 0.15) { return fade (norm (add (shape (bp (noise (sec), 1500, 5500), [] (double t) { return std::exp (-t * 55) + 0.6 * (t > 0.008 ? std::exp (-(t - 0.008) * 90) : 0.0); }), make (sec, [] (double t) { return std::sin (2 * pi * 2100 * t) * std::exp (-t * 90); }), 0.4))); }
    Wave riser (double sec = 1.6)
    {
        auto n = noise (sec);
        double s = 0.0;
        for (std::size_t i = 0; i < n.size(); ++i) { const auto t = (double) i / sr / sec; const auto a = 1.0 - std::exp (-2 * pi * 300 * std::pow (40.0, t) / sr); s += (n[i] - s) * a; n[i] = s * t * t / std::sqrt (a); }
        return fade (norm (std::move (n)), 12);
    }
    Wave impact (double sec = 1.4) { return fade (norm (drive (add (tone (sec, [] (double t) { return 38 + 90 * std::exp (-t * 14); }, [] (double t, double ph) { return std::sin (2 * pi * ph) * std::exp (-t * 2.8); }), norm (shape (lp (noise (sec), 1800), [] (double t) { return std::exp (-t * 5); }), 1.0), 0.5), 1.8)), 30); }
    Wave laser (double sec = 0.35) { return fade (norm (tone (sec, [] (double t) { return 180 + 3200 * std::exp (-t * 14); }, [] (double t, double ph) { return std::sin (2 * pi * ph) * std::exp (-t * 7); }))); }
    Wave tom (double f = 140, double sec = 0.5, double decay = 7) { return fade (norm (add (tone (sec, [=] (double t) { return f * (1 + 0.5 * std::exp (-t * 25)); }, [=] (double t, double ph) { return std::sin (2 * pi * ph) * std::exp (-t * decay); }), shape (noise (sec), [] (double t) { return std::exp (-t * 120); }), 0.06))); }
    Wave woodblock (double f = 900, double sec = 0.18) const { return fade (norm (make (sec, [=] (double t) { return (std::sin (2 * pi * f * t) + 0.5 * std::sin (2 * pi * f * 1.51 * t)) * std::exp (-t * 38); }))); }
    Wave vox (int vowel, double f0 = 180, double sec = 0.32, double glide = -0.25)
    {
        static const double peaks[3][3][3] { { { 700, 160, 1.0 }, { 1700, 200, 0.6 }, { 2600, 250, 0.3 } }, { { 750, 140, 1.0 }, { 1200, 160, 0.5 }, { 2600, 220, 0.25 } }, { { 450, 110, 1.0 }, { 800, 130, 0.45 }, { 2500, 200, 0.15 } } };
        const auto* pk = peaks[vowel];
        auto x = tone (sec, [=] (double t) { return f0 * (1 + glide * t / sec); }, [=, this] (double t, double ph) {
            double s = 0;
            const auto f = f0 * (1 + glide * t / sec);
            for (int h = 1; h < 48 && f * h < 0.45 * sr; ++h)
            {
                double a = 0.01;
                for (int k = 0; k < 3; ++k) { const auto d = (f * h - pk[k][0]) / pk[k][1]; a += pk[k][2] / (1 + d * d); }
                s += a * std::sin (2 * pi * ph * h) / std::sqrt ((double) h);
            }
            return s * std::min (1.0, t / 0.015) * std::pow (std::max (0.0, 1 - t / sec), 0.6);
        });
        return fade (norm (hp (std::move (x), 70)), 12);
    }
    Wave rain (double sec = 2.0)
    {
        auto x = lp (noise (sec), 3000);
        for (auto& v : x) v *= 0.05;
        for (int k = 0; k < (int) (sec * 45); ++k) { const auto at = (std::size_t) (uniform() * (double) x.size()); const auto g = between (0.1, 0.9) * (uniform() < 0.5 ? -1 : 1), d = between (900, 3500); for (std::size_t i = at; i < x.size() && i < at + len (0.006); ++i) x[i] += g * std::exp (-(double) (i - at) / sr * d); }
        return fade (norm (std::move (x)), 60);
    }
    Wave logdrum (double sec = 0.9) const { return fade (norm (drive (tone (sec, [] (double t) { return 65.40639132514966 * (1 + 1.2 * std::exp (-t * 35)); }, [] (double t, double ph) { return (std::sin (2 * pi * ph) + 0.35 * std::sin (4 * pi * ph) * std::exp (-t * 6) + 0.12 * std::sin (6 * pi * ph) * std::exp (-t * 10)) * std::exp (-t * 3.4) * std::min (1.0, t / 0.0015); }), 1.6)), 20); }
    Wave phonkBell (double dr = 5.0, double sec = 0.5) const { return fade (norm (drive (shape (bp (make (sec, [] (double t) { return (std::sin (2 * pi * 523.25 * t) > 0 ? 0.6 : -0.6) + (std::sin (2 * pi * 774.41 * t) > 0 ? 0.4 : -0.4); }), 500, 5000), [] (double t) { return std::exp (-t * 7); }), dr))); }
    Wave dist808 (double sec = 1.8, double decay = 1.3, double dr = 8, double tn = 2500) const { return norm (lp (eight08 (sec, decay, 0.7, dr), tn)); }
    struct Partial { double hz, amp, decay; };
    Wave skin (std::vector<Partial> parts, double sec, double bend = 0.0, double slap = 0.2, double lo = 1500, double dr = 1.2)
    {
        auto x = tone (sec, [=] (double t) { return 1.0 + bend * std::exp (-t * 18); }, [&] (double t, double ph) { double s = 0; for (const auto& q : parts) s += q.amp * std::sin (2 * pi * q.hz * ph) * std::exp (-t * q.decay); return s; });
        return fade (norm (drive (add (std::move (x), shape (hp (noise (sec), lo), [] (double t) { return std::exp (-t * 130); }), slap), dr)));
    }
    Wave tablaNa (double f = 300) { return skin ({ { f, .5, 9 }, { f * 2, 1, 7 }, { f * 3, .6, 10 }, { f * 4, .3, 14 }, { f * 5, .2, 18 } }, .55, 0, .35, 2500); }
    Wave tablaTin (double f = 300) { return skin ({ { f, 1, 4.5 }, { f * 2, .35, 7 }, { f * 3, .12, 12 } }, .8, 0, .12); }
    Wave bayan (double f = 82, double sec = .9, double bend = .35) const
    {
        return fade (norm (drive (tone (sec, [=] (double t) { const auto d = (t - .16) / .13; return f * (1 + bend * std::exp (-d * d)) * (1 + .5 * std::exp (-t * 60)); }, [] (double t, double ph) { return (std::sin (2 * pi * ph) + .25 * std::sin (4 * pi * ph)) * std::exp (-t * 4); }), 1.5)), 20);
    }
    Wave dholLow (double f = 78) { return skin ({ { f, 1, 7 }, { f * 1.6, .5, 10 }, { f * 2.3, .25, 14 } }, .6, .5, .15, 800, 2.2); }
    Wave dholHigh (double f = 330) { return skin ({ { f, 1, 22 }, { f * 1.9, .7, 28 }, { f * 3.1, .5, 35 } }, .22, .1, .9, 2500, 2.0); }
    Wave dafRing (double sec = .5, double decay = 9)
    {
        Wave x (len (sec), 0.0);
        for (int k = 0; k < 26; ++k)
        {
            const auto at = (std::size_t) (std::abs (normal()) * .03 * sr);
            const auto f = between (3500, 9500), d = between (12, 30), a = between (.4, 1);
            for (std::size_t i = at; i < x.size(); ++i) { const auto t = (double) (i - at) / sr; x[i] += a * std::sin (2 * pi * f * t) * std::exp (-t * d); }
        }
        return fade (norm (shape (std::move (x), [=] (double t) { return std::exp (-t * decay); })));
    }
    Wave dafDum (double f = 92) { return room (skin ({ { f, 1, 6 }, { f * 1.59, .45, 9 }, { f * 2.14, .25, 12 } }, .6, .25, .1, 600, 1.4), .3, .12); }
    Wave dafTak() { return norm (add (skin ({ { 310, .7, 26 }, { 540, .5, 34 }, { 890, .3, 40 } }, .2, 0, .8, 1500), dafRing (.4), .45)); }
    Wave tombakTom (double f = 105) { return skin ({ { f, 1, 8 }, { f * 1.7, .4, 12 }, { f * 2.9, .15, 18 } }, .5, .45, .15, 900, 1.5); }
    Wave tombakTak() { return skin ({ { 520, 1, 30 }, { 980, .7, 38 }, { 1650, .4, 50 } }, .16, 0, .7, 2500); }
    template <typename F> Wave roll (F&& hit, int hits = 6, double gap = .045)
    {
        Wave out;
        for (int k = 0; k < hits; ++k) out = add (std::move (out), hit(), .45 + .55 * k / (hits - 1), (std::size_t) (k * gap * sr));
        return fade (norm (std::move (out)));
    }
    Wave breakSnare() { return norm (drive (room (snare (215, .28, 17, 22, 900, 9500, .62, .35), .18, .4), 2.2)); }
    Wave raveStab (double f = 130.81, double sec = .7) const
    {
        return fade (norm (shape (lp (make (sec, [=] (double t) { double s = 0; for (auto n : { 0, 3, 7, 10 }) for (auto d : { 1.0, 1.007 }) s += std::sin (2 * pi * f * std::exp2 (n / 12.0) * d * t) > 0 ? 1 : -1; return s; }), 3200), [] (double t) { return std::exp (-t * 5); })));
    }
    Wave siren (double sec = 1.4) const { return fade (norm (drive (tone (sec, [] (double t) { return 700 + 380 * std::sin (2 * pi * 2.1 * t); }, [=] (double t, double ph) { return std::sin (2 * pi * ph) * std::min (1.0, (sec - t) * 4); }), 3)), 30); }
    Wave sweep (double sec, double f0, double f1, bool up = true, double dr = 1.0) const
    {
        return fade (norm (drive (tone (sec, [=] (double t) { return f0 * std::pow (f1 / f0, t / sec); }, [=] (double t, double ph) { return std::sin (2 * pi * ph) * (up ? std::pow (t / sec, 1.2) : std::exp (-t * 2.2)); }), dr)), 10);
    }
    Wave noiseFall (double sec = 1.6) { return fade (norm (shape (bp (noise (sec), 800, 7000), [] (double t) { return std::exp (-t * 2.4); })), 20); }
    Wave tapeStop (double sec = 1.0) const { return fade (norm (lp (tone (sec, [=] (double t) { return 220 * std::pow (std::max (0.0, 1 - t / sec), 1.4) + 8; }, [] (double, double ph) { return (std::sin (2 * pi * ph) > 0 ? 1.0 : -1.0) + (std::sin (3 * pi * ph) > 0 ? .5 : -.5); }), 1800))); }
    Wave airHorn (double sec = 1.1) const
    {
        return fade (norm (drive (shape (bp (make (sec, [] (double t) { double s = 0; for (auto f : { 466.0, 554.0, 698.0, 470.0 }) s += std::fmod (f * (1 + .02 * std::exp (-t * 14)) * t, 1.0) - .5; return s; }), 350, 4500), [=] (double t) { return std::min (1.0, t / .02) * std::min (1.0, (sec - t) * 7); }), 3)));
    }
    Wave glitch (double sec = .35)
    {
        Wave out;
        while (out.size() < len (sec))
        {
            const auto n = between (.008, .04), f = between (200, 4000), level = std::floor (uniform() * 3) * .5;
            const auto tonal = uniform() < .7;
            const auto bit = tonal ? make (n, [=] (double t) { return (std::sin (2 * pi * f * t) > 0 ? 1.0 : -1.0) * level; }) : noise (n);
            for (auto v : bit) out.push_back (tonal ? v : v * .4);
        }
        out.resize (len (sec));
        return fade (crush (std::move (out), 3, 5));
    }
    Wave heart (double sec = .9) { const auto a = kick (42, 70, 20, 12, 0, .3, 1.3); auto x = add (Wave (len (sec), 0.0), a); return norm (add (std::move (x), a, .7, (std::size_t) (.27 * sr))); }
    Wave guira (double sec = .12) { return norm (shape (bp (noise (sec), 4500, 10000), [] (double t) { return std::exp (-t * 26) * (.6 + .4 * (std::sin (2 * pi * 95 * t) > 0 ? 1 : -1)); })); }
    Wave bells (std::vector<Partial> parts, double sec) const { return fade (norm (make (sec, [&] (double t) { double s = 0; for (const auto& q : parts) s += q.amp * std::sin (2 * pi * q.hz * t) * std::exp (-t * q.decay); return s; })), 20); }
    Wave reese (double sec = 1.2) const { return norm (drive (shape (lp (make (sec, [] (double t) { double s = 0; for (auto f : { 65.41, 66.0, 64.9 }) s += std::fmod (f * t, 1.0) - .5; return s; }), 700), [] (double t) { return std::exp (-t * 1.4); }), 2.5)); }
    Wave coin() const { return fade (norm (make (.42, [] (double t) { return t < .07 ? (std::sin (2 * pi * 988 * t) > 0 ? 1.0 : -1.0) : (std::sin (2 * pi * 1319 * t) > 0 ? 1.0 : -1.0) * std::exp (-(t - .07) * 9); }))); }
    Wave tumbi() { Wave x (len (1.0), 0.0); for (int h = 1; h < 32 && 523.25 * h < .45 * sr; ++h) { const auto a = std::abs (std::sin (pi * h * .13)) / std::pow (h, .8) * std::exp (-h / 24.0), f = 523.25 * h * std::sqrt (1 + .0008 * h * h), d = 6 * (1 + .12 * (h - 1)); for (std::size_t i = 0; i < x.size(); ++i) { const auto t = (double) i / sr; x[i] += a * std::sin (2 * pi * f * t + h) * std::exp (-t * d); } } return fade (norm (add (norm (std::move (x)), shape (hp (noise (.05), 1800), [] (double t) { return std::exp (-t * 220); }), .15))); }
};

constexpr int hey = 0, ah = 1, oh = 2;

// ---- the kits ---------------------------------------------------------------------------------------------------------------
// a pad's part in the groove (what the player treats alike; its level in the kit)
enum class Role { kick, bass, snare, clap, hat, open, perc, crash, tom, ghost, voice, fx };
struct Pad
{
    const char* name;
    Role role;
    int key;
    bool wide; // its noise differs left and right
    Wave (*make) (Shop&);
};
struct Groove { int pad; const char* steps; }; // two bars of 16ths
struct Kit
{
    const char* name;
    const char* category;
    double bpm, swing;
    std::array<Pad, padCount> pads;
    std::vector<Groove> groove;
};

#define S [] (Shop& s) -> Wave
const std::array<Kit, kitCount>& kits()
{
    using R = Role;
    // clang-format off
    static const std::array<Kit, kitCount> list { {
        { "Phonk", "Hip-hop", 145, 0.0, { {
            { "Drift Kick", R::kick, 36, false, S { return s.kick (52, 230, 40, 7, .5, .4, 4.5); } }, { "Dirty 808", R::bass, 35, false, S { return s.dist808(); } },
            { "Snare", R::snare, 38, false, S { return s.norm (s.drive (s.snare (195, .3, 16, 24, 1000, 8000, .7, .4), 3)); } }, { "Memphis Clap", R::clap, 39, true, S { return s.crush (s.clap (.4, { 0, .01, .021 }, 13, 800, 5000), 2, 7); } },
            { "Hat", R::hat, 42, false, S { return s.hat (.05, 85, 7000); } }, { "Open Hat", R::open, 46, true, S { return s.openhat (.4, 8, 6500); } },
            { "Phonk Bell", R::perc, 47, false, S { return s.phonkBell(); } }, { "Crash", R::crash, 49, true, S { return s.crash (1.5, 2.4); } },
            { "Blown Kick", R::kick, 41, false, S { return s.norm (s.drive (s.kick (46, 170, 25, 5, .3, .55, 3), 5)); } }, { "Long 808", R::fx, 43, false, S { return s.dist808 (2.4, .9, 12, 1800); } },
            { "Soft Bell", R::ghost, 45, false, S { return s.phonkBell (1.6, .35); } }, { "Tape Hey", R::voice, 48, false, S { return s.crush (s.vox (hey, 120, .35, -.3), 3, 7); } },
            { "Tight Hat", R::ghost, 44, false, S { return s.hat (.03, 130, 8000); } }, { "Tape Stop", R::fx, 50, false, S { return s.tapeStop(); } },
            { "Laser", R::fx, 51, false, S { return s.laser(); } }, { "Impact", R::fx, 52, true, S { return s.impact (1.5); } } } },
          { { 0, "x-----x---x-----x-----x---x---x-" }, { 1, "x-----x---x-----x-----x---x-----" }, { 3, "----x-------x-------x-------x---" }, { 4, "x-x-x-x-x-x-xxx-x-x-x-x-x-x-xxxx" }, { 6, "x--x--x-x--x--x-x--x--x-xx--x---" } } },
        { "Plugg", "Hip-hop", 150, 0.0, { {
            { "Soft Kick", R::kick, 36, false, S { return s.kick (50, 150, 26, 9, .15, .35, 1.3); } }, { "Round 808", R::bass, 35, false, S { return s.eight08 (2.2, 1.1, .4, 1.3); } },
            { "Snare", R::snare, 38, false, S { return s.snare (240, .22, 26, 34, 2000, 9000, .6, .3); } }, { "Snap Clap", R::clap, 39, true, S { return s.norm (s.add (s.clap (.3, { 0, .008 }, 20, 1200, 7000), s.snap(), .6)); } },
            { "Hat", R::hat, 42, false, S { return s.hat (.045, 100, 8000, .5); } }, { "Airy Hat", R::open, 46, true, S { return s.openhat (.5, 6, 8000); } },
            { "Bubble", R::perc, 47, false, S { return s.sweep (.12, 300, 1200, false); } }, { "Soft Crash", R::crash, 49, true, S { return s.lp (s.crash (1.8, 2), 7000); } },
            { "Rim", R::ghost, 37, false, S { return s.rim(); } }, { "Punch 808", R::fx, 43, false, S { return s.eight08 (1.8, 1.4, 1.0, 2.2); } },
            { "Snap", R::perc, 40, true, S { return s.snap(); } }, { "Tick", R::ghost, 44, false, S { return s.hat (.02, 200, 9000); } },
            { "Ooh", R::voice, 48, false, S { return s.vox (oh, 260, .4, 0); } }, { "Block Bell", R::perc, 45, false, S { return s.woodblock (1300, .25); } },
            { "Riser", R::fx, 50, true, S { return s.riser (1.4); } }, { "Impact", R::fx, 52, true, S { return s.impact (1.2); } } } },
          { { 0, "x-----x-----x---x-----x---x-----" }, { 1, "x-----x-----x---x-----x---x-----" }, { 2, "--------x---------------x-------" }, { 4, "x-xxx-x-x-xxx-x-x-xxx-x-xxx-x-xx" }, { 6, "---x-------x-------x-------x----" } } },
        { "Rage", "Hip-hop", 156, 0.0, { {
            { "Kick", R::kick, 36, false, S { return s.kick (50, 250, 45, 8, .5, .38, 3.5); } }, { "Fuzz 808", R::bass, 35, false, S { return s.dist808 (2.0, 1.1, 14, 3500); } },
            { "Crack Snare", R::snare, 38, false, S { return s.snare (250, .22, 24, 38, 2500, 10000, .75, .7); } }, { "Clap", R::clap, 39, true, S { return s.clap (.4, { 0, .007, .015, .026 }, 14, 1200, 8000); } },
            { "Hat", R::hat, 42, false, S { return s.hat (.04, 110, 8500, .8); } }, { "Open Hat", R::open, 46, true, S { return s.openhat (.55, 5, 7500); } },
            { "Zap", R::perc, 47, false, S { return s.laser (.18); } }, { "Crash", R::crash, 49, true, S { return s.crash (2, 1.6); } },
            { "Stomp", R::tom, 41, true, S { return s.room (s.kick (45, 160, 22, 6, .4, .4, 3), .3, .3); } }, { "Growl 808", R::fx, 43, false, S { return s.crush (s.dist808 (1.8, 1.2, 9, 4000), 2, 6); } },
            { "Trash Snare", R::ghost, 40, false, S { return s.crush (s.snare (210, .28, 16, 30, 1200, 9000, .8, .5), 3, 6); } }, { "Siren", R::fx, 45, false, S { return s.siren(); } },
            { "Shout", R::voice, 48, false, S { return s.norm (s.drive (s.vox (hey, 230, .3, -.1), 3)); } }, { "Glitch", R::fx, 44, true, S { return s.glitch(); } },
            { "Riser", R::fx, 50, false, S { return s.sweep (1.6, 120, 2400, true, 4); } }, { "Big Impact", R::fx, 52, true, S { return s.room (s.impact (1.5), .7, .4, 100, 3000); } } } },
          { { 0, "x---x---x-x---x-x---x---x-x---x-" }, { 1, "x-------x-x-----x-------x-x-----" }, { 3, "----x-------x-------x-------x---" }, { 4, "xxxxx-x-x-x-xxxxx-x-x-x-xxx-xxxx" }, { 6, "--------------x---------------x-" } } },
        { "UK Garage", "Dance", 132, 0.45, { {
            { "Garage Kick", R::kick, 36, false, S { return s.kick (54, 190, 38, 11, .45, .3, 2); } }, { "Organ Sub", R::bass, 35, false, S { return s.eight08 (.7, 3.5, .1, 1.8); } },
            { "Tight Snare", R::snare, 38, false, S { return s.snare (260, .18, 28, 40, 1800, 9500, .6, .5); } }, { "Clap", R::clap, 39, true, S { return s.room (s.clap (.25, { 0, .009, .018 }, 22), .25, .3); } },
            { "Skippy Hat", R::hat, 42, false, S { return s.hat (.04, 95, 7800); } }, { "Open Hat", R::open, 46, true, S { return s.openhat (.28, 11, 7500); } },
            { "Block", R::perc, 47, false, S { return s.woodblock (1100, .12); } }, { "Ride", R::crash, 49, true, S { return s.crash (1.2, 3); } },
            { "Bouncy Kick", R::kick, 41, false, S { return s.kick (58, 210, 34, 14, .3, .24, 1.8); } }, { "Rim", R::ghost, 37, false, S { return s.rim(); } },
            { "Shaker", R::perc, 44, true, S { return s.shaker(); } }, { "Chord Stab", R::fx, 45, false, S { return s.raveStab(); } },
            { "Chop Ah", R::voice, 48, false, S { return s.vox (ah, 320, .18, .15); } }, { "Chop Eh", R::voice, 50, false, S { return s.vox (hey, 380, .16, -.1); } },
            { "Sweep", R::fx, 51, true, S { return s.noiseFall(); } }, { "Impact", R::fx, 52, true, S { return s.impact (1); } } } },
          { { 0, "x---------x-----x---------x--x--" }, { 2, "----x-------x-------x-------x---" }, { 4, "--x-x-xx--x-x-x---x-x-xx--x-xx-x" }, { 5, "--x-------x-------x-------x-----" }, { 6, "-------x------x--------x-----x--" }, { 1, "x--x------x--x--x--x------x-----" } } },
        { "Amapiano", "Afro", 112, 0.15, { {
            { "Kick", R::kick, 36, false, S { return s.kick (50, 130, 24, 9, .2, .38, 1.4); } }, { "Log Drum", R::bass, 35, false, S { return s.logdrum (1.0); } },
            { "Rim Snare", R::snare, 38, false, S { return s.snare (340, .15, 34, 50, 2500, 9000, .45, .5); } }, { "Clap", R::clap, 39, true, S { return s.clap (.3, { 0, .01 }, 20, 1000, 6000); } },
            { "Shaker", R::hat, 42, true, S { return s.shaker (.13); } }, { "Open Hat", R::open, 46, true, S { return s.openhat (.3, 10, 7000); } },
            { "Conga", R::perc, 47, false, S { return s.conga (330); } }, { "Ride", R::crash, 49, true, S { return s.crash (1.3, 2.8); } },
            { "Hard Log", R::tom, 41, false, S { return s.norm (s.drive (s.logdrum (.8), 3)); } }, { "Deep Log", R::fx, 43, false, S { return s.norm (s.lp (s.logdrum (1.4), 500)); } },
            { "Conga Lo", R::tom, 45, false, S { return s.conga (220); } }, { "Woodblock", R::ghost, 37, false, S { return s.woodblock (850); } },
            { "Whistle", R::fx, 44, false, S { return s.norm (s.shape (s.sweep (.45, 1900, 2300, false), [] (double t) { return 1 + .5 * std::sin (2 * pi * 28 * t); })); } }, { "Yebo", R::voice, 48, false, S { return s.vox (oh, 150, .35, .2); } },
            { "Tom", R::tom, 50, false, S { return s.tom (150, .4, 7); } }, { "Sweep", R::fx, 51, true, S { return s.noiseFall(); } } } },
          { { 0, "x---x---x---x---x---x---x---x---" }, { 1, "---x--x---x--x-x---x--x-x---x-x-" }, { 4, "xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx" }, { 2, "---x---x---x---x---x---x---x--xx" }, { 6, "------x-------xx------x------x--" } } },
        { "Reggaeton", "Latin", 94, 0.0, { {
            { "Dembow Kick", R::kick, 36, false, S { return s.kick (55, 190, 32, 9, .4, .35, 2.4); } }, { "808", R::bass, 35, false, S { return s.eight08 (1.5, 1.8, .5, 2); } },
            { "Dembow Snare", R::snare, 38, false, S { return s.snare (280, .2, 24, 34, 1800, 9000, .6, .5); } }, { "Clap", R::clap, 39, true, S { return s.clap(); } },
            { "Guira", R::hat, 42, true, S { return s.guira(); } }, { "Open Hat", R::open, 46, true, S { return s.openhat (.35, 8); } },
            { "Timbal", R::perc, 47, false, S { return s.skin ({ { 430, 1, 11 }, { 760, .6, 14 }, { 1230, .4, 18 } }, .35, 0, .3); } }, { "Crash", R::crash, 49, true, S { return s.crash(); } },
            { "Rim Snare", R::ghost, 37, false, S { return s.snare (400, .13, 36, 60, 3000, 10000, .4, .7); } }, { "Conga", R::tom, 45, false, S { return s.conga(); } },
            { "Bongo", R::tom, 41, false, S { return s.conga (520, .22); } }, { "Cowbell", R::perc, 44, false, S { return s.cowbell(); } },
            { "Eh", R::voice, 48, false, S { return s.vox (hey, 170, .22); } }, { "Air Horn", R::fx, 50, false, S { return s.airHorn(); } },
            { "Riser", R::fx, 51, true, S { return s.riser(); } }, { "Impact", R::fx, 52, true, S { return s.impact(); } } } },
          { { 0, "x---x---x---x---x---x---x---x---" }, { 2, "---x--x----x--x----x--x----x--x-" }, { 4, "x-x-x-x-x-x-x-x-x-x-x-x-x-x-x-x-" }, { 1, "x-----x-x-----x-x-----x-x---x---" }, { 6, "--------------x-----------x-x-xx" } } },
        { "Drum & Bass", "Dance", 174, 0.0, { {
            { "Break Kick", R::kick, 36, true, S { return s.room (s.kick (62, 180, 30, 13, .6, .22, 2.6), .12, .25); } }, { "Reese Hit", R::bass, 35, false, S { return s.fade (s.reese(), 20); } },
            { "Break Snare", R::snare, 38, true, S { return s.breakSnare(); } }, { "Clap", R::clap, 39, true, S { return s.clap (.25, { 0, .008 }, 24); } },
            { "Hat", R::hat, 42, false, S { return s.hat (.05, 70, 6000, .8); } }, { "Open Hat", R::open, 46, true, S { return s.openhat (.3, 9, 6000); } },
            { "Ghost Snare", R::ghost, 40, true, S { return s.lp (s.breakSnare(), 3500); } }, { "Crash", R::crash, 49, true, S { return s.crash (2, 1.8); } },
            { "Neuro Kick", R::kick, 41, false, S { return s.kick (50, 300, 60, 11, .5, .26, 4); } }, { "Neuro Snare", R::tom, 43, false, S { return s.norm (s.drive (s.snare (200, .3, 15, 17, 1500, 10000, .6, .6), 3)); } },
            { "Ride", R::perc, 47, true, S { return s.crash (.8, 5); } }, { "Shaker", R::perc, 44, true, S { return s.shaker(); } },
            { "Rave Stab", R::fx, 45, false, S { return s.raveStab(); } }, { "Siren", R::fx, 48, false, S { return s.siren(); } },
            { "Riser", R::fx, 50, true, S { return s.riser(); } }, { "Sub Drop", R::fx, 52, false, S { return s.sweep (1.8, 140, 32, false, 1.5); } } } },
          { { 0, "x---------x-----x---------x-----" }, { 2, "----x-------x-------x-------x---" }, { 6, "-------x-x-----x-------x-x-----x" }, { 4, "x-x-x-x-x-x-x-x-x-x-x-x-x-x-x-x-" } } },
        { "Hyperpop", "Pop", 160, 0.0, { {
            { "Clip Kick", R::kick, 36, false, S { return s.clip (s.kick (55, 320, 55, 8, .5, .32, 3), 3); } }, { "Bright 808", R::bass, 35, false, S { return s.dist808 (1.6, 1.3, 20, 6000); } },
            { "Pop Snare", R::snare, 38, false, S { return s.clip (s.snare (300, .22, 22, 30, 2500, 10000, .7, .8), 2.5); } }, { "Wide Clap", R::clap, 39, true, S { return s.room (s.clap (.3), .3, .5); } },
            { "Digital Hat", R::hat, 42, false, S { return s.crush (s.hat (.05, 80, 7000), 2, 4); } }, { "Bit Hat", R::open, 46, false, S { return s.crush (s.openhat (.35, 7), 2, 4); } },
            { "Bubble", R::perc, 47, false, S { return s.sweep (.1, 500, 3200, false); } }, { "Glass", R::crash, 49, true, S { return s.norm (s.add (s.bells ({ { 2100, 1, 4 }, { 3170, 1, 6 }, { 4410, 1, 7 }, { 6230, 1, 9 }, { 7890, 1, 12 } }, 1.2), s.shape (s.hp (s.noise (1.2), 5000), [] (double t) { return std::exp (-t * 25); }), .15)); } },
            { "Coin", R::fx, 45, false, S { return s.coin(); } }, { "Glitch", R::fx, 43, true, S { return s.glitch(); } },
            { "Glitch 2", R::ghost, 44, true, S { return s.glitch (.2); } }, { "Chip Ah", R::voice, 48, false, S { return s.crush (s.vox (ah, 420, .25, .2), 2, 5); } },
            { "Laser", R::fx, 41, false, S { return s.laser(); } }, { "Zap", R::tom, 50, false, S { return s.sweep (.2, 5000, 90, false, 3); } },
            { "Riser", R::fx, 51, false, S { return s.sweep (1.5, 200, 6000, true, 3); } }, { "Impact", R::fx, 52, true, S { return s.impact(); } } } },
          { { 0, "x---x---x---x-x-x---x---x---x-xx" }, { 2, "----x-------x-------x-------x---" }, { 4, "x-xxx-xxx-xxx-xxx-xxx-xxx-xxxxxx" }, { 6, "--x---x-x-----x---x---x-x---x-x-" }, { 1, "x---x---x---x-x-x---x---x---x-x-" } } },
        { "Dhol & Tabla", "World", 98, 0.2, { {
            { "Dhol Low", R::kick, 36, false, S { return s.dholLow(); } }, { "Bayan Ge", R::bass, 35, false, S { return s.bayan (65.41); } },
            { "Dhol High", R::snare, 38, false, S { return s.dholHigh(); } }, { "Clap", R::clap, 39, true, S { return s.clap(); } },
            { "Tabla Te", R::hat, 42, false, S { return s.skin ({ { 420, .5, 45 }, { 760, .3, 60 } }, .14, 0, .8, 1200); } }, { "Ghungroo", R::open, 46, true, S { return s.dafRing (.5, 7); } },
            { "Tabla Na", R::perc, 47, false, S { return s.tablaNa(); } }, { "Manjira", R::crash, 49, false, S { return s.bells ({ { 2790, 1, 3.5 }, { 2822, 1, 3.5 }, { 5340, 1, 3.5 }, { 7410, 1, 3.5 } }, 1.4); } },
            { "Tabla Tin", R::ghost, 45, false, S { return s.tablaTin(); } }, { "Bayan Bend", R::fx, 43, false, S { return s.bayan (75, 1.1, .7); } },
            { "Bayan Ka", R::ghost, 40, false, S { return s.skin ({ { 190, 1, 40 }, { 330, .5, 50 } }, .15, 0, .5, 900); } }, { "Dhol Roll", R::fx, 50, false, S { return s.roll ([&s] { return s.dholHigh(); }); } },
            { "Dholak", R::tom, 41, false, S { return s.skin ({ { 210, 1, 12 }, { 365, .5, 16 } }, .35, .35, .3); } }, { "Hoi", R::voice, 48, false, S { return s.vox (oh, 190, .3, .3); } },
            { "Tumbi Hit", R::fx, 44, false, S { return s.tumbi(); } }, { "Big Dhol", R::fx, 52, true, S { return s.room (s.dholLow (62), .6, .4, 100, 3000); } } } },
          { { 0, "x-----x-x-x-----x-----x-x-x-----" }, { 2, "x-xx--x-x-xx--x-x-xx--x-x-xx-xxx" }, { 6, "--x---x-----x-x---x---x-----x-x-" }, { 1, "x-------x-------x-------x---x---" }, { 4, "---x-x-----x-x-----x-x-----x-x--" } } },
        { "Daf & Tombak", "World", 120, 0.1, { {
            { "Daf Dum", R::kick, 36, true, S { return s.dafDum(); } }, { "Low Dum", R::bass, 35, false, S { return s.norm (s.drive (s.skin ({ { 65.41, 1, 3.2 }, { 104, .25, 7 } }, 1.3, .3, .05, 500), 1.6)); } },
            { "Tombak Tak", R::snare, 38, false, S { return s.tombakTak(); } }, { "Clap", R::clap, 39, true, S { return s.room (s.clap (.3), .3, .3); } },
            { "Finger Snap", R::hat, 42, false, S { return s.skin ({ { 1250, 1, 60 }, { 2300, .5, 70 } }, .09, 0, .6, 3000); } }, { "Daf Rings", R::open, 46, true, S { return s.dafRing(); } },
            { "Daf Tak", R::perc, 47, true, S { return s.dafTak(); } }, { "Ring Shake", R::crash, 49, true, S { return s.roll ([&s] { return s.dafRing (.3, 14); }, 7, .06); } },
            { "Tombak Tom", R::tom, 45, false, S { return s.tombakTom(); } }, { "Tombak Deep", R::tom, 41, false, S { return s.tombakTom (82); } },
            { "Riz Roll", R::fx, 50, false, S { return s.roll ([&s] { return s.tombakTak(); }, 9, .033); } }, { "Daf Slap", R::ghost, 40, true, S { return s.skin ({ { 260, .8, 20 }, { 470, .6, 26 }, { 800, .5, 34 } }, .25, 0, 1, 1000, 2); } },
            { "Dayereh", R::tom, 43, true, S { return s.norm (s.add (s.skin ({ { 180, 1, 13 }, { 300, .5, 18 } }, .4, .2, .3), s.dafRing (.4, 12), .3)); } }, { "Zang", R::ghost, 44, false, S { return s.bells ({ { 3120, 1, 6 }, { 4790, 1, 6 }, { 6630, 1, 6 } }, .9); } },
            { "Hey", R::voice, 48, false, S { return s.vox (hey, 180, .3); } }, { "Big Daf", R::fx, 52, true, S { return s.room (s.dafDum (70), .7, .4, 100, 3000); } } } },
          { { 0, "x-----x-----x---x-----x-----x---" }, { 6, "---x-----x--------xx-----x----x-" }, { 5, "------x-----------x-----x-------" }, { 2, "--x-x---x-x---x---x-x---x-x-x-xx" }, { 4, "-x---x-x---x-x-x-x---x-x---x-x-x" }, { 1, "x-----------x---x-----------x---" } } },
        { "Toronto Dark", "Hip-hop", 132, 0.0, { {
            { "Muted Kick", R::kick, 36, false, S { return s.norm (s.lp (s.kick (47, 140, 24, 7, .2, .5, 1.8), 2500)); } }, { "Night 808", R::bass, 35, false, S { return s.norm (s.lp (s.eight08 (2.6, .8, .35, 1.8), 900)); } },
            { "Late Snare", R::snare, 38, true, S { return s.room (s.snare (180, .28, 16, 24, 900, 7000, .6, .2), .5, .35); } }, { "Cold Snap", R::clap, 39, true, S { return s.room (s.snap (.15), .5, .35); } },
            { "Muffled Hat", R::hat, 42, false, S { return s.norm (s.lp (s.hat (.06, 70, 6000), 7000)); } }, { "Open Hat", R::open, 46, true, S { return s.norm (s.lp (s.openhat (.5, 6), 7000)); } },
            { "Far Rim", R::perc, 47, true, S { return s.room (s.rim(), .6, .5); } }, { "Dark Crash", R::crash, 49, true, S { return s.norm (s.lp (s.crash (2, 1.6), 4500)); } },
            { "Heartbeat", R::fx, 41, false, S { return s.heart(); } }, { "Glide 808", R::fx, 43, false, S { return s.eight08 (2.4, .9, .3, 2.6); } },
            { "Underwater Snare", R::ghost, 40, false, S { return s.norm (s.lp (s.snare (170, .35, 12, 18, 600, 5000, .7), 1500)); } }, { "Shaker", R::ghost, 44, true, S { return s.norm (s.lp (s.shaker(), 6000)); } },
            { "Far Ooh", R::voice, 48, true, S { return s.room (s.vox (oh, 210, .5, -.05), .8, .7, 200, 2500); } }, { "Rain", R::fx, 45, true, S { return s.rain(); } },
            { "Reverse Snare", R::fx, 50, true, S { return s.reverse (s.room (s.snare(), .5, .6)); } }, { "Deep Impact", R::fx, 52, true, S { return s.norm (s.lp (s.impact (1.8), 1500)); } } } },
          { { 0, "x---------x-----x-----x---------" }, { 1, "x---------x-----x-----x---------" }, { 3, "--------x---------------x-------" }, { 4, "x-x-x-x-x-xxx-x-x-x-x-x-x-x-xxx-" }, { 6, "------x-------------x---------x-" } } },
        { "FX & Transitions", "FX", 128, 0.0, { {
            { "Impact", R::kick, 36, true, S { return s.room (s.impact (1.5), .8, .5, 80, 4000); } }, { "Sub Drop", R::fx, 35, false, S { return s.sweep (2, 150, 30, false, 1.5); } },
            { "Deep Boom", R::fx, 38, true, S { return s.norm (s.lp (s.impact (2), 700)); } }, { "Reverse Clap", R::fx, 39, true, S { return s.reverse (s.room (s.clap(), .5, .6)); } },
            { "Zap", R::perc, 42, false, S { return s.sweep (.25, 6000, 60, false, 3); } }, { "Noise Fall", R::fx, 46, true, S { return s.noiseFall(); } },
            { "Glitch Run", R::perc, 47, true, S { return s.glitch (.8); } }, { "Reverse Crash", R::fx, 49, true, S { return s.reverse (s.crash (1.8, 2)); } },
            { "Noise Riser", R::fx, 41, true, S { return s.riser (2); } }, { "Tone Riser", R::fx, 43, false, S { return s.sweep (2, 110, 1760, true, 2); } },
            { "Fast Riser", R::fx, 45, false, S { return s.sweep (.8, 220, 3520, true, 2); } }, { "Tape Stop", R::fx, 48, false, S { return s.tapeStop(); } },
            { "Siren", R::fx, 50, false, S { return s.siren(); } }, { "Air Horn", R::fx, 51, false, S { return s.airHorn(); } },
            { "Laser", R::fx, 44, false, S { return s.laser(); } }, { "Heartbeat", R::fx, 52, false, S { return s.heart(); } } } },
          { { 0, "x-------------------------------" }, { 4, "--------x-------------------x---" }, { 6, "------------------------x-------" }, { 8, "----------------x---------------" } } },
        // Scattah Studio 0.9
        { "Boom Bap", "Hip-hop", 90, 0.3, { {
            { "Dusty Kick", R::kick, 36, false, S { return s.crush (s.kick (58, 150, 28, 11, .6, .3, 2.2), 1.6, 8); } },
            { "Upright Low", R::bass, 35, false, S { return s.norm (s.lp (s.eight08 (.9, 3.2, .15, 1.6), 700)); } },
            { "SP Snare", R::snare, 38, true, S { return s.crush (s.room (s.snare (205, .28, 17, 24, 900, 7500, .65, .4), .16, .35), 1.6, 8); } },
            { "Crate Clap", R::clap, 39, true, S { return s.crush (s.clap (.3, { 0, .012, .022 }, 18, 900, 5000), 1.8, 8); } },
            { "Dusty Hat", R::hat, 42, false, S { return s.norm (s.lp (s.hat (.06, 70, 5500), 9000)); } },
            { "Loose Hat", R::open, 46, true, S { return s.norm (s.lp (s.openhat (.35, 9, 5500), 9000)); } },
            { "Shaker", R::perc, 47, true, S { return s.norm (s.lp (s.shaker (.14), 9000)); } },
            { "Ride", R::crash, 49, true, S { return s.lp (s.crash (1.4, 3), 8000); } },
            { "Knock Kick", R::kick, 41, false, S { return s.norm (s.drive (s.kick (64, 200, 40, 14, .7, .24, 3), 2)); } },
            { "Ghost Kick", R::fx, 43, false, S { return s.norm (s.lp (s.kick (58, 140, 28, 13, .2, .22, 1.5), 900)); } },
            { "Rim", R::ghost, 45, false, S { return s.crush (s.rim(), 1.6, 8); } },
            { "Scratch", R::voice, 48, false, S { return s.crush (s.sweep (.18, 900, 260, false, 3), 2, 6); } },
            { "Vinyl", R::fx, 44, true, S { return s.norm (s.lp (s.rain (2.4), 5000)); } },
            { "Horn Hit", R::fx, 50, false, S { return s.crush (s.airHorn (.5), 2, 7); } },
            { "Tom", R::tom, 51, false, S { return s.crush (s.tom (110, .4, 9), 1.6, 8); } },
            { "Tape Stop", R::fx, 52, false, S { return s.tapeStop(); } } } },
          { { 0, "x------x--x-----x-----x---x-----" }, { 2, "----x-------x-------x-------x---" }, { 4, "x-x-x-x-x-x-x-x-x-x-x-x-x-x-x-xx" }, { 1, "x------x--x-----x-----x---x-----" }, { 10, "-------x-----------x-----------x" } } },
        { "West Coast", "Hip-hop", 96, 0.12, { {
            { "Slap Kick", R::kick, 36, false, S { return s.kick (54, 210, 42, 10, .5, .32, 2.4); } },
            { "Moog Low", R::bass, 35, false, S { return s.norm (s.lp (s.eight08 (1.2, 2.2, .1, 3.5), 1200)); } },
            { "Slap Snare", R::snare, 38, false, S { return s.snare (220, .26, 20, 26, 1600, 9000, .62, .6); } },
            { "Party Clap", R::clap, 39, true, S { return s.room (s.clap (.35, { 0, .01, .02, .031 }, 15), .3, .3); } },
            { "Hat", R::hat, 42, false, S { return s.hat (.045, 95, 7500); } },
            { "Open Hat", R::open, 46, true, S { return s.openhat (.4, 8, 7000); } },
            { "Cabasa", R::perc, 47, true, S { return s.guira (.1); } },
            { "Crash", R::crash, 49, true, S { return s.crash (1.8, 2); } },
            { "Low Kick", R::kick, 41, false, S { return s.kick (44, 150, 26, 6, .3, .5, 2); } },
            { "Snap", R::perc, 43, true, S { return s.room (s.snap(), .25, .25); } },
            { "Cowbell", R::perc, 45, false, S { return s.cowbell(); } },
            { "Hey", R::voice, 48, false, S { return s.room (s.vox (hey, 170, .28, -.1), .3, .3); } },
            { "Tick", R::ghost, 44, false, S { return s.hat (.02, 190, 9000); } },
            { "Whistle", R::fx, 50, false, S { return s.norm (s.shape (s.sweep (.7, 1300, 1560, false), [] (double t) { return 1 + .25 * std::sin (2 * pi * 6 * t); })); } },
            { "Tom", R::tom, 51, false, S { return s.tom (120, .5, 7); } },
            { "Impact", R::fx, 52, true, S { return s.impact (1.3); } } } },
          { { 0, "x-----x---x-----x--x--x---x-----" }, { 3, "----x-------x-------x-------x---" }, { 4, "x-x-x-x-x-x-x-x-x-x-x-x-x-xxx-x-" }, { 1, "x-----x---x-----x--x--x---x-----" }, { 6, "--x---x---x---x---x---x---x---x-" }, { 10, "--------------x---------------x-" } } },
        { "Melodic Trap", "Hip-hop", 144, 0.0, { {
            { "Clean Kick", R::kick, 36, false, S { return s.kick (50, 210, 38, 9, .4, .36, 2.2); } },
            { "Warm 808", R::bass, 35, false, S { return s.eight08 (2.4, 1.0, .45, 1.9); } },
            { "Crisp Snare", R::snare, 38, false, S { return s.snare (230, .2, 26, 34, 2200, 10000, .66, .5); } },
            { "Studio Clap", R::clap, 39, true, S { return s.room (s.clap (.32, { 0, .008, .017 }, 17, 1100, 8000), .3, .18); } },
            { "Hat", R::hat, 42, false, S { return s.hat (.04, 110, 8200); } },
            { "Open Hat", R::open, 46, true, S { return s.openhat (.38, 8, 7600); } },
            { "Perc Tap", R::perc, 47, false, S { return s.woodblock (1450, .1); } },
            { "Crash", R::crash, 49, true, S { return s.crash (1.8, 1.9); } },
            { "Deep Kick", R::kick, 41, false, S { return s.kick (45, 170, 30, 6, .3, .5, 2); } },
            { "Punch 808", R::fx, 43, false, S { return s.eight08 (1.6, 1.6, 1.1, 2.8); } },
            { "Rim", R::ghost, 45, false, S { return s.rim(); } },
            { "Ooh", R::voice, 48, true, S { return s.room (s.vox (oh, 250, .45, 0), .6, .5); } },
            { "Tight Hat", R::ghost, 44, false, S { return s.hat (.022, 170, 9000); } },
            { "Riser", R::fx, 50, true, S { return s.riser (1.6); } },
            { "Reverse Clap", R::fx, 51, true, S { return s.reverse (s.room (s.clap(), .5, .5)); } },
            { "Impact", R::fx, 52, true, S { return s.impact (1.4); } } } },
          { { 0, "x-------x-x-----x-----x-x-------" }, { 1, "x-------x-x-----x-----x-x-------" }, { 3, "--------x---------------x-------" }, { 4, "x-x-x-x-x-xxx-x-x-x-xxxxx-x-x-xx" }, { 6, "------x-------x-------x--x------" } } },
        { "Mad World", "Hip-hop", 140, 0.0, { {
            { "Earth Kick", R::kick, 36, true, S { return s.room (s.norm (s.drive (s.kick (44, 200, 28, 6, .5, .5, 4), 2)), .25, .25, 80, 3000); } },
            { "Broken 808", R::bass, 35, false, S { return s.norm (s.lp (s.dist808 (2.4, .9, 16, 3000), 2600)); } },
            { "Cave Snare", R::snare, 38, true, S { return s.room (s.norm (s.drive (s.snare (185, .3, 15, 22, 900, 8500, .7, .5), 2.5)), .7, .45, 300, 5000); } },
            { "Crowd Clap", R::clap, 39, true, S { return s.room (s.clap (.5, { 0, .013, .024, .041, .055 }, 12, 800, 7000), .6, .45); } },
            { "Metal Hat", R::hat, 42, false, S { return s.crush (s.hat (.05, 80, 6500, .9), 1.4, 7); } },
            { "Open Metal", R::open, 46, true, S { return s.crush (s.openhat (.6, 5, 6000), 1.4, 7); } },
            { "Clay Drum", R::perc, 47, true, S { return s.room (s.conga (210, .35), .4, .35); } },
            { "Dust Crash", R::crash, 49, true, S { return s.norm (s.drive (s.crash (2.2, 1.4), 3)); } },
            { "March Tom", R::tom, 41, true, S { return s.room (s.tom (78, .7, 5), .6, .4, 80, 3000); } },
            { "Alarm", R::fx, 43, false, S { return s.norm (s.lp (s.siren (1.6), 2500)); } },
            { "Ghost Snare", R::ghost, 45, false, S { return s.norm (s.lp (s.snare (170, .3, 14, 20, 700, 5000, .7), 2000)); } },
            { "Chant", R::voice, 48, true, S { return s.room (s.norm (s.add (s.vox (hey, 130, .4, -.15), s.vox (oh, 98, .4, -.1), .8)), .8, .5); } },
            { "Glitch", R::ghost, 44, true, S { return s.glitch (.25); } },
            { "Warp", R::fx, 50, true, S { return s.room (s.sweep (1.6, 90, 1400, true, 4), .6, .4); } },
            { "Tape Drop", R::fx, 51, false, S { return s.tapeStop (1.3); } },
            { "Quake", R::fx, 52, true, S { return s.room (s.norm (s.drive (s.impact (2), 2.5)), 1.0, .5, 40, 2500); } } } },
          { { 0, "x-----x-----x---x---------x-x---" }, { 1, "x-----x-----x---x---------x-----" }, { 2, "--------x---------------x-------" }, { 4, "x---x-x-x---x-xxx---x-x-x-x-x---" }, { 6, "---x------x--x-----x------x--x--" }, { 8, "----------------------------x-x-" } } },
        { "Space R&B", "R&B", 128, 0.08, { {
            { "Velvet Kick", R::kick, 36, false, S { return s.norm (s.lp (s.kick (49, 160, 28, 8, .3, .42, 2), 4000)); } },
            { "Glow 808", R::bass, 35, false, S { return s.norm (s.lp (s.eight08 (2.6, .85, .3, 2.4), 1100)); } },
            { "Plate Snare", R::snare, 38, true, S { return s.room (s.snare (200, .25, 18, 26, 1200, 9000, .62, .35), .6, .35); } },
            { "Wide Snap", R::clap, 39, true, S { return s.room (s.norm (s.add (s.snap (.16), s.clap (.3, { 0, .009 }, 20, 1200, 7000), .5)), .45, .35); } },
            { "Silk Hat", R::hat, 42, false, S { return s.norm (s.lp (s.hat (.05, 90, 7500), 11000)); } },
            { "Air Hat", R::open, 46, true, S { return s.norm (s.lp (s.openhat (.55, 5.5, 7500), 11000)); } },
            { "Bubble Perc", R::perc, 47, true, S { return s.room (s.sweep (.1, 420, 1100, false), .35, .35); } },
            { "Shimmer", R::crash, 49, true, S { return s.reverse (s.crash (1.2, 2.4)); } },
            { "Soft Tom", R::tom, 41, true, S { return s.room (s.tom (96, .5, 6), .4, .3); } },
            { "Slide 808", R::fx, 43, false, S { return s.eight08 (2.2, 1.0, .9, 2.2); } },
            { "Far Rim", R::ghost, 45, true, S { return s.room (s.rim(), .5, .45); } },
            { "Mmm", R::voice, 48, true, S { return s.room (s.vox (oh, 196, .5, .05), .8, .6, 200, 3000); } },
            { "Shaker", R::ghost, 44, true, S { return s.norm (s.lp (s.shaker (.13), 10000)); } },
            { "Orbit", R::fx, 50, true, S { return s.room (s.sweep (1.4, 1600, 200, false, 1.2), .8, .6); } },
            { "Heartbeat", R::fx, 51, false, S { return s.heart(); } },
            { "Deep Impact", R::fx, 52, true, S { return s.norm (s.lp (s.impact (1.8), 2000)); } } } },
          { { 0, "x-------x---x---x-----x---------" }, { 1, "x-------x---x---x-----x---------" }, { 3, "--------x---------------x-------" }, { 4, "x-x-xxx-x-x-x-xxx-x-x-x-xxx-x-x-" }, { 6, "-----x----x----------x-----x----" }, { 12, "--x---x---x---x---x---x---x---x-" } } },
        { "Midnight 80s", "Pop", 112, 0.0, { {
            { "Linn Kick", R::kick, 36, false, S { return s.kick (60, 170, 36, 13, .55, .24, 1.8); } },
            { "Synth Low", R::bass, 35, false, S { return s.norm (s.lp (s.reese (.6), 900)); } },
            { "Gated Snare", R::snare, 38, true, S { return s.fade (s.norm (s.shape (s.room (s.snare (190, .3, 14, 20, 900, 9000, .65, .4), 1.0, .9), [] (double t) { return t < .26 ? 1.0 : std::exp (-(t - .26) * 60); }))); } },
            { "Neon Clap", R::clap, 39, true, S { return s.room (s.clap (.35, { 0, .011, .021 }, 14, 1000, 7000), .5, .45); } },
            { "Machine Hat", R::hat, 42, false, S { return s.hat (.045, 85, 7800, .3); } },
            { "Machine Open", R::open, 46, false, S { return s.hat (.34, 9, 7200, .3); } },
            { "Tambourine", R::perc, 47, true, S { return s.norm (s.add (s.dafRing (.22, 18), s.shaker (.1), .5)); } },
            { "Big Crash", R::crash, 49, true, S { return s.crash (2.2, 1.6); } },
            { "Gated Tom", R::tom, 41, true, S { return s.fade (s.norm (s.shape (s.room (s.tom (150, .5, 6), .8, .7), [] (double t) { return t < .32 ? 1.0 : std::exp (-(t - .32) * 50); }))); } },
            { "Low Gated Tom", R::tom, 43, true, S { return s.fade (s.norm (s.shape (s.room (s.tom (92, .6, 5), .8, .7), [] (double t) { return t < .36 ? 1.0 : std::exp (-(t - .36) * 50); }))); } },
            { "Cowbell", R::perc, 45, false, S { return s.cowbell (.3); } },
            { "Ah", R::voice, 48, true, S { return s.room (s.vox (ah, 262, .6, 0), 1.0, .7); } },
            { "Rim", R::ghost, 44, false, S { return s.rim(); } },
            { "Laser Tom", R::fx, 50, false, S { return s.laser (.4); } },
            { "Riser", R::fx, 51, true, S { return s.riser (1.8); } },
            { "Impact", R::fx, 52, true, S { return s.room (s.impact (1.4), .8, .5, 80, 4000); } } } },
          { { 0, "x---x---x---x---x---x---x---x---" }, { 2, "----x-------x-------x-------x---" }, { 4, "x-x-x-x-x-x-x-x-x-x-x-x-x-x-x-x-" }, { 1, "x-x-x-x-x-x-x-x-x-x-x-x-x-x-x-x-" }, { 6, "--x---x---x---x---x---x---x---x-" }, { 8, "----------------------------xx-x" } } },
        { "Deep House", "Dance", 122, 0.1, { {
            { "Round Kick", R::kick, 36, false, S { return s.kick (50, 150, 30, 9, .25, .34, 1.6); } },
            { "Warm Sub", R::bass, 35, false, S { return s.norm (s.lp (s.eight08 (.7, 3.2, .05, 1.8), 800)); } },
            { "Soft Snare", R::snare, 38, true, S { return s.room (s.snare (230, .2, 24, 32, 1500, 8000, .55, .2), .35, .3); } },
            { "Deep Clap", R::clap, 39, true, S { return s.room (s.clap (.3, { 0, .01, .02 }, 18, 900, 6000), .45, .35); } },
            { "Silk Hat", R::hat, 42, false, S { return s.norm (s.lp (s.hat (.045, 95, 7500), 11000)); } },
            { "Off Hat", R::open, 46, true, S { return s.norm (s.lp (s.openhat (.28, 11, 7500), 11000)); } },
            { "Conga", R::perc, 47, false, S { return s.conga (300); } },
            { "Ride", R::crash, 49, true, S { return s.lp (s.crash (1.1, 3.4), 9000); } },
            { "Low Conga", R::tom, 41, false, S { return s.conga (205); } },
            { "Organ Stab", R::fx, 43, false, S { return s.norm (s.lp (s.raveStab (130.81, .45), 1800)); } },
            { "Rim", R::ghost, 45, true, S { return s.room (s.rim(), .3, .3); } },
            { "Deep Ah", R::voice, 48, true, S { return s.room (s.vox (ah, 196, .4, -.05), .7, .55); } },
            { "Shaker", R::perc, 44, true, S { return s.shaker (.12); } },
            { "Sweep", R::fx, 50, true, S { return s.noiseFall (2); } },
            { "Riser", R::fx, 51, true, S { return s.riser (2); } },
            { "Impact", R::fx, 52, true, S { return s.room (s.impact (1.2), .8, .5, 80, 3000); } } } },
          { { 0, "x---x---x---x---x---x---x---x---" }, { 3, "----x-------x-------x-------x---" }, { 5, "--x---x---x---x---x---x---x---x-" }, { 12, "xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx" }, { 6, "---x--x----x--x----x--x---xx--x-" }, { 1, "--x---x---x--x----x---x---x--x-x" }, { 10, "-------x--x------------x--x-----" } } },
        { "Tech House", "Dance", 127, 0.06, { {
            { "Club Kick", R::kick, 36, false, S { return s.norm (s.drive (s.kick (52, 260, 48, 10, .6, .3, 2.6), 1.6)); } },
            { "Rubber Bass", R::bass, 35, false, S { return s.norm (s.lp (s.dist808 (.5, 5, 4, 1800), 1500)); } },
            { "Snap Snare", R::snare, 38, false, S { return s.snare (270, .16, 32, 42, 2200, 10000, .6, .5); } },
            { "Club Clap", R::clap, 39, true, S { return s.room (s.clap (.25, { 0, .008, .016 }, 22, 1200, 9000), .2, .25); } },
            { "Tight Hat", R::hat, 42, false, S { return s.hat (.035, 120, 8500); } },
            { "Off Hat", R::open, 46, true, S { return s.openhat (.22, 14, 8000); } },
            { "Bongo", R::perc, 47, false, S { return s.conga (560, .16); } },
            { "Ride", R::crash, 49, true, S { return s.crash (.9, 4.5); } },
            { "Low Tom", R::tom, 41, false, S { return s.tom (98, .3, 11); } },
            { "Bleep", R::fx, 43, false, S { return s.sweep (.14, 880, 820, false, 2); } },
            { "Block", R::ghost, 45, false, S { return s.woodblock (980, .1); } },
            { "Chop", R::voice, 48, false, S { return s.vox (hey, 210, .14, .1); } },
            { "Shaker", R::perc, 44, true, S { return s.shaker (.09); } },
            { "Zap", R::fx, 50, false, S { return s.laser (.22); } },
            { "Riser", R::fx, 51, true, S { return s.riser (2); } },
            { "Impact", R::fx, 52, true, S { return s.impact (1.1); } } } },
          { { 0, "x---x---x---x---x---x---x---x---" }, { 3, "----x-------x-------x-------x---" }, { 5, "--x---x---x---x---x---x---x---x-" }, { 4, "x-xxx-xxx-xxx-xxx-xxx-xxx-xxxxxx" }, { 1, "--x--x----x--x----x--x----x-xx--" }, { 6, "------x--x----x-------x--x---x--" }, { 11, "----------x---------------x-----" } } },
        { "Afro House", "Afro", 121, 0.12, { {
            { "Skin Kick", R::kick, 36, false, S { return s.kick (50, 140, 26, 9, .2, .36, 1.5); } },
            { "Log Low", R::bass, 35, false, S { return s.norm (s.lp (s.logdrum (1.1), 900)); } },
            { "Djembe Slap", R::snare, 38, false, S { return s.skin ({ { 380, 1, 18 }, { 690, .6, 24 }, { 1150, .4, 30 } }, .25, 0, .7); } },
            { "Village Clap", R::clap, 39, true, S { return s.room (s.clap (.4, { 0, .014, .027, .04 }, 14, 900, 6000), .4, .3); } },
            { "Shaker", R::hat, 42, true, S { return s.shaker (.12); } },
            { "Open Hat", R::open, 46, true, S { return s.openhat (.26, 11, 7200); } },
            { "Djembe Tone", R::perc, 47, false, S { return s.skin ({ { 210, 1, 9 }, { 372, .4, 14 } }, .4, .1, .25); } },
            { "Ride", R::crash, 49, true, S { return s.crash (1.2, 3); } },
            { "Djembe Bass", R::tom, 41, false, S { return s.skin ({ { 78, 1, 6 }, { 130, .3, 10 } }, .6, .25, .12, 600); } },
            { "Talking Drum", R::tom, 43, false, S { return s.skin ({ { 180, 1, 7 }, { 330, .3, 12 } }, .5, .55, .15); } },
            { "Woodblock", R::ghost, 45, false, S { return s.woodblock (780); } },
            { "Call", R::voice, 48, true, S { return s.room (s.vox (oh, 165, .45, .25), .7, .5); } },
            { "Kalimba Hit", R::perc, 44, false, S { return s.bells ({ { 523.25, 1, 5 }, { 1412, .35, 9 }, { 2830, .15, 14 } }, .8); } },
            { "Rain Stick", R::fx, 50, true, S { return s.rain (2.2); } },
            { "Riser", R::fx, 51, true, S { return s.riser (2); } },
            { "Impact", R::fx, 52, true, S { return s.room (s.impact (1.3), .8, .5, 80, 3000); } } } },
          { { 0, "x---x---x---x---x---x---x---x---" }, { 4, "xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx" }, { 6, "x--x--x---x--x--x--x--x---x-xx--" }, { 2, "------x------x--------x------x-x" }, { 8, "x---------x-----x---------x-----" }, { 1, "--x---x--x--x-----x---x--x--x---" }, { 3, "------------x---------------x---" } } },
        { "Drill", "Hip-hop", 142, 0.0, { {
            { "Drill Kick", R::kick, 36, false, S { return s.kick (50, 260, 46, 9, .55, .34, 3); } },
            { "Slide 808", R::bass, 35, false, S { return s.eight08 (2.2, 1.1, .5, 3.2); } },
            { "Cold Snare", R::snare, 38, false, S { return s.snare (245, .2, 26, 36, 2200, 10000, .7, .7); } },
            { "Clap", R::clap, 39, true, S { return s.clap (.3, { 0, .008, .017 }, 18, 1200, 8000); } },
            { "Triplet Hat", R::hat, 42, false, S { return s.hat (.035, 120, 8400); } },
            { "Open Hat", R::open, 46, true, S { return s.openhat (.32, 10, 7600); } },
            { "Rim", R::perc, 47, false, S { return s.rim(); } },
            { "Crash", R::crash, 49, true, S { return s.crash (1.8, 2); } },
            { "Stomp", R::kick, 41, false, S { return s.kick (44, 190, 26, 6, .4, .48, 3); } },
            { "Gun Cock", R::fx, 43, false, S { return s.norm (s.add (s.rim(), s.snare (500, .08, 60, 80, 3000, 11000, .6, .8), .8, (std::size_t) (.07 * s.sr))); } },
            { "Ghost Snare", R::ghost, 45, false, S { return s.norm (s.lp (s.snare (220, .16, 30, 40, 1500, 8000, .6), 3500)); } },
            { "Grr", R::voice, 48, false, S { return s.norm (s.shape (s.vox (hey, 95, .45, -.1), [] (double t) { return .55 + .45 * std::sin (2 * pi * 24 * t); })); } },
            { "Tick", R::ghost, 44, false, S { return s.hat (.02, 200, 9200); } },
            { "Bell", R::fx, 50, false, S { return s.bells ({ { 1046.5, 1, 4 }, { 2890, .4, 7 }, { 5650, .2, 10 } }, 1.0); } },
            { "Reverse", R::fx, 51, true, S { return s.reverse (s.crash (1.4, 2)); } },
            { "Impact", R::fx, 52, true, S { return s.impact (1.4); } } } },
          { { 0, "x-----x---------x--x------x-----" }, { 1, "x-----x---------x--x------x-----" }, { 2, "------x-------x-------x---x-----" }, { 4, "x--x--x-x--x--x-x--x--x-x--x-xxx" }, { 6, "---x------x--------x------x--x--" } } },
    } };
    // clang-format on
    return list;
}
#undef S

double levelOf (Role role)
{
    switch (role)
    {
        case Role::kick: return 0.95;
        case Role::bass: return 0.85;
        case Role::snare: return 0.72;
        case Role::clap: return 0.66;
        case Role::hat: return 0.36;
        case Role::open: return 0.36;
        case Role::perc: return 0.5;
        case Role::crash: return 0.42;
        case Role::tom: return 0.66;
        case Role::ghost: return 0.5;
        case Role::voice: return 0.55;
        case Role::fx: return 0.6;
    }
    return 0.6;
}
int clampKit (int k) noexcept { return std::clamp (k, 0, kitCount - 1); }
int clampPad (int k) noexcept { return std::clamp (k, 0, padCount - 1); }
int bassPad (int kit) noexcept
{
    for (int i = 0; i < padCount; ++i)
        if (kits()[(std::size_t) clampKit (kit)].pads[(std::size_t) i].role == Role::bass)
            return i;
    return 1;
}

// ---- the kits' sounds, rendered once per kit and sample rate and kept -------------------------------------------------------
struct KitSounds
{
    int kit = 0;
    double rate = 48000.0;
    std::array<Sound, padCount> pads;
};
const KitSounds* soundsOf (int kit, double rate)
{
    static std::mutex mutex;
    static std::map<std::pair<int, int>, std::unique_ptr<KitSounds>> cache;
    const std::pair<int, int> key { clampKit (kit), (int) std::lround (rate) };
    const std::lock_guard<std::mutex> lock (mutex);
    auto& entry = cache[key];
    if (entry == nullptr)
    {
        entry = std::make_unique<KitSounds>();
        entry->kit = key.first;
        entry->rate = rate;
        for (int i = 0; i < padCount; ++i)
            entry->pads[(std::size_t) i] = renderPad (key.first, i, rate);
    }
    return entry.get();
}
} // namespace

const char* kitName (int kit) noexcept { return kits()[(std::size_t) clampKit (kit)].name; }
const char* kitCategory (int kit) noexcept { return kits()[(std::size_t) clampKit (kit)].category; }
double kitTempo (int kit) noexcept { return kits()[(std::size_t) clampKit (kit)].bpm; }
const char* padName (int kit, int pad) noexcept { return kits()[(std::size_t) clampKit (kit)].pads[(std::size_t) clampPad (pad)].name; }
int padKey (int kit, int pad) noexcept { return kits()[(std::size_t) clampKit (kit)].pads[(std::size_t) clampPad (pad)].key; }
int padOfKey (int kit, int key) noexcept
{
    for (int i = 0; i < padCount; ++i)
        if (padKey (kit, i) == key)
            return i;
    return -1;
}

Sound renderPad (int kit, int pad, double rate)
{
    const auto& q = kits()[(std::size_t) clampKit (kit)].pads[(std::size_t) clampPad (pad)];
    const auto seed = 2027ull + 1000ull * (std::uint64_t) kit + 10ull * (std::uint64_t) pad;
    Shop left { rate, seed };
    const auto a = q.make (left);
    auto b = a;
    if (q.wide)
    {
        Shop right { rate, seed + 5 };
        b = q.make (right);
    }
    Sound out;
    out.left.resize (a.size());
    out.right.resize (a.size());
    const auto cross = q.wide ? 0.25 : 0.0; // (wide, not two different sounds)
    for (std::size_t i = 0; i < a.size(); ++i)
    {
        const auto r = i < b.size() ? b[i] : 0.0;
        out.left[i] = (float) (a[i] * (1.0 - cross) + r * cross);
        out.right[i] = (float) (r * (1.0 - cross) + a[i] * cross);
    }
    return out;
}

// ---- the values ---------------------------------------------------------------------------------------------------------------
const std::vector<EngineParam>& params()
{
    static const std::vector<EngineParam> table {
        { p::kit, "Kit", 0, kitCount - 1, true }, { p::tune, "Tune", -12, 12 }, { p::decay, "Decay", 5, 100 }, { p::punch, "Punch", -100, 100 },
        { p::drive, "Drive", 0, 100 }, { p::room, "Room", 0, 100 }, { p::width, "Width", 0, 150 }, { p::volume, "Volume", -36, 6 },
        { p::complexity, "Complexity", 0, 100 }, { p::intensity, "Intensity", 0, 100 }, { p::swing, "Swing", 0, 100 }, { p::feel, "Feel", 0, 100 },
        { p::fills, "Fills", 0, 100 }, { p::bars, "Bars", 1, 8, true }, { p::take, "Take", 1, 999, true }, { p::mutes, "Muted pads", 0, 65535, true },
    };
    return table;
}
float defaultValue (int index) noexcept
{
    static constexpr float d[paramCount] { 0, 0, 100, 0, 0, 8, 100, 0, 50, 65, 0, 35, 50, 4, 1, 0 };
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
        case p::kit: return kitName ((int) std::lround (raw));
        case p::tune: std::snprintf (t, sizeof (t), "%+.1f st", raw); break;
        case p::volume: std::snprintf (t, sizeof (t), "%+.1f dB", raw); break;
        case p::punch: std::snprintf (t, sizeof (t), "%+.0f%%", raw); break;
        case p::bars: std::snprintf (t, sizeof (t), raw < 1.5f ? "%.0f bar" : "%.0f bars", raw); break;
        case p::take: case p::mutes: std::snprintf (t, sizeof (t), "%.0f", raw); break;
        default: std::snprintf (t, sizeof (t), "%.0f%%", raw); break;
    }
    return t;
}

// ---- the player ---------------------------------------------------------------------------------------------------------------
Performance performanceOf (const ChannelDef& c) noexcept
{
    Performance out;
    out.kit = (int) std::lround (value (c, p::kit));
    out.complexity = value (c, p::complexity) / 100.0;
    out.intensity = value (c, p::intensity) / 100.0;
    out.swing = value (c, p::swing) / 100.0;
    out.feel = value (c, p::feel) / 100.0;
    out.fills = value (c, p::fills) / 100.0;
    out.bars = (int) std::lround (value (c, p::bars));
    out.take = (int) std::lround (value (c, p::take));
    return out;
}

std::vector<Note> writePart (const Performance& how, int channel, std::int64_t from)
{
    const auto& kit = kits()[(std::size_t) clampKit (how.kit)];
    const auto bars = std::clamp (how.bars, 1, 64);
    Shop dice { 48000.0, (std::uint64_t) (how.take * 7919 + how.kit * 104729) };
    struct Hit { int step; double sub; int pad; double level; }; // sub: 0 … 1 inside the step
    std::vector<Hit> hits;
    const auto total = bars * 16;
    const auto busy = std::clamp (how.complexity, 0.0, 1.0);
    const auto findRole = [&kit] (Role role, int skip = 0) {
        for (int i = 0; i < padCount; ++i)
            if (kit.pads[(std::size_t) i].role == role && skip-- == 0)
                return i;
        return -1;
    };
    const auto weight = [] (int s) { return s % 16 == 0 ? 1.0 : s % 4 == 0 ? 0.85 : s % 2 == 0 ? 0.5 : 0.25; };
    const auto kick = findRole (Role::kick), snare = findRole (Role::snare) >= 0 ? findRole (Role::snare) : findRole (Role::clap);
    const auto crash = findRole (Role::crash), openHat = findRole (Role::open), ghost = findRole (Role::ghost);

    // where the fills are: the last bar of every four (every eight when the drummer holds back), and the part's last bar
    const auto fillEvery = how.fills > 0.75 ? 2 : how.fills > 0.3 ? 4 : 8;
    const auto fillSteps = how.fills < 0.05 ? 0 : how.fills < 0.35 ? 4 : how.fills < 0.8 ? 6 : 8;
    std::vector<bool> inFill ((std::size_t) total, false);
    if (fillSteps > 0)
        for (int b = 0; b < bars; ++b)
            if ((b + 1) % fillEvery == 0 || b == bars - 1)
                for (int s = (b + 1) * 16 - fillSteps; s < (b + 1) * 16; ++s)
                    inFill[(std::size_t) s] = true;

    // the groove, thinned or thickened
    for (const auto& line : kit.groove)
    {
        const auto role = kit.pads[(std::size_t) line.pad].role;
        const bool anchor = role == Role::kick || role == Role::snare || role == Role::clap || role == Role::bass;
        for (int s = 0; s < total; ++s)
        {
            const auto on = line.steps[s % 32] == 'x';
            const auto w = weight (s);
            const auto roll = dice.uniform(), extra = dice.uniform();
            if (inFill[(std::size_t) s] && (role == Role::hat || role == Role::perc || (role == Role::kick && s % 4 != 0)))
                continue;
            if (on)
            {
                const auto cut = std::max (0.0, 0.5 - busy) * 2.0; // 0 … 1
                if (cut > 0.0 && w < cut * (anchor ? 0.6 : 0.95) && roll < 0.25 + 0.75 * cut)
                    continue;
                hits.push_back ({ s, 0.0, line.pad, 0.78 + 0.22 * w });
                // hats that roll: two or three strokes in the step
                if (role == Role::hat && busy > 0.55 && extra < (busy - 0.5) * 0.35)
                {
                    const auto parts = roll < 0.65 ? 2 : 3;
                    for (int k = 1; k < parts; ++k)
                        hits.push_back ({ s, (double) k / parts, line.pad, 0.62 + 0.1 * k });
                }
            }
            else if (busy > 0.5)
            {
                const auto more = (busy - 0.5) * 2.0;
                const auto chance = role == Role::kick ? 0.10 * (s % 4 == 3 || s % 4 == 2) : role == Role::hat ? 0.30 : role == Role::perc ? 0.09 : 0.0;
                if (extra < chance * more)
                    hits.push_back ({ s, 0.0, line.pad, 0.5 });
            }
        }
    }
    // ghost strokes around the backbeat
    if (busy > 0.45 && (ghost >= 0 || snare >= 0))
        for (int s = 0; s < total; ++s)
            if (! inFill[(std::size_t) s] && (s % 8 == 7 || s % 8 == 1 || s % 16 == 10) && dice.uniform() < (busy - 0.4) * 0.6)
                hits.push_back ({ s, 0.0, ghost >= 0 ? ghost : snare, 0.3 });
    // an open hat that breathes into the next bar
    if (openHat >= 0 && busy > 0.35 && kit.pads[(std::size_t) openHat].role == Role::open)
        for (int b = 0; b < bars; ++b)
            if (! inFill[(std::size_t) (b * 16 + 14)] && dice.uniform() < 0.25 + 0.35 * busy)
                hits.push_back ({ b * 16 + 14, 0.0, openHat, 0.7 });

    // the fills: four ways of saying the same thing
    if (fillSteps > 0 && snare >= 0)
        for (int b = 0; b < bars; ++b)
        {
            const auto end = (b + 1) * 16;
            if (! inFill[(std::size_t) (end - 1)])
                continue;
            const auto kind = (int) (dice.uniform() * 4.0);
            std::vector<int> toms;
            for (int k = 0; findRole (Role::tom, k) >= 0; ++k)
                toms.push_back (findRole (Role::tom, k));
            for (int s = end - fillSteps; s < end; ++s)
            {
                const auto at = (double) (s - (end - fillSteps)) / fillSteps; // 0 … 1
                const auto rise = 0.5 + 0.5 * at;
                if (kind == 0) // a snare roll that doubles
                {
                    hits.push_back ({ s, 0.0, snare, rise });
                    if (at >= 0.5) hits.push_back ({ s, 0.5, snare, rise * 0.85 });
                }
                else if (kind == 1 && ! toms.empty()) // down the drums
                    hits.push_back ({ s, 0.0, toms[(std::size_t) std::min ((int) (at * (double) toms.size()), (int) toms.size() - 1)], 0.65 + 0.35 * at });
                else if (kind == 2) // snare and kick in turn
                    hits.push_back ({ s, 0.0, (s % 3 == 0) ? kick : snare, 0.6 + 0.35 * at });
                else if (s % 2 == 0 || dice.uniform() < 0.4) // a broken one with air in it
                    hits.push_back ({ s, 0.0, toms.empty() || dice.uniform() < 0.5 ? snare : toms[(std::size_t) (dice.uniform() * (double) toms.size())], 0.55 + 0.4 * at });
            }
            if (crash >= 0 && end < total)
                hits.push_back ({ end, 0.0, crash, 0.85 });
        }
    if (crash >= 0 && how.fills > 0.3)
        hits.push_back ({ 0, 0.0, crash, 0.8 });

    // the hands: how hard, how late, how loose
    const auto force = 0.42 + 0.53 * std::clamp (how.intensity, 0.0, 1.0);
    const auto feel = std::clamp (how.feel, 0.0, 1.0);
    const auto swing = std::clamp (how.swing + kit.swing * (how.swing <= 0.0 ? 1.0 : 0.0), 0.0, 1.0);
    std::vector<Note> notes;
    std::map<std::pair<int, std::int64_t>, bool> seen;
    for (const auto& h : hits)
    {
        if (h.pad < 0 || h.step >= total)
            continue;
        const auto& pad = kit.pads[(std::size_t) h.pad];
        auto at = (double) (h.step * ticksPerStep) + h.sub * ticksPerStep;
        if (! seen.emplace (std::make_pair (pad.key, (std::int64_t) at), true).second)
            continue; // (one stroke per drum and place)
        if (h.step % 2 == 1)
            at += swing * ticksPerStep * 0.36;
        const auto late = pad.role == Role::snare || pad.role == Role::clap ? 9.0 : pad.role == Role::hat ? -3.0 : 0.0;
        if (h.step > 0)
            at += feel * (late + std::clamp (dice.normal(), -2.0, 2.0) * 7.0);
        auto v = h.level * force * (1.0 + feel * 0.13 * std::clamp (dice.normal(), -2.0, 2.0));
        if (pad.role == Role::hat)
            v *= h.step % 4 == 0 ? 1.0 : h.step % 2 == 0 ? 1.0 - 0.12 * feel : 1.0 - 0.3 * feel;
        Note n;
        n.start = from + std::max<std::int64_t> (0, (std::int64_t) std::llround (at));
        n.length = pad.role == Role::bass ? ticksPerStep * 3 : ticksPerStep / 2;
        n.channel = channel;
        n.key = pad.key;
        n.velocity = (float) std::clamp (v, 0.06, 1.0);
        notes.push_back (n);
    }
    // an 808 rings until the next one
    std::sort (notes.begin(), notes.end(), [] (const Note& a, const Note& b) { return a.start != b.start ? a.start < b.start : a.key < b.key; });
    const auto low = kit.pads[(std::size_t) bassPad (how.kit)].key;
    for (std::size_t i = 0; i < notes.size(); ++i)
        if (notes[i].key == low)
        {
            auto until = from + (std::int64_t) total * ticksPerStep;
            for (std::size_t k = i + 1; k < notes.size(); ++k)
                if (notes[k].key == low) { until = notes[k].start; break; }
            notes[i].length = std::clamp<std::int64_t> (until - notes[i].start, ticksPerStep / 2, ticksPerStep * 12);
        }
    return notes;
}

void writeIntoPattern (Pattern& pattern, const Performance& how, int channel)
{
    std::vector<Note> all;
    for (const auto& n : pattern.notes)
        if (n.channel != channel)
            all.push_back (n);
    const auto part = writePart (how, channel);
    all.insert (all.end(), part.begin(), part.end());
    pattern.notes = std::move (all);
    pattern.sortNotes();
    const auto needed = (std::int64_t) std::clamp (how.bars, 1, 64) * 16 * ticksPerStep;
    if (pattern.setLength() > 0 && pattern.lengthTicks < needed)
        pattern.lengthTicks = needed;
}
} // namespace drummer

// ---- the instrument --------------------------------------------------------------------------------------------------------------
namespace
{
namespace dp = drummer::p;

// How loud each kit plays, so that changing the kit keeps the song's level (measured: each kit's own part at its tempo)
constexpr std::array<float, drummer::kitCount> kitTrim { 0.75f, 1.05f, 0.80f, 1.20f, 1.20f, 1.0f, 1.90f, 0.57f, 1.0f, 1.05f, 0.97f, 1.80f, 1.35f, 1.0f, 0.85f, 0.63f, 0.86f, 0.88f, 1.1f, 0.9f, 1.03f, 0.86f };
class DrummerInstrument final : public Instrument
{
public:
    DrummerInstrument()
    {
        for (int i = 0; i < drummer::paramCount; ++i)
            values[(std::size_t) i].store (drummer::defaultValue (i));
    }
    void prepare (double sampleRate) noexcept override
    {
        rate = sampleRate > 0.0 ? sampleRate : 48000.0;
        loadKit();
        const auto size = [this] (double ms) { return (std::size_t) std::max (8.0, ms * 0.001 * rate); };
        static constexpr double combs[] { 29.7, 34.1, 37.9, 41.3, 30.9, 35.3, 39.1, 42.7 };
        for (std::size_t i = 0; i < rooms.size(); ++i)
        {
            rooms[i].line.assign (size (combs[i]), 0.0f);
            rooms[i].at = 0;
            rooms[i].low = 0.0f;
        }
        for (auto& v : voices) v = {};
        tail = 0;
    }
    void configure (const ChannelDef& channel, double) noexcept override
    {
        pitchCents.store (channel.sampler.pitch * 100.0f);
        for (int i = 0; i < drummer::paramCount; ++i)
            values[(std::size_t) i].store (drummer::value (channel, i));
        loadKit();
    }
    void setParameter (int index, float v) noexcept override
    {
        if (index <= dp::kit || index > dp::volume || ! std::isfinite (v)) // (the kit itself can't change on the audio thread)
            return;
        values[(std::size_t) index].store (drummer::params()[(std::size_t) index].raw (v));
    }
    void setNextNoteExpression (float pan, float cents, bool) noexcept override { nextPan = pan; nextCents = cents; }
    void setChannelPitchNow (float knob, float rest) noexcept override { live.set (knob, rest); }

    void noteOn (int key, float velocity) noexcept override
    {
        const auto* kit = sounds.load();
        const auto pan = std::exchange (nextPan, 0.0f), cents = std::exchange (nextCents, 0.0f);
        if (kit == nullptr)
            return;
        const auto low = basePad.load();
        auto pad = drummer::padOfKey (kit->kit, key);
        auto semis = 0.0;
        const auto pitched = key >= drummer::bassKey;
        if (pitched) { pad = low; semis = key - drummer::bassKey; }
        if (pad < 0 || (((int) values[dp::mutes].load() >> pad) & 1) != 0)
            return;
        const auto role = roles[(std::size_t) pad].load();
        for (auto& v : voices) // an open hat stops for a closed one; one 808 at a time
            if (v.kit != nullptr && ((role == 1 && v.role == 2) || (role == 2 && v.role == 2) || (role == 3 && v.role == 3)))
                v.stopping = true;
        auto* use = &voices[0];
        for (auto& v : voices)
        {
            if (v.kit == nullptr) { use = &v; break; }
            if (v.at > use->at) use = &v;
        }
        *use = {};
        use->kit = kit;
        use->pad = pad;
        use->role = role;
        use->key = key;
        use->pitched = pitched;
        use->cents = cents + semis * 100.0;
        const auto g = levels[(std::size_t) pad].load() * (0.12f + 0.88f * std::pow (std::clamp (velocity, 0.0f, 1.0f), 1.6f)) * 0.55f * kitTrim[(std::size_t) std::clamp (kit->kit, 0, drummer::kitCount - 1)];
        use->gainL = g * std::min (1.0f, 1.0f - pan);
        use->gainR = g * std::min (1.0f, 1.0f + pan);
        use->id = startingNoteId();
    }
    void noteOff (int key) noexcept override
    {
        for (auto& v : voices) // (only the 808 in tune follows the key's length: drums ring out)
            if (v.kit != nullptr && v.pitched && endsVoice (v.key, v.id, key))
                v.releasing = true;
    }
    // 808 slides: the 808 that sounds glides to the note, as a producer draws them
    bool followsSlides() const noexcept override { return true; }
    void slideTo (int key, float cents, float samples) noexcept override
    {
        for (auto& v : voices)
            if (v.kit != nullptr && v.pitched && ! v.stopping)
            {
                v.goal = cents + (key - drummer::bassKey) * 100.0;
                v.glide = std::max (1.0, (double) samples);
                v.key = key;
                v.releasing = false;
            }
    }
    void allNotesOff() noexcept override
    {
        for (auto& v : voices) v.stopping = true;
    }
    void panic() noexcept override
    {
        for (auto& v : voices) v = {};
        for (auto& r : rooms) std::fill (r.line.begin(), r.line.end(), 0.0f), r.low = 0.0f;
        tail = 0;
    }
    bool idle() const noexcept override
    {
        return tail <= 0 && std::none_of (voices.begin(), voices.end(), [] (const Voice& v) { return v.kit != nullptr; });
    }

    void render (float* left, float* right, int n, float gainLeft, float gainRight) noexcept override
    {
        const auto tune = values[dp::tune].load(), decay = values[dp::decay].load() / 100.0f, punch = values[dp::punch].load() / 100.0f;
        const auto drive = values[dp::drive].load() / 100.0f, room = values[dp::room].load() / 100.0f, width = values[dp::width].load() / 100.0f;
        const auto level = std::pow (10.0f, values[dp::volume].load() / 20.0f);
        const auto channelCents = (std::isnan (live.knob) ? pitchCents.load() : live.knob) + wheelCents();
        const auto stop = 1.0f - (float) std::exp (-1.0 / (0.004 * rate)), release = 1.0f - (float) std::exp (-1.0 / (0.05 * rate));
        const auto cut = decay >= 0.995f ? 0.0 : 1.0 / (0.02 * std::pow (60.0, decay) * rate); // (time constant 20 ms … 1.2 s)
        const auto pre = 1.0f + drive * drive * 9.0f, post = 1.0f / std::pow (pre, 0.55f);
        bool any = false;
        for (int pos = 0; pos < n; pos += chunk)
        {
            const auto c = std::min (chunk, n - pos);
            std::fill (bufL, bufL + c, 0.0f);
            std::fill (bufR, bufR + c, 0.0f);
            for (auto& v : voices)
            {
                if (v.kit == nullptr)
                    continue;
                any = true;
                const auto& snd = v.kit->pads[(std::size_t) v.pad];
                const auto size = (double) snd.left.size();
                if (v.glide > 0.0)
                {
                    v.cents += (v.goal - v.cents) * std::min (1.0, c / v.glide);
                    v.glide -= c;
                }
                const auto step = std::exp2 ((channelCents + v.cents + tune * 100.0) / 1200.0) * v.kit->rate / rate;
                for (int i = 0; i < c; ++i)
                {
                    const auto whole = (std::size_t) v.at;
                    if (v.at >= size - 1.0) { v.kit = nullptr; break; }
                    const auto t = (float) (v.at - (double) whole);
                    auto g = v.env * (1.0f + punch * std::exp ((float) (-v.age * 55.0)) * (punch > 0.0f ? 1.4f : 0.85f));
                    if (cut > 0.0) g *= (float) std::exp (-(v.age * rate) * cut);
                    bufL[i] += (snd.left[whole] * (1.0f - t) + snd.left[whole + 1] * t) * g * v.gainL;
                    bufR[i] += (snd.right[whole] * (1.0f - t) + snd.right[whole + 1] * t) * g * v.gainR;
                    v.at += step;
                    v.age += 1.0 / rate;
                    if (v.stopping) v.env -= v.env * stop;
                    else if (v.releasing) v.env -= v.env * release;
                    if (v.env < 1.0e-4f || (cut > 0.0 && v.age * rate * cut > 11.0)) { v.kit = nullptr; break; }
                }
            }
            if (any) tail = (int) (1.2 * rate);
            for (int i = 0; i < c; ++i)
            {
                auto l = bufL[i], r = bufR[i];
                if (drive > 0.0f)
                {
                    l = std::tanh (l * pre) * post;
                    r = std::tanh (r * pre) * post;
                }
                const auto mid = 0.5f * (l + r), side = 0.5f * (l - r) * width;
                l = mid + side;
                r = mid - side;
                if (tail > 0) // a small room: four damped combs a side
                {
                    float wet[2] { 0.0f, 0.0f };
                    const auto in = mid * 0.32f;
                    for (std::size_t k = 0; k < rooms.size(); ++k)
                    {
                        auto& q = rooms[k];
                        const auto y = q.line[q.at];
                        q.low += (y - q.low) * 0.42f;
                        q.line[q.at] = in + q.low * 0.74f + 1.0e-20f;
                        if (++q.at >= q.line.size()) q.at = 0;
                        wet[k / 4] += (k % 2 == 0 ? y : -y);
                    }
                    l += wet[0] * room;
                    r += wet[1] * room;
                }
                left[pos + i] += l * level * gainLeft;
                right[pos + i] += r * level * gainRight;
            }
            tail -= std::min (tail, c);
        }
    }

private:
    struct Voice
    {
        const drummer::KitSounds* kit = nullptr;
        int pad = 0, role = 0, key = 60;
        double at = 0.0, age = 0.0, cents = 0.0, goal = 0.0, glide = 0.0;
        float env = 1.0f, gainL = 1.0f, gainR = 1.0f;
        bool stopping = false, releasing = false, pitched = false;
        std::uint32_t id = 0;
    };
    struct Comb { std::vector<float> line = std::vector<float> (64, 0.0f); std::size_t at = 0; float low = 0.0f; };

    void loadKit()
    {
        const auto want = (int) std::lround (values[dp::kit].load());
        const auto* now = sounds.load();
        if (now != nullptr && now->kit == want && now->rate == rate)
            return;
        const auto* kit = drummer::soundsOf (want, rate);
        basePad.store (drummer::bassPad (want));
        for (int i = 0; i < drummer::padCount; ++i)
        {
            const auto role = drummer::kits()[(std::size_t) want].pads[(std::size_t) i].role;
            levels[(std::size_t) i].store ((float) drummer::levelOf (role));
            roles[(std::size_t) i].store (role == drummer::Role::hat ? 1 : role == drummer::Role::open ? 2 : role == drummer::Role::bass ? 3 : 0);
        }
        sounds.store (kit);
    }

    static constexpr int chunk = 64;
    std::array<std::atomic<float>, drummer::paramCount> values {};
    std::array<std::atomic<float>, drummer::padCount> levels {};
    std::array<std::atomic<int>, drummer::padCount> roles {};
    std::atomic<int> basePad { 1 };
    std::atomic<const drummer::KitSounds*> sounds { nullptr };
    std::atomic<float> pitchCents { 0.0f };
    std::array<Voice, 28> voices {};
    std::array<Comb, 8> rooms {};
    LiveChannelPitch live;
    float nextPan = 0.0f, nextCents = 0.0f;
    double rate = 48000.0;
    int tail = 0;
    float bufL[chunk] {}, bufR[chunk] {};
};

std::optional<float> getDrummer (const ChannelDef& c, const EngineParam& q) { return drummer::value (c, q.index); }
bool setDrummer (ChannelDef& c, const EngineParam& q, float raw) { return drummer::setValue (c, q.index, raw); }
} // namespace

std::unique_ptr<Instrument> makeDrummerInstrument() { return std::make_unique<DrummerInstrument>(); }

namespace modelparams
{
Table drummerModelTable() { return { &drummer::params(), &getDrummer, &setDrummer }; }
} // namespace modelparams

namespace banks
{
std::vector<Preset> drummerBank();
std::vector<Preset> drummerBank()
{
    const auto make = [] (const char* name, int k, std::vector<std::pair<int, float>> changes = {}) {
        return Preset { name, drummer::kitCategory (k), { "drums", "kit", "drummer", "beat" }, [k, changes] (ChannelDef& c) {
                           for (int i = 0; i < drummer::paramCount; ++i)
                               drummer::setValue (c, i, drummer::defaultValue (i));
                           drummer::setValue (c, dp::kit, (float) k);
                           for (const auto& [index, v] : changes)
                               drummer::setValue (c, index, v);
                       } };
    };
    std::vector<Preset> out;
    for (int k = 0; k < 12; ++k)
        out.push_back (make (drummer::kitName (k), k));
    // a kit with a sound and a way of playing of its own
    out.push_back (make ("Phonk Blown Out", 0, { { dp::drive, 60.0f }, { dp::punch, 35.0f }, { dp::intensity, 90.0f }, { dp::volume, -1.0f } }));
    out.push_back (make ("Phonk Memphis", 0, { { dp::tune, -3.0f }, { dp::room, 22.0f }, { dp::complexity, 30.0f }, { dp::swing, 25.0f } }));
    out.push_back (make ("Plugg Dreams", 1, { { dp::room, 30.0f }, { dp::width, 130.0f }, { dp::intensity, 45.0f }, { dp::swing, 20.0f } }));
    out.push_back (make ("Rage Stadium", 2, { { dp::drive, 35.0f }, { dp::room, 35.0f }, { dp::intensity, 95.0f }, { dp::fills, 75.0f }, { dp::volume, -2.0f } }));
    out.push_back (make ("Garage Shuffle", 3, { { dp::swing, 62.0f }, { dp::complexity, 70.0f }, { dp::feel, 50.0f } }));
    out.push_back (make ("Amapiano Late Night", 4, { { dp::complexity, 75.0f }, { dp::feel, 60.0f }, { dp::intensity, 50.0f }, { dp::room, 18.0f } }));
    out.push_back (make ("Reggaeton Club", 5, { { dp::punch, 45.0f }, { dp::drive, 20.0f }, { dp::intensity, 85.0f } }));
    out.push_back (make ("Liquid Drum & Bass", 6, { { dp::intensity, 50.0f }, { dp::room, 25.0f }, { dp::feel, 45.0f }, { dp::complexity, 65.0f } }));
    out.push_back (make ("Jungle Rinse", 6, { { dp::complexity, 95.0f }, { dp::fills, 90.0f }, { dp::drive, 30.0f }, { dp::tune, 2.0f } }));
    out.push_back (make ("Hyperpop Glitch", 7, { { dp::complexity, 90.0f }, { dp::decay, 45.0f }, { dp::fills, 100.0f }, { dp::volume, 3.0f } }));
    out.push_back (make ("Bhangra Party", 8, { { dp::intensity, 90.0f }, { dp::complexity, 75.0f }, { dp::swing, 30.0f }, { dp::fills, 70.0f }, { dp::volume, -2.5f } }));
    out.push_back (make ("Persian Wedding", 9, { { dp::complexity, 85.0f }, { dp::intensity, 85.0f }, { dp::fills, 80.0f }, { dp::room, 20.0f }, { dp::volume, -2.5f } }));
    out.push_back (make ("Daf Meditation", 9, { { dp::complexity, 15.0f }, { dp::intensity, 40.0f }, { dp::room, 55.0f }, { dp::fills, 10.0f } }));
    out.push_back (make ("Toronto Slow Jam", 10, { { dp::complexity, 25.0f }, { dp::room, 28.0f }, { dp::intensity, 45.0f }, { dp::feel, 55.0f } }));
    // Scattah Studio 0.9 (after the ones above: a preset's place in the list stays)
    for (int k = 12; k < drummer::kitCount; ++k)
        out.push_back (make (drummer::kitName (k), k));
    out.push_back (make ("Boom Bap Basement", 12, { { dp::drive, 25.0f }, { dp::swing, 55.0f }, { dp::feel, 60.0f }, { dp::tune, -2.0f } }));
    out.push_back (make ("West Coast Lowrider", 13, { { dp::swing, 30.0f }, { dp::feel, 45.0f }, { dp::intensity, 55.0f } }));
    out.push_back (make ("Melodic Trap Radio", 14, { { dp::intensity, 85.0f }, { dp::complexity, 65.0f }, { dp::punch, 25.0f } }));
    out.push_back (make ("Mad World Arena", 15, { { dp::room, 50.0f }, { dp::drive, 25.0f }, { dp::intensity, 95.0f }, { dp::fills, 80.0f }, { dp::volume, -2.0f } }));
    out.push_back (make ("Space R&B After Hours", 16, { { dp::room, 40.0f }, { dp::complexity, 30.0f }, { dp::intensity, 45.0f }, { dp::tune, -2.0f } }));
    out.push_back (make ("Midnight 80s Drive", 17, { { dp::intensity, 90.0f }, { dp::room, 25.0f }, { dp::fills, 70.0f } }));
    out.push_back (make ("Deep House Sunrise", 18, { { dp::complexity, 35.0f }, { dp::intensity, 45.0f }, { dp::room, 30.0f } }));
    out.push_back (make ("Tech House Warehouse", 19, { { dp::drive, 30.0f }, { dp::intensity, 90.0f }, { dp::complexity, 70.0f }, { dp::volume, -1.0f } }));
    out.push_back (make ("Afro House Ceremony", 20, { { dp::complexity, 80.0f }, { dp::feel, 55.0f }, { dp::room, 28.0f } }));
    out.push_back (make ("Drill Night Shift", 21, { { dp::complexity, 70.0f }, { dp::intensity, 85.0f }, { dp::tune, -1.0f } }));
    return out;
}
} // namespace banks
} // namespace lynx
