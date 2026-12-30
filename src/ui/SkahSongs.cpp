#include "ui/SkahSongs.h"

#include "core/MusicKnowledge.h"
#include "engine/SampleLibrary.h"
#include "ui/PluginSkin.h"
#include "ui/Theme.h"

namespace lynx::skah
{
namespace
{
// the style catalogue: moods, instruments and production; the genres come from Sk@H's knowledge
const char* moodTags[] = { "dark", "melodic", "wavey", "cinematic", "moody", "eerie", "uplifting", "sad", "romantic", "aggressive", "dreamy",
                           "chill", "hype", "nostalgic", "spacey", "epic" };
const char* voiceTags[] = { "rap", "sung", "auto-tuned", "falsetto", "harmonies", "choir", "whispered", "ad-libs" };
const char* soundTags[] = { "808s", "piano", "guitar", "strings", "synth pads", "sarangi", "santoor", "oud", "flute", "bells", "brass", "plucks", "sub bass",
                            "vinyl texture", "reverb drenched", "lo-fi", "orchestral" };

const auto dot = juce::String::fromUTF8 ("  \xc2\xb7  ");

juce::Colour glassFill() { return theme::colour::bg2.withAlpha (0.62f); }

void panel (juce::Graphics& g, juce::Rectangle<float> r, bool lit = false)
{
    g.setColour (glassFill());
    g.fillRoundedRectangle (r, 12.0f);
    // (light falls on the top of the glass)
    g.setGradientFill ({ juce::Colours::white.withAlpha (lit ? 0.10f : 0.055f), 0, r.getY(), juce::Colours::white.withAlpha (0.0f), 0, r.getY() + juce::jmin (46.0f, r.getHeight() * 0.5f), false });
    g.fillRoundedRectangle (r, 12.0f);
    g.setGradientFill ({ theme::colour::accent.withAlpha (lit ? 0.85f : 0.35f), r.getX(), r.getY(), theme::neonPartner().withAlpha (lit ? 0.6f : 0.18f), r.getRight(), r.getBottom(), false });
    g.drawRoundedRectangle (r.reduced (0.5f), 12.0f, lit ? 1.6f : 1.0f);
}

void setUp (juce::TextEditor& t, const juce::String& hint, bool multi)
{
    t.setMultiLine (multi, true);
    t.setReturnKeyStartsNewLine (multi);
    t.setFont (theme::font (14.0f));
    t.setTextToShowWhenEmpty (hint, theme::colour::textDisabled);
    t.setColour (juce::TextEditor::backgroundColourId, theme::colour::bg0.withAlpha (0.55f));
    t.setColour (juce::TextEditor::outlineColourId, theme::colour::accent.withAlpha (0.35f));
    t.setColour (juce::TextEditor::focusedOutlineColourId, theme::neonPartner());
    t.setTitle (hint);
}

void setUp (juce::Label& l, const juce::String& text, float size = 12.0f, bool bold = false)
{
    l.setText (text, juce::dontSendNotification);
    l.setFont (theme::font (size, bold));
    l.setColour (juce::Label::textColourId, bold ? theme::colour::textPrimary : theme::colour::textSecondary);
    l.setBorderSize ({});
}

class Chip final : public juce::TextButton
{
public:
    explicit Chip (const juce::String& t) : juce::TextButton (t) { setClickingTogglesState (true); setColour (juce::TextButton::buttonColourId, theme::colour::bg4); }
};

// a few choices side by side, one lit
class Choice final : public juce::Component, public juce::SettableTooltipClient
{
public:
    std::function<void (int)> onChange;
    explicit Choice (juce::StringArray names)
    {
        for (const auto& n : names)
        {
            auto* b = buttons.add (new juce::TextButton (n));
            b->setColour (juce::TextButton::buttonColourId, theme::colour::bg4);
            b->onClick = [this, i = buttons.size() - 1] { set (i); if (onChange) onChange (i); };
            addAndMakeVisible (b);
        }
        set (0);
    }
    void set (int i)
    {
        chosen = i;
        for (int k = 0; k < buttons.size(); ++k) buttons[k]->setToggleState (k == i, juce::dontSendNotification);
    }
    int get() const { return chosen; }
    void resized() override
    {
        auto r = getLocalBounds();
        const auto w = r.getWidth() / juce::jmax (1, buttons.size());
        for (int k = 0; k < buttons.size(); ++k) buttons[k]->setBounds ((k + 1 == buttons.size() ? r : r.removeFromLeft (w)).reduced (1, 0));
    }

private:
    juce::OwnedArray<juce::TextButton> buttons;
    int chosen = 0;
};

// "Weirdness  50%": a name, a slider and its value
class Amount final : public juce::Component
{
public:
    Amount (const juce::String& n, const juce::String& tip)
    {
        setUp (name, n);
        setUp (value, "50%");
        value.setJustificationType (juce::Justification::centredRight);
        slider.setSliderStyle (juce::Slider::LinearHorizontal);
        slider.setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
        slider.setRange (0.0, 100.0, 1.0);
        slider.setValue (50.0, juce::dontSendNotification);
        slider.setDoubleClickReturnValue (true, 50.0);
        slider.onValueChange = [this] { value.setText (juce::String (juce::roundToInt (slider.getValue())) + "%", juce::dontSendNotification); };
        slider.setTooltip (tip);
        slider.setTitle (n);
        for (juce::Component* c : { (juce::Component*) &name, (juce::Component*) &value, (juce::Component*) &slider }) addAndMakeVisible (c);
    }
    double get() const { return slider.getValue() / 100.0; }
    void resized() override
    {
        auto r = getLocalBounds();
        auto top = r.removeFromTop (16);
        value.setBounds (top.removeFromRight (44));
        name.setBounds (top);
        slider.setBounds (r);
    }

private:
    juce::Label name, value;
    juce::Slider slider;
};

// the heart
class Heart final : public juce::Button
{
public:
    Heart() : juce::Button ("Favourite") { setTooltip ("Favourite"); }
    void paintButton (juce::Graphics& g, bool over, bool) override
    {
        const auto r = getLocalBounds().toFloat().reduced (5.0f);
        juce::Path h;
        h.startNewSubPath (0.5f, 0.95f);
        h.cubicTo (-0.25f, 0.45f, 0.08f, -0.15f, 0.5f, 0.22f);
        h.cubicTo (0.92f, -0.15f, 1.25f, 0.45f, 0.5f, 0.95f);
        h.closeSubPath();
        h.applyTransform (h.getTransformToScaleToFit (r, true));
        g.setColour (getToggleState() ? theme::colour::accent : over ? theme::colour::textPrimary : theme::colour::textSecondary);
        if (getToggleState()) g.fillPath (h);
        else g.strokePath (h, juce::PathStrokeType (1.4f));
    }
};

// play / stop, round
class PlayButton final : public juce::Button
{
public:
    PlayButton() : juce::Button ("Play") {}
    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        const auto r = getLocalBounds().toFloat().reduced (3.0f);
        const auto side = juce::jmin (r.getWidth(), r.getHeight());
        const auto c = juce::Rectangle<float> (side, side).withCentre (r.getCentre());
        g.setGradientFill ({ theme::colour::accent.brighter (over ? 0.25f : 0.05f), c.getX(), c.getY(), theme::colour::accent.darker (0.35f), c.getX(), c.getBottom(), false });
        g.fillEllipse (down ? c.reduced (1.0f) : c);
        g.setColour (juce::Colours::white);
        const auto m = c.getCentre();
        const auto s = side * 0.2f;
        if (getToggleState()) g.fillRoundedRectangle (juce::Rectangle<float> (s * 1.8f, s * 1.8f).withCentre (m), 2.0f);
        else
        {
            juce::Path p;
            p.addTriangle (m.x - s * 0.75f, m.y - s * 1.1f, m.x - s * 0.75f, m.y + s * 1.1f, m.x + s * 1.2f, m.y);
            g.fillPath (p);
        }
    }
};

juce::String kindText (const LibrarySong& s)
{
    if (s.kind == "remix") return "remix";
    if (s.kind == "extended") return "extended";
    if (s.kind == "edit") return "new part";
    if (s.kind == "around") return "around a sample";
    if (s.kind == "upload") return "your upload";
    return s.take > 0 ? "take " + juce::String (s.take) : juce::String();
}

juce::String infoText (const LibrarySong& s, bool date)
{
    juce::StringArray i;
    if (s.seconds > 0.0) i.add (library::clock (s.seconds));
    if (s.bpm > 0.0) i.add (juce::String (juce::roundToInt (s.bpm)) + " BPM");
    if (s.key.isNotEmpty()) i.add (s.key);
    if (s.kind != "upload") i.add (s.instrumental ? "instrumental" : "vocals");
    if (kindText (s).isNotEmpty()) i.add (kindText (s));
    if (date) i.add (s.made.formatted ("%d %b, %H:%M"));
    return i.joinIntoString (dot);
}

// ---- the song as a heat map -------------------------------------------------------------------------------------------
class HeatWave final : public juce::Component, public juce::SettableTooltipClient
{
public:
    std::function<void (double fraction)> onPlayFrom;
    std::function<void()> onRegion;
    std::shared_ptr<const SoundMap> map;
    std::vector<acegen::Section> parts;
    double seconds = 0.0, at = -1.0;        // at: the playhead (seconds), -1 none
    double from = 0.0, to = 0.0;            // the marked region (seconds); from == to: none
    bool marking = false;                   // a drag marks a region (the "make a part again" editor is open)
    double line = -1.0;                     // where "go on from" starts, -1 none

