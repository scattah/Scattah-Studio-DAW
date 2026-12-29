#include "ui/SkahSongs.h"

#include "core/MusicKnowledge.h"
#include "ui/Theme.h"

#include "ScattahArt.h"

namespace lynx::skah
{
namespace
{
// the style catalogue (Suno's tags): moods, voices, instruments and production; the genres come from Sk@H's knowledge
const char* moodTags[] = { "dark", "melodic", "wavey", "cinematic", "moody", "eerie", "uplifting", "sad", "romantic", "aggressive", "dreamy",
                           "chill", "hype", "nostalgic", "spacey", "epic" };
const char* voiceTags[] = { "male vocals", "female vocals", "rap", "sung", "auto-tuned", "falsetto", "harmonies", "choir", "whispered" };
const char* soundTags[] = { "808s", "piano", "guitar", "strings", "synth pads", "sarangi", "flute", "bells", "brass", "plucks", "sub bass",
                            "vinyl texture", "reverb drenched", "lo-fi", "orchestral" };

juce::String safe (const juce::var& v) { return v.isVoid() ? juce::String() : v.toString(); }

// a WAV file's length from its header (byte rate and data size)
double wavSeconds (const juce::File& f)
{
    juce::FileInputStream in (f);
    if (! in.openedOk()) return 0.0;
    char riff[12];
    if (in.read (riff, 12) != 12 || juce::String (riff, 4) != "RIFF") return 0.0;
    double byteRate = 0.0;
    while (! in.isExhausted())
    {
        char id[4];
        if (in.read (id, 4) != 4) break;
        const auto len = (juce::int64) (juce::uint32) in.readInt();
        const juce::String name (id, 4);
        if (name == "fmt ")
        {
            in.readShort(); in.readShort(); in.readInt();
            byteRate = (double) (juce::uint32) in.readInt();
            in.skipNextBytes (len - 12);
        }
        else if (name == "data")
            return byteRate > 0.0 ? (double) len / byteRate : 0.0;
        else
            in.skipNextBytes (len + (len & 1));
    }
    return 0.0;
}

// a song's cover: the Scattah disc, turned to its own angle and washed in its own colour (from its name)
void drawCover (juce::Graphics& g, juce::Rectangle<float> r, const juce::String& seed, bool playing, float spin)
{
    static const auto disc = juce::ImageCache::getFromMemory (scattahart::scattahdischd_png, scattahart::scattahdischd_pngSize);
    const auto h = (float) (seed.hashCode() & 0xffff) / 65535.0f;
    const auto tint = juce::Colour::fromHSV (h, 0.8f, 0.9f, 1.0f);
    g.setGradientFill (juce::ColourGradient (tint.darker (0.85f), r.getX(), r.getY(), juce::Colour (0xff050507), r.getRight(), r.getBottom(), false));
    g.fillRoundedRectangle (r, 8.0f);
    const auto c = r.getCentre();
    const auto side = r.getWidth() * 0.86f;
    if (disc.isValid())
    {
        juce::Graphics::ScopedSaveState s (g);
        g.addTransform (juce::AffineTransform::rotation (h * juce::MathConstants<float>::twoPi + spin, c.x, c.y));
        g.setOpacity (1.0f);
        g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
        g.drawImage (disc, juce::Rectangle<float> (side, side).withCentre (c), juce::RectanglePlacement::centred);
    }
    // its colour over the disc, soft
    g.setGradientFill (juce::ColourGradient (tint.withAlpha (0.38f), r.getX(), r.getY(), tint.withRotatedHue (0.15f).withAlpha (0.12f), r.getRight(), r.getBottom(), false));
    g.fillEllipse (juce::Rectangle<float> (side, side).withCentre (c));
    g.setColour (juce::Colour (0xff030305));
    g.fillEllipse (juce::Rectangle<float> (side * 0.3f, side * 0.3f).withCentre (c));
    g.setColour (tint.brighter (0.3f).withAlpha (playing ? 0.95f : 0.5f));
    g.drawEllipse (juce::Rectangle<float> (side * 0.3f, side * 0.3f).withCentre (c), playing ? 2.0f : 1.0f);
}

class Chip final : public juce::TextButton
{
public:
    explicit Chip (const juce::String& t) : juce::TextButton (t) { setClickingTogglesState (true); setColour (juce::TextButton::buttonColourId, theme::colour::bg4); }
};
} // namespace

juce::File SongsView::libraryFolder()
{
    return juce::File::getSpecialLocation (juce::File::userMusicDirectory).getChildFile ("Scattah Studio").getChildFile ("Sk@H");
}

// --- one song in the library ---------------------------------------------------------------------------------------
struct SongsView::Card final : public juce::Component
{
    juce::File file;
    juce::String title, styles, info;
    bool playing = false;
    float spin = 0.0f;
    juce::TextButton play { "Play" }, add { "Add to song" }, remix { "Remix" }, around { "Song around it" }, more { "..." };
    std::function<void (Card&)> onPlay, onAdd, onRemix, onAround, onMore;

