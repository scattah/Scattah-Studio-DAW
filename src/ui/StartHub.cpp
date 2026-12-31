#include "ui/StartHub.h"

#include <ScattahArt.h>
#include <ScattahDemos.h>

#include "engine/ProjectFile.h"
#include "ui/I18n.h"
#include "ui/MangoFinder.h"
#include "ui/Theme.h"

namespace lynx::starthub
{
const std::vector<Demo>& demos()
{
    static const std::vector<Demo> all {
        { "trap", "Black Ice", "Dark trap", 0xffff2d55 },        { "melodic", "Golden Hour", "Melodic trap", 0xffffb13a },
        { "rage", "Red Alert", "Rage", 0xffff6a1a },             { "drill", "North Side", "UK drill", 0xff7a5cff },
        { "plugg", "Sugar Glass", "Plugg", 0xff38d6c0 },         { "phonk", "Midnight Drift", "Phonk", 0xffc04cff },
        { "jersey", "Turnpike", "Jersey club", 0xff5a8cff },     { "boombap", "Corner Store", "Boom bap", 0xffd08a3a },
        { "lofi", "Rainy Window", "Lo-fi", 0xff4fb58a },         { "rnb", "Slow Lane", "R&B", 0xffff5ab0 },
        { "afro", "Sun Dance", "Afrobeats", 0xffe8c22a },        { "house", "Warehouse", "House", 0xff22c8ff } };
    return all;
}

std::optional<Song> open (const Demo& demo)
{
    int size = 0;
    const auto name = juce::String (demo.id) + "_lynx_gz";
    const auto* data = scattahdemos::getNamedResource (name.toRawUTF8(), size);
    if (data == nullptr) return std::nullopt;
    juce::MemoryInputStream packed (data, (size_t) size, false);
    juce::GZIPDecompressorInputStream in (&packed, false, juce::GZIPDecompressorInputStream::gzipFormat);
    juce::String error;
    auto song = ProjectFile::fromJson (in.readEntireStreamAsString(), error);
    if (song) { song->info.title = demo.name; song->info.genre = demo.style; }
    return song;
}

namespace
{
using onboarding::Choice;
struct Do { Go go; juce::String title, text; };

const char* nameOf (Choice c)
{
    switch (c)
    {
        case Choice::fl: return "FL Studio";
        case Choice::live: return "Ableton or Bitwig";
        case Choice::timeline: return "Logic, Cubase or Pro Tools";
        case Choice::mobile: return "BandLab or GarageBand";
        default: return "New to this";
    }
}

std::vector<Do> work (Choice c)
{
    const Do finder { Go::finder, "Find anything", "The Fruit Feature Finder: sounds, plugins, commands and what words mean. It also suggests what fits your beat." };
    const Do skah { Go::skah, "Tell Sk@H the beat in your head", "Type \"dark drill in C# minor with strings\" and it builds the whole beat, every note yours to edit." };
    switch (c)
    {
        case Choice::fl:
            return { { Go::openFile, "Open an .flp project", "Your patterns, notes, mixer and playlist come with it. FL Studio Mobile's .flm too." },
                     { Go::channelRack, "Go to the Channel Rack", "Steps, piano roll and playlist work the way your hands already know. F5 to F9 open the windows." }, finder, skah };
        case Choice::live:
            return { { Go::openFile, "Open an .als set", "Tracks, clips and scenes come with it. Bitwig: save as .dawproject and open that." },
                     { Go::clipGrid, "Fill the clip grid", "Drag loops into slots and launch scenes, with the arrangement beside it." }, finder, skah };
        case Choice::timeline:
            return { { Go::openFile, "Bring a song over", "Cubase and Studio One save .dawproject. From Logic or Pro Tools, bring the MIDI file, and drag the stems in." },
                     { Go::instrument, "Add an instrument track", "One track per instrument on a timeline, with the Mixer at hand (F9)." },
                     { Go::record, "Record a take", "Arm a voice or guitar track and press Record." }, skah };
        case Choice::mobile:
            return { { Go::openFile, "Open your phone project", "BandLab's project file, GarageBand's .band or a MIDI file. Stems: just drag them in." },
                     { Go::record, "Record your voice", "A voice track that is ready to record, with tuning and effects." },
                     { Go::loops, "Browse the loops", "Drag one onto the timeline; it follows your tempo." }, skah };
        default:
            return { { Go::tour, "Make your first song", "A short tour, about five minutes, with real sounds from the first click." },
                     { Go::record, "Record your voice", "A voice track that is ready to record." }, { Go::toolsTour, "See what each window does", "A quick walk round the studio." }, skah };
    }
}

constexpr Choice order[] { Choice::fl, Choice::live, Choice::timeline, Choice::mobile, Choice::newcomer };

class Page final : public juce::Component
{
public:
    Page (Host h, Choice c) : host (std::move (h)), from (c == Choice::none ? Choice::fl : c) { setOpaque (false); }

