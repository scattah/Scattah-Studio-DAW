#pragma once

// Scattah Studio 0.7.3: the notes the song plays, for the fire playhead (ui/FirePlayhead.h). The rack renderer (audio
// thread) reports each note-on it plays; the UI takes the strongest velocity and the count since its last frame, so
// the flame flares on every hit, harder for loud notes and chords.

#include <atomic>
#include <cstdint>

namespace lynx::notehits
{
inline std::atomic<float>& strongest() noexcept
{
    static std::atomic<float> v { 0.0f };
    return v;
}
inline std::atomic<std::uint32_t>& count() noexcept
{
    static std::atomic<std::uint32_t> n { 0 };
    return n;
}

// (audio thread) a note started at `velocity` 0..1
inline void hit (float velocity) noexcept
{
    auto& s = strongest();
    auto current = s.load (std::memory_order_relaxed);
    while (velocity > current && ! s.compare_exchange_weak (current, velocity, std::memory_order_relaxed)) {}
    count().fetch_add (1, std::memory_order_relaxed);
}

struct Taken
{
    float velocity = 0.0f;
    std::uint32_t notes = 0;
};
// (UI thread) the hits since the last call
inline Taken take() noexcept
{
    return { strongest().exchange (0.0f, std::memory_order_relaxed), count().exchange (0, std::memory_order_relaxed) };
}
} // namespace lynx::notehits
