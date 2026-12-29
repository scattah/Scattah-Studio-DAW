#include "core/BuiltinSounds.h"

#include "core/Instruments.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <mutex>
#include <vector>

namespace lynx::builtinsounds
{
std::string defaultFor (InstrumentKind kind)
{
    switch (kind)
    {
        case InstrumentKind::granulizer:
        case InstrumentKind::wavetraveller:
        case InstrumentKind::fruityslicer:
        case InstrumentKind::slicex:
            return drumLoopPath;
        default:
            return {};
    }
}

bool isBuiltin (const std::string& path) noexcept
{
    return path == drumLoopPath || path == kickPath || path == snarePath || path == clapPath || path == hatPath;
}

std::string oneShotForNote (int note)
{
    switch (note)
    {
        case 35: case 36: return kickPath;
        case 37: case 38: case 40: return snarePath;
        case 39: return clapPath;
        case 42: case 44: case 46: return hatPath;
        default: return {};
    }
}

namespace
{
std::shared_ptr<const SampleData> makeDrumLoop()
{
    constexpr double rate = 48000.0, bpm = 140.0;
    const auto beat = 60.0 / bpm;
    const auto frames = (std::size_t) std::llround (8.0 * beat * rate);
    auto out = std::make_shared<SampleData>();
    out->sampleRate = rate;
    out->left.assign (frames, 0.0f);
    out->right.assign (frames, 0.0f);

    struct Hit { double at; InstrumentKind kind; float velocity; int key; };
    std::vector<Hit> hits;
    // two bars: kick on 1 and the "and" of 2 / 4 (bar 2 a bounce more), snare + clap on 3, hats on the 8ths with rolls
    for (int bar = 0; bar < 2; ++bar)
    {
        const auto b0 = bar * 4.0;
        for (auto k : { 0.0, 1.5, 2.75 })
            hits.push_back ({ b0 + k, InstrumentKind::kick, 1.0f, 36 });
        if (bar == 1)
            hits.push_back ({ b0 + 3.5, InstrumentKind::kick, 0.9f, 36 });
        hits.push_back ({ b0 + 2.0, InstrumentKind::snare, 0.95f, 38 });
        hits.push_back ({ b0 + 2.0, InstrumentKind::clap, 0.7f, 39 });
        for (int h = 0; h < 8; ++h)
            hits.push_back ({ b0 + h * 0.5, InstrumentKind::hat, h % 2 == 0 ? 0.75f : 0.5f, 42 });
        for (int r = 0; r < 4; ++r) // a roll at the end of the bar
            hits.push_back ({ b0 + 3.5 + r * 0.125, InstrumentKind::hat, 0.45f + 0.08f * (float) r, 42 });
    }

    // each drum on its own engine, rendered note by note into the loop
    for (auto kind : { InstrumentKind::kick, InstrumentKind::snare, InstrumentKind::clap, InstrumentKind::hat })
    {
        auto engine = makeInstrument (kind);
        if (engine == nullptr)
            continue;
        engine->prepare (rate);
        std::vector<Hit> mine;
        for (const auto& h : hits)
            if (h.kind == kind)
                mine.push_back (h);
        std::sort (mine.begin(), mine.end(), [] (const Hit& a, const Hit& b) { return a.at < b.at; });
        std::size_t next = 0;
        constexpr int block = 64;
        for (std::size_t pos = 0; pos < frames; pos += block)
        {
            while (next < mine.size() && (std::size_t) std::llround (mine[next].at * beat * rate) <= pos)
            {
                engine->noteOn (mine[next].key, mine[next].velocity);
                ++next;
            }
            const auto n = (int) std::min<std::size_t> (block, frames - pos);
            engine->render (out->left.data() + pos, out->right.data() + pos, n, 0.8f, 0.8f);
        }
    }

    // keep it under full scale
    float peak = 0.0f;
    for (std::size_t i = 0; i < frames; ++i)
        peak = std::max ({ peak, std::abs (out->left[i]), std::abs (out->right[i]) });
    if (peak > 0.0f)
    {
        const auto g = 0.89f / peak;
        for (std::size_t i = 0; i < frames; ++i) { out->left[i] *= g; out->right[i] *= g; }
    }
    for (int m = 0; m < 16; ++m) // a marker on every 8th note (the slicers' slices)
        out->markerStarts.push_back ((std::int64_t) std::llround (m * 0.5 * beat * rate));
    out->acidBeats = 8.0f;
    out->bitsPerSample = 24;
    return out;
}
// one hit of a drum engine, `seconds` long with a short fade at the end
std::shared_ptr<const SampleData> makeOneShot (InstrumentKind kind, int key, double seconds)
{
    constexpr double rate = 48000.0;
    const auto frames = (std::size_t) (seconds * rate);
    auto out = std::make_shared<SampleData>();
    out->sampleRate = rate;
    out->left.assign (frames, 0.0f);
    out->right.assign (frames, 0.0f);
    if (auto engine = makeInstrument (kind))
    {
        engine->prepare (rate);
        engine->noteOn (key, 1.0f);
        for (std::size_t pos = 0; pos < frames; pos += 64)
            engine->render (out->left.data() + pos, out->right.data() + pos, (int) std::min<std::size_t> (64, frames - pos), 1.0f, 1.0f);
    }
    float peak = 0.0f;
    for (std::size_t i = 0; i < frames; ++i)
        peak = std::max ({ peak, std::abs (out->left[i]), std::abs (out->right[i]) });
    const auto g = peak > 0.0f ? 0.89f / peak : 1.0f;
    const auto fade = std::min<std::size_t> (frames, (std::size_t) (0.02 * rate));
    for (std::size_t i = 0; i < frames; ++i)
    {
        const auto f = i + fade >= frames ? (float) (frames - i) / (float) fade : 1.0f;
        out->left[i] *= g * f;
        out->right[i] *= g * f;
    }
    out->bitsPerSample = 24;
    return out;
}
} // namespace

std::shared_ptr<const SampleData> load (const std::string& path)
{
    if (! isBuiltin (path))
        return nullptr;
    static std::mutex lock;
    static std::map<std::string, std::shared_ptr<const SampleData>> made;
    const std::lock_guard<std::mutex> l (lock);
    auto& slot = made[path];
    if (slot == nullptr)
    {
        if (path == drumLoopPath) slot = makeDrumLoop();
        else if (path == kickPath) slot = makeOneShot (InstrumentKind::kick, 36, 0.9);
        else if (path == snarePath) slot = makeOneShot (InstrumentKind::snare, 38, 0.6);
        else if (path == clapPath) slot = makeOneShot (InstrumentKind::clap, 39, 0.6);
        else slot = makeOneShot (InstrumentKind::hat, 42, 0.35);
    }
    return slot;
}
} // namespace lynx::builtinsounds
