#include "ui/SkahPanel.h"

#include "ui/SkahBrain.h"
#include "ui/SkahFlip.h"
#include "ui/SkahGen.h"
#include "ui/IdeaLab.h"
#include "engine/SampleLibrary.h"
#include "ui/SkahLocal.h"
#include "ui/SkahTools.h"
#include "ui/Theme.h"
#include "ui/ToolWindow.h"

#include "ScattahArt.h"

namespace lynx
{
namespace
{
const juce::Colour skahRed { 0xffe0203f };
std::atomic<int> workingPanels { 0 };

// the prompts shown under an empty chat
const char* starters[] = {
    "Dark trap beat, 140 BPM, eerie piano and hard 808s, like Metro Boomin",
    "Make a song about late nights in Toronto, dark R&B, female vocals",
    "Build a beat around a sample",
    "Remix a sample as lo-fi jazz",
};

class Pill final : public juce::TextButton
{
public:
    explicit Pill (const juce::String& text) : juce::TextButton (text)
    {
        setColour (juce::TextButton::buttonColourId, theme::colour::bg4);
        setColour (juce::TextButton::textColourOffId, theme::colour::textPrimary);
    }
};
} // namespace

struct SkahPanel::Impl : private juce::TextEditor::Listener
{
    SkahPanel& owner;
    AudioEngine& engine;
    skah::Tools tools;
    skah::Settings settings = skah::Settings::load();
    std::unique_ptr<skah::Brain> brain;      // the Claude API (optional)
    std::unique_ptr<skah::LocalBrain> local; // Sk@H's own free, offline brain (the default)
    std::unique_ptr<skah::Flip> flip;
    std::unique_ptr<skah::MusicGen> gen;     // Sk@H Music Engine: songs and remixes (runs for minutes, beside the chat)
    std::unique_ptr<juce::FileChooser> sampleChooser;
    juce::String genStatus;

    juce::Label title, subtitle, status;
    juce::TextEditor transcript, input;
    juce::TextButton send { "Send" }, stopButton { "Stop" }, newChat { "New chat" }, gear { "Settings" }, flipButton { "Flip a sample" }, songButton { "Make a song" }, ideaButton { "Idea Lab" };
    juce::OwnedArray<Pill> starterButtons;

    // settings view
    juce::Component settingsView;
    juce::Label engineLabel, keyLabel, modelLabel, keyHelp, musicEngineInfo;
    juce::TextEditor keyField;
    juce::ComboBox engineBox, modelBox;
    juce::TextButton saveSettings { "Save" }, cancelSettings { "Cancel" };
    juce::HyperlinkButton getKey { "Get an API key at console.anthropic.com", juce::URL ("https://console.anthropic.com/settings/keys") };
    bool showingSettings = false;

