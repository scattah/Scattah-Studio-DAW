#pragma once

// Scattah Studio 1.1: Bassbox, Scattah's bass amp, made for 808s and bass lines. A clean DI path and an amp path (a
// preamp that drives into an asymmetric clipper, a bass / mid / treble tone stack with a sweepable mid, and one of two
// cabinet voicings) blended together, then a sub shelf so the low end stays big after the drive. Written for Scattah;
// cookbook biquads, no allocation, audio-thread safe.

#include <algorithm>
#include <array>
#include <cmath>

namespace lynx::bassbox
{
enum Param { gain, bass, mid, midFreq, treble, cab, blend, sub, output, count };

inline double driveGain (float v) noexcept { return 1.0 + 59.0 * (double) v * (double) v; } // ×1 … ×60
inline double toneDb (float v) noexcept { return ((double) v - 0.5) * 24.0; }               // −12 … +12 dB
inline double midHz (float v) noexcept { return 200.0 * std::pow (15.0, (double) v); }      // 200 Hz … 3 kHz
inline int cabOf (float v) noexcept { return std::clamp ((int) std::lround (v * 2.0f), 0, 2); } // 0 Off, 1 Tight 4x10, 2 Deep 1x15
inline double subDb (float v) noexcept { return 12.0 * (double) v; }                        // 0 … +12 dB under 60 Hz
inline double outputDb (float v) noexcept { return -18.0 + 24.0 * (double) v; }             // −18 … +6 dB

struct Biquad
{
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
    std::array<double, 2> z1 {}, z2 {};
    double run (int c, double x) noexcept
    {
        const double y = b0 * x + z1[(std::size_t) c];
        z1[(std::size_t) c] = b1 * x - a1 * y + z2[(std::size_t) c];
        z2[(std::size_t) c] = b2 * x - a2 * y;
        return y;
    }
    void clear() noexcept { z1 = {}; z2 = {}; }
    // RBJ cookbook: 0 peak, 1 low shelf, 2 high shelf, 3 low pass, 4 high pass
    void set (int type, double f, double sr, double db, double q) noexcept
    {
        const double A = std::pow (10.0, db / 40.0), w = 2.0 * 3.14159265358979 * std::min (f, sr * 0.45) / sr, c = std::cos (w), s = std::sin (w);
        const double alpha = s / (2.0 * q), sq = 2.0 * std::sqrt (A) * alpha;
        double B0, B1, B2, A0, A1, A2;
        switch (type)
        {
            case 0: B0 = 1 + alpha * A; B1 = -2 * c; B2 = 1 - alpha * A; A0 = 1 + alpha / A; A1 = -2 * c; A2 = 1 - alpha / A; break;
            case 1: B0 = A * ((A + 1) - (A - 1) * c + sq); B1 = 2 * A * ((A - 1) - (A + 1) * c); B2 = A * ((A + 1) - (A - 1) * c - sq);
                    A0 = (A + 1) + (A - 1) * c + sq; A1 = -2 * ((A - 1) + (A + 1) * c); A2 = (A + 1) + (A - 1) * c - sq; break;
            case 2: B0 = A * ((A + 1) + (A - 1) * c + sq); B1 = -2 * A * ((A - 1) + (A + 1) * c); B2 = A * ((A + 1) + (A - 1) * c - sq);
                    A0 = (A + 1) - (A - 1) * c + sq; A1 = 2 * ((A - 1) - (A + 1) * c); A2 = (A + 1) - (A - 1) * c - sq; break;
            case 3: B0 = (1 - c) / 2; B1 = 1 - c; B2 = (1 - c) / 2; A0 = 1 + alpha; A1 = -2 * c; A2 = 1 - alpha; break;
            default: B0 = (1 + c) / 2; B1 = -(1 + c); B2 = (1 + c) / 2; A0 = 1 + alpha; A1 = -2 * c; A2 = 1 - alpha; break;
        }
        b0 = B0 / A0; b1 = B1 / A0; b2 = B2 / A0; a1 = A1 / A0; a2 = A2 / A0;
    }
};

class Engine
{
public:
    void prepare (double rate) noexcept { sr = rate > 0 ? rate : 44100.0; last = {}; last.fill (-1.0f); reset(); }
    void reset() noexcept { for (auto* b : all()) b->clear(); }
    int tail() const noexcept { return (int) (sr * 0.02); }

    void process (float* l, float* r, int n, const float* p) noexcept
    {
        update (p);
        const double pre = driveGain (p[gain]), makeup = 1.0 / std::sqrt (pre) * 1.4;
        const double di = (double) p[blend], out = std::pow (10.0, outputDb (p[output]) / 20.0);
        const int c = cabOf (p[cab]);
        float* io[2] = { l, r };
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < n; ++i)
            {
                const double x = (double) io[ch][i];
                // the amp: a high pass, the drive (a little asymmetric, for the even harmonics 808s love), the tone stack
                double a = hp.run (ch, x) * pre;
                a = (std::tanh (a + 0.15) - std::tanh (0.15)) * makeup;
                a = toneBass.run (ch, a); a = toneMid.run (ch, a); a = toneTreble.run (ch, a);
                if (c > 0) { a = cabLow.run (ch, a); a = cabBody.run (ch, a); a = cabCut.run (ch, a); }
                double y = a * (1.0 - di) + x * di;
                y = subShelf.run (ch, y);
                io[ch][i] = (float) (y * out);
            }
    }

private:
    double sr = 44100.0;
    Biquad hp, toneBass, toneMid, toneTreble, cabLow, cabBody, cabCut, subShelf;
    std::array<float, count> last {};
    std::array<Biquad*, 8> all() noexcept { return { &hp, &toneBass, &toneMid, &toneTreble, &cabLow, &cabBody, &cabCut, &subShelf }; }

    void update (const float* p) noexcept
    {
        bool changed = false;
        for (int k = 0; k < count; ++k) changed = changed || p[k] != last[(std::size_t) k];
        if (! changed) return;
        for (int k = 0; k < count; ++k) last[(std::size_t) k] = p[k];
        hp.set (4, 28.0, sr, 0.0, 0.707);
        toneBass.set (1, 100.0, sr, toneDb (p[bass]), 0.7);
        toneMid.set (0, midHz (p[midFreq]), sr, toneDb (p[mid]), 0.9);
        toneTreble.set (2, 2500.0, sr, toneDb (p[treble]), 0.7);
        const int c = cabOf (p[cab]);
        // the cabinets: a tight 4x10 (punchy upper bass, rolled off at 5 kHz) and a deep 1x15 (big lows, dark)
        cabLow.set (3, c == 2 ? 2600.0 : 5000.0, sr, 0.0, 0.9);
        cabBody.set (0, c == 2 ? 80.0 : 140.0, sr, c == 2 ? 4.0 : 3.0, 1.1);
        cabCut.set (0, c == 2 ? 600.0 : 900.0, sr, -3.5, 1.4);
        subShelf.set (1, 60.0, sr, subDb (p[sub]), 0.7);
    }
};
} // namespace lynx::bassbox
