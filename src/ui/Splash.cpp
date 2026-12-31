#include "ui/Splash.h"

#include <atomic>
#include <mutex>
#include <optional>
#include <thread>

#include "ScattahArt.h"
#include "core/StartupSound.h"
#include "engine/PluginHost.h"
#include "ui/I18n.h"
#include "ui/Theme.h"
#include "ui/WindowOwner.h"

#include <cstring>

#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #include <windows.h>
 #undef near // (windows.h; the drawing below has a variable of that name)
 #undef far
#endif

namespace lynx
{
namespace
{
double clamp01 (double x) { return juce::jlimit (0.0, 1.0, x); }
} // namespace

// --- options --------------------------------------------------------------------------------------

StartupOptions StartupOptions::load()
{
    StartupOptions options;
    juce::StringArray lines;
    lines.addLines (PluginHost::settingsFolder().getChildFile ("ui-options.txt").loadFileAsString());

    for (const auto& line : lines)
    {
        const auto key = line.upToFirstOccurrenceOf ("=", false, false).trim();
        const auto on = line.fromFirstOccurrenceOf ("=", false, false).trim() != "0";

        if (key == "splash")
            options.splash = on;
        else if (key == "startupSound")
            options.sound = on;
    }

    return options;
}

std::shared_ptr<const SampleData> makeStartupSample()
{
    auto sound = startup::makeSound (48000.0);
    auto sample = std::make_shared<SampleData>();
    sample->left = std::move (sound.left);
    sample->right = std::move (sound.right);
    sample->sampleRate = sound.sampleRate;
    return sample;
}

// --- the splash -----------------------------------------------------------------------------------

SplashScreen::SplashScreen()
    : logoMark (logoImage())   // the app icon by w3teal (512 px, src/ui/LogoData.h)
{
    setOpaque (false);
    setSize (width, height);
    status = tr ("Starting the audio engine...");
}

SplashScreen::~SplashScreen()
{
    stopTimer();
}

void SplashScreen::showOnDesktop()
{
    if (const auto* display = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay())
        setCentrePosition (display->userArea.getCentre());

    addToDesktop (0); // no title bar, no taskbar entry
    setAlwaysOnTop (true);
    setVisible (true);
    toFront (false);
    startTimerHz (60);
}

void SplashScreen::startClock()
{
    clockStartMs = juce::Time::getMillisecondCounterHiRes();
    time = 0.0;
}

double SplashScreen::remainingDuration (double sinceProcessStart, double landing)
{
    return juce::jmax (landing, minimumDuration - juce::jmax (0.0, sinceProcessStart));
}

double SplashScreen::getElapsed() const
{
    return clockStartMs < 0.0 ? 0.0 : (juce::Time::getMillisecondCounterHiRes() - clockStartMs) / 1000.0;
}

void SplashScreen::setStatus (const juce::String& text)
{
    status = text;
    repaint();
}

void SplashScreen::finish (std::function<void()> whenGone)
{
    onGone = std::move (whenGone);
    fadeStartMs = juce::Time::getMillisecondCounterHiRes();

    if (! isTimerRunning())
        startTimerHz (60);
}

void SplashScreen::whenLanded (double seconds, std::function<void()> then)
{
    onLanded = std::move (then);
    juce::Timer::callAfterDelay (juce::roundToInt (seconds * 1000.0), [safe = juce::Component::SafePointer<SplashScreen> (this)] {
        if (safe != nullptr)
            if (auto landed = std::exchange (safe->onLanded, nullptr)) landed();
    });
}

void SplashScreen::setProgress (double done, const juce::String& text)
{
    wanted = done;
    status = text;
    repaint();
}

void SplashScreen::mouseUp (const juce::MouseEvent&)
{
    if (onLanded != nullptr) // (straight to the mango: the loading starts now)
        clockStartMs = juce::Time::getMillisecondCounterHiRes() - barDuration * 1000.0;
    if (auto landed = std::exchange (onLanded, nullptr)) landed();
}

void SplashScreen::setTimeForSnapshot (double seconds)
{
    time = seconds;
    repaint();
}

void SplashScreen::timerCallback()
{
    time = getElapsed();
    if (wanted >= 0.0) shown += (wanted - shown) * (wanted >= 1.0 ? 0.24 : 0.12);

    if (fadeStartMs >= 0.0)
    {
        const auto f = (juce::Time::getMillisecondCounterHiRes() - fadeStartMs) / 1000.0 / fadeOutTime;
        setAlpha ((float) (1.0 - clamp01 (f)));

        if (f >= 1.0)
        {
            stopTimer();
            setVisible (false);
            removeFromDesktop();

            if (auto gone = std::move (onGone))
                juce::MessageManager::callAsync (std::move (gone)); // may delete this splash
            return;
        }
    }

    repaint();
}

void SplashScreen::paint (juce::Graphics& g)
{
    if (clockStartMs >= 0.0 && fadeStartMs < 0.0) // (the drop's frames: see getDropFrames)
    {
        const auto now = juce::Time::getMillisecondCounterHiRes();
        if (getElapsed() <= 1.05)
        {
            if (lastDropPaintMs >= 0.0)
                longestDropGapMs = juce::jmax (longestDropGapMs, now - lastDropPaintMs);
            ++dropFrames;
        }
        lastDropPaintMs = now;
    }

    SplashFrame frame;
    frame.t = time;
    frame.barDuration = barDuration;
    frame.progress = wanted >= 0.0 ? shown : -1.0;
    frame.status = status;
    frame.subtitle = juce::String ("The floor is your canvas");
    frame.version = tr ("Version {0}", { JUCE_APPLICATION_VERSION_STRING });
    frame.logo = &logoMark;
    drawSplashFrame (g, frame);

    if (auto first = std::exchange (onFirstFrame, nullptr))
    {
        firstFrameTime = std::chrono::steady_clock::now();
        juce::MessageManager::callAsync (std::move (first)); // (after this frame is on the screen)
    }
}

std::array<juce::Font, 4> makeSplashFonts()
{
    std::array<juce::Font, 4> fonts { juce::Font (juce::FontOptions (78.0f, juce::Font::bold)), juce::Font (juce::FontOptions (30.0f, juce::Font::bold)),
                                      juce::Font (theme::font (theme::type::title)), juce::Font (theme::font (theme::type::small, true)) };
    for (auto& f : fonts)
        f.getTypefacePtr(); // (looked up here, once)
    return fonts;
}

namespace
{
// the loading bar: a drum loop as a heat camera would see it (time to the right, low notes at the bottom)
// (quiet is see-through; then electric blue, crimson, orange-red, orange, yellow)
juce::Colour heat (float v)
{
    static const std::pair<float, juce::Colour> steps[] { { 0.00f, juce::Colour (0x000a3cff) }, { 0.10f, juce::Colour (0x3a0a3cff) }, { 0.24f, juce::Colour (0xe60648ff) },
                                                          { 0.36f, juce::Colour (0xff1e8bff) }, { 0.45f, juce::Colour (0xffc4123a) }, { 0.57f, juce::Colour (0xffff3a16) },
                                                          { 0.68f, juce::Colour (0xffff8a1a) }, { 0.80f, juce::Colour (0xffffc91f) }, { 1.00f, juce::Colour (0xfffff59a) } };
    const auto x = juce::jlimit (0.0f, 1.0f, v);
    size_t k = 0;
    while (k + 2 < std::size (steps) && x > steps[k + 1].first) ++k;
    return steps[k].second.interpolatedWith (steps[k + 1].second, (x - steps[k].first) / (steps[k + 1].first - steps[k].first));
}
struct Hit { float at, tall, loud, fade; }; // where (0 ... 1), how high up it reaches, how strong, how long it rings
const Hit hits[] { { 0.0f, 0.95f, 1.0f, 0.10f }, { 0.125f, 0.80f, 0.62f, 0.05f }, { 0.25f, 0.88f, 0.95f, 0.09f }, { 0.375f, 0.82f, 0.60f, 0.045f }, { 0.4375f, 0.70f, 0.74f, 0.06f },
                   { 0.5f, 0.97f, 1.0f, 0.11f }, { 0.625f, 0.80f, 0.62f, 0.05f }, { 0.6875f, 0.76f, 0.80f, 0.06f }, { 0.75f, 0.92f, 1.0f, 0.10f }, { 0.875f, 0.84f, 0.66f, 0.05f }, { 0.9375f, 0.86f, 0.72f, 0.04f } };
constexpr int heatW = 1040, heatH = 128;

float loudAt (float x)
{
    float v = 0.0f;
    for (const auto& h : hits)
        if (x >= h.at) v = juce::jmax (v, h.loud * std::exp (-(x - h.at) / h.fade));
    return v;
}
juce::Image makeHeat()
{
    juce::Image image (juce::Image::ARGB, heatW, heatH, true, juce::SoftwareImageType());
    juce::Image::BitmapData to (image, juce::Image::BitmapData::writeOnly);
    juce::Random dice (27);
    for (int y = 0; y < heatH; ++y)
    {
        const auto up = 1.0f - (float) y / (float) heatH;
        float smear = 0.0f; // (a note's streak lasts a few pixels to the right)
        for (int x = 0; x < heatW; ++x)
        {
            const auto u = (float) x / (float) heatW;
            float v = 0.0f;
            for (const auto& h : hits)
            {
                if (u < h.at) continue;
                const auto age = (u - h.at) / h.fade;
                const auto top = h.tall * (1.0f - 0.16f * juce::jmin (1.0f, age));
                const auto edge = juce::jlimit (0.0f, 1.0f, (top - up) * 9.0f + 0.5f);
                v = juce::jmax (v, h.loud * edge * (0.34f * std::exp (-age * 0.35f) + 0.72f * std::exp (-age * (0.7f + up * 1.1f))));
            }
            v += up < 0.05f ? 0.30f : 0.0f; // (the bass never quite stops)
            if (dice.nextInt (5) == 0) smear = dice.nextFloat();
            v *= 0.62f + 0.30f * dice.nextFloat() + 0.28f * smear;
            to.setPixelColour (x, y, heat (v));
        }
    }
    return image;
}
} // namespace

void drawSplashFrame (juce::Graphics& g, const SplashFrame& frame)
{
    std::optional<std::array<juce::Font, 4>> made;
    if (frame.fonts == nullptr) made = makeSplashFonts();
    const auto* fonts = frame.fonts != nullptr ? frame.fonts : made->data();
    const auto disc = juce::ImageCache::getFromMemory (scattahart::scattahdischd_png, scattahart::scattahdischd_pngSize);
    const auto centre = juce::ImageCache::getFromMemory (scattahart::scattahcenter_png, scattahart::scattahcenter_pngSize);
    const auto mango = juce::ImageCache::getFromMemory (scattahart::scattahmangohd_png, scattahart::scattahmangohd_pngSize);
    const auto all = juce::jmax (0.5, frame.barDuration);
    const auto t = frame.t;
    const auto u = clamp01 (t / all);
    const auto ease = [] (double x) { x = clamp01 (x); return (float) (x * x * (3.0 - 2.0 * x)); };

    // ---- the disc, and the way into its middle: it turns, slows down and stops upright (55 %), then opens (by 88 %)
    const juce::Point<float> c ((float) SplashScreen::width * 0.5f, 290.0f);
    constexpr float radius = 262.0f;
    const auto in = ease ((u - 0.56) / 0.32);
    const auto open = in * in * (2.0f - in);           // (it starts slowly and ends softly)
    const auto zoom = 1.0f + 2.90f * open;
    const auto pulse = 1.0f;
    const auto gone = ease ((u - 0.82) / 0.12);        // the disc's black middle clears, and the mango is by itself
    const auto spin = 1.0 - clamp01 (u / 0.54);
    const auto turn = (float) (-juce::MathConstants<double>::twoPi * 2.0 * spin * spin * spin); // (two turns, ending exactly upright)
    g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
    if (disc.isValid() && gone < 1.0f)
    {
        juce::Graphics::ScopedSaveState s (g);
        g.setOpacity (1.0f - gone);
        juce::Path round;
        round.addEllipse (juce::Rectangle<float> (radius * 2.0f, radius * 2.0f).withCentre (c));
        // (the black middle clears as it opens: what is behind the disc shows through)
        const auto hub = radius * pulse * zoom * 0.222f;
        const auto clear = ease ((in - 0.08) / 0.25);
        if (clear > 0.0f)
        {
            round.setUsingNonZeroWinding (false);
            round.addEllipse (juce::Rectangle<float> (hub * 2.0f, hub * 2.0f).withCentre (c));
        }
        g.reduceClipRegion (round);
        const auto k = 2.0f * radius * pulse * zoom / (float) disc.getWidth();
        g.beginTransparencyLayer (1.0f - gone);
        g.setOpacity (1.0f);
        g.drawImageTransformed (disc, juce::AffineTransform::translation (-(float) disc.getWidth() * 0.5f, -(float) disc.getHeight() * 0.5f).scaled (k).rotated (turn).translated (c.x, c.y));
        // its middle stays upright
        if (clear <= 0.0f)
        {
            g.setColour (juce::Colours::black);
            g.fillEllipse (juce::Rectangle<float> (hub * 2.0f, hub * 2.0f).withCentre (c));
        }
        if (centre.isValid() && clear <= 0.0f)
        {
            const auto r = radius * pulse * zoom * 0.279f;
            g.drawImage (centre, juce::Rectangle<float> (r * 2.0f, r * 2.0f).withCentre (c.translated (-0.0082f * radius * zoom, 0.0041f * radius * zoom)));
        }
        // a light that goes round the glass
        g.setOpacity (1.0f);
        const auto a = (float) (t * 1.7);
        const auto far = c.translated (std::cos (a) * radius * 0.7f, std::sin (a) * radius * 0.7f);
        juce::ColourGradient shine (juce::Colours::white.withAlpha (0.26f * (1.0f - in)), far, juce::Colours::white.withAlpha (0.0f), far.translated (radius * 0.55f, 0.0f), true);
        g.setGradientFill (shine);
        g.fillEllipse (juce::Rectangle<float> (radius * 2.0f, radius * 2.0f).withCentre (c));
        g.endTransparencyLayer();
    }
    if (const auto black = 1.0f - ease ((in - 0.08) / 0.25); in > 0.08f && black > 0.0f)
    {
        const auto hub = juce::jmin (radius, radius * zoom * 0.222f);
        g.setColour (juce::Colours::black.withAlpha (black));
        g.fillEllipse (juce::Rectangle<float> (hub * 2.0f, hub * 2.0f).withCentre (c));
        if (centre.isValid()) // (the small mango stays until the big one is there: the disc's clip has a hole now)
        {
            juce::Graphics::ScopedSaveState s (g);
            juce::Path round;
            round.addEllipse (juce::Rectangle<float> (radius * 2.0f, radius * 2.0f).withCentre (c));
            g.reduceClipRegion (round);
            g.setOpacity (black);
            const auto r = radius * zoom * 0.279f;
            g.drawImage (centre, juce::Rectangle<float> (r * 2.0f, r * 2.0f).withCentre (c.translated (-0.0082f * radius * zoom, 0.0041f * radius * zoom)));
        }
    }
    if (mango.isValid() && in > 0.08f)
    {
        // the mango of the middle grows into the whole drawing (the small one is a little wider)
        const auto land = ease ((u - 0.90) / 0.10);
        const auto bob = 1.0f + 0.05f * std::sin (land * juce::MathConstants<float>::pi);
        const auto high = 2.0f * radius * pulse * 0.2386f * zoom * bob;
        const auto kY = high / (float) mango.getHeight(), kX = kY * (1.0f - 0.034f * (1.0f - ease ((in - 0.1) / 0.8)));
        if (gone > 0.0f)
        {
            juce::ColourGradient glow (juce::Colour (0xffffb22e).withAlpha (0.55f * gone), c, juce::Colour (0x00ff8a1a), c.translated (radius * 0.98f, 0.0f), true);
            glow.addColour (0.45, juce::Colour (0xffff8a1a).withAlpha (0.32f * gone));
            g.setGradientFill (glow);
            g.fillEllipse (juce::Rectangle<float> (radius * 2.0f, radius * 2.0f).withCentre (c));
        }
        g.setOpacity (ease ((in - 0.08) / 0.25));
        g.drawImageTransformed (mango, juce::AffineTransform::translation (-(float) mango.getWidth() * 0.5f, -(float) mango.getHeight() * 0.5f)
                                           .scaled (kX, kY)
                                           .translated (c.x - 0.0115f * radius * zoom * (1.0f - gone), c.y - 0.0230f * radius * zoom * (1.0f - gone)));
        g.setOpacity (1.0f);
    }

    // ---- the loading bar
    static const auto heatMap = makeHeat();
    const auto box = juce::Rectangle<float> (60.0f, 574.0f, (float) SplashScreen::width - 120.0f, 104.0f);
    const auto part = frame.progress >= 0.0 ? (float) (frame.progress > 0.995 ? 1.0 : frame.progress) : t <= 0.0 ? 0.0f : (float) clamp01 (0.04 + 0.96 * ease (u / 0.97));
    const auto text = box.withTrimmedLeft (16.0f).withTrimmedRight (16.0f).withHeight (26.0f).translated (0.0f, 3.0f);
    g.setFont (fonts[3].withHeight (15.0f));
    // (no card behind it: a soft dark edge keeps the words readable on any desktop picture)
    const auto say = [&] (const juce::String& words, juce::Colour colour, juce::Justification side) {
        g.setColour (juce::Colours::black.withAlpha (0.30f));
        for (const auto& d : { juce::Point<float> (-1.5f, 0.0f), juce::Point<float> (1.5f, 0.0f), juce::Point<float> (0.0f, -1.5f), juce::Point<float> (0.0f, 1.8f),
                               juce::Point<float> (-1.0f, -1.0f), juce::Point<float> (1.0f, -1.0f), juce::Point<float> (-1.0f, 1.0f), juce::Point<float> (1.0f, 1.0f) })
            g.drawText (words, text + d, side, true);
        g.setColour (colour);
        g.drawText (words, text, side, true);
    };
    say (part >= 1.0f ? tr ("Ready") : frame.status, juce::Colours::white, juce::Justification::centredLeft);
    say (juce::String (juce::roundToInt (part * 100.0f)) + "%", juce::Colour (0xffffc91f), juce::Justification::centredRight);

    const auto map = juce::Rectangle<float> (box.getX() + 14.0f, box.getY() + 31.0f, box.getWidth() - 28.0f, 46.0f);
    const auto wave = juce::Rectangle<float> (map.getX(), map.getBottom() + 4.0f, map.getWidth(), 16.0f);
    const auto at = map.getX() + map.getWidth() * part;
    {
        juce::Graphics::ScopedSaveState s (g);
        juce::Path round;
        round.addRoundedRectangle (map, 5.0f);
        g.reduceClipRegion (round);
        g.setOpacity (0.20f); // (what is still to come: only just there)
        g.drawImage (heatMap, map, juce::RectanglePlacement::stretchToFit);
        g.setOpacity (1.0f);
        {
            juce::Graphics::ScopedSaveState done (g);
            g.reduceClipRegion (map.withRight (at).toNearestInt());
            g.drawImage (heatMap, map, juce::RectanglePlacement::stretchToFit);
        }
        for (const auto& h : hits) // the beats, marked
        {
            g.setColour (juce::Colour (0xffffd48a).withAlpha (h.at <= part ? 0.75f : 0.16f));
            g.fillRect (map.getX() + map.getWidth() * h.at, map.getY(), 1.0f, map.getHeight());
        }
        juce::ColourGradient warm (juce::Colour (0xffff7a1a).withAlpha (0.65f), at, 0.0f, juce::Colour (0x00ff7a1a), at - 34.0f, 0.0f, false);
        g.setGradientFill (warm);
        g.fillRect (at - 34.0f, map.getY(), 34.0f, map.getHeight());
    }
    // the same loop as a wave
    for (int i = 0; i < 128; ++i)
    {
        const auto x = (float) i / 128.0f;
        const auto loud = juce::jlimit (0.06f, 1.0f, loudAt (x) * (0.72f + 0.28f * std::abs (std::sin ((float) i * 2.7f))));
        const auto lit = x <= part;
        g.setColour (lit ? heat (0.42f + 0.55f * loud) : juce::Colours::white.withAlpha (0.30f));
        g.fillRoundedRectangle (juce::Rectangle<float> (2.2f, wave.getHeight() * loud).withCentre ({ wave.getX() + wave.getWidth() * x + 1.6f, wave.getCentreY() }), 1.1f);
    }
    if (part > 0.0f)
    {
        g.setColour (juce::Colour (0xfffff2b0));
        g.fillRoundedRectangle (at - 1.0f, map.getY() - 2.0f, 2.0f, map.getHeight() + 22.0f, 1.0f);
    }
}
// --- the card on a thread of its own (Windows, round 190hd) --------------------------------------
//
// The card was a JUCE window on the message thread: the start-up could not build the main window or open the audio
// device while the logo dropped (each would stop the drop), and its logo was the process's first Direct2D image, so
// the Direct3D 11 + Direct2D device (~0.35-0.4 s) was made before the card could show. Here the same drawing
// (drawSplashFrame) runs on a thread of its own with the CPU (JUCE's software renderer, JUCE patch 30: no Direct2D
// image on this thread) into a layered window of its own (UpdateLayeredWindow, as JUCE's own transparent windows do
// without Direct2D): the card shows within a few tens of milliseconds and its 60 frames a second no longer depend on
// what the message thread does. Same size, place, drop, timing and fade as the JUCE card. LYNX_SPLASH_THREAD=0: the
// JUCE card.
#if JUCE_WINDOWS
} // namespace lynx