    Card()
    {
        for (auto* b : { &play, &add, &remix, &around, &more }) addAndMakeVisible (b);
        play.onClick = [this] { if (onPlay) onPlay (*this); };
        add.onClick = [this] { if (onAdd) onAdd (*this); };
        remix.onClick = [this] { if (onRemix) onRemix (*this); };
        around.onClick = [this] { if (onAround) onAround (*this); };
        more.onClick = [this] { if (onMore) onMore (*this); };
        add.setTooltip ("Put this song on the Playlist on its own track");
        remix.setTooltip ("Remake it in a new style (type the style when asked)");
        around.setTooltip ("Build a whole new song around this one (drums, bass, keys, vocals)");
    }

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat().reduced (2.0f);
        g.setColour (theme::colour::bg3.withAlpha (playing ? 1.0f : 0.85f));
        g.fillRoundedRectangle (r, 10.0f);
        g.setGradientFill (juce::ColourGradient (theme::colour::accent.withAlpha (playing ? 0.8f : 0.3f), r.getX(), r.getY(), theme::neonPartner().withAlpha (playing ? 0.5f : 0.15f),
                                                 r.getRight(), r.getBottom(), false));
        g.drawRoundedRectangle (r.reduced (0.5f), 10.0f, 1.0f);
        auto inner = r.reduced (8.0f);
        drawCover (g, inner.removeFromLeft (inner.getHeight()), title, playing, spin);
        inner.removeFromLeft (12.0f);
        g.setColour (theme::colour::textPrimary);
        g.setFont (theme::font (15.0f, true));
        g.drawText (title, inner.removeFromTop (20.0f), juce::Justification::centredLeft, true);
        g.setColour (theme::colour::textSecondary);
        g.setFont (theme::font (12.5f));
        g.drawFittedText (styles, inner.removeFromTop (34.0f).toNearestInt(), juce::Justification::topLeft, 2);
        inner.removeFromTop (2.0f);
        g.setColour (theme::colour::textDisabled);
        g.setFont (theme::font (11.5f));
        g.drawText (info, inner.removeFromTop (16.0f), juce::Justification::centredLeft, true);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (10);
        r.removeFromLeft (r.getHeight() + 12);
        auto row = r.removeFromBottom (26);
        play.setBounds (row.removeFromLeft (60).reduced (1, 0));
        row.removeFromLeft (4);
        add.setBounds (row.removeFromLeft (100).reduced (1, 0));
        row.removeFromLeft (4);
        remix.setBounds (row.removeFromLeft (70).reduced (1, 0));
        row.removeFromLeft (4);
        around.setBounds (row.removeFromLeft (124).reduced (1, 0));
        row.removeFromLeft (4);
        more.setBounds (row.removeFromLeft (34).reduced (1, 0));
    }
};

