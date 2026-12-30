// Scattah's own instruments' windows (ui/ScattahEditors.h).

#include "ui/ScattahEditors.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

#include "core/NovaSynth.h"
#include "core/SessionDrummer.h"
#include "core/WorldInstrument.h"
#include "engine/AudioEngine.h"
#include "ui/HintBar.h"
#include "ui/I18n.h"
#include "ui/PluginSkin.h"
#include "ui/Theme.h"
#include "ui/ValueControl.h"

namespace lynx
{
namespace
{
juce::String u8 (const std::string& s) { return juce::String::fromUTF8 (s.c_str()); }

// what both windows share: the channel, its values, the engine's table
struct Page
{
    AudioEngine& engine;
    std::function<ChannelDef* (Song&)> locate;
    int channel;
    InstrumentKind kind;
    const std::vector<EngineParam>& table;
    float (*read) (const ChannelDef&, int) noexcept;
    bool (*write) (ChannelDef&, int, float);
    float (*fresh) (int) noexcept;
    std::string (*text) (int, float);
    const char* title;

    const ChannelDef* def() const
    {
        const auto* c = locate ? cowRead ([&] { return locate (const_cast<Song&> (engine.getSong())); }) : nullptr;
        return c != nullptr && c->instrument == kind ? c : nullptr;
    }
    float value (int index) const
    {
        if (channel >= 0)
            if (const auto v = engine.getAutomationDisplay().valueOf ({ AutomationTargetKind::channelParam, channel, 0, index }))
                return table[(std::size_t) index].raw (*v);
        const auto* c = def();
        return c != nullptr ? read (*c, index) : fresh (index);
    }
    void set (int index, float raw, bool undoable = true)
    {
        engine.editSong ([l = locate, k = kind, w = write, index, raw] (Song& s) {
            auto* c = l ? l (s) : nullptr;
            if (c != nullptr && c->instrument == k)
                w (*c, index, raw);
        }, undoable);
    }
    void hear (int key) const
    {
        if (const auto* c = def())
            engine.auditionSound (*c, { key });
    }
    juce::String name() const
    {
        const auto* c = def();
        return c != nullptr && ! c->name.empty() ? u8 (c->name) : juce::String (title);
    }
};

void repaintAll (juce::Component& c)
{
    c.repaint();
    for (auto* child : c.getChildren())
        child->repaint();
}

void panel (juce::Graphics& g, juce::Rectangle<int> r, const juce::String& title)
{
    g.setColour (theme::colour::bg2);
    g.fillRoundedRectangle (r.toFloat(), 7.0f);
    g.setColour (juce::Colours::white.withAlpha (0.05f));
    g.drawRoundedRectangle (r.toFloat().reduced (0.5f), 7.0f, 1.0f);
    g.setColour (theme::colour::textSecondary);
    g.setFont (theme::font (9.5f, true));
    g.drawText (theme::caps (title), r.reduced (10, 6).removeFromTop (12), juce::Justification::centredLeft, false);
}

void header (juce::Graphics& g, int width, const juce::String& title, const juce::String& under)
{
    const juce::Rectangle<float> top (0.0f, 0.0f, (float) width, 54.0f);
    g.setGradientFill (juce::ColourGradient (theme::colour::bg3, 0.0f, 0.0f, theme::colour::bg1, 0.0f, top.getBottom(), false));
    g.fillRect (top);
    g.setColour (theme::colour::textPrimary);
    g.setFont (theme::font (22.0f, true));
    g.drawText (title, juce::Rectangle<float> (14.0f, 7.0f, 320.0f, 26.0f), juce::Justification::centredLeft, false);
    g.setColour (theme::colour::accent);
    g.fillRect (juce::Rectangle<float> (14.0f, 36.0f, 26.0f, 2.0f));
    g.setColour (theme::colour::textSecondary);
    g.setFont (theme::font (10.0f));
    g.drawText (under, juce::Rectangle<float> (46.0f, 30.0f, 420.0f, 14.0f), juce::Justification::centredLeft, false);
}

// a glass tile (kits, instruments, pads)
void tile (juce::Graphics& g, juce::Rectangle<float> r, bool on, bool hot, juce::Colour tint)
{
    auto low = theme::colour::bg3, high = theme::colour::bg4;
    if (on)
    {
        low = tint.withMultipliedBrightness (0.55f);
        high = tint;
        for (int k = 3; k > 0; --k)
        {
            g.setColour (tint.withAlpha (0.09f));
            g.fillRoundedRectangle (r.expanded ((float) k * 1.5f), 6.0f + (float) k);
        }
    }
    else if (hot)
        high = high.brighter (0.15f);
    g.setGradientFill (juce::ColourGradient (high, 0.0f, r.getY(), low, 0.0f, r.getBottom(), false));
    g.fillRoundedRectangle (r, 5.0f);
    g.setColour (juce::Colours::white.withAlpha (on ? 0.22f : 0.08f));
    g.drawLine (r.getX() + 5.0f, r.getY() + 1.0f, r.getRight() - 5.0f, r.getY() + 1.0f, 1.0f);
}

class Knob final : public juce::Component, public ui::HintSource
{
public:
    Knob (Page& pg, int i, juce::String caption) : page (pg), index (i), label (std::move (caption)) { setRepaintsOnMouseActivity (true); }

    const EngineParam& param() const { return page.table[(std::size_t) index]; }
    double position() const { return param().normalised (page.value (index)); }
    void setPosition (double x)
    {
        page.set (index, param().raw ((float) std::clamp (x, 0.0, 1.0)));
        if (auto* parent = getParentComponent())
            repaintAll (*parent);
    }
    ui::ValueSpec spec() const
    {
        ui::ValueSpec s;
        s.name = page.name() + " - " + u8 (param().name);
        s.minimum = 0.0;
        s.maximum = 1.0;
        s.defaultValue = param().normalised (page.fresh (index));
        s.pixelsForRange = 180.0;
        s.toText = [i = index, t = page.text, &table = page.table] (double x) { return tr (u8 (t (i, table[(std::size_t) i].raw ((float) x)))); };
        s.fromText = ui::inverseOf (s.toText, 0.0, 1.0);
        if (page.channel >= 0)
            s.target = AutomationTarget { AutomationTargetKind::channelParam, page.channel, 0, index };
        return s;
    }
    ui::Hint hintAt (juce::Point<int>) override { return ui::valueHint (spec(), position(), ui::valueGestures()); }