    HeatWave() { setMouseCursor (juce::MouseCursor::PointingHandCursor); setTitle ("The song"); }

    juce::Rectangle<float> wave() const { return getLocalBounds().toFloat().withTrimmedTop (22.0f); }
    float xOf (double s) const { return seconds > 0.0 ? wave().getX() + (float) (s / seconds) * wave().getWidth() : 0.0f; }
    double secondsAt (float x) const { return juce::jlimit (0.0, seconds, (double) ((x - wave().getX()) / juce::jmax (1.0f, wave().getWidth())) * seconds); }

    void paint (juce::Graphics& g) override
    {
        const auto r = wave();
        g.setColour (theme::colour::bg0);
        g.fillRoundedRectangle (r, 8.0f);
        // the parts
        g.setFont (theme::font (11.0f, true));
        for (std::size_t i = 0; i < parts.size(); ++i)
        {
            const auto a = xOf (parts[i].start), b = xOf (parts[i].end);
            const juce::Rectangle<float> tag (a + 1.0f, 0.0f, b - a - 2.0f, 18.0f);
            const auto now = at >= parts[i].start && at < parts[i].end;
            g.setColour (now ? theme::colour::accent.withAlpha (0.9f) : theme::colour::bg4);
            g.fillRoundedRectangle (tag, 4.0f);
            if (tag.getWidth() > 26.0f)
            {
                g.setColour (now ? juce::Colours::white : theme::colour::textSecondary);
                g.drawText (parts[i].name, tag.reduced (4.0f, 0.0f), juce::Justification::centredLeft, true);
            }
            if (i > 0)
            {
                g.setColour (theme::colour::textDisabled.withAlpha (0.35f));
                g.drawVerticalLine ((int) a, r.getY(), r.getBottom());
            }
        }
        if (map == nullptr || map->columns.empty())
        {
            g.setColour (theme::colour::textDisabled);
            g.drawText (map == nullptr ? "Reading the song..." : "No sound to show", r, juce::Justification::centred, false);
        }
        else
        {
            const auto n = map->columns.size();
            const auto mid = r.getCentreY(), half = r.getHeight() * 0.46f;
            for (auto x = r.getX() + 1.0f; x < r.getRight() - 1.0f; x += 3.0f)
            {
                const auto i = juce::jmin (n - 1, (std::size_t) ((x - r.getX()) / r.getWidth() * (float) n));
                const auto& c = map->columns[i];
                // loud and bright is hot, quiet and dull is cold
                auto colour = heat (0.10f + 1.35f * c.body + 0.34f * c.bright);
                const auto s = (double) ((x - r.getX()) / r.getWidth()) * seconds;
                if (to > from && (s < from || s > to)) colour = colour.withMultipliedSaturation (0.35f).withMultipliedAlpha (0.45f);
                else if (at >= 0.0 && s > at && ! (to > from)) colour = colour.withMultipliedAlpha (0.55f);
                g.setColour (colour);
                const auto h = juce::jmax (1.0f, c.peak * half);
                g.fillRoundedRectangle (x, mid - h, 2.0f, h * 2.0f, 1.0f);
            }
        }
        if (to > from)
        {
            const juce::Rectangle<float> sel (xOf (from), r.getY(), xOf (to) - xOf (from), r.getHeight());
            g.setColour (theme::neonPartner().withAlpha (0.10f));
            g.fillRect (sel);
            g.setColour (theme::neonPartner());
            g.drawRect (sel, 1.5f);
            for (const auto x : { sel.getX(), sel.getRight() }) g.fillRoundedRectangle (x - 2.5f, r.getCentreY() - 14.0f, 5.0f, 28.0f, 2.5f);
        }
        if (line >= 0.0)
        {
            g.setColour (theme::neonPartner());
            g.fillRect (juce::Rectangle<float> (xOf (line) - 1.0f, r.getY(), 2.0f, r.getHeight()));
        }
        if (at >= 0.0)
        {
            g.setColour (juce::Colours::white);
            g.fillRect (juce::Rectangle<float> (xOf (at) - 0.75f, r.getY(), 1.5f, r.getHeight()));
        }
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        down = secondsAt (e.position.x);
        dragged = false;
        edge = 0;
        if (marking && to > from)
        {
            if (std::abs (e.position.x - xOf (from)) < 8.0f) edge = 1;
            else if (std::abs (e.position.x - xOf (to)) < 8.0f) edge = 2;
        }
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (! marking || (! dragged && std::abs (e.getDistanceFromDragStartX()) < 4)) return;
        dragged = true;
        const auto s = secondsAt (e.position.x);
        if (edge == 1) from = juce::jmin (s, to);
        else if (edge == 2) to = juce::jmax (s, from);
        else from = juce::jmin (down, s), to = juce::jmax (down, s);
        repaint();
        if (onRegion) onRegion();
    }
    void mouseUp (const juce::MouseEvent& e) override
    {
        if (dragged) return;
        if (e.position.y < 20.0f) // a part's name marks it (or plays from it)
            for (const auto& p : parts)
                if (down >= p.start && down < p.end)
                {
                    if (marking)
                    {
                        from = p.start, to = p.end;
                        repaint();
                        if (onRegion) onRegion();
                    }
                    else if (onPlayFrom && seconds > 0.0) onPlayFrom (p.start / seconds);
                    return;
                }
        if (onPlayFrom && seconds > 0.0) onPlayFrom (down / seconds);
    }

private:
    double down = 0.0;
    bool dragged = false;
    int edge = 0;
};

// what plays, always at the bottom: its cover, its name, where it is; click the wave to go somewhere else
class PlayerBar final : public juce::Component
{
public:
    std::function<void()> onStop, onOpen;
    std::function<void (double fraction)> onSeek;
    LibrarySong song;
    std::shared_ptr<const SoundMap> map;
    double at = 0.0;
    PlayButton stop;

    PlayerBar()
    {
        stop.setToggleState (true, juce::dontSendNotification);
        stop.setTooltip ("Stop");
        stop.onClick = [this] { if (onStop) onStop(); };
        addAndMakeVisible (stop);
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
        setTitle ("Now playing");
    }
    juce::Rectangle<float> wave() const { return getLocalBounds().toFloat().withTrimmedLeft (juce::jmin (236.0f, (float) getWidth() * 0.45f)).withTrimmedRight (62.0f).reduced (0.0f, 9.0f); }
    void paint (juce::Graphics& g) override
    {
        const auto r = getLocalBounds().toFloat().reduced (1.0f);
        panel (g, r, true);
        const auto art = juce::Rectangle<float> (r.getX() + 7.0f, r.getY() + 7.0f, r.getHeight() - 14.0f, r.getHeight() - 14.0f);
        {
            juce::Graphics::ScopedSaveState s (g);
            juce::Path clip;
            clip.addRoundedRectangle (art, 6.0f);
            g.reduceClipRegion (clip);
            g.setOpacity (1.0f);
            g.drawImage (coverArt (song, 160), art);
        }
        const auto w = wave();
        auto text = juce::Rectangle<float> (art.getRight() + 10.0f, r.getY() + 8.0f, w.getX() - art.getRight() - 18.0f, r.getHeight() - 16.0f);
        g.setColour (theme::colour::textPrimary);
        g.setFont (theme::font (13.5f, true));
        g.drawText (song.title, text.removeFromTop (text.getHeight() * 0.55f), juce::Justification::bottomLeft, true);
        g.setColour (theme::colour::textSecondary);
        g.setFont (theme::font (11.5f));
        g.drawText (library::clock (at) + " / " + library::clock (song.seconds), text, juce::Justification::topLeft, true);
        const auto done = song.seconds > 0.0 ? (float) juce::jlimit (0.0, 1.0, at / song.seconds) : 0.0f;
        const auto n = map != nullptr ? map->columns.size() : 0;
        for (auto x = w.getX(); x < w.getRight(); x += 3.0f)
        {
            const auto u = (x - w.getX()) / juce::jmax (1.0f, w.getWidth());
            const auto c = n > 0 ? map->columns[juce::jmin (n - 1, (std::size_t) (u * (float) n))] : SoundMap::Column { 0.15f, 0.1f, 0.2f };
            const auto h = juce::jmax (1.5f, c.peak * w.getHeight());
            g.setColour (u <= done ? heat (0.10f + 1.35f * c.body + 0.34f * c.bright) : theme::colour::textDisabled.withAlpha (0.35f));
            g.fillRoundedRectangle (x, w.getCentreY() - h * 0.5f, 2.0f, h, 1.0f);
        }
    }
    void resized() override { stop.setBounds (getLocalBounds().removeFromRight (58).withSizeKeepingCentre (42, 42)); }
    void mouseUp (const juce::MouseEvent& e) override
    {
        const auto w = wave();
        if (e.position.x >= w.getX() - 4.0f) { if (onSeek) onSeek (juce::jlimit (0.0, 0.999, (double) ((e.position.x - w.getX()) / juce::jmax (1.0f, w.getWidth())))); }
        else if (onOpen) onOpen();
    }
};

// the words, the part being played lit
class Words final : public juce::Component
{
public:
    std::vector<acegen::Section> parts;
    bool instrumental = false;
    int now = -1;

