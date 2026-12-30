#pragma once

// Scattah Studio 1.1: Howl, Scattah's fuzz-wah. A resonant wah filter swept by how hard you play (Auto), by a pedal
// position you set or automate (Pedal), or by an LFO in time with the song (LFO), with a fuzz before or after it.
// Written for Scattah: a TPT state-variable filter for the wah, an asymmetric soft clipper with a tone filter for the
// fuzz, an envelope follower on the summed input so both sides sweep together. No allocation, audio-thread safe.

#include <algorithm>
#include <array>
#include <cmath>

namespace lynx::howl
{
enum Param { mode, pedal, sensitivity, rate, low, high, resonance, fuzz, tone, order, mix, output, count };

inline int modeOf (float v) noexcept { return std::clamp ((int) std::lround (v * 2.0f), 0, 2); }  // 0 Auto, 1 Pedal, 2 LFO
inline double lowHz (float v) noexcept { return 200.0 * std::pow (6.0, (double) v); }          // 200 Hz … 1.2 kHz
inline double highHz (float v) noexcept { return 1000.0 * std::pow (4.0, (double) v); }        // 1 … 4 kHz
inline double q (float v) noexcept { return 0.8 + 11.2 * (double) v * (double) v; }             // 0.8 … 12
inline double toneHz (float v) noexcept { return 900.0 * std::pow (14.0, (double) v); }        // 0.9 … 12.6 kHz
inline double outputDb (float v) noexcept { return -18.0 + 24.0 * (double) v; }                // -18 … +6 dB
// the LFO rate: a note value in time with the song
struct Rate { const char* name; double beats; };
constexpr std::array<Rate, 8> rates { { { "4 bars", 16.0 }, { "2 bars", 8.0 }, { "1 bar", 4.0 }, { "1/2", 2.0 }, { "1/4", 1.0 }, { "1/8", 0.5 }, { "1/16", 0.25 }, { "1/8T", 1.0 / 3.0 } } };
inline int rateOf (float v) noexcept { return std::clamp ((int) std::lround (v * (float) (rates.size() - 1)), 0, (int) rates.size() - 1); }

class Engine
{
public:
    void prepare (double rate) noexcept { sr = rate > 0 ? rate : 44100.0; reset(); }
    void reset() noexcept
    {
        for (auto& s : sides) s = {};
        env = 0.0; phase = 0.0; pos = 0.0;
    }
    int tail() const noexcept { return (int) (sr * 0.05); }
    double position() const noexcept { return pos; } // where the wah is (0 heel … 1 toe), for the panel

    void process (float* l, float* r, int n, const float* p, double bpm) noexcept
    {
        const int m = modeOf (p[mode]);
        const double lo = lowHz (p[low]), hi = std::max (lo * 1.05, highHz (p[high])), res = q (p[resonance]);
        const double drive = (double) p[fuzz], wet = (double) p[mix], gain = std::pow (10.0, outputDb (p[output]) / 20.0);
        const bool fuzzFirst = p[order] < 0.5f;
        const double att = std::exp (-1.0 / (0.004 * sr)), rel = std::exp (-1.0 / (0.15 * sr));
        const double sens = 1.0 + 14.0 * (double) p[sensitivity] * (double) p[sensitivity];
        const double lfoHz = (bpm > 0 ? bpm : 120.0) / 60.0 / rates[(std::size_t) rateOf (p[rate])].beats;
        const double smooth = std::exp (-1.0 / (0.006 * sr));
        // the fuzz: pre gain 1 … 80, a little bias for even harmonics, and its level brought back down
        const double pre = 1.0 + 79.0 * drive * drive, bias = 0.18 * drive, makeup = 1.0 / std::sqrt (pre) * (1.0 + 0.6 * drive);
        const double toneG = std::tan (3.14159265358979 * std::min (toneHz (p[tone]), sr * 0.45) / sr), toneA = toneG / (1.0 + toneG);
        auto fuzzIt = [&] (double x, Side& s) {
            if (drive <= 0.001) return x;
            double y = std::tanh (x * pre + bias) - std::tanh (bias);
            s.tone += toneA * (y - s.tone); // one-pole tone filter after the clipper
            return s.tone * makeup;
        };
        for (int i = 0; i < n; ++i)
        {
            const double x = 0.5 * ((double) l[i] + (double) r[i]);
            const double a = std::abs (x);
            env = a > env ? att * env + (1.0 - att) * a : rel * env + (1.0 - rel) * a;
            double target = m == 1 ? (double) p[pedal] : m == 2 ? 0.5 + 0.5 * std::sin (phase * 6.283185307179586) : std::min (1.0, env * sens);
            if (m == 2) { phase += lfoHz / sr; if (phase >= 1.0) phase -= 1.0; }
            pos = smooth * pos + (1.0 - smooth) * target;
            const double f = lo * std::pow (hi / lo, pos);
            const double g = std::tan (3.14159265358979 * std::min (f, sr * 0.45) / sr), k = 1.0 / res;
            const double a1 = 1.0 / (1.0 + g * (g + k)), a2 = g * a1, a3 = g * a2;
            float* io[2] = { l + i, r + i };
            for (int c = 0; c < 2; ++c)
            {
                auto& s = sides[(std::size_t) c];
                const double dry = (double) *io[c];
                double v = fuzzFirst ? fuzzIt (dry, s) : dry;
                // TPT state-variable filter: the wah is its band pass, with a little low pass under it for body
                const double v3 = v - s.ic2, v1 = a1 * s.ic1 + a2 * v3, v2 = s.ic2 + a2 * s.ic1 + a3 * v3;
                s.ic1 = 2.0 * v1 - s.ic1; s.ic2 = 2.0 * v2 - s.ic2;
                double w = v1 * (1.0 + 0.35 * res / 4.0) + 0.2 * v2;
                if (! fuzzFirst) w = fuzzIt (w, s);
                *io[c] = (float) ((dry * (1.0 - wet) + w * wet) * gain);
            }
        }
    }

private:
    struct Side { double ic1 = 0, ic2 = 0, tone = 0; };
    std::array<Side, 2> sides {};
    double sr = 44100.0, env = 0.0, phase = 0.0, pos = 0.0;
};
} // namespace lynx::howl