    void paint (juce::Graphics& g) override
    {
        const skin::StyleScope scope { skin::resolve (skin::Style::glow) };
        auto area = getLocalBounds().toFloat();
        const auto caption = area.removeFromBottom (12.0f);
        const auto valueArea = area.removeFromBottom (12.0f);
        const auto size = juce::jmin (area.getWidth() - 12.0f, area.getHeight() - 8.0f); // (room for the glow round it)
        skin::KnobLook look;
        look.value = (float) position();
        look.bipolar = param().low < 0.0f && param().high > 0.0f && std::abs (param().low + param().high) < 1.0f;
        look.accent = theme::colour::accent;
        look.hover = isMouseOver() ? 1.0f : 0.0f;
        look.active = drag.isActive();
        skin::knob (g, juce::Rectangle<float> (size, size).withCentre (area.getCentre()), look);
        g.setFont (theme::font (9.5f));
        g.setColour (skin::valueColour (isMouseOverOrDragging()));
        g.drawFittedText (spec().text (position()), valueArea.toNearestInt(), juce::Justification::centred, 1, 1.0f);
        g.setColour (skin::captionColour());
        g.setFont (theme::font (9.0f, true));
        g.drawFittedText (theme::caps (label), caption.toNearestInt(), juce::Justification::centred, 1, 1.0f);
    }
    void mouseDown (const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu())
        {
            ui::showValueMenu (*this, &page.engine, spec(), position(), [this] (double v) { setPosition (v); });
            return;
        }
        if (ui::isResetClick (e))
        {
            setPosition (spec().defaultValue);
            return;
        }
        drag.begin (e, position());
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (! drag.isActive())
            return;
        const auto s = spec();
        setPosition (drag.update (e, s));
        ui::reportTweak (s);
        ui::showValueTip (*this, getLocalBounds(), s.text (position()));
    }
    void mouseUp (const juce::MouseEvent&) override
    {
        drag.end();
        ui::hideValueTip();
    }
    void mouseDoubleClick (const juce::MouseEvent&) override { setPosition (spec().defaultValue); }
    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override
    {
        if (const auto v = ui::wheelValue (position(), e, w, spec()))
        {
            setPosition (*v);
            ui::flashValueTip (*this, getLocalBounds(), spec().text (position()));
        }
    }

private:
    Page& page;
    int index;
    juce::String label;
    ui::ValueDrag drag;
};

class Push final : public juce::Component, public juce::SettableTooltipClient
{
public:
    Push (juce::String text, bool mainOne, std::function<void()> action) : label (std::move (text)), strong (mainOne), run (std::move (action)) { setRepaintsOnMouseActivity (true); }
    void paint (juce::Graphics& g) override
    {
        const auto r = getLocalBounds().toFloat().reduced (2.0f);
        tile (g, r, strong, isMouseOver(), isMouseButtonDown() ? theme::colour::accent.darker (0.3f) : theme::colour::accent);
        g.setColour (strong ? juce::Colours::white : theme::colour::textPrimary);
        g.setFont (theme::font (11.5f, true));
        g.drawFittedText (label, r.toNearestInt(), juce::Justification::centred, 1, 1.0f);
    }
    void mouseUp (const juce::MouseEvent& e) override
    {
        if (getLocalBounds().contains (e.getPosition()) && run)
            run();
        repaint();
    }

private:
    juce::String label;
    bool strong;
    std::function<void()> run;
};

using KnobRow = std::vector<std::unique_ptr<Knob>>;
void layRow (KnobRow& row, juce::Rectangle<int> r)
{
    if (row.empty())
        return;
    const auto w = r.getWidth() / (int) row.size();
    for (auto& k : row)
        k->setBounds (r.removeFromLeft (w).reduced (1, 0));
}

// ---- Session Drummer ---------------------------------------------------------------------------------------------------------
namespace dp = drummer::p;

class DrummerEditor final : public juce::Component, public ui::HintSource, private juce::ChangeListener
{
public:
    DrummerEditor (AudioEngine& e, std::function<ChannelDef* (Song&)> locate, int channel)
        : page { e, std::move (locate), channel, InstrumentKind::drummer, drummer::params(), &drummer::value, &drummer::setValue, &drummer::defaultValue, &drummer::paramText, "Session Drummer" },
          writeButton (tr ("Write the part"), true, [this] { write (false); }), takeButton (tr ("New take"), false, [this] { write (true); })
    {
        const auto add = [this] (KnobRow& row, int index, const char* caption) {
            row.push_back (std::make_unique<Knob> (page, index, tr (caption)));
            addAndMakeVisible (*row.back());
        };
        add (sound, dp::tune, TR_NOOP ("Tune"));
        add (sound, dp::decay, TR_NOOP ("Decay"));
        add (sound, dp::punch, TR_NOOP ("Punch"));
        add (sound, dp::drive, TR_NOOP ("Drive"));
        add (sound, dp::room, TR_NOOP ("Room"));
        add (sound, dp::width, TR_NOOP ("Width"));
        add (sound, dp::volume, TR_NOOP ("Volume"));
        add (player, dp::complexity, TR_NOOP ("Complexity"));
        add (player, dp::intensity, TR_NOOP ("Intensity"));
        add (player, dp::swing, TR_NOOP ("Swing"));
        add (player, dp::feel, TR_NOOP ("Feel"));
        add (player, dp::fills, TR_NOOP ("Fills"));
        add (player, dp::bars, TR_NOOP ("Bars"));
        writeButton.setTooltip (tr ("Writes the drummer's part into the pattern you are on. Every note is yours to edit."));
        takeButton.setTooltip (tr ("The same drummer plays it again, a little differently"));
        if (page.channel >= 0)
        {
            addAndMakeVisible (writeButton);
            addAndMakeVisible (takeButton);
        }
        page.engine.addChangeListener (this);
        setSize (880, 456);
    }
    ~DrummerEditor() override { page.engine.removeChangeListener (this); }