namespace juce
{
void lynxSoftwareImagesOnThisThread (bool on); // cmake/LynxPatchJuce.cmake fix 30
}

namespace lynx
{
namespace
{
double steadySeconds()
{
    return std::chrono::duration<double> (std::chrono::steady_clock::now().time_since_epoch()).count();
}

class ThreadedSplash final : public StartupSplash
{
public:
    ThreadedSplash()
        : fonts (makeSplashFonts()),
          subtitle (juce::String ("The floor is your canvas")),
          version (tr ("Version {0}", { JUCE_APPLICATION_VERSION_STRING })),
          dropStatus (tr ("Loading the workspace...")),
          status (tr ("Starting the audio engine..."))
    {
        wake = CreateEventW (nullptr, FALSE, FALSE, nullptr);
    }

    ~ThreadedSplash() override
    {
        quit = true;
        if (wake != nullptr)
            SetEvent (wake);
        if (thread.joinable())
            thread.join();
        if (wake != nullptr)
            CloseHandle (wake);
    }

    void showOnDesktop() override
    {
        if (! thread.joinable())
            thread = std::thread ([this] { run(); });
    }

    void startClock() override { clockStart.store (steadySeconds()); }

    double getElapsed() const override
    {
        const auto start = clockStart.load();
        return start < 0.0 ? 0.0 : steadySeconds() - start;
    }