    int layout (int width, juce::Graphics* g)
    {
        auto y = 6.0f;
        auto draw = [&] (const juce::String& t, float size, bool bold, juce::Colour c) {
            juce::AttributedString a;
            a.append (t, theme::font (size, bold), c);
            a.setWordWrap (juce::AttributedString::byWord);
            a.setLineSpacing (3.0f);
            juce::TextLayout l;
            l.createLayout (a, (float) juce::jmax (40, width - 24));
            if (g != nullptr) l.draw (*g, { 12.0f, y, (float) width - 24.0f, l.getHeight() + 2.0f });
            y += l.getHeight() + 4.0f;
        };
        if (instrumental || parts.empty())
            draw (instrumental ? "Instrumental: no words." : "No words were saved with this song.", 13.5f, false, theme::colour::textDisabled);
        else
            for (int i = 0; i < (int) parts.size(); ++i)
            {
                const auto lit = i == now;
                draw (juce::String::fromUTF8 (parts[(std::size_t) i].name.c_str()), 11.5f, true, lit ? theme::colour::accent.brighter (0.25f) : theme::colour::textDisabled);
                if (! parts[(std::size_t) i].words.empty())
                    draw (juce::String::fromUTF8 (parts[(std::size_t) i].words.c_str()), 14.5f, false, lit ? theme::colour::textPrimary : theme::colour::textSecondary);
                y += 8.0f;
            }
        return (int) y + 6;
    }
    void paint (juce::Graphics& g) override { layout (getWidth(), &g); }
};
} // namespace

// ==== one song in the library ==========================================================================================
struct SongCard final : public juce::Component
{
    LibrarySong song;
    bool playing = false, chosen = false;
    PlayButton play;
    Heart heart;
    juce::TextButton more { "..." };
    std::function<void (SongCard&)> onPlay, onOpen, onHeart, onMore;

    explicit SongCard (LibrarySong s) : song (std::move (s))
    {
        for (juce::Component* c : { (juce::Component*) &play, (juce::Component*) &heart, (juce::Component*) &more }) addAndMakeVisible (c);
        play.onClick = [this] { if (onPlay) onPlay (*this); };
        heart.setToggleState (song.favourite, juce::dontSendNotification);
        heart.onClick = [this] { if (onHeart) onHeart (*this); };
        more.setTooltip ("Add to project, stems, rename, delete...");
        more.onClick = [this] { if (onMore) onMore (*this); };
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
        setTitle (song.title);
    }
    void setPlaying (bool p) { if (playing != p) { playing = p; play.setToggleState (p, juce::dontSendNotification); repaint(); } }
    void paint (juce::Graphics& g) override
    {
        const auto r = getLocalBounds().toFloat().reduced (1.0f);
        panel (g, r, playing || chosen || isMouseOver());
        auto inner = getLocalBounds().reduced (8);
        const auto art = inner.removeFromLeft (inner.getHeight());
        g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
        {
            juce::Graphics::ScopedSaveState s (g);
            juce::Path clip;
            clip.addRoundedRectangle (art.toFloat(), 7.0f);
            g.reduceClipRegion (clip);
            g.setOpacity (1.0f);
            g.drawImage (coverArt (song, 160), art.toFloat());
        }
        inner.removeFromLeft (12);
        inner.removeFromRight (124);
        g.setColour (theme::colour::textPrimary);
        g.setFont (theme::font (15.0f, true));
        g.drawText (song.title, inner.removeFromTop (22), juce::Justification::centredLeft, true);
        g.setColour (theme::colour::textSecondary);
        g.setFont (theme::font (12.5f));
        g.drawText (song.styles, inner.removeFromTop (18), juce::Justification::centredLeft, true);
        g.setColour (theme::colour::textDisabled);
        g.setFont (theme::font (11.5f));
        g.drawText (infoText (song, true), inner.removeFromTop (18), juce::Justification::centredLeft, true);
    }
    void resized() override
    {
        auto r = getLocalBounds().reduced (10);
        more.setBounds (r.removeFromRight (32).withSizeKeepingCentre (32, 26));
        r.removeFromRight (4);
        heart.setBounds (r.removeFromRight (30).withSizeKeepingCentre (30, 30));
        r.removeFromRight (4);
        play.setBounds (r.removeFromRight (42).withSizeKeepingCentre (42, 42));
    }
    void mouseEnter (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override { repaint(); }
    void mouseUp (const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu()) { if (onMore) onMore (*this); }
        else if (! e.mouseWasDraggedSinceMouseDown() && onOpen) onOpen (*this);
    }
};

// ==== the view =========================================================================================================
struct SongsView::Impl
{
    SongsView& owner;
    Hooks hooks;
    juce::File folder;
    enum Page { creating, browsing, song };
    int page = creating;
    bool wide = false;

    juce::OwnedArray<juce::TextButton> tabs;

    // --- create
    struct Box final : public juce::Component { std::function<void (juce::Graphics&)> draw; void paint (juce::Graphics& g) override { if (draw) draw (g); } };
    Box createBox, libraryBox, songBox;
    juce::Viewport createView;
    juce::Label aboutLabel, stylesLabel, excludeLabel, lyricsLabel, voiceLabel, lengthLabel, takesLabel, tempoLabel;
    juce::TextEditor about, styles, exclude, lyrics, title;
    juce::OwnedArray<Chip> chips;
    juce::Component chipBox;
    juce::Viewport chipView;
    juce::TextButton write { "Write lyrics" }, verse { "+ Verse" }, chorus { "+ Chorus" }, bridge { "+ Bridge" };
    Choice voice { { "Any", "Male", "Female", "None" } }, takes { { "1", "2" } }, tempo { { "Let Sk@H pick", "Match my project" } };
    juce::ComboBox length;
    Amount weird { "Weirdness", "Low: safe and familiar. High: surprising" }, strict { "Style influence", "Low: loosely inspired by the styles. High: sticks to them" };
    juce::TextButton create { "Create" }, bring { "Upload audio" }, bringToo { "Upload audio" };
    juce::String wroteFor;

    // --- library
    juce::TextEditor search;
    Choice filter { { "All", "Favourites", "Versions" } };
    juce::Component list;
    juce::Viewport listView;
    juce::Label empty;
    juce::OwnedArray<SongCard> cards;
    std::vector<LibrarySong> songs;
    juce::String stamp;

    // --- the song
    LibrarySong current;
    PlayButton bigPlay;
    Heart bigHeart;
    juce::Label songTitle, songStyles, songInfo;
    juce::TextButton back { "Library" }, goOn { "Extend" }, redo { "Replace a part" }, remix { "Remix" }, stems { "Stems" }, beat { "Make a beat" }, add { "Add to project" }, around { "Build around" }, saveArt { "Save cover" };
    HeatWave wave;
    Words words;
    juce::Viewport wordsView;
    juce::String editor; // "", "extend", "replace", "remix"
    juce::Label editTitle, editNote;
    juce::TextEditor editWords, editStyle;
    Choice howLong { { "15 s", "30 s", "1 min", "2 min" } }, howClose { { "Close to it", "Free" } };
    juce::ToggleButton keepWords { "Sing the words" };
    juce::TextButton editGo { "Go" }, editCancel { "Close" };

    // --- playing
    juce::File playingFile;
    PlayerBar player;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::File fresh; // the last song that landed

    Impl (SongsView& o, Hooks h, juce::File f) : owner (o), hooks (std::move (h)), folder (std::move (f))
    {
        for (auto* t : { "Create", "Library", "Song" })
        {
            auto* b = tabs.add (new juce::TextButton (t));
            b->setColour (juce::TextButton::buttonColourId, theme::colour::bg3);
            b->onClick = [this, i = tabs.size() - 1] { if (i != song || current.file != juce::File()) show (i); };
            owner.addAndMakeVisible (b);
        }
        buildCreate();
        buildLibrary();
        buildSong();
        owner.addChildComponent (player);
        player.onStop = [this] { stopPlaying(); };
        player.onOpen = [this] { open (player.song); };
        player.onSeek = [this] (double f) { startPlaying (player.song, f); };
    }