    int kit() const { return (int) std::lround (page.value (dp::kit)); }
    static juce::Rectangle<int> kitTile (int k) { return { 12 + (k % 2) * 104, 62 + (k / 2) * 24, 100, 22 }; }
    static juce::Rectangle<int> padTile (int p) { return { 232 + (p % 4) * 76, 86 + (3 - p / 4) * 58, 70, 52 }; }
    static juce::Rectangle<int> playerPanel() { return { 546, 62, 322, 264 }; }
    static juce::Rectangle<int> partView() { return { 556, 84, 302, 78 }; }

    void paint (juce::Graphics& g) override
    {
        const auto k = kit();
        g.fillAll (theme::colour::bg1);
        header (g, getWidth(), "SESSION DRUMMER", juce::String (drummer::kitName (k)) + juce::String::fromUTF8 (" \xc2\xb7 ") + tr (drummer::kitCategory (k))
                                                      + juce::String::fromUTF8 (" \xc2\xb7 ") + tr ("feels right around {0} BPM", { juce::String ((int) drummer::kitTempo (k)) }));
        const auto mouse = getMouseXYRelative();
        for (int i = 0; i < drummer::kitCount; ++i)
        {
            const auto r = kitTile (i);
            tile (g, r.toFloat(), i == k, isMouseOver() && r.contains (mouse), theme::colour::accent);
            g.setColour (i == k ? juce::Colours::white : theme::colour::textPrimary);
            g.setFont (theme::font (10.0f, true));
            g.drawText (drummer::kitName (i), r.reduced (5, 1), juce::Justification::centredLeft, true); // (its tempo is in the header)
        }
        panel (g, { 224, 62, 314, 264 }, tr ("Pads"));
        const auto muted = (int) std::lround (page.value (dp::mutes));
        for (int p = 0; p < drummer::padCount; ++p)
        {
            const auto r = padTile (p);
            const bool off = ((muted >> p) & 1) != 0;
            tile (g, r.toFloat(), p == pressed, isMouseOver() && r.contains (mouse), theme::colour::accent);
            g.setColour (off ? theme::colour::textDisabled : theme::colour::textPrimary);
            g.setFont (theme::font (10.0f, true));
            g.drawFittedText (drummer::padName (k, p), r.reduced (5, 4).withTrimmedBottom (12), juce::Justification::centredLeft, 2, 1.0f);
            g.setColour (theme::colour::textDisabled);
            g.setFont (theme::font (8.5f));
            g.drawText (juce::MidiMessage::getMidiNoteName (drummer::padKey (k, p), true, true, 5), r.reduced (5, 4).removeFromBottom (10), juce::Justification::centredLeft, false);
            const auto led = juce::Rectangle<float> (5.0f, 5.0f).withCentre ({ (float) r.getRight() - 8.0f, (float) r.getBottom() - 9.0f });
            g.setColour (off ? theme::colour::bg0 : theme::colour::accent);
            g.fillEllipse (led);
        }
        panel (g, playerPanel(), tr ("The player"));
        paintPart (g);
        panel (g, { 12, 334, 856, 110 }, tr ("Sound"));
    }

    // the part as it would be written now: every drum its own row
    void paintPart (juce::Graphics& g)
    {
        const auto r = partView().toFloat();
        g.setColour (theme::colour::bg0);
        g.fillRoundedRectangle (r, 5.0f);
        const auto* c = page.def();
        if (c == nullptr)
            return;
        auto how = drummer::performanceOf (*c);
        const auto notes = drummer::writePart (how, 0);
        const auto ticks = (double) (how.bars * 16 * ticksPerStep);
        for (int b = 0; b <= how.bars; ++b)
        {
            g.setColour (theme::colour::gridBar.withAlpha (0.7f));
            g.drawVerticalLine ((int) (r.getX() + r.getWidth() * (float) b / (float) how.bars), r.getY() + 3.0f, r.getBottom() - 3.0f);
        }
        const auto rowH = (r.getHeight() - 10.0f) / (float) drummer::padCount;
        for (const auto& n : notes)
        {
            const auto pad = drummer::padOfKey (how.kit, n.key);
            if (pad < 0)
                continue;
            const auto x = r.getX() + 4.0f + (r.getWidth() - 10.0f) * (float) ((double) n.start / ticks);
            const auto y = r.getBottom() - 5.0f - rowH * (float) (pad + 1);
            g.setColour ((pad == 0 || pad == 2 || pad == 3 ? theme::colour::accent : theme::colour::textSecondary).withAlpha (0.35f + 0.65f * n.velocity));
            g.fillRoundedRectangle (x, y, 2.6f, rowH - 0.8f, 1.0f);
        }
    }

    void resized() override
    {
        auto r = playerPanel().reduced (8, 0).withTop (170);
        auto top = r.removeFromTop (102);
        juce::ignoreUnused (top);
        layRow (player, { r.getX(), 172, r.getWidth(), 86 });
        writeButton.setBounds (r.getX(), 274, 190, 40);
        takeButton.setBounds (r.getX() + 194, 274, r.getWidth() - 194, 40);
        layRow (sound, { 22, 354, 836, 84 });
    }

