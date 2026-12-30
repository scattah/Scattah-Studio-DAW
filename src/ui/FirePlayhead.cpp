#include "ui/FirePlayhead.h"

#include "ui/Motion.h"
#include "ui/Theme.h"

#include <array>
#include <cmath>

namespace lynx::ui::fire
{
void Level::advance (float strongestVelocity, unsigned notes, double nowMs) noexcept
{
    const auto dt = lastMs < 0.0 ? 1000.0 / 60.0 : juce::jlimit (0.0, 200.0, nowMs - lastMs);
    lastMs = nowMs;
    if (notes > 0)
    {
        // a hit: the note's velocity, a chord (or a kick with hats) a little more
        const auto target = juce::jlimit (0.0f, 1.0f, 0.35f + 0.55f * strongestVelocity + 0.05f * (float) juce::jmin (notes, 4u));
        value = juce::jmax (value, target);
    }
    else
        value = juce::jmax (0.0f, value - (float) (dt / 450.0)); // (dies down over about 0.45 s)
}

bool enabled() noexcept
{
    return theme::glass() && ui::motion::enabled();
}

namespace
{
// smooth noise that repeats every 64 cells
struct Noise
{
    std::array<float, 64 * 64> v {};
    Noise()
    {
        juce::Random r (1977);
        for (auto& x : v) x = r.nextFloat();
    }
    float operator() (float x, float y) const noexcept
    {
        const auto fx = std::floor (x), fy = std::floor (y);
        const auto ix = (int) fx & 63, iy = (int) fy & 63, jx = (ix + 1) & 63, jy = (iy + 1) & 63;
        auto u = x - fx, w = y - fy;
        u = u * u * (3.0f - 2.0f * u);
        w = w * w * (3.0f - 2.0f * w);
        const auto a = v[(std::size_t) (iy * 64 + ix)], b = v[(std::size_t) (iy * 64 + jx)], c = v[(std::size_t) (jy * 64 + ix)], d = v[(std::size_t) (jy * 64 + jx)];
        const auto top = a + (b - a) * u, low = c + (d - c) * u;
        return top + (low - top) * w;
    }
};

// the colours of burning gas by its heat, with their alpha: nothing, dark red, orange, yellow, and a pale yellow at its hottest
const std::array<juce::PixelARGB, 256>& flameColours()
{
    static const auto table = [] {
        std::array<juce::PixelARGB, 256> t;
        struct Stop { float at; juce::uint32 c; };
        static constexpr Stop stops[] { { 0.0f, 0x00500400 }, { 0.12f, 0x30780a04 }, { 0.28f, 0x96c81e06 }, { 0.46f, 0xdcff5a0c }, { 0.66f, 0xf5ff9c1e }, { 0.84f, 0xffffd24a }, { 1.0f, 0xfffff0b4 } };
        for (int i = 0; i < 256; ++i)
        {
            const auto x = (float) i / 255.0f;
            auto k = 0;
            while (k < (int) std::size (stops) - 2 && x > stops[k + 1].at) ++k;
            t[(std::size_t) i] = juce::Colour (stops[k].c).interpolatedWith (juce::Colour (stops[k + 1].c), juce::jlimit (0.0f, 1.0f, (x - stops[k].at) / (stops[k + 1].at - stops[k].at))).getPixelARGB();
        }
        return t;
    }();
    return table;
}
} // namespace

// 0.11: the line is fire and nothing else: two thin strands of flame twisting round each other like DNA, lit all the way
// down. Where it touches a note the paper catches: flames leap up from that place, the paper round it chars away with
// a ragged edge of ember, sparks lift off, and it heals. Worked out for each pixel of a narrow column (the only thing drawn).
void paint (juce::Graphics& g, float x, juce::Rectangle<float> area, float level, double seconds, const std::vector<Touch>& touches)
{
    const auto clip = g.getClipBounds().toFloat().getIntersection (area);
    if (clip.getHeight() < 1.0f) return;
    static const Noise noise;
    const auto& colours = flameColours();
    const auto l = juce::jlimit (0.0f, 1.0f, level);
    const auto t = (float) std::fmod (seconds, 3600.0);

    constexpr int half = reach - 2; // points either side
    const auto scale = juce::jlimit (1.0f, 2.0f, (float) g.getInternalContext().getPhysicalPixelScaleFactor());
    const auto top = std::floor (clip.getY()), high = std::ceil (clip.getBottom()) - top;
    const auto w = (int) (2.0f * (float) half * scale), h = (int) std::ceil (high * scale);
    static juce::Image image; // (message thread only)
    if (image.getWidth() != w || image.getHeight() < h) image = juce::Image (juce::Image::ARGB, w, h, true, juce::SoftwareImageType());
    {
        juce::Image::BitmapData px (image, juce::Image::BitmapData::writeOnly);
        const auto one = 1.0f / scale, twist = 0.052f, spin = t * 3.0f;
        for (int j = 0; j < h; ++j)
        {
            auto* row = reinterpret_cast<juce::PixelARGB*> (px.getLinePointer (j));
            std::fill (row, row + w, juce::PixelARGB (0, 0, 0, 0));
            const auto y = top + ((float) j + 0.5f) * one;

            // how much fire this height has: the notes just touched, their flames reaching up from them
            auto fire = 0.0f;
            for (const auto& c : touches)
            {
                if (c.age > 0.75f) continue;
                const auto up = c.y - y, tall = (20.0f + 46.0f * c.strength) * juce::jmin (1.0f, 0.35f + c.age * 6.0f), low = 16.0f;
                auto shape = up >= 0.0f ? juce::jmax (0.0f, 1.0f - up / tall) : juce::jmax (0.0f, 1.0f + up / low);
                if (up < 0.0f) shape = shape * shape * (3.0f - 2.0f * shape);
                fire = juce::jmax (fire, shape * (0.55f + 0.45f * c.strength) * juce::jmin (1.0f, (0.75f - c.age) / 0.45f));
            }

            // ---- the char: behind the line, round each touched note, its edge ragged and glowing
            for (const auto& c : touches)
            {
                const auto life = c.age / burnsFor;
                if (life >= 1.0f || std::abs (y - c.y) > 22.0f || y < c.top || y > c.bottom) continue;
                const auto size = (5.0f + 11.0f * c.strength) * std::sqrt (juce::jmin (1.0f, 0.12f + life * 2.2f)) * (life > 0.62f ? 1.0f - (life - 0.62f) / 0.38f : 1.0f);
                const auto glow = 1.0f - life * 0.85f, near = juce::jlimit (0.0f, 1.0f, ((float) half + c.x) / 14.0f); // (it is gone before the column's edge)
                for (int i = juce::jmax (0, (int) (((float) half + c.x - 24.0f) * scale)); i < juce::jmin (w, (int) (((float) half + c.x + 24.0f) * scale)); ++i)
                {
                    const auto dx = ((float) i + 0.5f) * one - (float) half;
                    if (dx > 1.5f) break; // (the paper ahead of the line isn't lit yet)
                    if (dx < c.from) continue;
                    const auto ragged = noise (dx * 0.21f + c.y, y * 0.21f) * 0.62f + noise (dx * 0.6f, y * 0.6f + c.y) * 0.38f - 0.5f;
                    const auto in = size * (1.0f + 0.95f * ragged) * near - std::hypot (dx - c.x, (y - c.y) * 1.15f);
                    if (in > 0.0f) // burnt: black, a little ash, and the ember line inside its edge
                    {
                        const auto ember = std::exp (-in * in * 0.55f) * glow * (0.55f + 0.75f * noise (dx * 0.5f + t * 2.0f, y * 0.5f - t * 1.6f));
                        const auto dark = juce::jmin (0.88f, in * 0.5f) * (1.0f - life * life);
                        const auto ash = (int) (10.0f + 14.0f * noise (dx * 0.9f, y * 0.9f));
                        const auto a = juce::jmax (dark, juce::jmin (1.0f, ember * 1.3f));
                        const auto mix = juce::jmin (1.0f, ember * 1.25f);
                        const auto& hot = colours[(std::size_t) juce::jlimit (0, 255, (int) (ember * 235.0f))];
                        juce::PixelARGB p ((juce::uint8) (a * 255.0f), (juce::uint8) (a * (float) ash * (1.0f - mix)), (juce::uint8) (a * (float) ash * 0.8f * (1.0f - mix)), (juce::uint8) (a * (float) ash * 0.7f * (1.0f - mix)));
                        p.setARGB (p.getAlpha(), (juce::uint8) juce::jmin ((int) p.getAlpha(), p.getRed() + hot.getRed()), (juce::uint8) juce::jmin ((int) p.getAlpha(), p.getGreen() + hot.getGreen()),
                                   (juce::uint8) juce::jmin ((int) p.getAlpha(), p.getBlue() + hot.getBlue()));
                        if (p.getAlpha() >= row[i].getAlpha()) row[i] = p;
                    }
                    else if (in > -7.0f) // scorched: the paper browned round it
                    {
                        const auto a = 0.42f * (1.0f + in / 7.0f) * (1.0f - life) * (0.6f + 0.6f * c.strength);
                        const juce::PixelARGB brown ((juce::uint8) (a * 255.0f), (juce::uint8) (a * 70.0f), (juce::uint8) (a * 30.0f), (juce::uint8) (a * 8.0f));
                        if (brown.getAlpha() > row[i].getAlpha()) row[i] = brown;
                    }
                }
            }

            // ---- the threads, and the flames where there is fire
            const auto lit = 0.30f + 0.16f * l; // (every part of it burns a little)
            fire = juce::jmax (fire, lit);
            const auto swing = 5.2f + 2.6f * l + 2.0f * fire;
            float at[2], wide[2], hot[2];
            for (int k = 0; k < 2; ++k)
            {
                const auto turn = y * twist + spin + (float) k * juce::MathConstants<float>::pi;
                const auto depth = 0.5f + 0.5f * std::cos (turn); // 1: in front
                const auto waver = noise (y * 0.045f + t * 3.4f, 7.0f + 19.0f * (float) k) - 0.5f;
                const auto feed = noise (y * 0.07f + t * 5.2f, 31.0f + 11.0f * (float) k);
                at[k] = std::sin (turn) * swing + waver * (1.0f + 8.0f * fire);
                wide[k] = 0.70f + 0.55f * depth + 2.3f * fire * (0.55f + 0.9f * feed) * (0.6f + 0.4f * depth);
                hot[k] = (0.52f + 0.42f * depth) * (0.78f + 0.40f * feed) + 0.45f * fire;
            }
            const auto far = 6.0f + 30.0f * fire;
            for (int i = juce::jmax (0, (int) (((float) half - far - 6.0f) * scale)); i < juce::jmin (w, (int) (((float) half + far + 6.0f) * scale)); ++i)
            {
                const auto dx = ((float) i + 0.5f) * one - (float) half;
                auto heat = 0.0f;
                for (int k = 0; k < 2; ++k)
                {
                    const auto d = std::abs (dx - at[k]), r = d / wide[k];
                    auto here = r < 4.0f ? std::exp (-r * r * 0.9f) * hot[k] : 0.0f;
                    if (fire > 0.02f)
                    {
                        // tongues of burning gas: long shreds that rise, bend and break off
                        const auto bend = (noise (y * 0.05f + t * 4.0f, 3.0f + 9.0f * (float) k) - 0.5f) * 10.0f;
                        const auto shred = noise ((dx + bend) * 0.17f + 13.0f * (float) k, y * 0.050f + t * 7.5f) * 0.58f + noise ((dx + bend) * 0.42f, y * 0.11f + t * 13.0f + 5.0f * (float) k) * 0.42f;
                        const auto lick = std::exp (-d / (2.0f + 10.0f * fire)) * juce::jlimit (0.0f, 1.0f, (shred - 0.62f + 0.42f * fire) * 3.4f);
                        here = juce::jmax (here, lick * (0.35f + 0.95f * fire)) + 0.25f * juce::jmin (here, lick);
                    }
                    heat = juce::jmax (heat, here);
                }
                if (heat < 0.03f) continue;
                const auto& c = colours[(std::size_t) juce::jlimit (0, 255, (int) (heat * 255.0f))];
                auto p = row[i]; // (over the char)
                const auto rest = 255 - c.getAlpha();
                p.setARGB ((juce::uint8) (c.getAlpha() + p.getAlpha() * rest / 255), (juce::uint8) (c.getRed() + p.getRed() * rest / 255), (juce::uint8) (c.getGreen() + p.getGreen() * rest / 255),
                           (juce::uint8) (c.getBlue() + p.getBlue() * rest / 255));
                row[i] = p;
            }
        }
    }
    // the light the flames throw on what is round them
    for (const auto side : { -1.0f, 1.0f })
    {
        const auto r = 13.0f + 9.0f * l;
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xffff5a14).withAlpha (0.13f + 0.13f * l), x, 0.0f, juce::Colour (0x00ff5a14), x + side * r, 0.0f, false));
        g.fillRect (juce::Rectangle<float> (side < 0.0f ? x - r : x, top, r, high));
    }
    for (const auto& c : touches)
        if (c.age < 0.6f)
        {
            const auto a = (0.10f + 0.22f * c.strength) * (1.0f - c.age / 0.6f), r = (float) half - 2.0f;
            g.setGradientFill (juce::ColourGradient (juce::Colour (0xffff6a1a).withAlpha (a), x, c.y - 10.0f, juce::Colour (0x00ff5a14), x + r, c.y - 10.0f, true));
            g.fillRect (juce::Rectangle<float> (r * 2.0f, r * 2.0f).withCentre ({ x, c.y - 10.0f }).getIntersection (clip));
        }
    const juce::Graphics::ScopedSaveState state (g);
    g.setOpacity (1.0f);
    g.drawImageTransformed (image.getClippedImage ({ 0, 0, w, h }), juce::AffineTransform::scale (1.0f / scale).translated (x - (float) half, top));
    // a few specks along the whole line, always rising from it
    for (int i = (int) std::floor (top / 34.0f) - 2; i <= (int) std::ceil ((top + high) / 34.0f) + 1; ++i)
    {
        const auto seed = (float) i * 5.71f + 300.0f, r1 = noise (seed, 2.5f), r2 = noise (seed, 12.5f);
        const auto cycle = t * (0.7f + 0.7f * r2) + r1 * 7.0f, lived = cycle - std::floor (cycle);
        const auto side = noise (seed + std::floor (cycle) * 3.3f, 30.5f) - 0.5f;
        const auto sx = x + side * (8.0f + 46.0f * lived), sy = ((float) i + r1) * 34.0f - 40.0f * lived;
        const auto hue = colours[(std::size_t) (int) (245.0f - 140.0f * lived)];
        g.setColour (juce::Colour (hue.getRed(), hue.getGreen(), hue.getBlue()).withAlpha ((1.0f - lived) * (0.55f + 0.45f * l)));
        g.fillEllipse (juce::Rectangle<float> (1.5f, 2.1f).withCentre ({ sx, sy }));
    }
    // the sparks of each touch: specks that fly up, slow and go out
    for (const auto& c : touches)
        for (int i = 0; i < 3 + (int) (7.0f * c.strength); ++i)
        {
            const auto seed = c.y * 3.7f + (float) i * 17.3f, r1 = noise (seed, 1.5f), r2 = noise (seed, 9.5f), r3 = noise (seed, 21.5f);
            const auto lived = c.age / (0.45f + 0.55f * r3);
            if (lived >= 1.0f) continue;
            const auto slow = 1.0f - (1.0f - lived) * (1.0f - lived);
            const auto sx = x + c.x * 0.5f + (r1 - 0.5f) * 84.0f * slow + std::sin (t * 9.0f + seed) * 2.0f * lived, sy = c.y - (14.0f + 52.0f * r2) * slow;
            if (std::abs (sx - x) > (float) half - 2.0f) continue;
            const auto size = (1.0f + 1.1f * r3) * (1.0f - 0.6f * lived);
            const auto hue = colours[(std::size_t) (int) (250.0f - 150.0f * lived)];
            g.setColour (juce::Colour (hue.getRed(), hue.getGreen(), hue.getBlue()).withAlpha (1.0f - lived * lived));
            g.fillEllipse (juce::Rectangle<float> (size, size * 1.5f).withCentre ({ sx, sy }));
        }
}
} // namespace lynx::ui::fire