    Impl (SkahPanel& o, AudioEngine& e) : owner (o), engine (e), tools (e)
    {
        brain = std::make_unique<skah::Brain> (
            [this] (const juce::String& name, const juce::var& in) { return tools.run (name, in); },
            [] (const juce::String& name, const juce::var& in) { return skah::Tools::describe (name, in); },
            skah::Tools::definitions(),
            skah::Brain::Callbacks {
                [this] (const juce::String& t) { append ("Sk@H", t, theme::colour::textPrimary); },
                [this] (const juce::String& a) { setStatus (a + "..."); activity (a); },
                [this] (const juce::String& err) { append ("Sk@H", err, theme::colour::warning); },
                [this] { setBusy (false); } });
        local = std::make_unique<skah::LocalBrain> (
            [this] (const juce::String& name, const juce::var& in) { return tools.run (name, in); },
            skah::LocalBrain::Callbacks {
                [this] (const juce::String& t) { append ("Sk@H", t, theme::colour::textPrimary); },
                [this] (const juce::String& a) { setStatus (a + "..."); activity (a); },
                [this] (const juce::String& err) { append ("Sk@H", err, theme::colour::warning); },
                [this] { setBusy (false); } });
        flip = std::make_unique<skah::Flip> (
            e, [this] (const juce::String& name, const juce::var& in) { return tools.run (name, in); },
            [this] (const juce::String& t) { append ("Sk@H", t, theme::colour::textPrimary); },
            [this] (const juce::String& a) { setStatus (a + "..."); activity (a); },
            [this] (bool ok, const skah::FlipResult& r) { local->flipDone (ok, r); setStatus ({}); });
        local->startFlip = [this] (bool chooseFile, bool useStems) { flip->start (chooseFile, useStems); };

        // Sk@H Music Engine (ui/SkahGen): songs and remixes run beside the chat, which stays free meanwhile
        gen = std::make_unique<skah::MusicGen> (e, skah::MusicGen::Callbacks {
            [this] (const juce::String& t) { append ("Sk@H", t, theme::colour::textPrimary); },
            [this] (const juce::String& a) { activity (a); },
            [this] (const juce::String& st) { genStatus = st; if (! busy()) setStatus (st); },
            [this] (bool ok) {
                genStatus = {};
                if (! busy()) setStatus ({});
                if (ok) local->setFocusClip (skah::lastAudioClip (engine));
                owner.repaint();
            } });
        tools.longTools = [this] (const juce::String& name, const juce::var& in) -> juce::var {
            auto error = [] (const juce::String& why) { auto* o = new juce::DynamicObject(); o->setProperty ("error", why); return juce::var (o); };
            auto started = [] (const juce::String& note) { auto* o = new juce::DynamicObject(); o->setProperty ("started", true); o->setProperty ("note", note); return juce::var (o); };
            const int clip = in.hasProperty ("clip") ? (int) in["clip"] : -1;
            if (name == "beat_around_sample")
            {
                local->beatAround (clip, in["style"].toString(), (bool) in["chords"]);
                return started ("Building the beat around the sample now");
            }
            if (gen->running()) return error ("The music engine is already making something; it runs one at a time (say cancel to stop it)");
            if (name == "generate_song")
            {
                acegen::SongRequest r;
                r.caption = in["prompt"].toString().toStdString();
                r.lyrics = in["lyrics"].toString().toStdString();
                r.instrumental = (bool) in["instrumental"];
                r.seconds = in.hasProperty ("seconds") ? (double) in["seconds"] : 60.0;
                r.key = in["key"].toString().toStdString();
                gen->song (r);
                return started ("The song is cooking on this computer (a few minutes); it lands on the Playlist and Sk@H tells the person when it's done");
            }
            if (name == "remix_sample")
            {
                acegen::RemixRequest r;
                r.caption = in["style"].toString().toStdString();
                r.close = ! (bool) in["loose"];
                r.strength = in.hasProperty ("amount") ? juce::jlimit (0.0, 1.0, (double) in["amount"]) : 0.5;
                gen->remixClip (clip, r);
                return started ("The remix is cooking on this computer (a few minutes); it lands under the original");
            }
            return error ("Unknown tool " + name);
        };
        local->longRunning = [this] { return gen->running(); };
        local->cancelLong = [this] { gen->cancel(); };
        local->chooseSample = [this] (std::function<void (int)> then) {
            sampleChooser = std::make_unique<juce::FileChooser> ("Pick a sample for Sk@H", juce::File::getSpecialLocation (juce::File::userMusicDirectory),
                                                                 "*.wav;*.mp3;*.aif;*.aiff;*.flac;*.ogg;*.m4a");
            juce::Component::SafePointer<SkahPanel> safe (&owner);
            sampleChooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this, safe, then] (const juce::FileChooser& fc) {
                if (safe == nullptr) return;
                const auto file = fc.getResult();
                then (file == juce::File() ? -1 : skah::placeSampleOnPlaylist (engine, file, true));
            });
        };

        title.setText ("Sk@H", juce::dontSendNotification);
        title.setFont (theme::font (22.0f, true));
        title.setColour (juce::Label::textColourId, skahRed);
        subtitle.setText ("Your producer. Free and offline: beats, songs with vocals, remixes, chops, how-tos.", juce::dontSendNotification);
        subtitle.setFont (theme::font (13.0f));
        subtitle.setColour (juce::Label::textColourId, theme::colour::textSecondary);
        status.setFont (theme::font (12.5f));
        status.setColour (juce::Label::textColourId, theme::colour::textSecondary);
        for (auto* c : { &title, &subtitle, &status }) owner.addAndMakeVisible (c);

        transcript.setMultiLine (true, true);
        transcript.setReadOnly (true);
        transcript.setScrollbarsShown (true);
        transcript.setCaretVisible (false);
        transcript.setFont (theme::font (15.0f));
        transcript.setColour (juce::TextEditor::backgroundColourId, theme::colour::bg0);
        transcript.setColour (juce::TextEditor::outlineColourId, theme::colour::border);
        transcript.setTitle ("Sk@H conversation");
        owner.addAndMakeVisible (transcript);