    void mouseMove (const juce::MouseEvent&) override { repaint (0, 54, 540, 280); }
    void mouseExit (const juce::MouseEvent&) override { repaint (0, 54, 540, 280); }
    void mouseDown (const juce::MouseEvent& e) override
    {
        for (int i = 0; i < drummer::kitCount; ++i)
            if (kitTile (i).contains (e.getPosition()) && i != kit())
            {
                const auto from = kit();
                page.engine.editSong ([l = page.locate, from, i] (Song& s) {
                    auto* c = l ? l (s) : nullptr;
                    if (c == nullptr || c->instrument != InstrumentKind::drummer)
                        return;
                    drummer::setValue (*c, dp::kit, (float) i);
                    if (c->name == drummer::kitName (from) || c->name == "Session Drummer")
                        c->name = drummer::kitName (i);
                });
                page.hear (drummer::padKey (i, 0));
                repaint();
                return;
            }
        for (int p = 0; p < drummer::padCount; ++p)
            if (padTile (p).contains (e.getPosition()))
            {
                if (e.mods.isPopupMenu())
                    page.set (dp::mutes, (float) ((int) std::lround (page.value (dp::mutes)) ^ (1 << p)));
                else
                {
                    pressed = p;
                    page.hear (drummer::padKey (kit(), p));
                }
                repaint();
                return;
            }
    }
    void mouseUp (const juce::MouseEvent&) override
    {
        pressed = -1;
        repaint();
    }
    ui::Hint hintAt (juce::Point<int> at) override
    {
        ui::Hint h;
        if (juce::Rectangle<int> (12, 62, 206, 264).contains (at)) h.text = tr ("Kits: click one to play it");
        else if (juce::Rectangle<int> (224, 62, 314, 264).contains (at)) h.text = tr ("Pads: click to hear, right-click to switch one off. From C5 up, the keyboard plays the kit's 808 in tune");
        else if (partView().contains (at)) h.text = tr ("The part as it will be written");
        return h;
    }

private:
    void write (bool newTake)
    {
        if (page.channel < 0)
            return;
        page.engine.editSong ([ch = page.channel, newTake] (Song& s) {
            if (ch >= (int) s.channels.size() || s.channels[(std::size_t) ch].instrument != InstrumentKind::drummer)
                return;
            auto& c = s.channels[(std::size_t) ch];
            if (newTake)
            {
                const auto t = (int) std::lround (drummer::value (c, dp::take));
                drummer::setValue (c, dp::take, (float) (t >= 999 ? 1 : t + 1));
            }
            drummer::writeIntoPattern (s.activePattern(), drummer::performanceOf (c), ch);
        });
        repaintAll (*this);
    }
    void changeListenerCallback (juce::ChangeBroadcaster*) override
    {
        if (page.def() != nullptr)
            repaintAll (*this);
    }

    Page page;
    Push writeButton, takeButton;
    KnobRow sound, player;
    int pressed = -1;
};

// ---- Scattah World -------------------------------------------------------------------------------------------------------------
namespace wp = world::p;

class WorldEditor final : public juce::Component, public ui::HintSource, private juce::ChangeListener
{
public:
    WorldEditor (AudioEngine& e, std::function<ChannelDef* (Song&)> locate, int channel)
        : page { e, std::move (locate), channel, InstrumentKind::world, world::params(), &world::value, &world::setValue, &world::defaultValue, &world::paramText, "Scattah World" }
    {
        const auto add = [this] (int index, const char* caption) {
            knobs.push_back (std::make_unique<Knob> (page, index, tr (caption)));
            addAndMakeVisible (*knobs.back());
        };
        add (wp::tone, TR_NOOP ("Tone"));
        add (wp::decay, TR_NOOP ("Decay"));
        add (wp::body, TR_NOOP ("Body"));
        add (wp::attack, TR_NOOP ("Attack"));
        add (wp::vibrato, TR_NOOP ("Vibrato"));
        add (wp::breath, TR_NOOP ("Breath"));
        add (wp::glide, TR_NOOP ("Glide"));
        add (wp::width, TR_NOOP ("Width"));
        add (wp::volume, TR_NOOP ("Volume"));
        page.engine.addChangeListener (this);
        setSize (820, 410);
    }
    ~WorldEditor() override { page.engine.removeChangeListener (this); }

    int which() const { return (int) std::lround (page.value (wp::instrument)); }
    static juce::Rectangle<int> cell (int i) { return { 12 + (i % 3) * 134, 62 + (i / 3) * 37, 130, 33 }; }
    static juce::Rectangle<int> picture() { return { 420, 62, 388, 218 }; }
    static juce::Colour tint (int i)
    {
        const juce::String f (world::instrumentFamily (i));
        if (f.startsWith ("Struck") || f.startsWith ("Plucked")) return juce::Colour (0xffe8203f);
        if (f.startsWith ("Bowed")) return juce::Colour (0xffc22a86);
        if (f.startsWith ("Winds")) return juce::Colour (0xff2a8fc2);
        return juce::Colour (0xffc98a1e);
    }

    void paint (juce::Graphics& g) override
    {
        const auto w = which();
        g.fillAll (theme::colour::bg1);
        header (g, getWidth(), "SCATTAH WORLD", tr ("Modelled instruments. No samples are played."));
        const auto mouse = getMouseXYRelative();
        for (int i = 0; i < world::instrumentCount; ++i)
        {
            const auto r = cell (i);
            tile (g, r.toFloat(), i == w, isMouseOver() && r.contains (mouse), tint (i));
            g.setColour (i == w ? juce::Colours::white : tint (i).brighter (0.2f));
            g.fillEllipse (juce::Rectangle<float> (5.0f, 5.0f).withCentre ({ (float) r.getX() + 11.0f, (float) r.getCentreY() }));
            g.setColour (i == w ? juce::Colours::white : theme::colour::textPrimary);
            g.setFont (theme::font (11.0f, true));
            g.drawFittedText (world::instrumentName (i), r.withTrimmedLeft (20).reduced (2, 0), juce::Justification::centredLeft, 1, 1.0f);
        }
        const auto pic = picture();
        panel (g, pic, tr (world::instrumentFamily (w)));
        paintString (g, pic.reduced (18, 0).withTop (pic.getY() + 62).withHeight (96).toFloat(), w);
        g.setColour (theme::colour::textPrimary);
        g.setFont (theme::font (26.0f, true));
        g.drawText (world::instrumentName (w), pic.reduced (12, 0).withTop (pic.getY() + 24).withHeight (30), juce::Justification::centredLeft, false);
        g.setColour (theme::colour::textSecondary);
        g.setFont (theme::font (11.0f));
        g.drawText (tr (world::instrumentPlace (w)) + juce::String::fromUTF8 (" \xc2\xb7 ") + tr ("click to hear it around {0}", { juce::MidiMessage::getMidiNoteName (world::comfortableKey (w), true, true, 5) }),
                    pic.reduced (12, 10).removeFromBottom (16), juce::Justification::centredLeft, false);
        panel (g, { 12, 290, 796, 108 }, tr ("Sound"));
    }

