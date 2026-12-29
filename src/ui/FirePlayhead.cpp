#include "ui/FirePlayhead.h"

#include "ui/Motion.h"
#include "ui/Theme.h"

#include <cmath>
#include <vector>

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
// cheap hash noise 0..1
float hash (int i, int salt) noexcept
{
    auto n = (std::uint32_t) (i * 374761393 + salt * 668265263);
    n = (n ^ (n >> 13)) * 1274126177u;
    return (float) ((n ^ (n >> 16)) & 0xffffff) / (float) 0xffffff;
}

juce::Colour heat (float t) noexcept // 0 = white-hot, 1 = deep red smoke
{
    const juce::Colour white (0xfffff6d8), yellow (0xffffd23a), orange (0xffff7a1a), red (0xffe0203f), ember (0xff6a0a1c);
    if (t < 0.18f) return white.interpolatedWith (yellow, t / 0.18f);
    if (t < 0.45f) return yellow.interpolatedWith (orange, (t - 0.18f) / 0.27f);
    if (t < 0.75f) return orange.interpolatedWith (red, (t - 0.45f) / 0.3f);
    return red.interpolatedWith (ember, juce::jmin (1.0f, (t - 0.75f) / 0.25f));
}
} // namespace

void paint (juce::Graphics& g, float x, juce::Rectangle<float> area, float level, double seconds)
{
    const auto top = area.getY(), height = area.getHeight();
    if (height <= 0.0f)
        return;
    const auto l = juce::jlimit (0.0f, 1.0f, level);

    // the glow either side of the line (wider when loud)
    const auto glowW = 5.0f + 13.0f * l;
    {
        juce::ColourGradient left (juce::Colour (0xffff5a1f).withAlpha (0.0f), x - glowW, 0.0f, juce::Colour (0xffff5a1f).withAlpha (0.25f + 0.3f * l), x, 0.0f, false);
        g.setGradientFill (left);
        g.fillRect (juce::Rectangle<float> (x - glowW, top, glowW, height));
        juce::ColourGradient right (juce::Colour (0xffff5a1f).withAlpha (0.25f + 0.3f * l), x, 0.0f, juce::Colour (0xffff5a1f).withAlpha (0.0f), x + glowW, 0.0f, false);
        g.setGradientFill (right);
        g.fillRect (juce::Rectangle<float> (x, top, glowW, height));
    }

    // the tongues: each rises along the line from a seeded start, swaying, shrinking and cooling as it climbs.
    // They are spread over the whole height (one every ~12 px), each looping over its own climb, so the line burns
    // everywhere; the loud parts give them more size, speed and sway. Drawn in three passes (the red outer flames,
    // the yellow bodies, the white-hot cores) so neighbouring tongues melt into one fire.
    const auto count = juce::jlimit (16, 260, (int) (height / 9.0f));
    const auto t = (float) seconds;
    struct Tongue { float cx, y, size, alpha, life; };
    const auto helixAmp = 4.0f + 10.0f * l, helixWave = 0.055f, helixSpin = t * (3.0f + 4.0f * l); // (the helix's shape, as drawn below)
    std::vector<Tongue> tongues;
    tongues.reserve ((size_t) count);
    for (int i = 0; i < count; ++i)
    {
        const auto s1 = hash (i, 1), s2 = hash (i, 2), s3 = hash (i, 3);
        const auto span = 40.0f + 70.0f * s2;            // how far one tongue climbs (px)
        const auto speed = (1.1f + 1.0f * s3) * (0.8f + 1.0f * l);
        const auto life = std::fmod (t * speed + s1, 1.0f); // 0 = born, 1 = gone
        const auto baseY = top + height * ((float) i + 0.5f) / (float) count + span * 0.5f;
        const auto y = baseY - life * span;
        if (y < top - 30.0f || y > area.getBottom() + 30.0f)
            continue;
        const auto sway = std::sin (t * (6.0f + 5.0f * s2) + s1 * 6.28f) * (1.0f + 7.0f * l) * (0.3f + life);
        const auto size = (4.0f + 9.0f * l * l + 4.0f * l) * (1.0f - life * 0.7f) * (0.65f + 0.7f * s3);
        const auto alpha = (1.0f - life * life) * (0.35f + 0.65f * l);
        // (every other tongue rides a strand of the helix below, so the DNA itself is made of fire; the rest burn on the line)
        const auto onStrand = i % 3 != 0;
        const auto helix = onStrand ? std::sin (y * helixWave + helixSpin + (float) (i & 1) * juce::MathConstants<float>::pi) * helixAmp : 0.0f;
        tongues.push_back ({ x + helix + sway * 0.6f, y, size, alpha, life });
    }
    for (const auto& k : tongues) // the outer flames, soft
    {
        const auto w = k.size * 1.7f, h = k.size * 3.0f;
        juce::ColourGradient grad (heat (0.5f + k.life * 0.4f).withAlpha (k.alpha * 0.7f), k.cx, k.y, heat (0.8f).withAlpha (0.0f), k.cx + w * 0.5f, k.y, true);
        g.setGradientFill (grad);
        g.fillEllipse (k.cx - w * 0.5f, k.y - h * 0.6f, w, h);
    }
    for (const auto& k : tongues) // the bodies
    {
        g.setColour (heat (0.22f + k.life * 0.4f).withAlpha (k.alpha * 0.85f));
        g.fillEllipse (k.cx - k.size * 0.45f, k.y - k.size * 1.1f, k.size * 0.9f, k.size * 1.9f);
    }
    for (const auto& k : tongues) // the white-hot cores
        if (k.life < 0.6f)
        {
            g.setColour (heat (0.03f + k.life * 0.25f).withAlpha (juce::jmin (1.0f, k.alpha * 1.2f)));
            g.fillEllipse (k.cx - k.size * 0.2f, k.y - k.size * 0.6f, k.size * 0.4f, k.size * 1.05f);
        }

    // sparks: bright embers thrown out of the line, flying up and outwards, drawn as short streaks along their path
    {
        const auto sparks = juce::jlimit (4, 80, (int) (height / 30.0f * (0.3f + 1.2f * l)));
        for (int i = 0; i < sparks; ++i)
        {
            const auto s1 = hash (i, 11), s2 = hash (i, 12), s3 = hash (i, 13);
            const auto life = std::fmod (t * (1.6f + 1.4f * s3) + s1, 1.0f);
            const auto dir = s2 < 0.5f ? -1.0f : 1.0f;
            const auto vx = dir * (14.0f + 30.0f * s3) * (0.5f + l) * 0.9f;
            const auto vy = -(30.0f + 50.0f * s2);
            const auto y0 = top + height * hash (i, 14);
            const auto px = x + vx * life, py = y0 + vy * life + 22.0f * life * life; // (a little gravity)
            const auto tail = 0.07f;
            const auto qx = x + vx * (life - tail), qy = y0 + vy * (life - tail) + 22.0f * (life - tail) * (life - tail);
            const auto a = (1.0f - life) * (0.5f + 0.5f * l);
            g.setColour (heat (0.1f + 0.6f * life).withAlpha (a));
            g.drawLine (qx, qy, px, py, 1.4f);
            g.setColour (juce::Colour (0xfffff6d8).withAlpha (a));
            g.fillEllipse (px - 1.0f, py - 1.0f, 2.0f, 2.0f);
        }
    }

    // the double helix: two burning strands twisting round the line like DNA, the rungs between them, the strand in
    // front hot and thick, the one behind dim; it spins with time and swells with the level (a kick widens it)
    {
        const auto amp = helixAmp, wave = helixWave, spin = helixSpin; // (one twist every ~115 px)
        const auto stepY = 3.0f;
        for (int strand = 0; strand < 2; ++strand)
        {
            // the back half of each strand first, then the front, so the front always crosses over
            for (int pass = 0; pass < 2; ++pass)
            {
                juce::Path path;
                auto started = false;
                for (auto y = top; y <= area.getBottom() + stepY; y += stepY)
                {
                    const auto phase = y * wave + spin + (float) strand * juce::MathConstants<float>::pi;
                    const auto depth = std::cos (phase); // > 0: in front
                    const auto front = depth > 0.0f;
                    if (front != (pass == 1))
                    {
                        started = false;
                        continue;
                    }
                    const auto px = x + std::sin (phase) * amp;
                    if (! started)
                        path.startNewSubPath (px, y);
                    else
                        path.lineTo (px, y);
                    started = true;
                }
                const auto hot = pass == 1;
                g.setColour (heat (hot ? 0.5f : 0.8f).withAlpha (hot ? 0.35f + 0.3f * l : 0.18f));
                g.strokePath (path, juce::PathStrokeType (hot ? 5.0f + 2.5f * l : 3.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                g.setColour (heat (hot ? 0.2f : 0.65f).withAlpha (hot ? 0.95f : 0.45f));
                g.strokePath (path, juce::PathStrokeType (hot ? 1.9f + 1.0f * l : 1.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                if (hot)
                {
                    g.setColour (heat (0.0f).withAlpha (0.9f));
                    g.strokePath (path, juce::PathStrokeType (0.9f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                }
            }
        }
        // the rungs: a bar between the strands every ~14 px, bright where the twist faces you, a glowing node at each end
        const auto rungStep = 14.0f;
        for (auto y = top + std::fmod (spin * 4.0f, rungStep); y <= area.getBottom(); y += rungStep)
        {
            const auto phase = y * wave + spin;
            const auto dx = std::sin (phase) * amp;
            const auto face = std::abs (std::cos (phase)); // 1: the rung faces you, 0: seen edge-on
            const auto a = (0.25f + 0.55f * face) * (0.6f + 0.4f * l);
            g.setColour (heat (0.35f).withAlpha (a * 0.8f));
            g.drawLine (x - dx, y, x + dx, y, 1.3f);
            g.setColour (heat (0.05f).withAlpha (a));
            g.fillEllipse (x + dx - 1.6f, y - 1.6f, 3.2f, 3.2f);
            g.fillEllipse (x - dx - 1.6f, y - 1.6f, 3.2f, 3.2f);
        }
    }

    // the line itself, white-hot with a yellow edge
    g.setColour (juce::Colour (0xffffb020).withAlpha (0.9f));
    g.fillRect (juce::Rectangle<float> (x - 1.5f, top, 3.5f, height));
    g.setColour (juce::Colour (0xfffff6d8));
    g.fillRect (juce::Rectangle<float> (x - 0.5f, top, 1.5f, height));
}
} // namespace lynx::ui::fire