        input.setMultiLine (true, true);
        input.setReturnKeyStartsNewLine (false); // (Return sends; Shift+Return makes a new line)
        input.setFont (theme::font (15.0f));
        input.setTextToShowWhenEmpty ("Describe it: style, artists, mood, tempo, sounds... (Return sends)", theme::colour::textDisabled);
        input.setTitle ("Message to Sk@H");
        input.addListener (this);
        owner.addAndMakeVisible (input);

        send.setColour (juce::TextButton::buttonColourId, skahRed);
        send.onClick = [this] { submit(); };
        stopButton.onClick = [this] { brain->stop(); local->stop(); gen->cancel(); setStatus ("Stopping after this step..."); };
        songButton.onClick = [this] {
            input.setText ("Make a song about ");
            input.grabKeyboardFocus();
            input.moveCaretToEnd();
            append ("Sk@H", "Describe the song after \"about\": what it's about, the style, the voice (male / female, rap / sung) and a length if you like. "
                            "Add \"instrumental\" for no vocals, or paste your own lyrics after \"lyrics:\". Then press Return.",
                    theme::colour::textPrimary);
        };
        songButton.setColour (juce::TextButton::buttonColourId, theme::colour::bg4);
        songButton.setTooltip ("Sk@H Music Engine: a whole song with vocals (or instrumental) from a description, made on this computer");
        owner.addAndMakeVisible (songButton);
        ideaButton.onClick = [this] { IdeaLab::open (engine, 1); };
        ideaButton.setColour (juce::TextButton::buttonColourId, theme::colour::bg4);
        ideaButton.setTooltip ("Idea Lab: hum or beatbox into the mic, one-click ideas (Inspire me), mood chord pads");
        owner.addAndMakeVisible (ideaButton);
        flipButton.onClick = [this] {
            if (busy()) return;
            append ("You", "Flip a sample", theme::colour::textPrimary);
            setBusy (true);
            local->send ("flip a sample");
        };
        newChat.onClick = [this] {
            brain->newChat();
            local->newChat();
            transcript.clear();
            greet();
            setBusy (false);
        };
        gear.onClick = [this] { showSettings (true); };
        flipButton.setColour (juce::TextButton::buttonColourId, theme::colour::bg4);
        flipButton.setTooltip ("Pick an audio file: Sk@H splits it into stems, turns them into MIDI and remakes it with Scattah's instruments");
        for (auto* b : { &send, &stopButton, &newChat, &gear, &flipButton }) owner.addAndMakeVisible (b);

        for (const auto* s : starters)
        {
            auto* p = starterButtons.add (new Pill (s));
            p->onClick = [this, text = juce::String (s)] { input.setText (text); submit(); };
            owner.addAndMakeVisible (p);
        }

        // settings view
        engineLabel.setText ("Sk@H's brain", juce::dontSendNotification);
        engineBox.addItem ("Built in: free, offline, no key (recommended)", 1);
        engineBox.addItem ("Claude API: understands anything, needs a paid key", 2);
        engineBox.setTitle ("Sk@H's brain");
        keyLabel.setText ("Anthropic API key (only for the Claude option)", juce::dontSendNotification);
        modelLabel.setText ("Claude model", juce::dontSendNotification);
        keyHelp.setText ("Sk@H's built-in brain is free and runs on this Mac with no internet. Optionally, Sk@H can think with Claude "
                         "(by Anthropic) instead, which understands any request but costs API credit (roughly 15 to 40 cents a beat). "
                         "The key stays on this Mac.",
                         juce::dontSendNotification);
        keyHelp.setFont (theme::font (13.0f));
        musicEngineInfo.setFont (theme::font (13.0f));
        musicEngineInfo.setColour (juce::Label::textColourId, theme::colour::textSecondary);
        keyHelp.setColour (juce::Label::textColourId, theme::colour::textSecondary);
        keyField.setPasswordCharacter ((juce::juce_wchar) 0x2022);
        keyField.setFont (theme::font (15.0f));
        keyField.setTitle ("Anthropic API key");
        int id = 1;
        for (const auto& m : skah::modelChoices()) modelBox.addItem (m.label, id++);
        modelBox.setTitle ("Model");
        saveSettings.setColour (juce::TextButton::buttonColourId, skahRed);
        saveSettings.onClick = [this] {
            settings.engine = engineBox.getSelectedId() == 2 ? "claude" : "local";
            settings.apiKey = keyField.getText().trim();
            const auto index = modelBox.getSelectedItemIndex();
            if (index >= 0) settings.model = skah::modelChoices()[(std::size_t) index].id;
            settings.save();
            showSettings (false);
        };
        cancelSettings.onClick = [this] { showSettings (false); };
        for (juce::Component* c : { (juce::Component*) &engineLabel, (juce::Component*) &engineBox, (juce::Component*) &keyLabel, (juce::Component*) &modelLabel, (juce::Component*) &keyHelp,
                                    (juce::Component*) &keyField, (juce::Component*) &modelBox, (juce::Component*) &saveSettings,
                                    (juce::Component*) &cancelSettings, (juce::Component*) &getKey, (juce::Component*) &musicEngineInfo })
            settingsView.addAndMakeVisible (c);
        owner.addChildComponent (settingsView);