    // lays everything out for `width`; returns the height it needs
    int build (int width)
    {
        spots.clear();
        const auto two = width >= 900;
        int y = 0;
        // where from
        int x = 0;
        for (const auto c : order)
        {
            const auto w = juce::roundToInt (juce::GlyphArrangement::getStringWidth (theme::font (14.0f, true), nameOf (c))) + 30;
            if (x + w > width && x > 0) { x = 0; y += 40; }
            spots.push_back ({ { x, y, w, 32 }, Spot::chip, (int) c, [this, c] { from = c; if (getParentComponent() != nullptr) build (getWidth()); repaint(); if (changed) changed(); } });
            x += w + 8;
        }
        y += 32 + 26;
        const auto top = y;
        const auto leftW = two ? (width - 24) * 46 / 100 : width;
        titles.clear();
        titles.push_back ({ { 0, y, leftW, 24 }, "Bring your work" });
        y += 34;
        actions = work (from);
        for (int i = 0; i < (int) actions.size(); ++i)
        {
            spots.push_back ({ { 0, y, leftW, 74 }, Spot::action, i, [this, g = actions[(size_t) i].go] { host.go (g); } });
            y += 82;
        }
        auto right = two ? top : y + 16;
        const auto rx = two ? leftW + 24 : 0, rw = width - rx;
        titles.push_back ({ { rx, right, rw, 24 }, "What's new" });
        right += 34;
        const auto cw = (rw - 14) / 2, ch = juce::jmax (150, 4 * 82 - 8);
        spots.push_back ({ { rx, right, cw, ch }, Spot::news, 0, [this] { host.go (Go::touchBar); } });
        spots.push_back ({ { rx + cw + 14, right, rw - cw - 14, ch }, Spot::news, 1, [this] { host.go (Go::finder); } });
        y = juce::jmax (y, right + ch) + 22;
        titles.push_back ({ { 0, y, width, 24 }, "Beats to take apart" });
        y += 34;
        const auto& all = demos();
        const auto columns = juce::jlimit (2, 6, width / 170), tw = (width - (columns - 1) * 10) / columns;
        for (int i = 0; i < (int) all.size(); ++i)
        {
            const auto r = i / columns, k = i % columns;
            spots.push_back ({ { k * (tw + 10), y + r * 92, tw, 82 }, Spot::beat, i, [this, &d = all[(size_t) i]] { host.play (d); } });
        }
        y += (((int) all.size() + columns - 1) / columns) * 92;
        small = { 0, y + 4, width, 32 };
        return y + 40;
    }
    std::function<void()> changed;