    void setStatus (const juce::String& text) override
    {
        const std::scoped_lock hold (lock);
        status = text;
    }

    void setBarDuration (double seconds) override { barDuration.store (seconds); }

    void raise() override
    {
        raiseAsked = true;
        SetEvent (wake);
    }

    void finish (std::function<void()> whenGone) override
    {
        {
            const std::scoped_lock hold (lock);
            onGone = std::move (whenGone);
        }
        fadeStart.store (steadySeconds());
        SetEvent (wake);
    }

    int getDropFrames() const override { return dropFrames.load(); }
    double getLongestDropGapMs() const override { return longestDropGapMs.load(); }

    std::chrono::steady_clock::time_point getFirstFrameTime() const override
    {
        return std::chrono::steady_clock::time_point (std::chrono::steady_clock::duration (firstFrameTicks.load()));
    }

    bool drawsOnItsOwnThread() const override { return true; }

    void whenLanded (double seconds, std::function<void()> then) override
    {
        {
            const std::scoped_lock hold (lock);
            onLanded = std::move (then);
        }
        landingAt.store (seconds);
    }

    double getLongestDropGapAt() const override { return longestDropGapAt.load(); }

    juce::String getLongestDropGapDetail() const override
    {
        const std::scoped_lock hold (lock);
        return longestGapDetail;
    }

private:
    // runs `f` on the message thread unless this card is gone by then (it is deleted there)
    void post (std::function<void (ThreadedSplash&)> f)
    {
        juce::MessageManager::callAsync ([weak = std::weak_ptr<int> (alive), self = this, f = std::move (f)] {
            if (! weak.expired())
                f (*self);
        });
    }