    // ---- create -------------------------------------------------------------------------------------------------------
    void buildCreate()
    {
        createView.setViewedComponent (&createBox, false);
        createView.setScrollBarsShown (true, false);
        owner.addAndMakeVisible (createView);
        auto put = [this] (juce::Component& c) { createBox.addAndMakeVisible (c); };
        for (const auto& [l, t] : { std::pair<juce::Label*, const char*> { &aboutLabel, "What's it about?" }, { &stylesLabel, "Styles" }, { &excludeLabel, "Keep out" },
                                    { &lyricsLabel, "Lyrics" }, { &voiceLabel, "Voice" }, { &lengthLabel, "Length" }, { &takesLabel, "Takes" }, { &tempoLabel, "Tempo and key" } })
        {
            setUp (*l, t, 12.5f, true);
            put (*l);
        }
        setUp (title, "Title (optional)", false);
        setUp (about, "Late nights in Toronto, chasing someone who's gone", true);
        setUp (styles, "Tap below or type your own: dark trapwave, airy keys", false);
        setUp (exclude, "Sounds you don't want: guitar, autotune", false);
        setUp (lyrics, "Yours, or leave empty and Sk@H writes them", true);
        for (auto* t : { &title, &about, &styles, &exclude, &lyrics }) put (*t);

        juce::StringArray tags;
        for (const auto& g : knowledge::genres())
            tags.add (juce::String (g.name).toLowerCase().upToFirstOccurrenceOf (" (", false, false).upToFirstOccurrenceOf (" / ", false, false).trim());
        for (auto t : moodTags) tags.add (t);
        for (auto t : voiceTags) tags.add (t);
        for (auto t : soundTags) tags.add (t);
        tags.removeDuplicates (true);
        for (const auto& t : tags)
        {
            auto* c = chips.add (new Chip (t));
            c->onClick = [this, c] { toggleTag (c->getButtonText(), c->getToggleState()); };
            chipBox.addAndMakeVisible (c);
        }
        styles.onTextChange = [this] { showTags(); };
        chipView.setViewedComponent (&chipBox, false);
        chipView.setScrollBarsShown (true, false);
        put (chipView);

        write.setTooltip ("Sk@H writes the words now (about a minute), so you can change them before the song is made");
        write.onClick = [this] { askLyrics(); };
        for (const auto& [b, tag] : { std::pair<juce::TextButton*, const char*> { &verse, "[Verse]" }, { &chorus, "[Chorus]" }, { &bridge, "[Bridge]" } })
        {
            b->onClick = [this, tag = juce::String (tag)] {
                const auto before = lyrics.getText();
                lyrics.moveCaretToEnd();
                lyrics.insertTextAtCaret ((before.isEmpty() || before.endsWith ("\n\n") ? "" : before.endsWith ("\n") ? "\n" : "\n\n") + tag + "\n");
                lyrics.grabKeyboardFocus();
            };
            put (*b);
        }
        put (write);
        voice.onChange = [this] (int) { showVoice(); };
        put (voice);
        for (auto s : { "Sk@H picks", "30 seconds", "1 minute", "2 minutes", "3 minutes", "4 minutes" }) length.addItem (s, length.getNumItems() + 1);
        length.setSelectedId (4, juce::dontSendNotification);
        put (length);
        takes.setTooltip ("Two takes: two different songs from the same idea, so you can keep the better one (twice the time)");
        put (takes);
        tempo.setTooltip ("Match my project: the song is made at your project's tempo and key, so it sits on your grid");
        put (tempo);
        put (weird);
        put (strict);
        create.setColour (juce::TextButton::buttonColourId, theme::colour::accent);
        create.setTooltip ("Makes the song on this computer. Press it again for more: they wait in line");
        create.onClick = [this] { submit(); };
        owner.addAndMakeVisible (create);
        for (auto* b : { &bring, &bringToo })
        {
            b->setColour (juce::TextButton::buttonColourId, theme::colour::bg4);
            b->setTooltip ("Your own song, loop or recording (WAV, MP3, AIFF, FLAC, OGG, M4A): make a beat from it, extend it, remix it, split it. Or drop files anywhere here");
            b->onClick = [this] { pickUpload(); };
        }
        owner.addAndMakeVisible (bring);
    }

