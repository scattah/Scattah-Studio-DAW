#pragma once

// Rotary Speaker (Scattah Studio 0.8): Scattah's own rotating speaker cabinet. A tube-style preamp, an 800 Hz crossover,
// a treble horn and a bass drum that each spin with their own weight (the horn answers Slow / Fast in about a second, the
// drum takes a few), heard by two microphones. The Doppler shift, the level and the brightness of each rotor all come from
// one piece of geometry: where the rotor points and how far it is from each microphone. Before it, an organ-style scanner
// vibrato / chorus (V1-V3, C1-C3).
//
// Written for Scattah Studio from the physics; header-only DSP, no allocation.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace lynx::rotary
{
enum Param { speed, slowRate, fastRate, accel, drive, balance, distance, width, vibrato, mix, count };
inline int speedOf (float v) noexcept { return std::clamp ((int) std::lround ((double) v * 2.0), 0, 2); } // 0 slow, 1 stop, 2 fast
inline double slowHz (float v) noexcept { return 0.3 + 1.4 * std::clamp ((double) v, 0.0, 1.0); }
inline double fastHz (float v) noexcept { return 4.0 + 5.0 * std::clamp ((double) v, 0.0, 1.0); }
inline double driveDb (float v) noexcept { return 30.0 * std::clamp ((double) v, 0.0, 1.0); }
inline double metres (float v) noexcept { return 0.25 + 1.25 * std::clamp ((double) v, 0.0, 1.0); }
inline double seconds (float v) noexcept { return 0.25 * std::pow (12.0, std::clamp ((double) v, 0.0, 1.0)); } // the horn's run-up
inline constexpr const char* vibratoNames[] { "Off", "V1", "V2", "V3", "C1", "C2", "C3" };
inline int vibratoOf (float v) noexcept { return std::clamp ((int) std::lround ((double) v * 6.0), 0, 6); }

class Engine
{
public:
    void prepare (double sampleRate) noexcept
    {
        rate = sampleRate > 0.0 ? sampleRate : 48000.0;
        for (int i = 0; i < 2; ++i) // two Butterworth halves each way: a 4th-order Linkwitz-Riley crossover
        {
            low[i].lowPass (rate, 800.0);
            high[i].highPass (rate, 800.0);
        }
        reset();
    }
    void reset() noexcept
    {
        for (auto& d : lines) d.fill (0.0f);
        write = 0;
        for (auto& b : low) b.reset();
        for (auto& b : high) b.reset();
        shade.fill (0.0);
        hornHz = drumHz = -1.0;
        scan = 0.0;
        dcIn = dcOut = 0.0;
        cur = -1.0;
    }
    int tail() const noexcept { return (int) (0.06 * rate); }

    void process (float* l, float* r, int n, const float* p) noexcept
    {
        const auto which = speedOf (p[speed]);
        const auto target = which == 0 ? slowHz (p[slowRate]) : which == 2 ? fastHz (p[fastRate]) : 0.0;
        if (hornHz < 0.0)
        {
            hornHz = target;
            drumHz = target * drumRatio;
        }
        const auto up = seconds (p[accel]);
        const auto hornK = 1.0 - std::exp (-1.0 / (up * (which == 2 ? 0.35 : 0.5) * rate));
        const auto drumK = 1.0 - std::exp (-1.0 / (up * (which == 2 ? 1.5 : 1.8) * rate));
        const auto gain = std::pow (10.0, driveDb (p[drive]) / 20.0), makeup = 1.0 / std::pow (gain, 0.48);
        const auto dist = metres (p[distance]);
        const auto spread = std::clamp ((double) p[width], 0.0, 1.0) * 0.5 * 3.14159265358979323846; // each microphone's angle
        const auto hornLevel = std::min (1.0, 2.0 * (double) p[balance]) * 1.15, drumLevel = std::min (1.0, 2.0 * (1.0 - (double) p[balance])) * 1.05;
        const auto vib = vibratoOf (p[vibrato]);
        const auto wetTarget = std::clamp ((double) p[mix], 0.0, 1.0);
        if (cur < 0.0) cur = wetTarget;
        for (int i = 0; i < n; ++i)
        {
            cur += (wetTarget - cur) * 0.002;
            double x = 0.5 * ((double) l[i] + r[i]);
            // the scanner vibrato: a short delay swept at 6.9 Hz; the C positions keep half of the straight sound
            lines[0][(std::size_t) write] = (float) x;
            if (vib > 0)
            {
                const auto depth = (((vib - 1) % 3) + 1) * 0.00019 * rate;
                const auto tri = scan < 0.5 ? 4.0 * scan - 1.0 : 3.0 - 4.0 * scan;
                const auto swept = read (0, 2.0 + depth * (1.0 + tri * (1.5 - 0.5 * tri * tri)));
                x = vib > 3 ? 0.62 * (x + swept) : swept;
            }
            scan += 6.9 / rate;
            if (scan >= 1.0) scan -= 1.0;
            // the preamp: a tube's lopsided bend, then its DC taken out
            const auto u = x * gain + 0.12;
            const auto bent = (u / std::sqrt (1.0 + u * u) - 0.11914522061843064) * makeup;
            const auto clean = gain <= 1.0001 ? x : bent;
            dcOut = clean - dcIn + 0.9995 * dcOut;
            dcIn = clean;
            const auto y = dcOut;
            lines[1][(std::size_t) write] = (float) high[1].tick (high[0].tick (y));
            lines[2][(std::size_t) write] = (float) low[1].tick (low[0].tick (y));

            hornHz += (target - hornHz) * hornK;
            drumHz += (target * drumRatio - drumHz) * drumK;
            hornAngle += hornHz / rate;
            drumAngle -= drumHz / rate; // (the two turn opposite ways)
            if (hornAngle >= 1.0) hornAngle -= 1.0;
            if (drumAngle < 0.0) drumAngle += 1.0;

            double out[2];
            for (int m = 0; m < 2; ++m)
            {
                const auto mic = m == 0 ? -spread : spread;
                out[m] = rotor (1, m, hornAngle * twoPi - mic, 0.19, dist, 0.62, 2200.0) * hornLevel
                         + rotor (2, 2 + m, drumAngle * twoPi - mic, 0.16, dist, 0.30, 500.0) * drumLevel;
            }
            write = (write + 1) & (lineSize - 1);
            l[i] = (float) (l[i] * (1.0 - cur) + out[0] * cur);
            r[i] = (float) (r[i] * (1.0 - cur) + out[1] * cur);
        }
        for (auto& s : shade)
            if (std::abs (s) < 1.0e-20) s = 0.0;
        if (std::abs (dcOut) < 1.0e-20) dcOut = 0.0;
    }
    double hornPhase() const noexcept { return hornAngle; }
    double drumPhase() const noexcept { return drumAngle; }
    double hornSpeed() const noexcept { return std::max (0.0, hornHz); }

private:
    static constexpr double twoPi = 6.283185307179586, drumRatio = 0.88;
    static constexpr int lineSize = 8192;
    struct Biquad
    {
        double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
        void lowPass (double sr, double hz) noexcept { make (sr, hz, true); }
        void highPass (double sr, double hz) noexcept { make (sr, hz, false); }
        void make (double sr, double hz, bool lowSide) noexcept
        {
            const auto w = twoPi * hz / sr, a = std::sin (w) / (2.0 * 0.7071067811865476), c = std::cos (w), a0 = 1.0 + a;
            b1 = (lowSide ? 1.0 - c : -(1.0 + c)) / a0;
            b0 = b2 = std::abs (b1) * 0.5;
            a1 = -2.0 * c / a0;
            a2 = (1.0 - a) / a0;
        }
        double tick (double x) noexcept
        {
            const auto y = b0 * x + z1;
            z1 = b1 * x - a1 * y + z2;
            z2 = b2 * x - a2 * y;
            if (std::abs (z1) < 1.0e-25) z1 = 0.0;
            if (std::abs (z2) < 1.0e-25) z2 = 0.0;
            return y;
        }
        void reset() noexcept { z1 = z2 = 0.0; }
    };
    double read (int line, double d) const noexcept
    {
        d = std::clamp (d, 1.0, (double) lineSize - 4.0);
        const auto whole = (int) d;
        const auto t = d - whole;
        const auto& b = lines[(std::size_t) line];
        const auto at = [&] (int back) { return (double) b[(std::size_t) ((write - back) & (lineSize - 1))]; };
        const auto ym1 = at (whole - 1), y0 = at (whole), y1 = at (whole + 1), y2 = at (whole + 2);
        const auto c1 = 0.5 * (y1 - ym1), c2 = ym1 - 2.5 * y0 + 2.0 * y1 - 0.5 * y2, c3 = 0.5 * (y2 - ym1) + 1.5 * (y0 - y1);
        return ((c3 * t + c2) * t + c1) * t + y0;
    }
    // one rotor at one microphone: `angle` 0 = pointing straight at it
    double rotor (int line, int k, double angle, double radius, double dist, double directional, double darkHz) noexcept
    {
        const auto c = std::cos (angle);
        const auto path = std::sqrt (dist * dist + radius * radius - 2.0 * dist * radius * c);
        const auto nearest = dist - radius;
        const auto y = read (line, 2.0 + (path - nearest) / 343.0 * rate);
        // turned away: quieter and darker (the sound comes round the mouth's edge and off the cabinet)
        const auto facing = 0.5 + 0.5 * c;
        const auto hz = darkHz * std::exp2 (3.2 * facing);
        const auto w = 1.0 - std::exp (-twoPi * std::min (hz, 0.45 * rate) / rate);
        auto& s = shade[(std::size_t) k];
        s += (y - s) * w;
        return s * (1.0 - directional + directional * facing) * (nearest / path) * 1.25;
    }

    double rate = 48000.0;
    std::array<std::array<float, lineSize>, 3> lines {};
    int write = 0;
    Biquad low[2], high[2];
    std::array<double, 4> shade {};
    double hornAngle = 0.0, drumAngle = 0.0, hornHz = -1.0, drumHz = -1.0, scan = 0.0, dcIn = 0.0, dcOut = 0.0, cur = -1.0;
};
} // namespace lynx::rotary
