#pragma once

// Beat Repeat (Scattah Studio 0.8): Scattah's own beat repeater. On every Interval it may (Chance) catch the slice of
// sound that plays there and repeat it on the Grid for Length: rolls, stutters, pitch-down drops, reversed chops and tape
// stops, always locked to the song. Hold repeats the current slice for as long as it is on (automate it, or play it).
//
// Written for Scattah Studio; header-only DSP, no allocation after prepare(). The random draws (chance, variation,
// reverse) come from the bar's place in the song, so a song always plays and exports the same.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace lynx::beatrepeat
{
enum Param { mode, interval, offset, grid, length, chance, variation, pitch, decay, gate, tone, reverse, tapeStop, routing, count };

constexpr double ppqTicks = 960.0; // (core/Song.h ppq)
struct Division { const char* name; double ticks; };
inline constexpr Division grids[] { { "1/4", 960 }, { "1/8", 480 }, { "1/8T", 320 }, { "1/16", 240 }, { "1/16T", 160 }, { "1/32", 120 }, { "1/32T", 80 }, { "1/64", 60 } };
inline constexpr Division intervals[] { { "1/4", 960 }, { "1/2", 1920 }, { "1 bar", 3840 }, { "2 bars", 7680 }, { "4 bars", 15360 }, { "8 bars", 30720 } };
inline constexpr Division lengths[] { { "1/16", 240 }, { "1/8", 480 }, { "1/4", 960 }, { "3/8", 1440 }, { "1/2", 1920 }, { "3/4", 2880 }, { "1 bar", 3840 } };
inline constexpr int gridCount = 8, intervalCount = 6, lengthCount = 7;

inline int step (float v, int n) noexcept { return std::clamp ((int) std::lround ((double) v * (n - 1)), 0, n - 1); }
inline float stepValue (int i, int n) noexcept { return (float) std::clamp (i, 0, n - 1) / (float) (n - 1); }
inline double pitchSemitones (float v) noexcept { return -12.0 * std::clamp ((double) v, 0.0, 1.0); } // per repeat
inline double repeatGain (float v) noexcept { return 1.0 - 0.5 * std::clamp ((double) v, 0.0, 1.0); } // per repeat

class Engine
{
public:
    void prepare (double sampleRate)
    {
        rate = sampleRate > 0.0 ? sampleRate : 48000.0;
        size = (int) std::ceil (rate * 3.2) + 8; // (a quarter note at 20 BPM)
        for (auto& b : buffer)
            b.assign ((std::size_t) size, 0.0f);
        reset();
    }
    void reset() noexcept
    {
        for (auto& b : buffer)
            std::fill (b.begin(), b.end(), 0.0f);
        write = 0;
        active = false;
        blend = 0.0;
        slot = -1;
        lp[0] = lp[1] = last[0] = last[1] = click[0] = click[1] = 0.0;
        expected = -1.0;
        shownRepeat = 0;
    }

    void process (float* l, float* r, int n, const float* p, double bpm, double songTicks, bool playing) noexcept
    {
        if (size <= 0)
            return;
        const auto perSample = std::clamp (bpm, 10.0, 999.0) / 60.0 * ppqTicks / rate;
        const bool hold = p[mode] >= 0.5f;
        // stopped: the grid keeps running by itself, so Hold still works while you jam
        auto tick = playing ? songTicks : freeTick;
        if (playing && expected >= 0.0 && std::abs (songTicks - expected) > 8.0 * perSample + 1.0)
        {
            active = false; // the song jumped (a loop, a click on the ruler)
            slot = -1;
        }
        const auto every = intervals[step (p[interval], intervalCount)].ticks;
        const auto shift = std::floor (p[offset] * 15.0 + 0.5) * 240.0;
        const auto clickFall = std::exp (-1.0 / (0.0008 * rate));
        const auto fade = 1.0 / std::max (1.0, 0.003 * rate);
        for (int i = 0; i < n; ++i, tick += perSample)
        {
            const double x[2] { l[i], r[i] };
            buffer[0][(std::size_t) write] = l[i];
            buffer[1][(std::size_t) write] = r[i];

            // --- does a repeat start here? ---
            if (hold)
            {
                if (! active || ! held)
                {
                    const auto g = grids[step (p[grid], gridCount)].ticks;
                    const auto line = std::floor (tick / g);
                    if (! active && (line != holdLine || holdLine < -1.0e17))
                    {
                        if (holdLine > -1.0e17)
                            begin (tick, g, 1.0e18, p, (std::int64_t) line, perSample);
                        holdLine = line;
                    }
                    else if (active)
                        active = false;
                    held = active;
                }
            }
            else
            {
                if (held)
                {
                    active = false;
                    held = false;
                }
                holdLine = -1.0e18;
                if (playing)
                {
                    const auto now = (std::int64_t) std::floor ((tick - shift) / every);
                    if (now != slot)
                    {
                        const bool onTheLine = (tick - shift) - (double) now * every < perSample * 2.0; // (not in the middle)
                        slot = now;
                        if (onTheLine && now >= 0 && draw (now, 1) < p[chance] - 1.0e-6f + (p[chance] >= 1.0f ? 1.0f : 0.0f))
                        {
                            auto g = step (p[grid], gridCount);
                            if (p[variation] > 0.0f && draw (now, 2) < p[variation])
                                g = std::clamp (g + (int) std::lround ((draw (now, 3) * 2.0 - 1.0) * (1.0 + 3.0 * p[variation])), 0, gridCount - 1);
                            begin (tick, grids[g].ticks, lengths[step (p[length], lengthCount)].ticks, p, now, perSample);
                        }
                    }
                }
            }
            if (active && tick - startTick >= lastTicks)
                active = false;

            // --- the repeat's voice ---
            double wet[2] { 0.0, 0.0 };
            const auto routed = step (p[routing], 3);
            double env = 1.0;
            if (active)
            {
                const auto elapsed = tick - startTick;
                const auto rep = (int) (elapsed / gridTicks);
                const auto inside = (elapsed - rep * gridTicks) / gridTicks; // 0 … 1 of the slice
                if (rep != repeatNow)
                {
                    repeatNow = rep;
                    click[0] = last[0]; // (what sounded just before fades out under the new slice)
                    click[1] = last[1];
                    readAt = 0.0;
                    shownRepeat = rep;
                }
                if (rep > 0)
                {
                    auto speed = std::exp2 (pitchSemitones (p[pitch]) * rep / 12.0);
                    speed = std::max (speed, 0.05);
                    if (p[tapeStop] >= 0.5f && lastTicks < 1.0e17)
                    {
                        const auto from = lastTicks * 0.45; // the last 55 % winds down
                        if (elapsed > from)
                        {
                            const auto t = (elapsed - from) / (lastTicks - from);
                            speed *= std::max (0.0, (1.0 - t) * (1.0 - t));
                            env *= 1.0 - t * t * t;
                        }
                    }
                    const auto at = backwards ? sliceSamples - 1.0 - readAt : readAt;
                    readSlice (at, wet);
                    readAt = std::min (readAt + speed, sliceSamples - 1.0);
                    env *= std::pow (repeatGain (p[decay]), rep - 1);
                    // each slice's own edges: 1.5 ms in and out, and the Gate's cut
                    const auto open = 0.08 + 0.92 * std::clamp ((double) p[gate], 0.0, 1.0);
                    const auto ms = 0.0015 * rate / sliceSamples;
                    env *= std::clamp (inside / ms, 0.0, 1.0) * std::clamp ((open - inside) / ms, 0.0, 1.0);
                    if (p[tone] > 0.0f) // each repeat duller than the last
                    {
                        const auto fc = std::max (180.0, 18000.0 * std::exp2 (-(double) p[tone] * 1.6 * rep));
                        const auto k = 1.0 - std::exp (-6.283185307179586 * std::min (fc, 0.45 * rate) / rate);
                        for (int c = 0; c < 2; ++c)
                            wet[c] = lp[c] += (wet[c] - lp[c]) * k;
                    }
                    else
                        lp[0] = wet[0], lp[1] = wet[1];
                    wet[0] *= env;
                    wet[1] *= env;
                }
                else // the first pass is the sound itself, being caught
                {
                    wet[0] = x[0];
                    wet[1] = x[1];
                }
            }
            for (int c = 0; c < 2; ++c)
            {
                if (active) wet[c] += click[c];
                click[c] *= clickFall;
            }
            blend += std::clamp ((active ? 1.0 : 0.0) - blend, -fade, fade);
            for (int c = 0; c < 2; ++c) // the way out: the last value fades under the returning sound (no click)
                active ? (void) (last[c] = wet[c]) : (void) (wet[c] = last[c]);
            for (int c = 0; c < 2; ++c)
            {
                double y;
                if (routed == 1) // Mix: the sound goes on, the repeats play over it
                    y = x[c] + (active && repeatNow > 0 ? wet[c] : 0.0) * blend;
                else if (routed == 2) // Repeats only
                    y = active ? wet[c] * blend : 0.0;
                else // Insert: the repeats take the sound's place
                    y = x[c] * (1.0 - blend) + wet[c] * blend;
                (c == 0 ? l : r)[i] = (float) y;
            }
            write = write + 1 == size ? 0 : write + 1;
        }
        if (playing)
            expected = tick;
        else
            expected = -1.0;
        freeTick = playing ? tick : (tick > 1.0e12 ? 0.0 : tick);
    }

    int repeat() const noexcept { return active ? shownRepeat + 1 : 0; } // for the display (0 = idle)
    int tail() const noexcept { return active ? 1 << 30 : (int) (0.01 * rate); } // (a caught slice plays on over silence)

private:
    // a number 0 … 1 from the place in the song (the same every time)
    static double draw (std::int64_t place, int which) noexcept
    {
        auto h = (std::uint64_t) place * 0x9E3779B97F4A7C15ull + (std::uint64_t) which * 0xBF58476D1CE4E5B9ull + 0x5CA77A4ull;
        h ^= h >> 30; h *= 0xBF58476D1CE4E5B9ull; h ^= h >> 27; h *= 0x94D049BB133111EBull; h ^= h >> 31;
        return (double) (h >> 11) / 9007199254740992.0;
    }
    void begin (double tick, double g, double last, const float* p, std::int64_t place, double perSample) noexcept
    {
        active = true;
        startTick = tick;
        gridTicks = g;
        lastTicks = last;
        sliceSamples = std::clamp (g / perSample, 16.0, (double) size - 8.0);
        sliceStart = write;
        repeatNow = 0;
        shownRepeat = 0;
        readAt = 0.0;
        backwards = p[reverse] > 0.0f && draw (place, 4) < p[reverse] + (p[reverse] >= 1.0f ? 1.0f : 0.0f);
    }
    void readSlice (double at, double* out) const noexcept
    {
        at = std::clamp (at, 0.0, sliceSamples - 1.0);
        const auto whole = (int) at;
        const auto t = at - whole;
        auto a = sliceStart + whole;
        if (a >= size) a -= size;
        auto b = a + 1;
        if (b >= size) b -= size;
        for (int c = 0; c < 2; ++c)
            out[c] = buffer[c][(std::size_t) a] * (1.0 - t) + buffer[c][(std::size_t) b] * t;
    }

    double rate = 48000.0;
    int size = 0, write = 0, sliceStart = 0, repeatNow = 0, shownRepeat = 0;
    std::vector<float> buffer[2];
    bool active = false, held = false, backwards = false;
    double blend = 0.0, startTick = 0.0, gridTicks = 240.0, lastTicks = 0.0, sliceSamples = 1000.0, readAt = 0.0;
    double lp[2] { 0.0, 0.0 }, last[2] { 0.0, 0.0 }, click[2] { 0.0, 0.0 }, expected = -1.0, freeTick = 0.0, holdLine = -1.0e18;
    std::int64_t slot = -1;
};
} // namespace lynx::beatrepeat
