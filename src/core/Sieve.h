#pragma once

// Scattah Studio 1.3: Sieve, Scattah's spectral gate. The sound is split into 512 frequency bands (a 1024-point FFT,
// 75 % overlap) and each band is gated on its own: a band under the threshold is turned down by Depth, with its own
// attack and release, so noise and room between the notes go while the notes stay whole. Tilt leans the threshold
// across the spectrum (dB per octave around 1 kHz), Low and High leave the bands outside them untouched, and Invert
// keeps only what is quiet (ghostly, reverb-only textures). Both sides are gated together, from their sum.
// Written for Scattah: its own radix-2 FFT, no allocation after prepare, audio-thread safe. Latency: 1024 samples.

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <vector>

namespace lynx::sieve
{
enum Param { threshold, depth, attack, release, tilt, low, high, invert, mix, output, count };

inline double thresholdDb (float v) noexcept { return -80.0 + 80.0 * (double) v; }        // -80 … 0 dB
inline double depthDb (float v) noexcept { return -90.0 * (double) v; }                   // 0 … -90 dB
inline double attackMs (float v) noexcept { return 1.0 * std::pow (200.0, (double) v); }  // 1 … 200 ms
inline double releaseMs (float v) noexcept { return 10.0 * std::pow (100.0, (double) v); } // 10 … 1000 ms
inline double tiltDb (float v) noexcept { return -6.0 + 12.0 * (double) v; }              // -6 … +6 dB per octave
inline double lowHz (float v) noexcept { return 20.0 * std::pow (100.0, (double) v); }    // 20 Hz … 2 kHz (the bottom: no limit)
inline double highHz (float v) noexcept { return 1000.0 * std::pow (20.0, (double) v); }  // 1 … 20 kHz (the top: no limit)
inline double outputDb (float v) noexcept { return -18.0 + 24.0 * (double) v; }           // -18 … +6 dB

constexpr int fftSize = 1024, hop = 256, bins = fftSize / 2 + 1;

inline void fft (std::complex<float>* x, int n, bool inverse) noexcept
{
    for (int i = 1, j = 0; i < n; ++i) // bit reversal
    {
        int bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap (x[i], x[j]);
    }
    for (int len = 2; len <= n; len <<= 1)
    {
        const double ang = 2.0 * 3.14159265358979323846 / len * (inverse ? 1.0 : -1.0);
        const std::complex<float> wl ((float) std::cos (ang), (float) std::sin (ang));
        for (int i = 0; i < n; i += len)
        {
            std::complex<float> w (1.0f, 0.0f);
            for (int k = 0; k < len / 2; ++k)
            {
                const auto u = x[i + k], v = x[i + k + len / 2] * w;
                x[i + k] = u + v;
                x[i + k + len / 2] = u - v;
                w *= wl;
            }
        }
    }
}

class Engine
{
public:
    void prepare (double rate) noexcept
    {
        sr = rate > 0 ? rate : 44100.0;
        for (int i = 0; i < fftSize; ++i) window[(std::size_t) i] = (float) std::sqrt (0.5 - 0.5 * std::cos (2.0 * 3.14159265358979323846 * i / fftSize));
        reset();
    }
    void reset() noexcept
    {
        for (auto& s : sides) { s.in.fill (0.0f); s.out.fill (0.0f); }
        gains.fill (1.0f);
        tableThr = 1.0e9; // (the threshold table is made again)
        fill = 0;
        level = 0.0;
    }
    int latency() const noexcept { return fftSize; }
    int tail() const noexcept { return fftSize + (int) (sr * 1.0); }
    double openness() const noexcept { return level; } // how much of the spectrum passes now (0 … 1), for the panel

    void process (float* l, float* r, int n, const float* p) noexcept
    {
        float* io[2] { l, r };
        const double wet = (double) p[mix], gain = std::pow (10.0, outputDb (p[output]) / 20.0);
        for (int i = 0; i < n; ++i)
        {
            for (int c = 0; c < 2; ++c)
            {
                auto& s = sides[(std::size_t) c];
                const float x = io[c][i];
                s.in[(std::size_t) (fftSize - hop + fill)] = x;
                s.dry[(std::size_t) ((dryPos + 0) % (fftSize))] = x;
                const float y = s.out[(std::size_t) fill];
                const float d = s.dry[(std::size_t) ((dryPos + 1) % fftSize)]; // the dry sound, delayed like the gated one
                io[c][i] = (float) ((wet * y + (1.0 - wet) * d) * gain);
            }
            dryPos = (dryPos + 1) % fftSize;
            if (++fill == hop)
            {
                frame (p);
                fill = 0;
            }
        }
    }

private:
    struct Side
    {
        std::array<float, fftSize> in {}, out {}, dry {};
        std::array<std::complex<float>, fftSize> spec {};
    };
    std::array<Side, 2> sides;
    std::array<float, fftSize> window {};
    std::array<float, bins> gains {}, thrPower {};
    double tableThr = 1.0e9, tableTilt = 0.0, tableLo = 0.0, tableHi = 0.0;
    double sr = 44100.0, level = 0.0;
    int fill = 0, dryPos = 0;