    // one period of its sound, drawn as the string (or the air) that makes it
    void paintString (juce::Graphics& g, juce::Rectangle<float> r, int w)
    {
        const auto tone = page.value (wp::tone) / 100.0f;
        const auto plucked = ! world::sustains (w);
        const auto partials = plucked ? 14 : 10;
        const auto seed = (float) (w * 13 % 17) / 17.0f;
        std::vector<float> shape (240);
        auto peak = 1.0e-6f;
        for (std::size_t i = 0; i < shape.size(); ++i)
        {
            const auto x = (float) i / (float) (shape.size() - 1);
            auto y = 0.0f;
            for (int h = 1; h <= partials; ++h)
            {
                const auto a = std::abs (std::sin (3.14159f * (float) h * (0.08f + 0.22f * seed))) / std::pow ((float) h, 1.1f - 0.4f * tone);
                y += a * std::sin (6.28318f * 2.0f * x * (float) h + seed * (float) h);
            }
            y *= plucked ? std::exp (-x * 1.8f) : 0.55f + 0.45f * std::sin (3.14159f * x);
            shape[i] = y;
            peak = std::max (peak, std::abs (y));
        }
        juce::Path path;
        for (std::size_t i = 0; i < shape.size(); ++i)
        {
            const juce::Point<float> p { r.getX() + r.getWidth() * (float) i / (float) (shape.size() - 1), r.getCentreY() - shape[i] / peak * r.getHeight() * 0.45f };
            i == 0 ? path.startNewSubPath (p) : path.lineTo (p);
        }
        g.setColour (theme::colour::gridBeat);
        g.drawHorizontalLine ((int) r.getCentreY(), r.getX(), r.getRight());
        skin::glowStroke (g, path, tint (w).brighter (0.25f), 2.0f, 1.0f);
    }

    void resized() override { layRow (knobs, { 20, 308, 780, 86 }); }
    void mouseMove (const juce::MouseEvent&) override { repaint (0, 54, 416, 230); }
    void mouseExit (const juce::MouseEvent&) override { repaint (0, 54, 416, 230); }
    void mouseDown (const juce::MouseEvent& e) override
    {
        for (int i = 0; i < world::instrumentCount; ++i)
            if (cell (i).contains (e.getPosition()))
            {
                const auto from = which();
                if (i != from)
                    page.engine.editSong ([l = page.locate, from, i] (Song& s) {
                        auto* c = l ? l (s) : nullptr;
                        if (c == nullptr || c->instrument != InstrumentKind::world)
                            return;
                        world::setValue (*c, wp::instrument, (float) i);
                        if (c->name == world::instrumentName (from) || c->name == "Scattah World")
                            c->name = world::instrumentName (i);
                    });
                page.hear (world::comfortableKey (i));
                repaint();
                return;
            }
        if (picture().contains (e.getPosition()))
            page.hear (world::comfortableKey (which()));
    }
    ui::Hint hintAt (juce::Point<int> at) override
    {
        ui::Hint h;
        if (juce::Rectangle<int> (12, 62, 402, 222).contains (at)) h.text = tr ("Instruments: click one to play it");
        else if (picture().contains (at)) h.text = tr ("Click to hear the instrument");
        return h;
    }

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override
    {
        if (page.def() != nullptr)
            repaintAll (*this);
    }
    Page page;
    KnobRow knobs;
};
// ---- Scattah Nova --------------------------------------------------------------------------------------------------------------
namespace np = nova::p;

// the heat of the site: from cold blue through yellow and orange to red
juce::Colour heat (float x)
{
    static const juce::Colour stops[] { juce::Colour (0xff2b4bff), juce::Colour (0xff19c3e6), juce::Colour (0xffffd23c), juce::Colour (0xffff7a1a), juce::Colour (0xffff2747) };
    x = juce::jlimit (0.0f, 1.0f, x) * 3.999f;
    const auto i = (int) x;
    return stops[i].interpolatedWith (stops[i + 1], x - (float) i);
}

class NovaEditor final : public juce::Component, public ui::HintSource, private juce::ChangeListener, private juce::Timer
{
public:
    NovaEditor (AudioEngine& e, std::function<ChannelDef* (Song&)> locate, int channel)
        : page { e, std::move (locate), channel, InstrumentKind::nova, nova::params(), &nova::value, &nova::setValue, &nova::defaultValue, &nova::paramText, "Scattah Nova" },
          before ("<", false, [this] { step (-1); }), after (">", false, [this] { step (1); }), mutate (tr ("Surprise me"), true, [this] { surprise(); }),
          list (*this)
    {
        const auto add = [this] (KnobRow& row, int index, const char* caption) {
            row.push_back (std::make_unique<Knob> (page, index, tr (caption)));
            addAndMakeVisible (*row.back());
        };
        add (front, np::cutoff, TR_NOOP ("Cutoff"));
        add (front, np::reso, TR_NOOP ("Reso"));
        add (front, np::attack, TR_NOOP ("Attack"));
        add (front, np::release, TR_NOOP ("Release"));
        add (front, np::age, TR_NOOP ("Age"));
        add (front, np::drive, TR_NOOP ("Drive"));
        add (front, np::delay, TR_NOOP ("Delay"));
        add (front, np::reverb, TR_NOOP ("Reverb"));
        const auto rows = [&] (int which, std::initializer_list<std::pair<int, const char*>> a, std::initializer_list<std::pair<int, const char*>> b) {
            for (const auto& [i, n] : a) add (pages[(std::size_t) which][0], i, n);
            for (const auto& [i, n] : b) add (pages[(std::size_t) which][1], i, n);
        };
        rows (0, { { np::waveA, TR_NOOP ("Wave A") }, { np::levelA, TR_NOOP ("Level A") }, { np::unison, TR_NOOP ("Unison") }, { np::detune, TR_NOOP ("Detune") }, { np::spread, TR_NOOP ("Spread") }, { np::sub, TR_NOOP ("Sub") }, { np::noise, TR_NOOP ("Noise") } },
              { { np::waveB, TR_NOOP ("Wave B") }, { np::levelB, TR_NOOP ("Level B") }, { np::semiB, TR_NOOP ("Tune B") }, { np::fineB, TR_NOOP ("Fine B") }, { np::fm, TR_NOOP ("FM") }, { np::fmEnv, TR_NOOP ("FM Env") }, { np::drift, TR_NOOP ("Drift") } });
        rows (1, { { np::filterType, TR_NOOP ("Filter") }, { np::keyTrack, TR_NOOP ("Key Track") }, { np::envCut, TR_NOOP ("Envelope") }, { np::fAttack, TR_NOOP ("F Attack") }, { np::fDecay, TR_NOOP ("F Decay") }, { np::fSustain, TR_NOOP ("F Sustain") }, { np::fRelease, TR_NOOP ("F Release") } },
              { { np::attack, TR_NOOP ("Attack") }, { np::decay, TR_NOOP ("Decay") }, { np::sustain, TR_NOOP ("Sustain") }, { np::release, TR_NOOP ("Release") }, { np::pitchEnv, TR_NOOP ("Pitch Env") }, { np::pitchTime, TR_NOOP ("Pitch Time") }, { np::tone, TR_NOOP ("Tone") } });
        rows (2, { { np::lfoRate, TR_NOOP ("LFO Rate") }, { np::lfoSync, TR_NOOP ("Sync") }, { np::lfoShape, TR_NOOP ("Shape") }, { np::lfoPitch, TR_NOOP ("To Pitch") }, { np::lfoCut, TR_NOOP ("To Filter") }, { np::lfoAmp, TR_NOOP ("To Level") }, { np::lfoWave, TR_NOOP ("To Wave") } },
              { { np::glide, TR_NOOP ("Glide") }, { np::mono, TR_NOOP ("Voices") }, { np::drift, TR_NOOP ("Drift") } });
        rows (3, { { np::drive, TR_NOOP ("Drive") }, { np::age, TR_NOOP ("Age") }, { np::chorus, TR_NOOP ("Chorus") }, { np::tone, TR_NOOP ("Tone") }, { np::width, TR_NOOP ("Width") }, { np::volume, TR_NOOP ("Volume") } },
              { { np::delay, TR_NOOP ("Delay") }, { np::delayTime, TR_NOOP ("Time") }, { np::feedback, TR_NOOP ("Feedback") }, { np::reverb, TR_NOOP ("Reverb") }, { np::size, TR_NOOP ("Size") } });
        static constexpr const char* names[] { TR_NOOP ("Sound"), TR_NOOP ("Envelopes"), TR_NOOP ("Motion"), TR_NOOP ("Space") };
        for (int i = 0; i < 4; ++i)
            tabs[(std::size_t) i] = tr (names[i]);
        for (auto* b : { &before, &after, &mutate }) addAndMakeVisible (b);
        mutate.setTooltip (tr ("A new sound close to this one, every time a different one"));
        search.setTextToShowWhenEmpty (tr ("Search: nav, weeknd, bell, 808..."), theme::colour::textDisabled);
        search.setFont (theme::font (12.0f));
        search.setColour (juce::TextEditor::backgroundColourId, theme::colour::bg0);
        search.setColour (juce::TextEditor::outlineColourId, juce::Colours::white.withAlpha (0.08f));
        search.onTextChange = [this] { filter(); };
        addAndMakeVisible (search);
        view.setViewedComponent (&list, false);
        view.setScrollBarsShown (true, false);
        view.setScrollBarThickness (7);
        addAndMakeVisible (view);
        showing = page.def() != nullptr ? nova::soundOf (*page.def()) : -1;
        lastSound = std::max (0, showing);
        filter();
        openPage (0);
        page.engine.addChangeListener (this);
        setSize (980, 604);
        if (const auto at = std::find (shown.begin(), shown.end(), lastSound); at != shown.end())
            view.setViewPosition (0, std::max (0, (int) (at - shown.begin()) * 27 - view.getHeight() / 2)); // (where its own sound is)
        startTimerHz (20);
    }
    ~NovaEditor() override { page.engine.removeChangeListener (this); }