    // ---- upload -------------------------------------------------------------------------------------------------------
    int bringing = 0;       // files being read
    bool dropping = false;  // files are held over the pages
    void pickUpload()
    {
        chooser = std::make_unique<juce::FileChooser> ("Upload audio", juce::File::getSpecialLocation (juce::File::userMusicDirectory), "*.wav;*.mp3;*.aif;*.aiff;*.flac;*.ogg;*.m4a");
        juce::Component::SafePointer<SongsView> safe (&owner);
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::canSelectMultipleItems, [safe] (const juce::FileChooser& fc) {
            juce::StringArray paths;
            for (const auto& f : fc.getResults()) paths.add (f.getFullPathName());
            if (safe != nullptr) safe->upload (paths);
        });
    }
    void upload (const juce::StringArray& paths)
    {
        if (paths.isEmpty()) return;
        bringing += paths.size();
        showBringing();
        juce::Component::SafePointer<SongsView> safe (&owner);
        juce::Thread::launch ([this, safe, paths, to = folder] {
            for (const auto& p : paths)
            {
                juce::String error;
                const auto f = library::bringIn (juce::File (p), to, error);
                juce::MessageManager::callAsync ([this, safe, f, error, last = p == paths[paths.size() - 1]] {
                    if (safe == nullptr) return;
                    bringing = juce::jmax (0, bringing - 1);
                    showBringing();
                    if (error.isNotEmpty())
                    {
                        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "Couldn't upload that", error + ".");
                        return;
                    }
                    fresh = f;
                    read (true);
                    if (last)
                        for (const auto& s : songs)
                            if (s.file == f) { open (s); break; }
                });
            }
        });
    }
    void showBringing()
    {
        for (auto* b : { &bring, &bringToo })
        {
            b->setEnabled (bringing == 0);
            b->setButtonText (bringing > 0 ? "Reading..." : "Upload audio");
        }
    }

    void showVoice()
    {
        const auto none = voice.get() == 3;
        for (juce::Component* c : { (juce::Component*) &lyrics, (juce::Component*) &write, (juce::Component*) &verse, (juce::Component*) &chorus, (juce::Component*) &bridge })
        {
            c->setEnabled (! none);
            c->setAlpha (none ? 0.35f : 1.0f);
        }
    }

    juce::StringArray styleWords() const
    {
        juce::StringArray parts;
        parts.addTokens (styles.getText(), ",", "");
        parts.trim();
        parts.removeEmptyStrings();
        return parts;
    }
    void toggleTag (const juce::String& tag, bool on)
    {
        auto parts = styleWords();
        if (on) parts.addIfNotAlreadyThere (tag);
        else parts.removeString (tag, true);
        styles.setText (parts.joinIntoString (", "), false);
    }
    void showTags()
    {
        const auto parts = styleWords();
        for (auto* c : chips) c->setToggleState (parts.contains (c->getButtonText(), true), juce::dontSendNotification);
    }

    std::optional<acegen::SongRequest> request()
    {
        const auto topic = about.getText().trim(), style = styles.getText().trim();
        if (topic.isEmpty() && style.isEmpty() && lyrics.getText().trim().isEmpty())
        {
            about.grabKeyboardFocus();
            return std::nullopt;
        }
        juce::StringArray caption;
        if (style.isNotEmpty()) caption.add (style);
        if (voice.get() == 1) caption.add ("male vocals");
        if (voice.get() == 2) caption.add ("female vocals");
        if (topic.isNotEmpty()) caption.add ("a song about " + topic);
        acegen::SongRequest r;
        r.caption = knowledge::engineCaption (caption.joinIntoString (", ").toStdString());
        if (r.caption.empty()) r.caption = "a polished modern song";
        r.title = title.getText().trim().toStdString();
        r.exclude = exclude.getText().trim().toStdString();
        r.instrumental = voice.get() == 3;
        r.lyrics = r.instrumental ? std::string() : lyrics.getText().trim().toStdString();
        static const double secs[] = { 0.0, 30.0, 60.0, 120.0, 180.0, 240.0 };
        r.seconds = secs[juce::jlimit (0, 5, length.getSelectedItemIndex())];
        r.takes = takes.get() + 1;
        r.weirdness = weird.get();
        r.styleInfluence = strict.get();
        if (tempo.get() == 1 && hooks.project)
        {
            const auto [bpm, key] = hooks.project();
            r.bpm = bpm;
            r.key = key.toStdString();
        }
        return r;
    }

    void submit()
    {
        const auto r = request();
        if (! r || ! hooks.create) return;
        hooks.create (*r);
        if (! wide) show (browsing);
        owner.repaint();
    }

    void askLyrics()
    {
        auto r = request();
        if (! r || ! hooks.writeLyrics) return;
        r->lyrics.clear();
        r->instrumental = false;
        write.setEnabled (false);
        write.setButtonText ("Writing...");
        const auto had = lyrics.getText();
        juce::Component::SafePointer<SongsView> safe (&owner);
        hooks.writeLyrics (*r, [this, safe, had] (const juce::String& text, const juce::String& error) {
            if (safe == nullptr) return;
            write.setEnabled (voice.get() != 3);
            write.setButtonText ("Write lyrics");
            if (error.isNotEmpty())
            {
                if (error != "Stopped") juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "No lyrics yet", error + ".");
                return;
            }
            // (typed while it wrote: both are kept)
            const auto now = lyrics.getText();
            lyrics.setText (now.trim().isEmpty() || now == had ? text : now.trimEnd() + "\n\n" + text, false);
        });
    }

    // ---- library ------------------------------------------------------------------------------------------------------
    void buildLibrary()
    {
        owner.addChildComponent (libraryBox);
        setUp (search, "Search titles, styles, words", false);
        search.onTextChange = [this] { fill(); };
        filter.onChange = [this] (int) { fill(); };
        listView.setViewedComponent (&list, false);
        listView.setScrollBarsShown (true, false);
        setUp (empty, {}, 13.5f);
        empty.setJustificationType (juce::Justification::centred);
        list.addAndMakeVisible (empty);
        for (juce::Component* c : { (juce::Component*) &search, (juce::Component*) &filter, (juce::Component*) &listView, (juce::Component*) &bringToo }) libraryBox.addAndMakeVisible (c);
    }

    void read (bool force = false)
    {
        const auto now = library::stamp (folder);
        if (now == stamp && ! force) return;
        stamp = now;
        songs = library::all (folder);
        fill();
        for (const auto& s : songs)
            if (s.file == current.file) { current = s; showSong(); return; }
        if (current.file != juce::File() && ! current.file.existsAsFile())
        {
            current = {};
            if (page == song) show (browsing);
        }
    }

    void fill()
    {
        cards.clear();
        for (const auto& s : songs)
        {
            if (filter.get() == 1 && ! s.favourite) continue;
            if (filter.get() == 2 && s.parent.isEmpty() && s.take == 0) continue;
            if (! library::matches (s, search.getText())) continue;
            auto* c = cards.add (new SongCard (s));
            c->setPlaying (s.file == playingFile);
            c->chosen = s.file == fresh;
            c->onPlay = [this] (SongCard& k) { togglePlay (k.song); };
            c->onOpen = [this] (SongCard& k) { open (k.song); };
            c->onHeart = [this] (SongCard& k) { favourite (k.song); };
            c->onMore = [this] (SongCard& k) { menu (k.song, k.more); };
            list.addAndMakeVisible (c);
        }
        empty.setVisible (cards.isEmpty());
        empty.setText (songs.empty() ? "Your songs show up here. Describe one in Create, or upload your own audio."
                                     : filter.get() == 1 ? "No favourites here yet: tap a song's heart." : "Nothing matches.", juce::dontSendNotification);
        layoutList();
    }

    void favourite (LibrarySong s)
    {
        s.favourite = ! s.favourite;
        if (! library::save (s)) return;
        if (s.file == current.file) current.favourite = s.favourite;
        later();
    }
    // (a card must not be deleted inside its own click)
    void later()
    {
        juce::Component::SafePointer<SongsView> safe (&owner);
        juce::MessageManager::callAsync ([this, safe] { if (safe != nullptr) read (true); });
    }

    void menu (const LibrarySong& s, juce::Component& by)
    {
        juce::PopupMenu m;
        m.addItem ("Make a beat from it", [this, s] { if (hooks.makeBeat) hooks.makeBeat (s.file); });
        m.addItem ("Add to project", [this, s] { if (hooks.addToSong) hooks.addToSong (s.file); });
        m.addItem ("Split into stems", [this, s] { if (hooks.stems) hooks.stems (s.file); });
        m.addItem ("Build a song around it", [this, s] { if (hooks.songAround) hooks.songAround (s.file); });
        m.addSeparator();
        m.addItem ("Use its styles again", [this, s] { styles.setText (s.styles, false); showTags(); show (creating); });
        m.addItem ("Rename...", [this, s] { rename (s); });
        m.addItem ("Save cover...", [this, s] { saveCover (s); });
        m.addItem ("Show in Finder", [f = s.file] { f.revealToUser(); });
        m.addSeparator();
        m.addItem ("Delete (to the Trash)", [this, s] {
            if (s.file == playingFile) stopPlaying();
            library::remove (s);
            later();
        });
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&by));
    }

    void rename (const LibrarySong& s)
    {
        auto* w = new juce::AlertWindow ("Rename", "The song's title:", juce::MessageBoxIconType::NoIcon);
        w->addTextEditor ("title", s.title);
        w->addButton ("Rename", 1, juce::KeyPress (juce::KeyPress::returnKey));
        w->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
        juce::Component::SafePointer<SongsView> safe (&owner);
        w->enterModalState (true, juce::ModalCallbackFunction::create ([this, safe, w, s] (int ok) {
            auto t = s;
            t.title = w->getTextEditorContents ("title").trim();
            if (ok != 1 || t.title.isEmpty() || safe == nullptr) return;
            library::save (t);
            read (true);
        }), true);
    }

    void saveCover (const LibrarySong& s)
    {
        const auto name = juce::File::createLegalFileName (s.title).trim();
        chooser = std::make_unique<juce::FileChooser> ("Save the cover", juce::File::getSpecialLocation (juce::File::userPicturesDirectory).getChildFile ((name.isEmpty() ? "Cover" : name) + ".png"), "*.png");
        chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting, [s] (const juce::FileChooser& fc) {
            const auto f = fc.getResult();
            if (f == juce::File()) return;
            f.deleteFile();
            juce::FileOutputStream out (f);
            if (out.openedOk()) juce::PNGImageFormat().writeImageToStream (coverArt (s, 1400), out); // (big enough to post)
        });
    }

    // ---- the song -----------------------------------------------------------------------------------------------------
    void buildSong()
    {
        owner.addChildComponent (songBox);
        songBox.draw = [this] (juce::Graphics& g) { paintSong (g); };
        setUp (songTitle, {}, 21.0f, true);
        songTitle.setEditable (false, true);
        songTitle.setTooltip ("Double-click to rename");
        songTitle.onTextChange = [this] {
            auto s = current;
            s.title = songTitle.getText().trim();
            if (s.title.isEmpty()) { songTitle.setText (current.title, juce::dontSendNotification); return; }
            library::save (s);
            current = s;
            later();
        };
        setUp (songStyles, {}, 13.0f);
        songStyles.setJustificationType (juce::Justification::topLeft);
        songStyles.setMinimumHorizontalScale (1.0f);
        setUp (songInfo, {}, 12.0f);
        bigPlay.onClick = [this] { togglePlay (current); };
        bigHeart.onClick = [this] { favourite (current); };
        back.onClick = [this] { show (browsing); };
        goOn.setTooltip ("The song goes on: from its end, or from where you click");
        redo.setTooltip ("Make a part again with new words or another sound; the rest stays exactly as it is");
        remix.setTooltip ("The whole song in another style");
        stems.setTooltip ("Vocals, drums, bass and the rest, each on its own track in your project");
        add.setTooltip ("The song on its own track in your project");
        beat.setTooltip ("Sk@H flips it now: chops for the hook, a dark version for the verse, drums and an 808 in its key, in your project");
        beat.onClick = [this] { if (hooks.makeBeat) hooks.makeBeat (current.file); };
        around.setTooltip ("A whole new song built around this one, in your project");
        saveArt.setTooltip ("The cover as a picture you can post");
        goOn.onClick = [this] { openEditor (editor == "extend" ? "" : "extend"); };
        redo.onClick = [this] { openEditor (editor == "replace" ? "" : "replace"); };
        remix.onClick = [this] { openEditor (editor == "remix" ? "" : "remix"); };
        stems.onClick = [this] { if (hooks.stems) hooks.stems (current.file); };
        add.onClick = [this] { if (hooks.addToSong) hooks.addToSong (current.file); };
        around.onClick = [this] { if (hooks.songAround) hooks.songAround (current.file); };
        saveArt.onClick = [this] { saveCover (current); };
        wave.onPlayFrom = [this] (double f) {
            if (editor == "extend") { wave.line = f * current.seconds; showEditor(); }
            startPlaying (current, f);
        };
        wave.onRegion = [this] { regionChanged(); };
        wordsView.setViewedComponent (&words, false);
        wordsView.setScrollBarsShown (true, false);
        setUp (editTitle, {}, 14.0f, true);
        setUp (editNote, {}, 12.0f);
        editNote.setMinimumHorizontalScale (1.0f);
        editNote.setJustificationType (juce::Justification::topLeft);
        setUp (editWords, "The words of this part (empty: no vocals)", true);
        setUp (editStyle, "Its sound", false);
        keepWords.setColour (juce::ToggleButton::textColourId, theme::colour::textPrimary);
        keepWords.onClick = [this] { showEditor(); };
        editGo.setColour (juce::TextButton::buttonColourId, theme::colour::accent);
        editGo.onClick = [this] { runEditor(); };
        editCancel.onClick = [this] { openEditor ({}); };
        for (juce::Component* c : std::initializer_list<juce::Component*> { &bigPlay, &bigHeart, &songTitle, &songStyles, &songInfo, &back, &goOn, &redo, &remix, &stems, &beat, &add, &around, &saveArt,
                                                                            &wave, &wordsView })
            songBox.addAndMakeVisible (c);
        for (juce::Component* c : std::initializer_list<juce::Component*> { &editTitle, &editNote, &editWords, &editStyle, &howLong, &howClose, &keepWords, &editGo, &editCancel })
            songBox.addChildComponent (c);
    }

    void open (const LibrarySong& s)
    {
        current = s;
        editor = {};
        wave.from = wave.to = 0.0;
        wave.line = -1.0;
        wave.marking = false;
        fresh = juce::File();
        showSong();
        showEditor();
        show (song);
    }

    void showSong()
    {
        songTitle.setText (current.title, juce::dontSendNotification);
        songStyles.setText (current.styles, juce::dontSendNotification);
        songInfo.setText (infoText (current, true), juce::dontSendNotification);
        bigHeart.setToggleState (current.favourite, juce::dontSendNotification);
        bigPlay.setToggleState (current.file == playingFile, juce::dontSendNotification);
        wave.seconds = current.seconds;
        wave.parts = current.instrumental ? std::vector<acegen::Section>() : acegen::sections (current.lyrics.toStdString(), current.seconds, current.bpm);
        words.parts = wave.parts;
        words.instrumental = current.instrumental;
        words.now = -1;
        wave.map = nullptr;
        juce::Component::SafePointer<SongsView> safe (&owner);
        soundMap (current.file, [this, safe, f = current.file] (std::shared_ptr<const SoundMap> m) {
            if (safe == nullptr || f != current.file) return;
            wave.map = std::move (m);
            wave.repaint();
        });
        layoutWords();
        songBox.repaint();
        wave.repaint();
    }

    void layoutWords()
    {
        const auto w = juce::jmax (80, wordsView.getMaximumVisibleWidth());
        words.setSize (w, juce::jmax (words.layout (w, nullptr), wordsView.getHeight()));
        words.repaint();
    }

    void openEditor (const juce::String& which)
    {
        editor = which;
        wave.marking = which == "replace";
        wave.line = which == "extend" ? current.seconds : -1.0;
        if (which != "replace") wave.from = wave.to = 0.0;
        editStyle.setText (which == "remix" ? juce::String() : current.styles, false);
        editWords.clear();
        keepWords.setToggleState (! current.instrumental, juce::dontSendNotification);
        if (which == "remix" && ! current.instrumental) editWords.setText (current.lyrics, false);
        if (which == "replace")
        {
            // it starts on the part that plays, else on the second one (or the middle)
            const auto t = wave.at;
            wave.from = current.seconds * 0.4, wave.to = juce::jmin (current.seconds, wave.from + 16.0);
            for (std::size_t i = 0; i < wave.parts.size(); ++i)
                if ((t >= wave.parts[i].start && t < wave.parts[i].end) || (t < 0.0 && i == 1)) wave.from = wave.parts[i].start, wave.to = wave.parts[i].end;
            regionChanged();
        }
        howLong.set (1);
        showEditor();
        owner.resized();
        wave.repaint();
    }

    // the part (or the bars) that is marked: its words are offered
    void regionChanged()
    {
        juce::String text;
        for (const auto& p : wave.parts)
        {
            const auto mid = 0.5 * (p.start + p.end);
            if (mid >= wave.from && mid <= wave.to && ! p.words.empty())
                text << (text.isEmpty() ? "" : "\n\n") << "[" << juce::String::fromUTF8 (p.name.c_str()) << "]\n" << juce::String::fromUTF8 (p.words.c_str());
        }
        if (text.isNotEmpty() || ! editWords.hasKeyboardFocus (true)) editWords.setText (text, false);
        showEditor();
    }

    void showEditor()
    {
        const auto on = editor.isNotEmpty(), remixing = editor == "remix", extending = editor == "extend";
        for (juce::Component* c : std::initializer_list<juce::Component*> { &editTitle, &editNote, &editWords, &editStyle, &editGo, &editCancel }) c->setVisible (on);
        howLong.setVisible (extending);
        howClose.setVisible (remixing);
        keepWords.setVisible (remixing);
        if (remixing) editWords.setVisible (keepWords.getToggleState());
        wordsView.setVisible (! on);
        goOn.setToggleState (extending, juce::dontSendNotification);
        redo.setToggleState (editor == "replace", juce::dontSendNotification);
        remix.setToggleState (remixing, juce::dontSendNotification);
        if (extending)
        {
            const auto end = wave.line >= current.seconds - 0.05;
            editTitle.setText (end ? "Go on from the end" : "Go on from " + library::clock (wave.line), juce::dontSendNotification);
            editNote.setText (end ? "Click the song to go on from an earlier point (what comes after it is replaced)." : "What comes after this point is replaced. The song you have stays in the library.", juce::dontSendNotification);
            editGo.setButtonText ("Extend");
        }
        else if (editor == "replace")
        {
            editTitle.setText ("Make " + library::clock (wave.from) + " to " + library::clock (wave.to) + " again", juce::dontSendNotification);
            editNote.setText ("Drag over the song, or click a part's name. Everything outside it stays the same recording.", juce::dontSendNotification);
            editGo.setButtonText ("Replace");
        }
        else if (remixing)
        {
            editTitle.setText ("The whole song in another style", juce::dontSendNotification);
            editNote.setText ("Close keeps its melody and timing; Free only its shape.", juce::dontSendNotification);
            editGo.setButtonText ("Remix");
        }
        songBox.repaint();
    }

    void runEditor()
    {
        const auto style = editStyle.getText().trim();
        const auto text = editWords.getText().trim();
        if (editor == "remix")
        {
            if (style.isEmpty()) { editStyle.grabKeyboardFocus(); return; }
            acegen::RemixRequest r;
            r.caption = knowledge::engineCaption (style.toStdString());
            r.close = howClose.get() == 0;
            r.strength = r.close ? 0.6 : 0.45;
            r.keepVocals = keepWords.getToggleState() && text.isNotEmpty();
            r.lyrics = text.toStdString();
            if (hooks.remix) hooks.remix (current.file, r);
        }
        else
        {
            acegen::EditRequest r;
            const auto extending = editor == "extend";
            r.caption = knowledge::engineCaption ((style.isEmpty() ? current.styles : style).toStdString());
            r.lyrics = text.toStdString();
            r.instrumental = text.isEmpty();
            r.songSeconds = current.seconds;
            r.bpm = current.bpm;
            r.key = current.key.toStdString();
            if (extending)
            {
                static const double more[] = { 15.0, 30.0, 60.0, 120.0 };
                r.start = wave.line < 0.0 ? current.seconds : wave.line;
                r.end = r.start + more[juce::jlimit (0, 3, howLong.get())];
                if (r.end > 600.0) r.end = 600.0;
            }
            else
            {
                r.start = wave.from;
                r.end = wave.to;
                if (r.end - r.start < 0.5) return;
            }
            if (hooks.edit) hooks.edit (current.file, r, extending, wholeLyrics (r, extending));
        }
        openEditor ({});
    }

    // the song's words once this edit is in
    juce::String wholeLyrics (const acegen::EditRequest& r, bool extending) const
    {
        juce::StringArray all;
        bool placed = false;
        const auto part = juce::String::fromUTF8 (r.lyrics.c_str()).trim();
        for (const auto& p : wave.parts)
        {
            const auto mid = 0.5 * (p.start + p.end);
            const auto inside = extending ? mid > r.start : mid >= r.start && mid <= r.end;
            if (inside)
            {
                if (! placed && ! extending && part.isNotEmpty()) all.add (part);
                placed = placed || ! extending;
                continue;
            }
            all.add ("[" + juce::String::fromUTF8 (p.name.c_str()) + "]" + (p.words.empty() ? juce::String() : "\n" + juce::String::fromUTF8 (p.words.c_str())));
        }
        if (! placed && part.isNotEmpty()) all.add (part);
        return all.isEmpty() ? juce::String ("[Instrumental]") : all.joinIntoString ("\n\n");
    }

    // ---- playing ------------------------------------------------------------------------------------------------------
    void startPlaying (const LibrarySong& s, double fraction)
    {
        playingFile = s.file;
        if (hooks.play) hooks.play (s.file, juce::jlimit (0.0, 0.999, fraction));
        startedAt = juce::Time::getMillisecondCounter();
        if (player.song.file != s.file) player.map = nullptr;
        player.song = s;
        player.at = fraction * s.seconds;
        juce::Component::SafePointer<SongsView> safe (&owner);
        soundMap (s.file, [this, safe, f = s.file] (std::shared_ptr<const SoundMap> m) {
            if (safe == nullptr || f != player.song.file) return;
            player.map = std::move (m);
            player.repaint();
        });
        showPlaying();
    }
    void stopPlaying()
    {
        playingFile = juce::File();
        if (hooks.play) hooks.play ({}, 0.0);
        showPlaying();
    }
    void togglePlay (const LibrarySong& s)
    {
        if (playingFile == s.file) stopPlaying();
        else startPlaying (s, editor == "replace" && s.file == current.file && current.seconds > 0.0 ? wave.from / current.seconds : 0.0);
    }
    void showPlaying()
    {
        for (auto* c : cards) c->setPlaying (c->song.file == playingFile);
        bigPlay.setToggleState (playingFile != juce::File() && playingFile == current.file, juce::dontSendNotification);
        if (playingFile != current.file && wave.at >= 0.0) { wave.at = -1.0; wave.repaint(); }
        if (player.isVisible() != (playingFile != juce::File()))
        {
            player.setVisible (playingFile != juce::File());
            owner.resized();
        }
        player.repaint();
    }
    juce::uint32 startedAt = 0;

    juce::String lastState;
    void tick()
    {
        if (playingFile != juce::File() && hooks.playing)
        {
            const auto frame = hooks.playing();
            if (frame < 0.0 && juce::Time::getMillisecondCounter() - startedAt > 1500)
            {
                playingFile = juce::File(); // it ended
                showPlaying();
            }
            else if (frame >= 0.0 && player.song.rate > 0.0)
            {
                player.at = frame / player.song.rate;
                player.repaint();
            }
            if (frame >= 0.0 && playingFile == current.file && current.rate > 0.0)
            {
                wave.at = frame / current.rate;
                wave.repaint();
                int now = -1;
                for (int i = 0; i < (int) words.parts.size(); ++i)
                    if (wave.at >= words.parts[(std::size_t) i].start && wave.at < words.parts[(std::size_t) i].end) now = i;
                if (now != words.now) { words.now = now; words.repaint(); }
            }
        }
        const auto doing = hooks.doing ? hooks.doing() : juce::String();
        const auto state = doing + juce::String (hooks.progress ? juce::roundToInt (hooks.progress() * 200.0) : 0) + "," + juce::String (hooks.waiting ? hooks.waiting() : 0);
        if (state != lastState) { lastState = state; owner.repaint (progressArea); }
    }

    // ---- drawing and layout -------------------------------------------------------------------------------------------
    void show (int p)
    {
        page = p;
        owner.resized();
        owner.repaint();
    }

    juce::Rectangle<int> progressArea, createGlass;
    void paintProgress (juce::Graphics& g)
    {
        const auto doing = hooks.doing ? hooks.doing() : juce::String();
        const auto wait = hooks.waiting ? hooks.waiting() : 0;
        auto r = progressArea.toFloat();
        if (r.isEmpty()) return;
        if (doing.isEmpty() && wait == 0)
        {
            g.setColour (theme::colour::textDisabled);
            g.setFont (theme::font (12.0f));
            g.drawText ("Made on this computer: no account, no credits, yours to use.", r, juce::Justification::centredLeft, true);
            return;
        }
        const auto f = (float) juce::jlimit (0.0, 1.0, hooks.progress ? hooks.progress() : 0.0);
        g.setColour (theme::colour::textPrimary);
        g.setFont (theme::font (12.5f));
        g.drawText (doing + "  " + juce::String (juce::roundToInt (f * 100.0f)) + "%" + (wait > 0 ? dot + juce::String (wait) + " waiting" : juce::String()), r.removeFromTop (18.0f), juce::Justification::centredLeft, true);
        r = r.removeFromTop (8.0f).translated (0.0f, 2.0f);
        g.setColour (theme::colour::bg0);
        g.fillRoundedRectangle (r, 4.0f);
        // the bar fills like a thermometer
        juce::Graphics::ScopedSaveState s (g);
        juce::Path clip;
        clip.addRoundedRectangle (r.withWidth (juce::jmax (8.0f, r.getWidth() * f)), 4.0f);
        g.reduceClipRegion (clip);
        juce::ColourGradient heatBar (heat (0.1f), r.getX(), 0, heat (1.0f), r.getRight(), 0, false);
        for (int i = 1; i < 8; ++i) heatBar.addColour (i / 8.0, heat (0.1f + 0.9f * (float) i / 8.0f));
        g.setGradientFill (heatBar);
        g.fillRect (r);
    }

    juce::Rectangle<int> art, editArea;
    void paintSong (juce::Graphics& g)
    {
        if (current.file == juce::File()) return;
        const auto a = art.toFloat();
        g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
        // its cover, huge and out of focus, lights the page
        {
            const auto small = coverArt (current, 24);
            const auto back = songBox.getLocalBounds().toFloat().withHeight (juce::jmax (a.getBottom() + 40.0f, (float) songBox.getHeight() * 0.62f));
            juce::Graphics::ScopedSaveState s (g);
            juce::Path clip;
            clip.addRoundedRectangle (back, 14.0f);
            g.reduceClipRegion (clip);
            g.setOpacity (0.42f);
            g.drawImage (small, back.expanded (back.getWidth() * 0.12f), juce::RectanglePlacement::fillDestination);
            g.setGradientFill ({ theme::colour::bg1.withAlpha (0.10f), 0, 0, theme::colour::bg1, 0, back.getBottom(), false });
            g.fillRect (back);
        }
        {
            juce::Graphics::ScopedSaveState s (g);
            juce::Path clip;
            clip.addRoundedRectangle (a, 12.0f);
            g.reduceClipRegion (clip);
            g.setOpacity (1.0f);
            g.drawImage (coverArt (current, 420), a);
        }
        g.setColour (theme::colour::accent.withAlpha (0.5f));
        g.drawRoundedRectangle (a, 12.0f, 1.0f);
        if (! editArea.isEmpty()) panel (g, editArea.toFloat(), editor.isNotEmpty());
    }

    static void rowOf (juce::Rectangle<int> r, std::initializer_list<juce::Component*> list, int gap = 4)
    {
        const auto n = (int) list.size();
        const auto w = (r.getWidth() - gap * (n - 1)) / juce::jmax (1, n);
        for (auto* c : list)
        {
            c->setBounds (r.removeFromLeft (w));
            r.removeFromLeft (gap);
        }
    }

    void layoutCreate (juce::Rectangle<int> r)
    {
        auto foot = r.removeFromBottom (76);
        foot.removeFromTop (6);
        progressArea = foot.removeFromTop (30);
        auto go = foot.removeFromTop (38);
        bring.setBounds (go.removeFromRight (124));
        go.removeFromRight (8);
        create.setBounds (go);
        createView.setBounds (r);
        const auto w = r.getWidth() - (createView.isVerticalScrollBarShown() ? createView.getScrollBarThickness() + 4 : 4);
        auto c = juce::Rectangle<int> (0, 0, w, 100000);
        auto gap = [&c] (int n) { c.removeFromTop (n); };
        aboutLabel.setBounds (c.removeFromTop (18));
        about.setBounds (c.removeFromTop (50));
        gap (10);
        stylesLabel.setBounds (c.removeFromTop (18));
        styles.setBounds (c.removeFromTop (28));
        gap (5);
        chipView.setBounds (c.removeFromTop (84));
        layoutChips();
        gap (10);
        auto head = c.removeFromTop (24);
        lyricsLabel.setBounds (head.removeFromLeft (56));
        write.setBounds (head.removeFromRight (104));
        head.removeFromRight (8);
        rowOf (head.removeFromRight (juce::jmin (head.getWidth(), 222)), { &verse, &chorus, &bridge });
        gap (4);
        lyrics.setBounds (c.removeFromTop (112));
        gap (10);
        auto two = c.removeFromTop (46);
        auto left = two.removeFromLeft (two.getWidth() * 3 / 5 - 5);
        two.removeFromLeft (10);
        voiceLabel.setBounds (left.removeFromTop (18));
        voice.setBounds (left.withHeight (26));
        lengthLabel.setBounds (two.removeFromTop (18));
        length.setBounds (two.withHeight (26));
        gap (10);
        two = c.removeFromTop (46);
        left = two.removeFromLeft (two.getWidth() * 3 / 5 + 40);
        two.removeFromLeft (10);
        tempoLabel.setBounds (left.removeFromTop (18));
        tempo.setBounds (left.withHeight (26));
        takesLabel.setBounds (two.removeFromTop (18));
        takes.setBounds (two.withHeight (26));
        gap (10);
        two = c.removeFromTop (40);
        weird.setBounds (two.removeFromLeft (two.getWidth() / 2 - 6));
        two.removeFromLeft (12);
        strict.setBounds (two);
        gap (8);
        excludeLabel.setBounds (c.removeFromTop (18));
        exclude.setBounds (c.removeFromTop (28));
        gap (8);
        title.setBounds (c.removeFromTop (28));
        gap (6);
        createBox.setSize (w, c.getY());
    }

    void layoutChips()
    {
        const auto w = juce::jmax (120, chipView.getWidth() - chipView.getScrollBarThickness() - 2);
        int x = 0, y = 0;
        for (auto* c : chips)
        {
            const auto cw = juce::roundToInt (theme::font (12.5f).getStringWidthFloat (c->getButtonText())) + 22;
            if (x + cw > w) { x = 0; y += 28; }
            c->setBounds (x, y, cw, 24);
            x += cw + 5;
        }
        chipBox.setSize (w, y + 26);
    }

    void layoutLibrary()
    {
        auto r = libraryBox.getLocalBounds();
        auto top = r.removeFromTop (28);
        bringToo.setBounds (top.removeFromRight (112));
        top.removeFromRight (8);
        const auto f = juce::jmin (270, top.getWidth() / 2);
        filter.setBounds (top.removeFromRight (f));
        top.removeFromRight (8);
        search.setBounds (top);
        r.removeFromTop (8);
        listView.setBounds (r);
        layoutList();
    }
    void layoutList()
    {
        const auto w = juce::jmax (200, listView.getWidth() - listView.getScrollBarThickness() - 4);
        auto y = 0;
        for (auto* c : cards)
        {
            c->setBounds (0, y, w, 78);
            y += 84;
        }
        empty.setBounds (0, 0, w, 90);
        list.setSize (w, juce::jmax (y, 90));
    }

    void layoutSong()
    {
        auto r = songBox.getLocalBounds();
        auto head = r.removeFromTop (juce::jlimit (96, 168, r.getHeight() / 4));
        art = head.removeFromLeft (head.getHeight());
        head.removeFromLeft (16);
        auto top = head.removeFromTop (28);
        back.setBounds (top.removeFromRight (72));
        back.setVisible (wide);
        songTitle.setBounds (top);
        auto foot = head.removeFromBottom (46);
        bigPlay.setBounds (foot.removeFromLeft (46));
        foot.removeFromLeft (6);
        bigHeart.setBounds (foot.removeFromLeft (32).withSizeKeepingCentre (32, 32));
        foot.removeFromLeft (8);
        songInfo.setBounds (foot);
        songStyles.setBounds (head);
        r.removeFromTop (12);
        wave.setBounds (r.removeFromTop (juce::jlimit (90, 150, r.getHeight() / 4)));
        r.removeFromTop (10);
        rowOf (r.removeFromTop (28), { &beat, &goOn, &redo, &remix });
        r.removeFromTop (4);
        rowOf (r.removeFromTop (28), { &stems, &add, &around, &saveArt });
        r.removeFromTop (10);
        editArea = r;
        auto in = r.reduced (12, 10);
        wordsView.setBounds (r.reduced (2, 6));
        layoutWords();
        auto t = in.removeFromTop (22);
        editCancel.setBounds (t.removeFromRight (64));
        editTitle.setBounds (t);
        editNote.setBounds (in.removeFromTop (in.getWidth() < 520 ? 34 : 20));
        in.removeFromTop (4);
        auto b = in.removeFromBottom (32);
        editGo.setBounds (b.removeFromRight (120));
        b.removeFromRight (10);
        if (editor == "extend") howLong.setBounds (b.removeFromLeft (juce::jmin (280, b.getWidth())).reduced (0, 2));
        else
        {
            howClose.setBounds (b.removeFromLeft (juce::jmin (200, b.getWidth() - 134)).reduced (0, 2));
            b.removeFromLeft (10);
            keepWords.setBounds (b);
        }
        in.removeFromBottom (8);
        editStyle.setBounds (in.removeFromTop (28));
        in.removeFromTop (6);
        editWords.setBounds (in);
    }
};