// --- the view ------------------------------------------------------------------------------------------------------
struct SongsView::Impl
{
    SongsView& owner;
    Hooks hooks;
    juce::Label createTitle { {}, "Create" }, libraryTitle { {}, "Your songs" }, empty;
    juce::TextEditor about, styles, lyrics;
    juce::ToggleButton instrumental { "Instrumental" };
    juce::ComboBox length;
    juce::TextButton create { "Create" };
    juce::OwnedArray<Chip> chips;
    juce::Component chipBox, list;
    juce::Viewport chipView, listView;
    juce::OwnedArray<Card> cards;
    juce::File playingFile;
    juce::String stamp;

    explicit Impl (SongsView& o, Hooks h) : owner (o), hooks (std::move (h))
    {
        for (auto* l : { &createTitle, &libraryTitle })
        {
            l->setFont (theme::font (17.0f, true));
            l->setColour (juce::Label::textColourId, theme::colour::textPrimary);
            owner.addAndMakeVisible (l);
        }
        auto field = [this] (juce::TextEditor& t, const juce::String& hint, bool multi) {
            t.setMultiLine (multi, true);
            t.setReturnKeyStartsNewLine (multi);
            t.setFont (theme::font (14.0f));
            t.setTextToShowWhenEmpty (hint, theme::colour::textDisabled);
            t.setColour (juce::TextEditor::backgroundColourId, theme::colour::bg0);
            t.setColour (juce::TextEditor::outlineColourId, theme::colour::accent.withAlpha (0.35f));
            t.setColour (juce::TextEditor::focusedOutlineColourId, theme::neonPartner());
            owner.addAndMakeVisible (t);
        };
        field (about, "What's the song about? (\"late nights in Toronto, chasing someone who's gone\")", true);
        field (styles, "Styles: tap the catalogue below or type your own (\"dark trapwave, 145 bpm, Nav-style\")", false);
        field (lyrics, "Lyrics (optional): paste your own, or leave empty and Sk@H writes them. [Verse] [Chorus] tags work.", true);
        instrumental.setColour (juce::ToggleButton::textColourId, theme::colour::textPrimary);
        owner.addAndMakeVisible (instrumental);
        for (auto s : { "Auto length", "1 minute", "2 minutes", "3 minutes", "4 minutes" })
            length.addItem (s, length.getNumItems() + 1);
        length.setSelectedId (3, juce::dontSendNotification);
        owner.addAndMakeVisible (length);
        create.setColour (juce::TextButton::buttonColourId, theme::colour::accent);
        create.onClick = [this] { submit(); };
        owner.addAndMakeVisible (create);

        // the catalogue: genres from Sk@H's knowledge, then moods, voices, sounds
        juce::StringArray tags;
        for (const auto& g : knowledge::genres()) // (their short names: "xo sound (dark r&b / synth-wave)" is "xo sound")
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
        chipView.setViewedComponent (&chipBox, false);
        chipView.setScrollBarsShown (true, false);
        owner.addAndMakeVisible (chipView);
        listView.setViewedComponent (&list, false);
        listView.setScrollBarsShown (true, false);
        owner.addAndMakeVisible (listView);
        empty.setText ("Your songs show up here. Describe one above and press Create: Sk@H makes it on this Mac.", juce::dontSendNotification);
        empty.setFont (theme::font (13.5f));
        empty.setColour (juce::Label::textColourId, theme::colour::textSecondary);
        empty.setJustificationType (juce::Justification::centred);
        list.addAndMakeVisible (empty);
    }

    void toggleTag (const juce::String& tag, bool on)
    {
        juce::StringArray parts;
        parts.addTokens (styles.getText(), ",", "");
        parts.trim();
        parts.removeEmptyStrings();
        if (on) parts.addIfNotAlreadyThere (tag);
        else parts.removeString (tag, true);
        styles.setText (parts.joinIntoString (", "), false);
    }