    void frame (const float* p) noexcept
    {
        // the spectrum of the last 1024 samples of each side
        for (auto& s : sides)
        {
            for (int i = 0; i < fftSize; ++i) s.spec[(std::size_t) i] = { s.in[(std::size_t) i] * window[(std::size_t) i], 0.0f };
            fft (s.spec.data(), fftSize, false);
        }
        const double thr = thresholdDb (p[threshold]), floorGain = std::pow (10.0, depthDb (p[depth]) / 20.0);
        const double frameRate = sr / hop;
        const float att = (float) std::exp (-1.0 / (attackMs (p[attack]) * 0.001 * frameRate));
        const float rel = (float) std::exp (-1.0 / (releaseMs (p[release]) * 0.001 * frameRate));
        // (at their ends Low and High leave nothing out: everything up to half the sample rate is gated)
        const double lo = p[low] <= 0.001f ? 0.0 : lowHz (p[low]);
        const double hi = p[high] >= 0.999f ? sr : std::max (lo * 1.1, highHz (p[high]));
        const double perOct = tiltDb (p[tilt]);
        const bool inv = p[invert] >= 0.5f;
        // 1.3 (CPU): each band's threshold as a power, worked out again only when Threshold, Tilt, Low or High move
        if (thr != tableThr || perOct != tableTilt || lo != tableLo || hi != tableHi)
        {
            const double norm = 2.0 / (fftSize * 0.5); // a full-scale sine in a band reads about 0 dB
            for (int k = 0; k < bins; ++k)
            {
                const double hz = (double) k * sr / fftSize;
                if (hz < lo || hz > hi) { thrPower[(std::size_t) k] = -1.0f; continue; } // (outside the range: untouched)
                const double t = thr + perOct * std::log2 (std::max (hz, 20.0) / 1000.0);
                const double mag = std::pow (10.0, t / 20.0) / norm; // the band's magnitude at the threshold, unscaled
                thrPower[(std::size_t) k] = (float) (mag * mag);
            }
            tableThr = thr; tableTilt = perOct; tableLo = lo; tableHi = hi;
        }
        double open = 0.0;
        for (int k = 0; k < bins; ++k)
        {
            float target = 1.0f;
            if (const auto tp = thrPower[(std::size_t) k]; tp >= 0.0f)
            {
                // the two sides' mean magnitude, squared, against the threshold's power (no square roots or logs)
                const auto& a0 = sides[0].spec[(std::size_t) k];
                const auto& a1 = sides[1].spec[(std::size_t) k];
                const float m = 0.5f * (std::sqrt (std::norm (a0)) + std::sqrt (std::norm (a1)));
                const bool above = m * m >= tp;
                target = (above != inv) ? 1.0f : (float) floorGain;
            }
            auto& g = gains[(std::size_t) k];
            g = target > g ? target + att * (g - target) : target + rel * (g - target);
            open += g;
        }
        level = open / bins;
        for (auto& s : sides)
        {
            for (int k = 0; k < bins; ++k)
            {
                s.spec[(std::size_t) k] *= gains[(std::size_t) k];
                if (k > 0 && k < fftSize / 2) s.spec[(std::size_t) (fftSize - k)] = std::conj (s.spec[(std::size_t) k]);
            }
            fft (s.spec.data(), fftSize, true);
            // overlap-add: sqrt-Hann in and out (a Hann) at 75 % overlap sums to 2
            constexpr float scale = 1.0f / (fftSize * 2.0f);
            for (int i = 0; i < fftSize - hop; ++i) s.out[(std::size_t) i] = s.out[(std::size_t) (i + hop)];
            for (int i = fftSize - hop; i < fftSize; ++i) s.out[(std::size_t) i] = 0.0f;
            for (int i = 0; i < fftSize; ++i) s.out[(std::size_t) i] += s.spec[(std::size_t) i].real() * window[(std::size_t) i] * scale;
            // slide the input along by one hop
            for (int i = 0; i < fftSize - hop; ++i) s.in[(std::size_t) i] = s.in[(std::size_t) (i + hop)];
        }
    }
};
} // namespace lynx::sieve