    static juce::Rectangle<int> picture() { return { 270, 62, 698, 218 }; }
    static juce::Rectangle<int> tab (int i) { return { 270 + i * 106, 388, 102, 26 }; }
    juce::Rectangle<int> chip (int i) const { return { 12 + (i % 3) * 82, 94 + (i / 3) * 24, 79, 21 }; }
    int chips() const { return (int) nova::categories().size() + 1; }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (theme::colour::bg1);
        header (g, getWidth(), "SCATTAH NOVA", juce::String ((int) nova::sounds().size()) + " " + tr ("sounds, all made here"));
        const auto mouse = getMouseXYRelative();
        for (int i = 0; i < chips(); ++i)
        {
            const auto r = chip (i);
            tile (g, r.toFloat(), i == category, isMouseOver (true) && r.contains (mouse), theme::colour::accent);
            g.setColour (i == category ? juce::Colours::white : theme::colour::textSecondary);
            g.setFont (theme::font (10.0f, true));
            g.drawFittedText (i == 0 ? tr ("All") : tr (nova::categories()[(std::size_t) i - 1].c_str()), r, juce::Justification::centred, 1, 1.0f);
        }
        paintPicture (g);
        panel (g, { 270, 288, 698, 94 }, {});
        for (int i = 0; i < 4; ++i)
        {
            const auto r = tab (i);
            tile (g, r.toFloat(), i == open, isMouseOver (true) && r.contains (mouse), theme::colour::accent);
            g.setColour (i == open ? juce::Colours::white : theme::colour::textSecondary);
            g.setFont (theme::font (11.0f, true));
            g.drawText (tabs[(std::size_t) i], r, juce::Justification::centred, false);
        }
        panel (g, { 270, 418, 698, 176 }, {});
    }