    void run()
    {
        juce::lynxSoftwareImagesOnThisThread (true);
        SetThreadPriority (GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
        // its window in physical pixels, like JUCE's (per-monitor DPI awareness)
        using SetContext = HANDLE (WINAPI*) (HANDLE);
        if (auto* user32 = GetModuleHandleW (L"user32.dll"))
            if (auto set = reinterpret_cast<SetContext> (reinterpret_cast<void*> (GetProcAddress (user32, "SetThreadDpiAwarenessContext"))))
                set (reinterpret_cast<HANDLE> (static_cast<std::intptr_t> (-4))); // DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2

        const auto logo = decodeLogoImage();

        // centred in the main display's work area (JUCE's card: the primary display's user area)
        const auto monitor = MonitorFromPoint (POINT { 0, 0 }, MONITOR_DEFAULTTOPRIMARY);
        MONITORINFO info {};
        info.cbSize = sizeof (info);
        GetMonitorInfoW (monitor, &info);
        UINT dpiX = 96, dpiY = 96;
        using GetDpi = HRESULT (WINAPI*) (HMONITOR, int, UINT*, UINT*);
        if (auto* shcore = LoadLibraryW (L"shcore.dll"))
            if (auto get = reinterpret_cast<GetDpi> (reinterpret_cast<void*> (GetProcAddress (shcore, "GetDpiForMonitor"))))
                if (FAILED (get (monitor, 0 /* MDT_EFFECTIVE_DPI */, &dpiX, &dpiY)))
                    dpiX = 96;
        const auto scale = juce::jmax (1.0, (double) dpiX / 96.0);
        const auto w = juce::roundToInt (SplashScreen::width * scale), h = juce::roundToInt (SplashScreen::height * scale);
        const auto& work = info.rcWork;
        const auto x = (work.left + work.right) / 2 - w / 2, y = (work.top + work.bottom) / 2 - h / 2;

        const auto instance = GetModuleHandleW (nullptr);
        WNDCLASSEXW windowClass {};
        windowClass.cbSize = sizeof (windowClass);
        windowClass.lpfnWndProc = DefWindowProcW;
        windowClass.hInstance = instance;
        windowClass.hCursor = LoadCursorW (nullptr, MAKEINTRESOURCEW (32512)); // (IDC_ARROW)
        windowClass.lpszClassName = L"LYNXSplashCard";
        RegisterClassExW (&windowClass);
        // no title (nothing looks for it), no taskbar entry, never activated
        const auto window = CreateWindowExW (WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, windowClass.lpszClassName, L"",
                                             WS_POPUP, x, y, w, h, nullptr, nullptr, instance, nullptr);

        BITMAPINFO bitmapInfo {};
        bitmapInfo.bmiHeader.biSize = sizeof (BITMAPINFOHEADER);
        bitmapInfo.bmiHeader.biWidth = w;
        bitmapInfo.bmiHeader.biHeight = -h; // (top-down)
        bitmapInfo.bmiHeader.biPlanes = 1;
        bitmapInfo.bmiHeader.biBitCount = 32;
        bitmapInfo.bmiHeader.biCompression = BI_RGB;
        void* bits = nullptr;
        const auto dib = window != nullptr ? CreateDIBSection (nullptr, &bitmapInfo, DIB_RGB_COLORS, &bits, nullptr, 0) : nullptr;
        const auto memoryDc = CreateCompatibleDC (nullptr);
        const auto oldBitmap = dib != nullptr ? SelectObject (memoryDc, dib) : nullptr;
        // (high resolution where Windows has it: 60 frames a second on the dot)
        auto timer = CreateWaitableTimerExW (nullptr, nullptr, 0x00000002 /* CREATE_WAITABLE_TIMER_HIGH_RESOLUTION */, TIMER_ALL_ACCESS);
        if (timer == nullptr)
            timer = CreateWaitableTimerW (nullptr, FALSE, nullptr);

        if (window == nullptr || dib == nullptr || bits == nullptr)
        {
            // (no card: the start-up goes on all the same)
            firstFrameTicks.store (std::chrono::steady_clock::now().time_since_epoch().count());
            post ([] (ThreadedSplash& s) { if (auto first = std::exchange (s.onFirstFrame, nullptr)) first(); });
            while (! quit && fadeStart.load() < 0.0)
                WaitForSingleObject (wake, 50);
            if (! quit)
                post ([] (ThreadedSplash& s) { s.gone(); });
            cleanUp (window, memoryDc, oldBitmap, dib, timer);
            return;
        }

        juce::Image frame (juce::Image::ARGB, w, h, true, juce::SoftwareImageType());
        // every glyph the card will draw, once, before its first frame (an outline looked up mid-drop waited for the
        // font system while the message thread loaded the window's fonts: a frame of ~0.1 s)
        {
            SplashFrame warm;
            warm.t = 1.6;
            warm.status = dropStatus + " " + status;
            warm.subtitle = subtitle;
            warm.version = version;
            warm.logo = &logo;
            warm.fonts = fonts.data();
            juce::Graphics g (frame);
            g.addTransform (juce::AffineTransform::scale ((float) scale));
            drawSplashFrame (g, warm);
        }
        constexpr double period = 1.0 / 60.0;
        auto next = steadySeconds();
        auto shown = false, faded = false;
        auto lastDropPaint = -1.0;

        while (! quit)
        {
            const auto now = steadySeconds();
            const auto start = clockStart.load(), fade = fadeStart.load();
            const auto t = start < 0.0 ? 0.0 : now - start;
            auto alpha = 1.0;
            if (fade >= 0.0)
            {
                const auto f = (now - fade) / SplashScreen::fadeOutTime;
                alpha = 1.0 - clamp01 (f);
                if (f >= 1.0)
                {
                    faded = true;
                    break;
                }
            }
            if (start >= 0.0 && fade < 0.0 && t <= 1.05) // (the drop's frames, as the JUCE card counts them)
            {
                if (lastDropPaint >= 0.0 && (now - lastDropPaint) * 1000.0 > longestDropGapMs.load())
                {
                    longestDropGapMs.store ((now - lastDropPaint) * 1000.0);
                    longestDropGapAt.store (t);
                    const std::scoped_lock hold (lock); // (what the frame before it spent its time on)
                    longestGapDetail = "draw " + juce::String (spent[0], 1) + " ms, show " + juce::String (spent[1], 1) + " ms, messages "
                                       + juce::String (spent[2], 1) + " ms, wait " + juce::String (spent[3], 1) + " ms";
                }
                ++dropFrames;
                lastDropPaint = now;
            }
            if (const auto landing = landingAt.load(); start >= 0.0 && landing >= 0.0 && t >= landing)
            {
                landingAt.store (-1.0);
                post ([] (ThreadedSplash& s) {
                    std::function<void()> then;
                    {
                        const std::scoped_lock hold (s.lock);
                        then = std::move (s.onLanded);
                    }
                    if (then)
                        then(); // (may delete this card)
                });
            }

            auto mark = steadySeconds();
            const auto lap = [&mark] (double& into) { const auto n = steadySeconds(); into = (n - mark) * 1000.0; mark = n; };
            SplashFrame look;
            look.t = t;
            look.barDuration = barDuration.load();
            {
                const std::scoped_lock hold (lock);
                look.status = status;
            }
            look.subtitle = subtitle;
            look.version = version;
            look.logo = &logo;
            look.fonts = fonts.data();
            frame.clear (frame.getBounds());
            {
                juce::Graphics g (frame);
                g.addTransform (juce::AffineTransform::scale ((float) scale));
                drawSplashFrame (g, look);
            }
            {
                const juce::Image::BitmapData pixels (frame, juce::Image::BitmapData::readOnly);
                for (int row = 0; row < h; ++row) // (premultiplied BGRA, as UpdateLayeredWindow wants)
                    std::memcpy (static_cast<std::uint8_t*> (bits) + (std::size_t) row * (std::size_t) w * 4, pixels.getLinePointer (row), (std::size_t) w * 4);
            }
            lap (spent[0]);
            POINT source { 0, 0 }, place { x, y };
            SIZE size { w, h };
            BLENDFUNCTION blend { AC_SRC_OVER, 0, (BYTE) juce::roundToInt (alpha * 255.0), AC_SRC_ALPHA };
            UpdateLayeredWindow (window, nullptr, &place, &size, memoryDc, &source, 0, &blend, ULW_ALPHA);
            if (raiseAsked.exchange (false))
                SetWindowPos (window, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
            if (! std::exchange (shown, true))
            {
                ShowWindow (window, SW_SHOWNOACTIVATE);
                firstFrameTicks.store (std::chrono::steady_clock::now().time_since_epoch().count());
                post ([] (ThreadedSplash& s) { if (auto first = std::exchange (s.onFirstFrame, nullptr)) first(); });
            }
            lap (spent[1]);

            MSG message;
            while (PeekMessageW (&message, nullptr, 0, 0, PM_REMOVE))
            {
                TranslateMessage (&message);
                DispatchMessageW (&message);
            }
            lap (spent[2]);

            // the next tick of a 60 Hz clock (a tick missed is skipped, as JUCE's timer does)
            next += period;
            const auto later = steadySeconds();
            while (next <= later)
                next += period;
            LARGE_INTEGER due;
            due.QuadPart = -juce::jmax ((LONGLONG) 1, (LONGLONG) ((next - later) * 1.0e7)); // (relative, 100 ns units)
            // (the timeout: the tick plus a little, in case the timer never signals; never a long wait)
            const auto timeoutMs = (DWORD) juce::jmax (1, (int) std::ceil ((next - later) * 1000.0) + 2);
            if (timer != nullptr && SetWaitableTimer (timer, &due, 0, nullptr, nullptr, FALSE))
            {
                const HANDLE waitFor[] = { timer, wake };
                MsgWaitForMultipleObjects (2, waitFor, FALSE, timeoutMs, QS_ALLINPUT);
            }
            else
            {
                MsgWaitForMultipleObjects (1, &wake, FALSE, timeoutMs, QS_ALLINPUT);
            }
            lap (spent[3]);
        }

        ShowWindow (window, SW_HIDE);
        cleanUp (window, memoryDc, oldBitmap, dib, timer);
        if (faded && ! quit)
            post ([] (ThreadedSplash& s) { s.gone(); });
    }

    static void cleanUp (HWND window, HDC memoryDc, HGDIOBJ oldBitmap, HBITMAP dib, HANDLE timer)
    {
        if (window != nullptr)
            DestroyWindow (window);
        if (oldBitmap != nullptr)
            SelectObject (memoryDc, oldBitmap);
        if (dib != nullptr)
            DeleteObject (dib);
        if (memoryDc != nullptr)
            DeleteDC (memoryDc);
        if (timer != nullptr)
            CloseHandle (timer);
    }

    // (message thread) the fade has ended
    void gone()
    {
        std::function<void()> then;
        {
            const std::scoped_lock hold (lock);
            then = std::move (onGone);
        }
        if (then)
            then(); // (may delete this card)
    }

    const std::array<juce::Font, 4> fonts;
    const juce::String subtitle, version, dropStatus;
    mutable std::mutex lock; // guards status, onGone, onLanded and longestGapDetail
    juce::String status;
    std::function<void()> onGone, onLanded;
    std::atomic<double> landingAt { -1.0 }, longestDropGapAt { -1.0 };
    double spent[4] {}; // (the splash thread) the last frame's draw, show, messages, wait, ms
    juce::String longestGapDetail; // (guarded by lock)
    std::atomic<double> clockStart { -1.0 }, fadeStart { -1.0 }, barDuration { SplashScreen::minimumDuration };
    std::atomic<bool> quit { false }, raiseAsked { false };
    std::atomic<int> dropFrames { 0 };
    std::atomic<double> longestDropGapMs { 0.0 };
    std::atomic<std::chrono::steady_clock::rep> firstFrameTicks { 0 };
    HANDLE wake = nullptr;
    std::shared_ptr<int> alive = std::make_shared<int> (0);
    std::thread thread; // (last)
};
} // namespace
#endif

juce::Array<juce::File> writeSplashShots (const juce::File& folder)
{
    juce::Array<juce::File> written;
    folder.createDirectory();
    const auto fonts = makeSplashFonts();
    const auto gpuLogo = decodeLogoImage();
#if JUCE_WINDOWS
    juce::lynxSoftwareImagesOnThisThread (true);
#endif
    const auto cpuLogo = decodeLogoImage();
#if JUCE_WINDOWS
    juce::lynxSoftwareImagesOnThisThread (false);
#endif
    for (const auto scale : { 1.0f, 1.5f })
        for (const auto t : { 0.0, 0.7, 1.8, 2.45, 2.85, 3.4 })
            for (const auto cpu : { false, true })
            {
                const juce::SoftwareImageType software;
                const juce::NativeImageType native;
                const juce::ImageType& type = cpu ? static_cast<const juce::ImageType&> (software) : static_cast<const juce::ImageType&> (native);
                juce::Image image (juce::Image::ARGB, juce::roundToInt (SplashScreen::width * scale), juce::roundToInt (SplashScreen::height * scale), true, type);
                {
                    juce::Graphics g (image);
                    g.addTransform (juce::AffineTransform::scale (scale));
                    SplashFrame frame;
                    frame.t = t;
                    frame.barDuration = SplashScreen::showTime;
                    frame.status = tr ("Loading the workspace...");
                    frame.subtitle = juce::String ("The floor is your canvas");
                    frame.version = tr ("Version {0}", { JUCE_APPLICATION_VERSION_STRING });
                    frame.logo = cpu ? &cpuLogo : &gpuLogo;
                    frame.fonts = fonts.data();
                    drawSplashFrame (g, frame);
                }
                const auto file = folder.getChildFile ("splash-" + juce::String (juce::roundToInt (scale * 100)) + "-" + juce::String (t, 2) + (cpu ? "-cpu" : "-gpu") + ".png");
                file.deleteFile();
                if (juce::FileOutputStream out (file); out.openedOk() && juce::PNGImageFormat().writeImageToStream (image, out))
                    written.add (file);
            }
    return written;
}

std::unique_ptr<StartupSplash> makeStartupSplash()
{
#if JUCE_WINDOWS
    if (juce::SystemStats::getEnvironmentVariable ("LYNX_SPLASH_THREAD", {}) != "0")
        return std::make_unique<ThreadedSplash>();
#endif
    return std::make_unique<SplashScreen>();
}
} // namespace lynx