SongsView::SongsView (Hooks h, juce::File folder) : impl (std::make_unique<Impl> (*this, std::move (h), std::move (folder)))
{
    impl->read (true);
    startTimerHz (20);
}

SongsView::~SongsView()
{
    if (impl->playingFile != juce::File() && impl->hooks.play) impl->hooks.play ({}, 0.0);
}

void SongsView::refresh() { impl->read(); }

void SongsView::landed (const juce::File& f)
{
    impl->fresh = f;
    impl->read (true);
    if (impl->page == Impl::creating && ! impl->wide) impl->show (Impl::browsing);
}

void SongsView::playForTest (int index, double fraction)
{
    if (index < (int) impl->songs.size()) impl->startPlaying (impl->songs[(std::size_t) index], fraction);
}

void SongsView::showForTest (int page, int index, const juce::String& editor)
{
    if (page == Impl::song && index < (int) impl->songs.size())
    {
        impl->open (impl->songs[(std::size_t) index]);
        impl->openEditor (editor);
        return;
    }
    impl->show (page);
}

void SongsView::timerCallback()
{
    if (! isShowing()) return;
    impl->tick();
    if (static_cast<int> (juce::Time::getMillisecondCounter() / 50) % 60 == 0) impl->read();
}

void SongsView::paint (juce::Graphics& g)
{
    // the room: deep, with the thermal light of the brand low in the corners and a fine grid over it
    const auto r = getLocalBounds().toFloat();
    g.setGradientFill ({ theme::colour::bg1.interpolatedWith (juce::Colour (0xff0a1046), 0.16f), 0, 0, theme::colour::bg0, 0, r.getBottom(), false });
    g.fillRect (r);
    const auto glow = [&] (float x, float y, float size, juce::Colour c) {
        const auto w = r.getWidth() * size;
        const juce::Point<float> at (r.getWidth() * x, r.getHeight() * y);
        g.setGradientFill ({ c, at.x, at.y, c.withAlpha (0.0f), at.x + w, at.y, true });
        g.fillRect (r);
    };
    glow (0.0f, 1.0f, 0.55f, theme::colour::accent.withAlpha (0.20f));
    glow (1.0f, 0.0f, 0.50f, theme::neonPartner().withAlpha (0.13f));
    glow (0.62f, 1.05f, 0.38f, heat (0.66f).withAlpha (0.09f));
    glow (0.05f, 0.0f, 0.40f, heat (0.25f).withAlpha (0.12f));
    g.setColour (juce::Colours::white.withAlpha (0.014f));
    for (auto x = 0.0f; x < r.getWidth(); x += 28.0f) g.fillRect (x, 0.0f, 1.0f, r.getHeight());
    for (auto y = 0.0f; y < r.getHeight(); y += 28.0f) g.fillRect (0.0f, y, r.getWidth(), 1.0f);
    if (! impl->createGlass.isEmpty()) panel (g, impl->createGlass.toFloat());
    impl->paintProgress (g);
}