    // the wave through the last moments: a landscape that glows from cold to hot
    void paintPicture (juce::Graphics& g)
    {
        const auto area = picture().toFloat();
        const juce::Graphics::ScopedSaveState keep (g);
        juce::Path clip;
        clip.addRoundedRectangle (area, 9.0f);
        g.reduceClipRegion (clip);
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff050309), area.getX(), area.getY(), juce::Colour (0xff1b0713), area.getX(), area.getBottom(), false));
        g.fillRect (area);
        const auto a = page.value (np::waveA), b = page.value (np::waveB), mixB = page.value (np::levelB) / 100.0f, fm = page.value (np::fm) / 100.0f;
        const auto shine = page.value (np::cutoff) / 100.0f, sway = page.value (np::lfoWave) * 0.03f, wide = page.value (np::detune) / 100.0f, rough = page.value (np::drive) / 100.0f;
        const auto ratio = std::round (std::exp2 (page.value (np::semiB) / 12.0f));
        constexpr int rowsShown = 22, points = 96;
        const auto horizon = area.getY() + 44.0f;
        for (int row = 0; row < rowsShown; ++row)
        {
            const auto depth = (float) row / (float) (rowsShown - 1); // 0 = far
            const auto y = horizon + (area.getBottom() - 18.0f - horizon) * depth * (0.35f + 0.65f * depth);
            const auto half = area.getWidth() * (0.24f + 0.34f * depth);
            const auto when = clock * 0.6f - (1.0f - depth) * 1.7f;
            juce::Path line;
            float highest = 0.0f;
            for (int i = 0; i <= points; ++i)
            {
                const auto x = (float) i / (float) points;
                const auto edge = std::sin (3.14159f * x);
                const auto phase = x * 2.0f + when * 0.13f * (0.4f + wide);
                const auto second = nova::waveAt (b, phase * ratio);
                auto v = nova::waveAt (a + sway * std::sin (when * 2.0f), phase + second * fm * fm * 0.8f);
                v = v * (1.0f - 0.4f * mixB) + second * mixB * 0.6f;
                v = std::tanh (v * (1.0f + 2.0f * rough));
                v *= edge * edge * (0.45f + 0.55f * shine) * (0.65f + 0.35f * std::sin (when * 1.7f + depth * 5.0f));
                highest = std::max (highest, std::abs (v));
                const juce::Point<float> p { area.getCentreX() + (x * 2.0f - 1.0f) * half, y - v * (12.0f + 46.0f * depth) };
                i == 0 ? line.startNewSubPath (p) : line.lineTo (p);
            }
            const auto c = heat (0.05f + 0.75f * depth + 0.3f * highest * shine);
            auto body = line;
            body.lineTo (area.getCentreX() + half, area.getBottom() + 30.0f);
            body.lineTo (area.getCentreX() - half, area.getBottom() + 30.0f);
            body.closeSubPath();
            g.setColour (juce::Colour (0xff07040b).withAlpha (0.72f)); // (the near rows hide the far ones)
            g.fillPath (body);
            g.setColour (c.withAlpha (0.14f + 0.12f * depth));
            g.strokePath (line, juce::PathStrokeType (4.5f));
            g.setColour (c.withAlpha (0.35f + 0.6f * depth));
            g.strokePath (line, juce::PathStrokeType (0.8f + 0.9f * depth));
        }
        const auto* c = page.def();
        const auto& s = nova::sounds()[(std::size_t) lastSound];
        g.setGradientFill (juce::ColourGradient (juce::Colours::black.withAlpha (0.65f), 0.0f, area.getY(), juce::Colours::transparentBlack, 0.0f, area.getY() + 70.0f, false));
        g.fillRect (area.withHeight (70.0f));
        g.setColour (juce::Colours::white);
        g.setFont (theme::font (23.0f, true));
        g.drawText (c != nullptr && showing < 0 ? juce::String (s.name) + " *" : juce::String (s.name), area.reduced (16.0f, 10.0f).withHeight (28.0f).withTrimmedRight (330.0f), juce::Justification::centredLeft, true);
        g.setColour (juce::Colours::white.withAlpha (0.6f));
        g.setFont (theme::font (10.5f));
        g.drawText (tr (s.category) + juce::String::fromUTF8 (" \xc2\xb7 ") + juce::String (s.tags).replace (" ", juce::String::fromUTF8 (" \xc2\xb7 ")), area.reduced (16.0f, 0.0f).withY (area.getY() + 38.0f).withHeight (14.0f).withTrimmedRight (330.0f), juce::Justification::centredLeft, true);
        g.setColour (juce::Colours::white.withAlpha (0.10f));
        g.drawRoundedRectangle (area.reduced (0.5f), 9.0f, 1.0f);
    }

    void resized() override
    {
        search.setBounds (12, 62, 244, 26);
        const auto top = chip (chips() - 1).getBottom() + 8;
        view.setBounds (12, top, 250, getHeight() - top - 10);
        list.setSize (242, std::max (1, (int) shown.size() * 27));
        const auto pic = picture();
        mutate.setBounds (pic.getRight() - 128, pic.getY() + 8, 120, 30);
        after.setBounds (mutate.getX() - 38, pic.getY() + 8, 34, 30);
        before.setBounds (after.getX() - 36, pic.getY() + 8, 34, 30);
        layRow (front, { 278, 294, 682, 86 });
        for (auto& pg : pages)
            for (int r = 0; r < 2; ++r)
                layRow (pg[(std::size_t) r], { 278, 422 + r * 86, (int) (682.0 / 7.0 * (double) pg[(std::size_t) r].size()), 84 });
    }
    void openPage (int which)
    {
        open = which;
        for (int i = 0; i < 4; ++i)
            for (auto& row : pages[(std::size_t) i])
                for (auto& k : row) k->setVisible (i == which);
        repaint();
    }
    void filter()
    {
        shown.clear();
        juce::StringArray words;
        words.addTokens (search.getText().toLowerCase(), " ,", "");
        words.removeEmptyStrings();
        for (int i = 0; i < (int) nova::sounds().size(); ++i)
        {
            const auto& s = nova::sounds()[(std::size_t) i];
            if (category > 0 && nova::categories()[(std::size_t) category - 1] != s.category) continue;
            const auto all = (juce::String (s.name) + " " + s.category + " " + s.tags).toLowerCase();
            if (std::all_of (words.begin(), words.end(), [&] (const juce::String& w) { return all.contains (w); }))
                shown.push_back (i);
        }
        list.setSize (242, std::max (1, (int) shown.size() * 27));
        view.setViewPosition (0, 0);
        repaintAll (list);
        repaint();
    }
    void choose (int sound)
    {
        const auto from = lastSound;
        page.engine.editSong ([l = page.locate, from, sound] (Song& s) {
            auto* c = l ? l (s) : nullptr;
            if (c == nullptr || c->instrument != InstrumentKind::nova)
                return;
            nova::apply (*c, sound);
            if (c->name.empty() || c->name == nova::sounds()[(std::size_t) from].name || c->name == "Scattah Nova")
                c->name = nova::sounds()[(std::size_t) sound].name;
        });
        lastSound = showing = sound;
        page.hear (nova::comfortableKey (sound));
        repaintAll (*this);
        list.repaint();
    }
    void step (int by)
    {
        if (shown.empty()) return;
        const auto at = std::find (shown.begin(), shown.end(), lastSound);
        const auto n = (int) shown.size();
        const auto next = at == shown.end() ? 0 : ((int) (at - shown.begin()) + by + n) % n;
        choose (shown[(std::size_t) next]);
        view.setViewPosition (0, juce::jlimit (0, std::max (0, list.getHeight() - view.getHeight()), next * 27 - view.getHeight() / 2));
    }
    void surprise()
    {
        // the sound it is, its colours moved: never its loudness, its pitch or whether it is a pluck or a pad
        auto& random = juce::Random::getSystemRandom();
        std::vector<std::pair<int, float>> moves;
        for (const auto i : { np::waveA, np::waveB, np::detune, np::cutoff, np::reso, np::envCut, np::fDecay, np::fm, np::lfoCut, np::lfoRate, np::chorus, np::delay, np::reverb, np::size, np::age, np::drive, np::tone })
        {
            const auto& q = nova::params()[(std::size_t) i];
            const auto far = i == np::waveA || i == np::waveB ? 0.14f : i == np::cutoff || i == np::drive ? 0.10f : 0.2f;
            moves.emplace_back (i, juce::jlimit (q.low, q.high, page.value (i) + (random.nextFloat() * 2.0f - 1.0f) * far * (q.high - q.low)));
        }
        page.engine.editSong ([l = page.locate, moves] (Song& s) {
            auto* c = l ? l (s) : nullptr;
            if (c != nullptr && c->instrument == InstrumentKind::nova)
                for (const auto& [i, v] : moves) nova::setValue (*c, i, v);
        });
        page.hear (nova::comfortableKey (lastSound));
        repaintAll (*this);
    }

    void mouseMove (const juce::MouseEvent& e) override { if (e.x < 270 || (e.y > 384 && e.y < 416)) repaint (0, 54, getWidth(), 366); }
    void mouseExit (const juce::MouseEvent&) override { repaint(); }
    void mouseDown (const juce::MouseEvent& e) override
    {
        for (int i = 0; i < chips(); ++i)
            if (chip (i).contains (e.getPosition()))
            {
                category = i;
                filter();
                return;
            }
        for (int i = 0; i < 4; ++i)
            if (tab (i).contains (e.getPosition()))
                return openPage (i);
        if (picture().contains (e.getPosition()))
            page.hear (nova::comfortableKey (lastSound));
    }
    ui::Hint hintAt (juce::Point<int> at) override
    {
        ui::Hint h;
        if (at.x < 266 && at.y > 60) h.text = tr ("Sounds: click one to load it and hear it");
        else if (picture().contains (at)) h.text = tr ("The sound's wave. Click to hear it");
        return h;
    }

