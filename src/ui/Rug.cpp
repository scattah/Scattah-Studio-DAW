#include "ui/Rug.h"

#include <cmath>
#include <vector>

#include "ScattahArt.h"
#include "platform/Paths.h"
#include "ui/Theme.h"

namespace lynx::rug
{
namespace
{
struct Follower
{
    juce::Component::SafePointer<juce::Component> component;
    std::function<juce::Rectangle<int>()> areaOf;
};

struct Loop final : private juce::Timer, private juce::DeletedAtShutdown
{
    Loop()
    {
        // the pictures' places in the file: one JPEG after another
        const auto* d = reinterpret_cast<const unsigned char*> (scattahart::scattahrug_mjpg);
        const auto n = (std::size_t) scattahart::scattahrug_mjpgSize;
        std::size_t start = 0;
        for (std::size_t i = 0; i + 1 < n; ++i)
            if (d[i] == 0xff && d[i + 1] == 0xd8) start = i;
            else if (d[i] == 0xff && d[i + 1] == 0xd9) frames.push_back ({ start, i + 2 - start });
        on = ! setting().existsAsFile();
        load (juce::jmin (26, (int) frames.size() - 1));
        startTimerHz (8);
    }
    ~Loop() override { instance = nullptr; }

    static juce::File setting() { return platform::settingsFile ("rug-still"); }
    void load (int i)
    {
        if (i < 0 || i >= (int) frames.size()) return;
        at = i;
        const auto& f = frames[(std::size_t) i];
        if (auto next = juce::ImageFileFormat::loadFrom (scattahart::scattahrug_mjpg + f.first, f.second); next.isValid())
            picture = next;
    }
    void timerCallback() override
    {
        if (! on || ! shown() || frames.size() < 2 || ! juce::Process::isForegroundProcess() || (busy && busy()))
            return;
        std::erase_if (followers, [] (const Follower& f) { return f.component == nullptr; });
        bool any = false;
        for (const auto& f : followers) any = any || f.component->isShowing();
        if (! any) return;
        if (at + step >= (int) frames.size() || at + step < 0) step = -step; // there and back: no jump
        load (at + step);
        for (const auto& f : followers)
            if (f.component != nullptr && f.component->isShowing())
                if (const auto r = f.areaOf(); ! r.isEmpty())
                    f.component->repaint (r);
    }

    std::vector<std::pair<std::size_t, std::size_t>> frames;
    std::vector<Follower> followers;
    std::function<bool()> busy;
    juce::Image picture;
    int at = 0, step = 1;
    bool on = true;
    static Loop* instance;
};
Loop* Loop::instance = nullptr;
Loop& loop()
{
    if (Loop::instance == nullptr) Loop::instance = new Loop();
    return *Loop::instance;
}
} // namespace

bool shown() { return theme::glass(); }
bool moving() { return loop().on; }
void setMoving (bool on)
{
    loop().on = on;
    if (on) Loop::setting().deleteFile();
    else Loop::setting().replaceWithText ("still");
}
void follow (juce::Component& c, std::function<juce::Rectangle<int>()> areaOf) { loop().followers.push_back ({ &c, std::move (areaOf) }); }
void setBusyTest (std::function<bool()> busy) { loop().busy = std::move (busy); }

void paint (juce::Graphics& g, juce::Rectangle<int> whole, float focus, juce::Colour tint, float dark)
{
    if (whole.isEmpty() || ! g.clipRegionIntersects (whole)) return;
    const juce::Graphics::ScopedSaveState keep (g);
    g.reduceClipRegion (whole);
    const auto& p = loop().picture;
    if (p.isValid())
    {
        const auto r = whole.toFloat();
        const auto scale = juce::jmax (r.getWidth() / (float) p.getWidth(), r.getHeight() / (float) p.getHeight());
        const auto h = (float) p.getHeight() * scale;
        const auto y = juce::jlimit (juce::jmin (r.getY(), r.getBottom() - h), r.getY(), r.getCentreY() - h * focus);
        g.setImageResamplingQuality (juce::Graphics::lowResamplingQuality);
        g.setOpacity (1.0f);
        g.drawImageTransformed (p, juce::AffineTransform::scale (scale).translated (r.getCentreX() - (float) p.getWidth() * scale * 0.5f, y));
    }
    g.setColour (tint.withAlpha (dark));
    g.fillRect (whole);
}
} // namespace lynx::rug
