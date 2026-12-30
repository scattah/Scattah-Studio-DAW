#pragma once

// Scattah Studio 1.3: Stepper, Scattah's step effect. Sixteen steps in time with the song, each with a level, a filter
// position and a pan, from one of twelve patterns: trance gates, half-time chops, filter walks, ping-pong pans. Gate
// sets how deep the level steps go, Filter how far the low pass follows the steps (with Resonance), Pan how wide the
// steps throw, Smooth how soft each step's edge is, Swing pushes the off steps late. The steps follow the song's
// position while it plays, so step 1 is always on the bar. Written for Scattah: a TPT state-variable low pass, no
// allocation, audio-thread safe.

#include <algorithm>
#include <array>
#include <cmath>

namespace lynx::stepper
{
enum Param { pattern, rate, gate, smooth, filter, resonance, pan, swing, mix, output, count };

struct Pattern
{
    const char* name;
    std::array<float, 16> level, cutoff, pan;
};
// level 0 … 1, cutoff 0 (dark) … 1 (open), pan -1 … 1
constexpr std::array<Pattern, 12> patterns { {
    { "Trance gate", { 1,0,1,0, 1,0,1,1, 1,0,1,0, 1,0,1,1 }, { 1,1,1,1, 1,1,1,1, 1,1,1,1, 1,1,1,1 }, { 0,0,0,0, 0,0,0,0, 0,0,0,0, 0,0,0,0 } },
    { "Offbeat", { 0,0,1,0, 0,0,1,0, 0,0,1,0, 0,0,1,1 }, { 1,1,1,1, 1,1,1,1, 1,1,1,1, 1,1,1,1 }, { 0,0,0,0, 0,0,0,0, 0,0,0,0, 0,0,0,0 } },
    { "Half chop", { 1,1,1,0, 0,0,1,0, 1,1,0,0, 1,0,1,0 }, { 1,1,1,1, 1,1,1,1, 1,1,1,1, 1,1,1,1 }, { 0,0,0,0, 0,0,0,0, 0,0,0,0, 0,0,0,0 } },
    { "Stutter", { 1,1,1,1, 1,0,1,0, 1,0.6f,1,0.6f, 1,0,0,0 }, { 1,1,1,1, 1,1,1,1, 1,1,1,1, 1,1,1,1 }, { 0,0,0,0, 0,0,0,0, 0,0,0,0, 0,0,0,0 } },
    { "Filter walk", { 1,1,1,1, 1,1,1,1, 1,1,1,1, 1,1,1,1 }, { 0.1f,0.2f,0.3f,0.4f, 0.5f,0.6f,0.7f,0.8f, 0.9f,0.8f,0.7f,0.6f, 0.5f,0.4f,0.3f,0.2f }, { 0,0,0,0, 0,0,0,0, 0,0,0,0, 0,0,0,0 } },
    { "Acid steps", { 1,0.7f,1,0.7f, 1,0.7f,1,1, 1,0.7f,1,0.7f, 1,1,0.7f,1 }, { 0.2f,0.6f,0.3f,0.9f, 0.2f,0.5f,1,0.4f, 0.2f,0.7f,0.3f,0.9f, 0.6f,0.2f,0.8f,1 }, { 0,0,0,0, 0,0,0,0, 0,0,0,0, 0,0,0,0 } },
    { "Ping pong", { 1,0,1,0, 1,0,1,0, 1,0,1,0, 1,0,1,0 }, { 1,1,1,1, 1,1,1,1, 1,1,1,1, 1,1,1,1 }, { -1,0,1,0, -1,0,1,0, -1,0,1,0, -1,0,1,0 } },
    { "Wide chop", { 1,1,0,1, 1,0,1,1, 0,1,1,0, 1,1,0,1 }, { 1,1,1,1, 1,1,1,1, 1,1,1,1, 1,1,1,1 }, { -0.8f,0.8f,0,-0.4f, 0.4f,0,-0.8f,0.8f, 0,0.6f,-0.6f,0, 0.8f,-0.8f,0,0.3f } },
    { "Pump", { 0.2f,0.5f,0.8f,1, 0.2f,0.5f,0.8f,1, 0.2f,0.5f,0.8f,1, 0.2f,0.5f,0.8f,1 }, { 1,1,1,1, 1,1,1,1, 1,1,1,1, 1,1,1,1 }, { 0,0,0,0, 0,0,0,0, 0,0,0,0, 0,0,0,0 } },
    { "Tape dips", { 1,1,1,1, 1,1,1,0.3f, 1,1,1,1, 1,1,0.4f,0.1f }, { 1,1,1,1, 1,1,1,0.4f, 1,1,1,1, 1,1,0.5f,0.2f }, { 0,0,0,0, 0,0,0,0, 0,0,0,0, 0,0,0,0 } },
    { "Rise", { 0.3f,0.35f,0.4f,0.45f, 0.5f,0.55f,0.6f,0.65f, 0.7f,0.75f,0.8f,0.85f, 0.9f,0.95f,1,1 }, { 0.05f,0.1f,0.15f,0.2f, 0.3f,0.35f,0.4f,0.5f, 0.55f,0.6f,0.7f,0.75f, 0.8f,0.9f,0.95f,1 }, { 0,0,0,0, 0,0,0,0, 0,0,0,0, 0,0,0,0 } },
    { "Morse", { 1,0,1,1, 0,1,0,0, 1,1,1,0, 1,0,1,0 }, { 0.8f,1,0.6f,0.6f, 1,0.9f,1,1, 0.5f,0.5f,0.5f,1, 0.9f,1,0.7f,1 }, { 0.3f,0,-0.3f,-0.3f, 0,0.5f,0,0, -0.5f,-0.5f,-0.5f,0, 0.4f,0,-0.4f,0 } },
} };

struct Rate { const char* name; double beats; };
constexpr std::array<Rate, 5> rates { { { "1/8", 0.5 }, { "1/16", 0.25 }, { "1/32", 0.125 }, { "1/8T", 1.0 / 3.0 }, { "1/16T", 1.0 / 6.0 } } };

inline int patternOf (float v) noexcept { return std::clamp ((int) std::lround (v * (float) (patterns.size() - 1)), 0, (int) patterns.size() - 1); }
inline int rateOf (float v) noexcept { return std::clamp ((int) std::lround (v * (float) (rates.size() - 1)), 0, (int) rates.size() - 1); }
inline double smoothMs (float v) noexcept { return 0.5 * std::pow (80.0, (double) v); } // 0.5 … 40 ms
inline double cutoffHz (double v) noexcept { return 120.0 * std::pow (150.0, std::clamp (v, 0.0, 1.0)); } // 120 Hz … 18 kHz
inline double q (float v) noexcept { return 0.6 + 5.4 * (double) v * (double) v; } // 0.6 … 6
inline double swingAmount (float v) noexcept { return 0.33 * (double) v; } // off steps up to a third of a step late
inline double outputDb (float v) noexcept { return -18.0 + 24.0 * (double) v; }

class Engine
{
public:
    void prepare (double rate) noexcept { sr = rate > 0 ? rate : 44100.0; reset(); }
    void reset() noexcept
    {
        for (auto& s : sides) s = {};
        beat = 0.0; lev = 1.0; cut = 1.0; pn = 0.0; shown = 0;
    }
    int tail() const noexcept { return (int) (sr * 0.05); }
    int step() const noexcept { return shown; } // the step playing (0 … 15), for the panel

