#include "core/FlipSong.h"

#include <algorithm>
#include <cmath>

namespace lynx::flip
{
std::vector<Part> beatPlan (int bars, int seed)
{
    bars = std::max (4, bars);
    std::vector<Part> all;
    if (bars < 16)
    {
        all.push_back ({ "Hook", Style::chops, bars, 1.0 });
        return all;
    }
    const auto turn = (unsigned) std::abs (seed);
    const int intro = bars >= 32 ? 4 : 2, outro = bars >= 40 ? 4 : 0;
    all.push_back ({ "Intro", Style::bed, intro, 0.8 });
    int left = bars - intro - outro;
    // hook and verse in turn, a bridge before the last hook when there is room for one
    bool hook = true, bridged = false;
    int hooks = 0;
    while (left > 0)
    {
        int n = std::min (left, 8);
        if (left - n > 0 && left - n < 4) n = left; // (no scrap of a part at the end)
        if (! hook && left <= 16 && left > 12 && bars >= 48 && ! bridged)
        {
            all.push_back ({ "Bridge", turn % 2 == 0 ? Style::halftime : Style::reverse, left - 8, 0.85 });
            left = 8;
            hook = true;
            bridged = true;
            continue;
        }
        if (hook) all.push_back ({ "Hook", hooks % 3 == 2 ? Style::stutter : Style::chops, n, 1.0 }), ++hooks;
        else all.push_back ({ "Verse", Style::bed, n, 0.9 });
        left -= n;
        hook = ! hook;
    }
    if (outro > 0) all.push_back ({ "Outro", Style::bed, outro, 0.75 });
    return all;
}

Arranged arrangeBeat (const Source& source, double bpm, int bars, int seed, double outRate)
{
    Arranged out;
    if (! (bpm > 0.0)) bpm = 120.0;
    out.parts = beatPlan (bars, seed);
    int hooks = 0;
    for (const auto& p : out.parts)
    {
        Options o;
        o.style = p.style;
        o.bpm = bpm;
        o.bars = std::min (p.bars, 4);  // (four bars said once, and again: a part has a phrase that comes back)
        o.semitones = 0;                // its own key
        o.outRate = outRate;
        o.seed = seed + (p.style == Style::bed ? 0 : 17 * ++hooks);
        const auto f = make (source, o);
        const auto want = (std::size_t) std::llround (p.bars * 240.0 / bpm * outRate);
        const auto have = f.left.size();
        for (std::size_t i = 0; i < want && have > 0; ++i)
        {
            out.left.push_back ((float) (f.left[i % have] * p.level));
            out.right.push_back ((float) (f.right[i % have] * p.level));
        }
    }
    return out;
}
} // namespace lynx::flip