    void submit()
    {
        if (hooks.busy && hooks.busy())
        {
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "Sk@H is cooking", "Sk@H's music engine is already making a song. It makes one at a time; this one can start when it's done.");
            return;
        }
        const auto topic = about.getText().trim(), style = styles.getText().trim();
        if (topic.isEmpty() && style.isEmpty())
        {
            about.grabKeyboardFocus();
            return;
        }
        juce::String caption = style;
        if (topic.isNotEmpty()) caption << (caption.isEmpty() ? "" : ", ") << "a song about " << topic;
        acegen::SongRequest r;
        r.caption = knowledge::engineCaption (caption.toStdString());
        r.instrumental = instrumental.getToggleState();
        r.lyrics = r.instrumental ? std::string() : lyrics.getText().trim().toStdString();
        static const double secs[] = { 0.0, 60.0, 120.0, 180.0, 240.0 };
        r.seconds = secs[juce::jlimit (0, 4, length.getSelectedItemIndex())];
        if (hooks.create) hooks.create (r);
    }

    void read()
    {
        const auto files = libraryFolder().findChildFiles (juce::File::findFiles, false, "*.wav");
        juce::String now;
        for (const auto& f : files) now << f.getFileName() << f.getLastModificationTime().toMilliseconds() << ";";
        if (now == stamp) return;
        stamp = now;
        auto sorted = files;
        std::sort (sorted.begin(), sorted.end(), [] (const juce::File& a, const juce::File& b) { return a.getLastModificationTime() > b.getLastModificationTime(); });
        cards.clear();
        for (const auto& f : sorted)
        {
            auto* c = cards.add (new Card());
            c->file = f;
            auto name = f.getFileNameWithoutExtension();
            // "<caption> (Sk@H) 2026-12-29 153012": the caption as the title, the date apart
            const auto at = name.lastIndexOf (" (Sk@H");
            c->title = (at > 0 ? name.substring (0, at) : name).trim();
            if (c->title.isEmpty()) c->title = "Untitled";
            const auto plan = juce::JSON::parse (f.withFileExtension (".json"));
            c->styles = safe (plan["caption"]);
            if (c->styles.isEmpty()) c->styles = name.contains ("remix") ? "Remix" : name.contains ("sample song") ? "Song around a sample" : "Sk@H song";
            juce::StringArray info;
            if (const auto secs = wavSeconds (f); secs > 0.0)
                info.add (juce::String ((int) secs / 60) + ":" + juce::String ((int) secs % 60).paddedLeft ('0', 2));
            if (safe (plan["bpm"]).isNotEmpty()) info.add (safe (plan["bpm"]) + " BPM");
            if (safe (plan["keyscale"]).isNotEmpty()) info.add (safe (plan["keyscale"]));
            const auto lyricText = safe (plan["lyrics"]);
            info.add (lyricText.isEmpty() || lyricText.containsIgnoreCase ("[instrumental]") ? "instrumental" : "vocals");
            info.add (f.getLastModificationTime().toString (true, true, false));
            c->info = info.joinIntoString (juce::String::fromUTF8 ("  \xc2\xb7  "));
            c->playing = f == playingFile;
            c->play.setButtonText (c->playing ? "Stop" : "Play");
            c->onPlay = [this] (Card& card) {
                const auto stop = card.file == playingFile;
                playingFile = stop ? juce::File() : card.file;
                if (hooks.preview) hooks.preview (playingFile);
                for (auto* k : cards) { k->playing = k->file == playingFile; k->play.setButtonText (k->playing ? "Stop" : "Play"); k->repaint(); }
            };
            c->onAdd = [this] (Card& card) { if (hooks.addToSong) hooks.addToSong (card.file); };
            c->onRemix = [this] (Card& card) { askRemix (card.file); };
            c->onAround = [this] (Card& card) { if (hooks.songAround) hooks.songAround (card.file); };
            c->onMore = [this] (Card& card) {
                juce::PopupMenu m;
                m.addItem ("Show in Finder", [f = card.file] { f.revealToUser(); });
                m.addItem ("Delete (to the Trash)", [this, f = card.file] {
                    if (f == playingFile && hooks.preview) { playingFile = juce::File(); hooks.preview ({}); }
                    f.moveToTrash();
                    f.withFileExtension (".json").moveToTrash();
                    read();
                });
                m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&card.more));
            };
            list.addAndMakeVisible (c);
        }
        empty.setVisible (cards.isEmpty());
        layoutList();
    }

    void askRemix (const juce::File& f)
    {
        auto* w = new juce::AlertWindow ("Remix with Sk@H", "Remake \"" + f.getFileNameWithoutExtension().upToFirstOccurrenceOf (" (Sk@H", false, false) + "\" in a new style:",
                                         juce::MessageBoxIconType::NoIcon);
        w->addTextEditor ("style", "lo-fi jazz, dusty drums, warm keys");
        w->addButton ("Remix", 1, juce::KeyPress (juce::KeyPress::returnKey));
        w->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
        w->enterModalState (true, juce::ModalCallbackFunction::create ([this, w, f] (int result) {
            const auto style = w->getTextEditorContents ("style").trim();
            if (result == 1 && style.isNotEmpty() && hooks.remix) hooks.remix (f, style);
        }), true);
    }

    void layoutList()
    {
        const auto w = juce::jmax (200, listView.getMaximumVisibleWidth());
        auto y = 0;
        for (auto* c : cards)
        {
            c->setBounds (0, y, w, 126);
            y += 132;
        }
        empty.setBounds (0, 0, w, 80);
        list.setSize (w, juce::jmax (y, 80));
    }

    void layoutChips()
    {
        const auto w = juce::jmax (200, chipView.getMaximumVisibleWidth());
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
};