    // the song's position at the start of the block (in beats) while it plays
    void setPosition (double beats, bool playing) noexcept { if (playing) { beat = beats; following = true; } else following = false; }

    void process (float* l, float* r, int n, const float* p, double bpm) noexcept
    {
        const auto& pat = patterns[(std::size_t) patternOf (p[pattern])];
        const double stepBeats = rates[(std::size_t) rateOf (p[rate])].beats;
        const double perSample = (bpm > 0 ? bpm : 120.0) / 60.0 / sr;
        const double g = (double) p[gate], f = (double) p[filter], wide = (double) p[pan], sw = swingAmount (p[swing]);
        const double res = q (p[resonance]), wet = (double) p[mix], outGain = std::pow (10.0, outputDb (p[output]) / 20.0);
        const double k = std::exp (-1.0 / (smoothMs (p[smooth]) * 0.001 * sr));
        for (int i = 0; i < n; ++i)
        {
            // which step: the off steps start late by the swing
            const double pos = beat / stepBeats;
            const auto whole = (long long) std::floor (pos);
            double frac = pos - (double) whole;
            int s = (int) (((whole % 16) + 16) % 16);
            if (s % 2 == 1 && frac < sw) s = (s + 15) % 16; // (still the step before, until the swing has passed)
            shown = s;
            const double wantLevel = 1.0 - g * (1.0 - (double) pat.level[(std::size_t) s]);
            const double wantCut = 1.0 - f * (1.0 - (double) pat.cutoff[(std::size_t) s]);
            const double wantPan = wide * (double) pat.pan[(std::size_t) s];
            lev = wantLevel + k * (lev - wantLevel);
            cut = wantCut + k * (cut - wantCut);
            pn = wantPan + k * (pn - wantPan);
            const double hz = std::min (cutoffHz (cut), sr * 0.45);
            const double gg = std::tan (3.14159265358979 * hz / sr), kk = 1.0 / res;
            const double a1 = 1.0 / (1.0 + gg * (gg + kk)), a2 = gg * a1, a3 = gg * a2;
            const double panL = std::sqrt (0.5 * (1.0 - pn)) * std::sqrt (2.0), panR = std::sqrt (0.5 * (1.0 + pn)) * std::sqrt (2.0);
            float* io[2] { l, r };
            for (int c = 0; c < 2; ++c)
            {
                auto& st = sides[(std::size_t) c];
                const double x = io[c][i];
                double y = x;
                if (f > 0.001) // the low pass only when the steps move it
                {
                    const double v3 = x - st.ic2, v1 = a1 * st.ic1 + a2 * v3, v2 = st.ic2 + a2 * st.ic1 + a3 * v3;
                    st.ic1 = 2.0 * v1 - st.ic1; st.ic2 = 2.0 * v2 - st.ic2;
                    y = v2 / std::sqrt (std::max (1.0, res * 0.6)); // (the resonance's peak, brought back toward the dry level)
                }
                y *= lev * (c == 0 ? panL : panR);
                io[c][i] = (float) ((wet * y + (1.0 - wet) * x) * outGain);
            }
            beat += perSample;
        }
        (void) following;
    }

private:
    struct Side { double ic1 = 0.0, ic2 = 0.0; };
    std::array<Side, 2> sides;
    double sr = 44100.0, beat = 0.0, lev = 1.0, cut = 1.0, pn = 0.0;
    bool following = false;
    int shown = 0;
};
} // namespace lynx::stepper