        greet();
        setBusy (false);
    }

    bool useClaude() const { return settings.engine == "claude" && settings.apiKey.isNotEmpty(); }
    bool busy() const { return brain->busy() || local->busy(); }

    void greet()
    {
        append ("Sk@H", "Yo, I'm Sk@H, your producer, built into Scattah Studio: free, offline, no account. Tell me what we're making, and the more "
                        "you tell me the better it comes out: the style, artists it should feel like, the mood, tempo, key and the sounds you want. "
                        "I'll build it right here in your session, then we keep tweaking it together. Say \"surprise me\" and I'll just go.\n\n"
                        "New: I make whole songs with vocals right on this Mac (\"Make a song\"), and you can drop a sample on this window: "
                        "I'll remix it with AI, build a beat around it, chop it into pads, warp it or flip it. Say \"session view\" to perform your sections live. "
                        "You can also ask me how to do anything in Scattah Studio. Everything I do can be undone (Cmd+Z).",
                theme::colour::textPrimary);
    }

    void append (const juce::String& who, const juce::String& text, juce::Colour colour)
    {
        transcript.moveCaretToEnd();
        if (! transcript.isEmpty()) transcript.insertTextAtCaret ("\n\n");
        transcript.setColour (juce::TextEditor::textColourId, who == "You" ? theme::colour::textSecondary : skahRed);
        transcript.setFont (theme::font (14.0f, true));
        transcript.insertTextAtCaret (who + "\n");
        transcript.setColour (juce::TextEditor::textColourId, colour);
        transcript.setFont (theme::font (15.0f));
        transcript.insertTextAtCaret (text.trim());
        transcript.moveCaretToEnd();
    }

    void activity (const juce::String& what)
    {
        transcript.moveCaretToEnd();
        transcript.setColour (juce::TextEditor::textColourId, theme::colour::textDisabled);
        transcript.setFont (theme::font (13.0f));
        transcript.insertTextAtCaret ("\n  > " + what);
        transcript.moveCaretToEnd();
    }

    void setStatus (const juce::String& s) { status.setText (s, juce::dontSendNotification); }

    bool countedBusy = false;
    void setBusy (bool busy)
    {
        if (busy != countedBusy)
        {
            workingPanels += busy ? 1 : -1;
            countedBusy = busy;
        }
        send.setEnabled (! busy);
        stopButton.setEnabled (busy);
        input.setReadOnly (false);
        setStatus (busy ? "Sk@H is working..." : (settings.engine == "claude" && settings.apiKey.isEmpty() ? "Claude is picked but has no key: using the built-in brain." : ""));
        flipButton.setEnabled (! busy);
        songButton.setEnabled (! busy);
        if (! busy && genStatus.isNotEmpty()) setStatus (genStatus);
        for (auto* p : starterButtons) p->setVisible (! busy && ! showingSettings && transcriptIsJustTheGreeting());
        owner.resized();
    }

    bool transcriptIsJustTheGreeting() const { return transcript.getText().startsWith ("Sk@H") && ! transcript.getText().contains ("\nYou\n"); }

    void submit()
    {
        const auto text = input.getText().trim();
        if (text.isEmpty() || busy()) return;
        input.clear();
        append ("You", text, theme::colour::textPrimary);
        setBusy (true);
        if (useClaude())
            brain->send (text, {}, settings);
        else
            local->send (text);
    }

    void textEditorReturnKeyPressed (juce::TextEditor&) override { submit(); }

    void showSettings (bool show)
    {
        showingSettings = show;
        if (show)
        {
            musicEngineInfo.setText ("Music engine (songs and remixes): " + skah::MusicGen::about() + " Songs are saved in Music/Scattah Studio/Sk@H.", juce::dontSendNotification);
            engineBox.setSelectedId (settings.engine == "claude" ? 2 : 1, juce::dontSendNotification);
            keyField.setText (settings.apiKey, false);
            int index = 0;
            for (std::size_t i = 0; i < skah::modelChoices().size(); ++i)
                if (settings.model == skah::modelChoices()[i].id) index = (int) i;
            modelBox.setSelectedItemIndex (index, juce::dontSendNotification);
        }
        settingsView.setVisible (show);
        for (juce::Component* c : { (juce::Component*) &transcript, (juce::Component*) &input, (juce::Component*) &send,
                                    (juce::Component*) &stopButton, (juce::Component*) &newChat })
            c->setVisible (! show);
        setBusy (busy());
    }

    void layout (juce::Rectangle<int> r)
    {
        r = r.reduced (16);
        auto header = r.removeFromTop (30);
        gear.setBounds (header.removeFromRight (84).reduced (0, 2));
        header.removeFromRight (6);
        newChat.setBounds (header.removeFromRight (90).reduced (0, 2));
        header.removeFromRight (6);
        flipButton.setBounds (header.removeFromRight (106).reduced (0, 2));
        flipButton.setVisible (! showingSettings);
        header.removeFromRight (6);
        songButton.setBounds (header.removeFromRight (100).reduced (0, 2));
        songButton.setVisible (! showingSettings);
        header.removeFromRight (6);
        ideaButton.setBounds (header.removeFromRight (82).reduced (0, 2));
        ideaButton.setVisible (! showingSettings);
        title.setBounds (header);
        subtitle.setBounds (r.removeFromTop (22));
        r.removeFromTop (8);
        if (showingSettings)
        {
            settingsView.setBounds (r);
            auto s = settingsView.getLocalBounds();
            engineLabel.setBounds (s.removeFromTop (22));
            engineBox.setBounds (s.removeFromTop (32).withWidth (juce::jmin (440, s.getWidth())));
            s.removeFromTop (10);
            keyHelp.setBounds (s.removeFromTop (72));
            s.removeFromTop (8);
            keyLabel.setBounds (s.removeFromTop (22));
            keyField.setBounds (s.removeFromTop (34));
            s.removeFromTop (6);
            getKey.setBounds (s.removeFromTop (24).withWidth (320));
            s.removeFromTop (10);
            modelLabel.setBounds (s.removeFromTop (22));
            modelBox.setBounds (s.removeFromTop (32).withWidth (320));
            s.removeFromTop (16);
            auto buttons = s.removeFromTop (36);
            s.removeFromTop (14);
            musicEngineInfo.setBounds (s.removeFromTop (60));
            saveSettings.setBounds (buttons.removeFromLeft (110));
            buttons.removeFromLeft (8);
            cancelSettings.setBounds (buttons.removeFromLeft (110));
            return;
        }
        auto bottom = r.removeFromBottom (78);
        status.setBounds (bottom.removeFromTop (20));
        auto row = bottom.reduced (0, 4);
        auto buttons = row.removeFromRight (90);
        send.setBounds (buttons.removeFromTop (row.getHeight() / 2).reduced (0, 1));
        stopButton.setBounds (buttons.reduced (0, 1));
        row.removeFromRight (8);
        input.setBounds (row);
        r.removeFromBottom (8);
        if (starterButtons.getFirst() != nullptr && starterButtons.getFirst()->isVisible())
        {
            auto pills = r.removeFromBottom (2 * 36 + 6);
            auto line1 = pills.removeFromTop (36), line2 = pills.removeFromBottom (36);
            for (int i = 0; i < starterButtons.size(); ++i)
            {
                auto& line = i < 2 ? line1 : line2;
                starterButtons[i]->setBounds (line.removeFromLeft (line.getWidth() / (i % 2 == 0 ? 2 : 1)).reduced (3, 2));
            }
            r.removeFromBottom (8);
        }
        transcript.setBounds (r);
    }
};

