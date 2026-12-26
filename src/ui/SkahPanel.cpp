#include "ui/SkahPanel.h"

#include "ui/SkahBrain.h"
#include "ui/SkahFlip.h"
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
    "Afrobeats in F major with guitar, like Burna Boy",
    "Flip a sample",
    "How do I record vocals?",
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

    juce::Label title, subtitle, status;
    juce::TextEditor transcript, input;
    juce::TextButton send { "Send" }, stopButton { "Stop" }, newChat { "New chat" }, gear { "Settings" }, flipButton { "Flip a sample" };
    juce::OwnedArray<Pill> starterButtons;

    // settings view
    juce::Component settingsView;
    juce::Label engineLabel, keyLabel, modelLabel, keyHelp;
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

        title.setText ("Sk@H", juce::dontSendNotification);
        title.setFont (theme::font (22.0f, true));
        title.setColour (juce::Label::textColourId, skahRed);
        subtitle.setText ("Your producer. Free and offline: beats, tweaks, sample flips, how-tos.", juce::dontSendNotification);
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
        stopButton.onClick = [this] { brain->stop(); local->stop(); setStatus ("Stopping after this step..."); };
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
                                    (juce::Component*) &cancelSettings, (juce::Component*) &getKey })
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
                        "Got a sample? Hit \"Flip a sample\": I'll split it into stems, turn them into MIDI and remake it with Scattah's instruments. "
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
        flipButton.setBounds (header.removeFromRight (116).reduced (0, 2));
        flipButton.setVisible (! showingSettings);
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