    void paint (juce::Graphics& g) override
    {
        g.setColour (juce::Colours::white);
        g.setFont (theme::font (18.0f, true));
        for (const auto& t : titles) g.drawText (t.second, t.first, juce::Justification::centredLeft, true);
        g.setColour (juce::Colours::white.withAlpha (0.45f));
        g.setFont (theme::font (11.5f));
        g.drawFittedText ("FL Studio, Ableton Live, Bitwig, Logic, Cubase, Pro Tools, Studio One, BandLab and GarageBand are trademarks of their owners; Scattah Studio is not affiliated with them.",
                          small, juce::Justification::topLeft, 2, 0.95f);
        for (int i = 0; i < (int) spots.size(); ++i)
        {
            const auto& s = spots[(size_t) i];
            const auto b = s.box.toFloat();
            const auto lit = i == over;
            switch (s.kind)
            {
                case Spot::chip:
                {
                    const auto on = (Choice) s.index == from;
                    if (on) g.setGradientFill (juce::ColourGradient::vertical (juce::Colour (0xffff7a95), b.getY(), juce::Colour (0xffc3103a), b.getBottom()));
                    else g.setColour (juce::Colours::white.withAlpha (lit ? 0.22f : 0.10f));
                    g.fillRoundedRectangle (b, 16.0f);
                    g.setColour (juce::Colours::white);
                    g.setFont (theme::font (14.0f, true));
                    g.drawText (nameOf ((Choice) s.index), s.box, juce::Justification::centred, true);
                    break;
                }
                case Spot::action:
                {
                    const auto& a = actions[(size_t) s.index];
                    glass (g, b, lit, juce::Colour (s.index == 0 ? 0xffffb22e : 0xff8f7bff));
                    auto r = s.box.reduced (18, 0).withTrimmedTop (12);
                    g.setColour (juce::Colours::white);
                    g.setFont (theme::font (15.5f, true));
                    g.drawText (a.title, r.removeFromTop (20), juce::Justification::centredLeft, true);
                    g.setColour (juce::Colours::white.withAlpha (0.72f));
                    g.setFont (theme::font (13.0f));
                    g.drawFittedText (a.text, r, juce::Justification::topLeft, 2, 0.94f);
                    break;
                }
                case Spot::news: news (g, s, lit); break;
                case Spot::beat:
                {
                    const auto& d = demos()[(size_t) s.index];
                    const juce::Colour c (d.colour);
                    g.setGradientFill (juce::ColourGradient::vertical (c.interpolatedWith (juce::Colour (0xff120f1d), lit ? 0.18f : 0.38f), b.getY(), c.interpolatedWith (juce::Colour (0xff120f1d), 0.78f), b.getBottom()));
                    g.fillRoundedRectangle (b, 12.0f);
                    g.setGradientFill (juce::ColourGradient::vertical (juce::Colours::white.withAlpha (0.24f), b.getY(), juce::Colours::white.withAlpha (0.02f), b.getCentreY()));
                    g.fillRoundedRectangle (b.withTrimmedBottom (b.getHeight() * 0.5f), 12.0f);
                    g.setColour (c.brighter (0.4f).withAlpha (lit ? 0.95f : 0.45f));
                    g.drawRoundedRectangle (b.reduced (0.5f), 12.0f, 1.0f);
                    auto r = s.box.reduced (13, 11);
                    const auto disc = juce::Rectangle<float> (26.0f, 26.0f).withPosition (b.getRight() - 37.0f, b.getY() + 11.0f);
                    g.setColour (juce::Colours::white.withAlpha (lit ? 1.0f : 0.85f));
                    g.fillEllipse (disc);
                    juce::Path play;
                    play.addTriangle (disc.getX() + 10.0f, disc.getY() + 7.5f, disc.getX() + 10.0f, disc.getBottom() - 7.5f, disc.getRight() - 6.5f, disc.getCentreY());
                    g.setColour (juce::Colour (0xff120f1d));
                    g.fillPath (play);
                    g.setColour (juce::Colours::white.withAlpha (0.8f));
                    g.setFont (theme::font (12.5f));
                    g.drawText (d.style, r.removeFromBottom (16), juce::Justification::centredLeft, true);
                    g.setColour (juce::Colours::white);
                    g.setFont (theme::font (15.0f, true));
                    g.drawText (d.name, r.removeFromBottom (20), juce::Justification::centredLeft, true);
                    break;
                }
            }
        }
    }

    void mouseMove (const juce::MouseEvent& e) override { hover (at (e.getPosition())); }
    void mouseExit (const juce::MouseEvent&) override { hover (-1); }
    void mouseUp (const juce::MouseEvent& e) override
    {
        if (e.mouseWasDraggedSinceMouseDown()) return;
        if (const auto i = at (e.getPosition()); i >= 0)
        {
            const auto run = spots[(size_t) i].run; // (it may rebuild the page)
            run();
        }
    }

private:
    struct Spot
    {
        enum Kind { chip, action, news, beat };
        juce::Rectangle<int> box;
        Kind kind;
        int index;
        std::function<void()> run;
    };