SkahPanel::SkahPanel (AudioEngine& engine) : impl (std::make_unique<Impl> (*this, engine))
{
    setSize (600, 760);
}

SkahPanel::~SkahPanel()
{
    if (impl != nullptr && impl->countedBusy) --workingPanels;
}

bool SkahPanel::working() { return workingPanels.load() > 0; }

// ---- the logo button -------------------------------------------------------------------------------------------------

SkahLogoButton::SkahLogoButton (AudioEngine& e) : engine (e)
{
    disc = juce::ImageCache::getFromMemory (scattahart::scattahdisc_png, scattahart::scattahdisc_pngSize);
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
    setTitle ("Sk@H, your producer");
    setDescription ("Opens Sk@H, the built-in AI producer");
    setHelpText ("Sk@H: click to talk to your built-in producer");
    setTooltip ("Sk@H: your built-in producer. Click to chat.");
    startTimerHz (30);
}

void SkahLogoButton::paint (juce::Graphics& g)
{
    const auto side = (float) juce::jmin (getWidth(), getHeight()) - 4.0f;
    const auto area = juce::Rectangle<float> (side, side).withCentre (getLocalBounds().toFloat().getCentre());
    const auto hover = isMouseOver (true);
    if (hover || SkahPanel::working())
    {
        g.setColour (skahRed.withAlpha (hover ? 0.55f : 0.35f));
        g.fillEllipse (area.expanded (2.0f));
    }
    if (disc.isValid())
    {
        g.saveState();
        g.addTransform (juce::AffineTransform::rotation (angle, area.getCentreX(), area.getCentreY()));
        g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
        g.drawImage (disc, area, juce::RectanglePlacement::centred);
        g.restoreState();
    }
    else
    {
        g.setColour (skahRed);
        g.fillEllipse (area);
    }
    if (! hover)
        return;
    g.setColour (juce::Colours::white.withAlpha (0.9f));
    g.drawEllipse (area.expanded (1.0f), 1.5f);
}