private:
    struct List final : juce::Component
    {
        explicit List (NovaEditor& o) : owner (o) { setRepaintsOnMouseActivity (true); }
        void paint (juce::Graphics& g) override
        {
            const auto mouse = getMouseXYRelative();
            const auto clip = g.getClipBounds();
            for (int i = std::max (0, clip.getY() / 27); i < (int) owner.shown.size() && i * 27 < clip.getBottom(); ++i)
            {
                const auto which = owner.shown[(std::size_t) i];
                const auto& s = nova::sounds()[(std::size_t) which];
                const juce::Rectangle<int> r (2, i * 27 + 1, getWidth() - 6, 25);
                const auto on = which == owner.lastSound;
                if (on || (isMouseOver() && r.contains (mouse)))
                    tile (g, r.toFloat(), on, true, theme::colour::accent);
                g.setColour (on ? juce::Colours::white : theme::colour::textPrimary);
                g.setFont (theme::font (12.0f, true));
                g.drawText (s.name, r.withTrimmedLeft (9).withTrimmedRight (60), juce::Justification::centredLeft, true);
                g.setColour (on ? juce::Colours::white.withAlpha (0.75f) : theme::colour::textDisabled);
                g.setFont (theme::font (9.5f));
                g.drawText (tr (s.category), r.withTrimmedRight (8), juce::Justification::centredRight, false);
            }
            if (owner.shown.empty())
            {
                g.setColour (theme::colour::textDisabled);
                g.setFont (theme::font (11.0f));
                g.drawText (tr ("Nothing by that name"), getLocalBounds().withHeight (26), juce::Justification::centred, false);
            }
        }
        void mouseDown (const juce::MouseEvent& e) override
        {
            const auto i = e.y / 27;
            if (i >= 0 && i < (int) owner.shown.size())
                owner.choose (owner.shown[(std::size_t) i]);
        }
        NovaEditor& owner;
    };

    void timerCallback() override
    {
        if (! isShowing())
            return;
        clock += 1.0f / 20.0f;
        repaint (picture());
    }
    void changeListenerCallback (juce::ChangeBroadcaster*) override
    {
        const auto* c = page.def();
        if (c == nullptr)
            return;
        showing = nova::soundOf (*c);
        if (showing >= 0) lastSound = showing;
        repaintAll (*this);
        list.repaint();
    }

    Page page;
    Push before, after, mutate;
    juce::TextEditor search;
    List list;
    juce::Viewport view;
    KnobRow front;
    std::array<std::array<KnobRow, 2>, 4> pages;
    std::array<juce::String, 4> tabs;
    std::vector<int> shown;
    int category = 0, open = 0, showing = -1, lastSound = 0;
    float clock = 0.0f;
};
} // namespace

std::unique_ptr<juce::Component> makeDrummerEditor (AudioEngine& engine, std::function<ChannelDef* (Song&)> locate, int channel)
{
    return std::make_unique<DrummerEditor> (engine, std::move (locate), channel);
}
std::unique_ptr<juce::Component> makeWorldEditor (AudioEngine& engine, std::function<ChannelDef* (Song&)> locate, int channel)
{
    return std::make_unique<WorldEditor> (engine, std::move (locate), channel);
}
std::unique_ptr<juce::Component> makeNovaEditor (AudioEngine& engine, std::function<ChannelDef* (Song&)> locate, int channel)
{
    return std::make_unique<NovaEditor> (engine, std::move (locate), channel);
}
} // namespace lynx