void SongsView::paintOverChildren (juce::Graphics& g)
{
    if (! impl->dropping) return;
    const auto r = getLocalBounds().toFloat().reduced (6.0f);
    g.setColour (theme::colour::bg0.withAlpha (0.86f));
    g.fillRoundedRectangle (r, 14.0f);
    g.setColour (theme::colour::accent);
    g.drawRoundedRectangle (r.reduced (4.0f), 12.0f, 2.0f);
    g.setColour (theme::colour::textPrimary);
    g.setFont (theme::font (22.0f, true));
    g.drawText ("Drop it to upload", r.withTrimmedBottom (30.0f), juce::Justification::centred, false);
    g.setColour (theme::colour::textSecondary);
    g.setFont (theme::font (13.5f));
    g.drawText ("Sk@H finds its tempo and key", r.withTrimmedTop (40.0f), juce::Justification::centred, false);
}

bool SongsView::isInterestedInFileDrag (const juce::StringArray& files)
{
    for (const auto& f : files)
        if (SampleLibrary::isSampleFile (juce::File (f))) return true;
    return false;
}

void SongsView::fileDragEnter (const juce::StringArray&, int, int) { impl->dropping = true; repaint(); }
void SongsView::fileDragExit (const juce::StringArray&) { impl->dropping = false; repaint(); }