void SkahLogoButton::mouseUp (const juce::MouseEvent& e)
{
    if (e.mouseWasClicked() && getLocalBounds().contains (e.getPosition()))
        SkahPanel::open (engine);
}

void SkahLogoButton::timerCallback()
{
    // (spins only while Sk@H works: idle, nothing repaints)
    if (SkahPanel::working())
    {
        angle = std::fmod (angle + 0.06f, juce::MathConstants<float>::twoPi);
        repaint();
    }
    else if (angle != 0.0f)
    {
        angle = 0.0f;
        repaint();
    }
}

void SkahPanel::paint (juce::Graphics& g)
{
    g.fillAll (theme::colour::bg2);
    g.setColour (skahRed);
    g.fillRect (getLocalBounds().removeFromTop (3));
}

void SkahPanel::resized()
{
    if (impl != nullptr) impl->layout (getLocalBounds());
}

bool SkahPanel::isInterestedInFileDrag (const juce::StringArray& files)
{
    for (const auto& f : files)
        if (SampleLibrary::isSampleFile (juce::File (f))) return true;
    return false;
}

void SkahPanel::filesDropped (const juce::StringArray& files, int, int)
{
    if (impl == nullptr) return;
    for (const auto& f : files)
    {
        const juce::File file (f);
        if (! SampleLibrary::isSampleFile (file)) continue;
        impl->append ("You", "(dropped " + file.getFileName() + ")", theme::colour::textSecondary);
        const auto clip = skah::placeSampleOnPlaylist (impl->engine, file, true);
        if (clip < 0)
            impl->append ("Sk@H", "I can't read \"" + file.getFileName() + "\" as audio. Try a WAV, MP3, AIFF or FLAC.", theme::colour::warning);
        else
            impl->local->sampleAdded (clip);
        return; // (one sample at a time)
    }
}

void SkahPanel::sendForTest (const juce::String& text)
{
    impl->input.setText (text);
    impl->submit();
}

void SkahPanel::open (AudioEngine& engine)
{
    if (auto* existing = findToolWindow ("skah"))
    {
        existing->toFront (true);
        return;
    }
    openToolWindow (std::make_unique<SkahPanel> (engine), "Sk@H, your producer", "skah", true);
}
} // namespace lynx