SongsView::SongsView (Hooks h) : impl (std::make_unique<Impl> (*this, std::move (h)))
{
    impl->read();
    startTimer (3000);
}

SongsView::~SongsView()
{
    if (impl->playingFile != juce::File() && impl->hooks.preview) impl->hooks.preview ({});
}

void SongsView::refresh() { impl->read(); }

void SongsView::timerCallback()
{
    if (isShowing()) impl->read();
    // the playing cover turns
    for (auto* c : impl->cards)
        if (c->playing) { c->spin += 0.05f; c->repaint(); }
}

void SongsView::paint (juce::Graphics& g)
{
    // the create area on dark glass, with its neon edge
    auto r = impl->about.getBounds().getUnion (impl->create.getBounds()).getUnion (impl->chipView.getBounds()).expanded (10).toFloat();
    g.setColour (theme::colour::bg0.withAlpha (0.6f));
    g.fillRoundedRectangle (r, 12.0f);
    g.setGradientFill (juce::ColourGradient (theme::colour::accent.withAlpha (0.4f), r.getX(), r.getY(), theme::neonPartner().withAlpha (0.25f), r.getRight(), r.getBottom(), false));
    g.drawRoundedRectangle (r.reduced (0.5f), 12.0f, 1.0f);
}

void SongsView::resized()
{
    auto r = getLocalBounds().reduced (10);
    auto& i = *impl;
    auto top = r.removeFromTop (juce::jmin (330, r.getHeight() / 2 + 40));
    i.createTitle.setBounds (top.removeFromTop (24));
    i.about.setBounds (top.removeFromTop (46));
    top.removeFromTop (6);
    i.styles.setBounds (top.removeFromTop (28));
    top.removeFromTop (6);
    auto foot = top.removeFromBottom (32);
    i.create.setBounds (foot.removeFromRight (120));
    foot.removeFromRight (8);
    i.length.setBounds (foot.removeFromRight (130).reduced (0, 2));
    foot.removeFromRight (8);
    i.instrumental.setBounds (foot.removeFromLeft (130));
    top.removeFromBottom (6);
    i.lyrics.setBounds (top.removeFromBottom (54));
    top.removeFromBottom (6);
    i.chipView.setBounds (top);
    i.layoutChips();
    r.removeFromTop (16);
    i.libraryTitle.setBounds (r.removeFromTop (24));
    r.removeFromTop (4);
    i.listView.setBounds (r);
    i.layoutList();
}
} // namespace lynx::skah