void SongsView::filesDropped (const juce::StringArray& files, int, int)
{
    impl->dropping = false;
    repaint();
    juce::StringArray sounds;
    for (const auto& f : files)
        if (SampleLibrary::isSampleFile (juce::File (f))) sounds.add (f);
    upload (sounds);
}

void SongsView::upload (const juce::StringArray& paths) { impl->upload (paths); }

void SongsView::resized()
{
    auto& i = *impl;
    auto r = getLocalBounds().reduced (8);
    i.wide = r.getWidth() >= 860;
    if (i.wide && i.page == Impl::creating) i.page = Impl::browsing; // (Create is always there on the left)
    for (int k = 0; k < i.tabs.size(); ++k)
    {
        i.tabs[k]->setVisible (! i.wide);
        i.tabs[k]->setToggleState (k == i.page, juce::dontSendNotification);
        i.tabs[k]->setEnabled (k != Impl::song || i.current.file != juce::File());
    }
    if (! i.wide)
    {
        auto t = r.removeFromTop (30);
        const auto w = t.getWidth() / 3;
        for (auto* b : i.tabs) b->setBounds (t.removeFromLeft (w).reduced (2, 0));
        r.removeFromTop (10);
    }
    const auto create = i.wide || i.page == Impl::creating;
    i.createView.setVisible (create);
    i.create.setVisible (create);
    i.bring.setVisible (create);
    i.createGlass = {};
    if (i.wide)
    {
        i.createGlass = r.removeFromLeft (juce::jlimit (350, 420, r.getWidth() * 2 / 5));
        i.layoutCreate (i.createGlass.reduced (12, 10));
        r.removeFromLeft (18);
    }
    else if (create) i.layoutCreate (r);
    else i.progressArea = r.removeFromBottom (34);
    if (i.player.isVisible())
    {
        i.player.setBounds (r.removeFromBottom (58));
        r.removeFromBottom (8);
    }
    i.libraryBox.setVisible (i.page == Impl::browsing);
    i.songBox.setVisible (i.page == Impl::song);
    i.libraryBox.setBounds (r);
    i.songBox.setBounds (r);
    i.layoutLibrary();
    i.layoutSong();
}
} // namespace lynx::skah