    int at (juce::Point<int> p) const
    {
        for (int i = 0; i < (int) spots.size(); ++i)
            if (spots[(size_t) i].box.contains (p)) return i;
        return -1;
    }
    void hover (int i)
    {
        if (i == over) return;
        over = i;
        setMouseCursor (i >= 0 ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
        repaint();
    }
    static void glass (juce::Graphics& g, juce::Rectangle<float> b, bool lit, juce::Colour edge)
    {
        g.setColour (juce::Colour (0xff1a152b).withAlpha (0.78f));
        g.fillRoundedRectangle (b, 13.0f);
        g.setGradientFill (juce::ColourGradient::vertical (juce::Colours::white.withAlpha (lit ? 0.26f : 0.15f), b.getY(), juce::Colours::white.withAlpha (0.03f), b.getCentreY()));
        g.fillRoundedRectangle (b, 13.0f);
        g.setColour (edge.withAlpha (lit ? 1.0f : 0.55f));
        g.drawRoundedRectangle (b.reduced (0.6f), 13.0f, lit ? 1.6f : 1.1f);
    }
    static void news (juce::Graphics& g, const Spot& s, bool lit)
    {
        const auto b = s.box.toFloat();
        glass (g, b, lit, juce::Colour (s.index == 0 ? 0xff22c8ff : 0xffffb22e));
        auto r = s.box.reduced (14, 12);
        auto words = r.removeFromBottom (86);
        const auto picture = s.index == 0 ? juce::ImageCache::getFromMemory (scattahart::newstouchbar_jpg, scattahart::newstouchbar_jpgSize)
                                          : juce::ImageCache::getFromMemory (scattahart::newscookup_jpg, scattahart::newscookup_jpgSize);
        if (picture.isValid() && r.getHeight() > 30)
        {
            juce::Graphics::ScopedSaveState keep (g);
            juce::Path round;
            round.addRoundedRectangle (r.toFloat(), 8.0f);
            g.reduceClipRegion (round);
            g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
            g.setOpacity (1.0f);
            g.drawImage (picture, r.toFloat(), juce::RectanglePlacement::xLeft | juce::RectanglePlacement::yTop | juce::RectanglePlacement::fillDestination);
        }
        words.removeFromTop (10);
        g.setColour (juce::Colours::white);
        g.setFont (theme::font (15.5f, true));
        g.drawText (s.index == 0 ? "Play the Touch Bar" : "The Fruit Feature Finder", words.removeFromTop (20), juce::Justification::centredLeft, true);
        g.setColour (juce::Colours::white.withAlpha (0.72f));
        g.setFont (theme::font (13.0f));
        g.drawFittedText (s.index == 0 ? "Your whole song on the MacBook's bar: slide through it, watch the visuals, or play keys that stay in your key."
                                       : "Click the fruit to search the whole studio, and to see which sounds and effects fit the beat you have open.",
                          words, juce::Justification::topLeft, 3, 0.94f);
    }

    Host host;
    Choice from;
    std::vector<Spot> spots;
    std::vector<std::pair<juce::Rectangle<int>, juce::String>> titles;
    std::vector<Do> actions;
    juce::Rectangle<int> small; // the trademark line
    int over = -1;
};

class Hub final : public juce::Component
{
public:
    Hub (Choice from, Host h, const juce::Image& back) : close (h.close), page (std::move (h), from), behind (mango::blurred (back))
    {
        setOpaque (true);
        setWantsKeyboardFocus (true);
        setTitle ("Start page");
        addAndMakeVisible (view);
        view.setViewedComponent (&page, false);
        view.setScrollBarsShown (true, false);
        page.changed = [this] { resized(); };
    }
    void parentHierarchyChanged() override
    {
        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<Hub> (this)] { if (safe != nullptr && safe->isShowing()) safe->grabKeyboardFocus(); });
    }
    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colour (0xff0b0710));
        if (behind.isValid())
        {
            g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
            g.drawImage (behind, getLocalBounds().toFloat(), juce::RectanglePlacement::stretchToFit);
        }
        g.fillAll (juce::Colour (0xa80c0812));
        const auto left = view.getX();
        const auto disc = juce::ImageCache::getFromMemory (scattahart::scattahdischd_png, scattahart::scattahdischd_pngSize);
        g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
        g.drawImage (disc, juce::Rectangle<float> ((float) left, 18.0f, 54.0f, 54.0f));
        g.setColour (juce::Colours::white);
        g.setFont (theme::font (26.0f, true));
        g.drawText ("The floor is your canvas", left + 70, 18, view.getWidth() - 130, 32, juce::Justification::centredLeft, true);
        g.setColour (juce::Colours::white.withAlpha (0.72f));
        g.setFont (theme::font (14.0f));
        g.drawText ("Pick where you come from and start there. This page is always in the Help menu.", left + 70, 50, view.getWidth() - 130, 20, juce::Justification::centredLeft, true);
        const auto x = closeBox().toFloat();
        g.setColour (juce::Colours::white.withAlpha (closeBox().contains (getMouseXYRelative()) ? 0.28f : 0.12f));
        g.fillEllipse (x);
        g.setColour (juce::Colours::white);
        const auto k = x.reduced (x.getWidth() * 0.34f);
        g.drawLine ({ k.getTopLeft(), k.getBottomRight() }, 2.0f);
        g.drawLine ({ k.getTopRight(), k.getBottomLeft() }, 2.0f);
    }
    void resized() override
    {
        const auto w = juce::jmin (1180, getWidth() - 48);
        auto r = getLocalBounds().withTrimmedTop (88).withTrimmedBottom (12).withSizeKeepingCentre (w, getHeight() - 100).withY (88);
        view.setBounds (r);
        const auto inner = w - 12;
        page.setSize (inner, page.build (inner));
    }
    void mouseMove (const juce::MouseEvent&) override { repaint (closeBox()); }
    void mouseUp (const juce::MouseEvent& e) override { if (closeBox().contains (e.getPosition()) && close) close(); }
    bool keyPressed (const juce::KeyPress& k) override
    {
        if (k != juce::KeyPress::escapeKey) return false;
        if (close) close();
        return true;
    }

private:
    juce::Rectangle<int> closeBox() const { return { view.getRight() - 40, 24, 36, 36 }; }
    std::function<void()> close;
    Page page;
    juce::Viewport view;
    juce::Image behind;
};
} // namespace

std::unique_ptr<juce::Component> make (Choice from, Host host, const juce::Image& behind) { return std::make_unique<Hub> (from, std::move (host), behind); }
} // namespace lynx::starthub
