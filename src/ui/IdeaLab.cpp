#include "ui/IdeaLab.h"

#include "core/AudioCapture.h"
#include "core/AudioToMidi.h"
#include "core/IdeaLab.h"
#include "core/ProjectKey.h"
#include "engine/AudioEngine.h"
#include "ui/AudioToMidi.h"
#include "ui/SkahTools.h"
#include "ui/Theme.h"
#include "ui/ToolWindow.h"

#include <map>

namespace lynx
{
namespace
{
const juce::Colour skahRed { 0xffe0203f };

juce::var obj (std::initializer_list<std::pair<const char*, juce::var>> fields)
{
    auto* o = new juce::DynamicObject();
    for (const auto& [k, v] : fields) o->setProperty (k, v);
    return juce::var (o);
}

const char* const soundIds[] { "piano", "keys", "pluck", "bell", "pad", "strings", "lead", "guitar" };
const char* const soundNames[] { "Piano", "Keys", "Pluck", "Bell", "Pad", "Strings", "Lead", "Guitar" };

void styleButton (juce::Button& b, bool primary = false)
{
    b.setColour (juce::TextButton::buttonColourId, primary ? skahRed : theme::colour::bg4);
    b.setColour (juce::TextButton::buttonOnColourId, skahRed);
    b.setColour (juce::TextButton::textColourOffId, theme::colour::textPrimary);
    b.setColour (juce::TextButton::textColourOnId, juce::Colours::white);
}

// one chord pad
class Pad final : public juce::Component
{
public:
    std::function<void()> onDown, onUp;
    juce::String name, roman, hint;
    bool lit = false;

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat().reduced (4.0f);
        juce::ColourGradient grad (lit ? skahRed.brighter (0.25f) : theme::colour::bg5, r.getTopLeft(), lit ? skahRed.darker (0.3f) : theme::colour::bg3,
                                   r.getBottomLeft(), false);
        g.setGradientFill (grad);
        g.fillRoundedRectangle (r, 10.0f);
        g.setColour (lit ? juce::Colours::white.withAlpha (0.9f) : theme::colour::borderStrong);
        g.drawRoundedRectangle (r, 10.0f, lit ? 2.0f : 1.0f);
        g.setColour (juce::Colours::white);
        g.setFont (theme::font (22.0f, true));
        g.drawText (name, r.withTrimmedBottom (r.getHeight() * 0.3f), juce::Justification::centred);
        g.setColour (lit ? juce::Colours::white : theme::colour::textSecondary);
        g.setFont (theme::font (13.0f));
        g.drawText (roman, r.withTrimmedTop (r.getHeight() * 0.55f), juce::Justification::centred);
        g.setFont (theme::font (11.0f, true));
        g.drawText (hint, r.reduced (8.0f, 6.0f), juce::Justification::topRight);
    }
    void mouseDown (const juce::MouseEvent&) override { if (onDown) onDown(); }
    void mouseUp (const juce::MouseEvent&) override { if (onUp) onUp(); }
};

// the input level and the note it hears
class InputMeter final : public juce::Component
{
public:
    float db = -90.0f;
    juce::String note;
    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        g.setColour (theme::colour::bg0);
        g.fillRoundedRectangle (r, 6.0f);
        const auto f = juce::jlimit (0.0f, 1.0f, (db + 60.0f) / 60.0f);
        g.setColour (f > 0.9f ? juce::Colours::orange : skahRed);
        g.fillRoundedRectangle (r.withWidth (r.getWidth() * f), 6.0f);
        g.setColour (theme::colour::textPrimary);
        g.setFont (theme::font (14.0f, true));
        g.drawText (note, r.reduced (10.0f, 0.0f), juce::Justification::centredRight);
    }
};

juce::String noteText (int key)
{
    static const char* const n[12] { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    return juce::String (n[((key % 12) + 12) % 12]) + juce::String (key / 12 - 1);
}
} // namespace

struct IdeaLab::Impl : private juce::Timer
{
    IdeaLab& owner;
    AudioEngine& engine;
    skah::Tools tools;
    int tab = 1;

    // shared
    juce::TextButton tabHum { "Hum" }, tabInspire { "Inspire" }, tabPads { "Chord pads" };
    juce::Label targetLabel { {}, "Plays on" }, keyLabel { {}, "Key" }, status;
    juce::ComboBox target, keyBox;

    // hum
    juce::TextButton melodyMode { "Melody" }, beatboxMode { "Beatbox" }, liveButton { "Live" }, rec4 { "Record 4 bars" }, rec8 { "Record 8 bars" }, stopRec { "Stop" };
    juce::ToggleButton snap { "Snap to key" };
    juce::ComboBox octave;
    InputMeter meter;
    juce::Label humHelp;
    bool live = false, recording = false, openedInput = false, inputOn = false;
    double rate = 44100.0;
    std::vector<float> take;
    std::int64_t skip = 0, wantFrames = 0;
    bool metronomeBefore = false;
    idealab::PitchTracker tracker;
    idealab::NoteFollower follower;
    idealab::BeatboxDetector beatbox;
    int liveChannel = -1;
    std::array<int, 3> kit { -1, -1, -1 };

    // inspire
    juce::OwnedArray<juce::TextButton> moodButtons;
    juce::ComboBox sound, bars;
    juce::ToggleButton withChords { "Chords" }, withMelody { "Melody" }, withBass { "Bass" };
    juce::TextButton inspireButton { "Inspire me" }, anotherButton { "Another take" }, keepButton { "Keep it" };
    juce::Label ideaText;
    juce::String mood = "dark";
    int ideaPattern = -1;
    juce::var ideaChannels;
    juce::String ideaSound;

    // pads
    juce::ComboBox padMood, padOctave;
    juce::ToggleButton spread { "Open voicing" }, strum { "Strum" }, hold { "Hold" };
    juce::OwnedArray<Pad> pads;
    juce::TextButton writeButton { "Write to Piano Roll" }, clearButton { "Clear" };
    juce::Label tapped;
    std::vector<idealab::PadChord> chords;
    std::map<int, std::vector<int>> sounding; // pad -> keys
    std::vector<int> taps;
    int heldPad = -1;
    std::array<bool, 8> keyDown {};

    Impl (IdeaLab& o, AudioEngine& e, int startTab) : owner (o), engine (e), tools (e), tab (startTab)
    {
        for (auto* b : { &tabHum, &tabInspire, &tabPads })
        {
            styleButton (*b);
            b->setClickingTogglesState (true);
            b->setRadioGroupId (701);
            owner.addAndMakeVisible (b);
        }
        tabHum.onClick = [this] { showTab (0); };
        tabInspire.onClick = [this] { showTab (1); };
        tabPads.onClick = [this] { showTab (2); };
        for (auto* l : { &targetLabel, &keyLabel })
        {
            l->setColour (juce::Label::textColourId, theme::colour::textSecondary);
            l->setFont (theme::font (13.0f));
            owner.addAndMakeVisible (l);
        }
        status.setColour (juce::Label::textColourId, theme::colour::textSecondary);
        status.setFont (theme::font (13.0f));
        owner.addAndMakeVisible (status);
        target.setTitle ("Plays on");
        target.onChange = [this] { targetChosen(); };
        owner.addAndMakeVisible (target);
        keyBox.setTitle ("Key");
        keyBox.addItem ("Project key / auto", 1);
        static const char* const names[12] { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };
        for (int r = 0; r < 12; ++r)
        {
            keyBox.addItem (juce::String (names[r]) + " minor", 100 + r * 2 + 1);
            keyBox.addItem (juce::String (names[r]) + " major", 100 + r * 2);
        }
        keyBox.setSelectedId (1, juce::dontSendNotification);
        keyBox.onChange = [this] { refreshPads(); };
        owner.addAndMakeVisible (keyBox);

        // hum
        for (auto* b : { &melodyMode, &beatboxMode })
        {
            styleButton (*b);
            b->setClickingTogglesState (true);
            b->setRadioGroupId (702);
        }
        melodyMode.setToggleState (true, juce::dontSendNotification);
        melodyMode.onClick = beatboxMode.onClick = [this] { follower.release(); refreshHum(); };
        styleButton (liveButton);
        liveButton.setClickingTogglesState (true);
        liveButton.setTooltip ("Hear the instrument (or the kit) while you sing or beatbox");
        liveButton.onClick = [this] { setLive (liveButton.getToggleState()); };
        styleButton (rec4, true);
        styleButton (rec8, true);
        styleButton (stopRec);
        rec4.onClick = [this] { startRecording (4); };
        rec8.onClick = [this] { startRecording (8); };
        stopRec.onClick = [this] { finishRecording (true); };
        snap.setToggleState (true, juce::dontSendNotification);
        snap.setTooltip ("Live notes snap to the key's scale");
        octave.addItem ("2 octaves down", 1);
        octave.addItem ("1 octave down", 2);
        octave.addItem ("As sung", 3);
        octave.addItem ("1 octave up", 4);
        octave.setSelectedId (3, juce::dontSendNotification);
        octave.setTitle ("Octave");
        humHelp.setFont (theme::font (13.0f));
        humHelp.setColour (juce::Label::textColourId, theme::colour::textSecondary);
        humHelp.setJustificationType (juce::Justification::topLeft);
        for (juce::Component* c : { (juce::Component*) &melodyMode, (juce::Component*) &beatboxMode, (juce::Component*) &liveButton, (juce::Component*) &rec4,
                                    (juce::Component*) &rec8, (juce::Component*) &stopRec, (juce::Component*) &snap, (juce::Component*) &octave,
                                    (juce::Component*) &meter, (juce::Component*) &humHelp })
            owner.addChildComponent (c);

        // inspire
        for (const auto& m : idealab::moods())
        {
            auto* b = moodButtons.add (new juce::TextButton (m.name));
            styleButton (*b);
            b->setClickingTogglesState (true);
            b->setRadioGroupId (703);
            b->onClick = [this, id = juce::String (m.id)] { mood = id; };
            owner.addChildComponent (b);
        }
        moodButtons[0]->setToggleState (true, juce::dontSendNotification);
        for (int i = 0; i < 8; ++i) sound.addItem (soundNames[i], i + 1);
        sound.setSelectedId (1, juce::dontSendNotification);
        sound.setTitle ("Sound");
        bars.addItem ("4 bars", 4);
        bars.addItem ("8 bars", 8);
        bars.setSelectedId (4, juce::dontSendNotification);
        for (auto* t : { &withChords, &withMelody, &withBass }) t->setToggleState (true, juce::dontSendNotification);
        styleButton (inspireButton, true);
        styleButton (anotherButton);
        styleButton (keepButton);
        inspireButton.onClick = [this] { inspire (false); };
        anotherButton.onClick = [this] { inspire (true); };
        keepButton.onClick = [this] { keepIdea(); };
        ideaText.setFont (theme::font (16.0f, true));
        ideaText.setColour (juce::Label::textColourId, theme::colour::textPrimary);
        ideaText.setJustificationType (juce::Justification::centred);
        for (juce::Component* c : { (juce::Component*) &sound, (juce::Component*) &bars, (juce::Component*) &withChords, (juce::Component*) &withMelody,
                                    (juce::Component*) &withBass, (juce::Component*) &inspireButton, (juce::Component*) &anotherButton,
                                    (juce::Component*) &keepButton, (juce::Component*) &ideaText })
            owner.addChildComponent (c);

        // pads
        int id = 1;
        for (const auto& m : idealab::moods()) padMood.addItem (m.name, id++);
        padMood.setSelectedId (1, juce::dontSendNotification);
        padMood.setTitle ("Mood");
        padMood.onChange = [this] { refreshPads(); };
        padOctave.addItem ("Low", 3);
        padOctave.addItem ("Middle", 4);
        padOctave.addItem ("High", 5);
        padOctave.setSelectedId (4, juce::dontSendNotification);
        padOctave.onChange = [this] { refreshPads(); };
        spread.onClick = [this] { refreshPads(); };
        hold.onClick = [this] { if (! hold.getToggleState()) releaseAllPads(); };
        for (int i = 0; i < 8; ++i)
        {
            auto* p = pads.add (new Pad());
            p->hint = juce::String (i + 1);
            p->onDown = [this, i] { padDown (i); };
            p->onUp = [this, i] { padUp (i); };
            owner.addChildComponent (p);
        }
        styleButton (writeButton, true);
        styleButton (clearButton);
        writeButton.onClick = [this] { writeTaps(); };
        clearButton.onClick = [this] { taps.clear(); refreshTapped(); };
        tapped.setFont (theme::font (13.0f));
        tapped.setColour (juce::Label::textColourId, theme::colour::textSecondary);
        for (juce::Component* c : { (juce::Component*) &padMood, (juce::Component*) &padOctave, (juce::Component*) &spread, (juce::Component*) &strum,
                                    (juce::Component*) &hold, (juce::Component*) &writeButton, (juce::Component*) &clearButton, (juce::Component*) &tapped })
            owner.addChildComponent (c);

        refreshTargets();
        refreshPads();
        refreshTapped();
        (tab == 0 ? tabHum : tab == 2 ? tabPads : tabInspire).setToggleState (true, juce::dontSendNotification);
        showTab (tab);
    }

    ~Impl() override
    {
        stopTimer();
        releaseAllPads();
        if (recording) finishRecording (false);
        stopInput();
    }

    void say (const juce::String& s) { status.setText (s, juce::dontSendNotification); }

    // ---- the key -----------------------------------------------------------------------------------------------------
    // root (0 = C) and minor; the project key when "auto", else the mood's usual
    std::pair<int, bool> currentKey (bool moodMinor)
    {
        const auto id = keyBox.getSelectedId();
        if (id >= 100) return { (id - 100) / 2, ((id - 100) % 2) == 1 };
        if (const auto k = projectkey::get (engine.getSong())) return { k->root, projectkey::isMinor (*k) };
        return { moodMinor ? 9 : 0, moodMinor };
    }

    // ---- the channel the notes play on -------------------------------------------------------------------------------
    void refreshTargets()
    {
        const auto keep = target.getSelectedId();
        target.clear (juce::dontSendNotification);
        const auto& s = engine.getSong();
        for (int i = 0; i < (int) s.channels.size(); ++i)
            if (s.channels[(std::size_t) i].instrument != InstrumentKind::audioClip)
                target.addItem (juce::String (i + 1) + ". " + juce::String (s.channels[(std::size_t) i].name), i + 1);
        target.addSeparator();
        for (int i = 0; i < 8; ++i) target.addItem ("New " + juce::String (soundNames[i]) + " channel", 1001 + i);
        target.addItem ("New 808 channel", 1009);
        const auto selected = engine.getSelectedChannel();
        if (keep > 0 && target.indexOfItemId (keep) >= 0) target.setSelectedId (keep, juce::dontSendNotification);
        else if (selected >= 0 && target.indexOfItemId (selected + 1) >= 0) target.setSelectedId (selected + 1, juce::dontSendNotification);
        else target.setSelectedId (1001, juce::dontSendNotification);
    }

    void targetChosen()
    {
        const auto id = target.getSelectedId();
        if (id <= 1000) return;
        // a new channel with that sound, made now and chosen
        const auto soundId = id == 1009 ? juce::String ("808") : juce::String (soundIds[id - 1001]);
        const auto list = tools.run ("find_instruments", obj ({ { "query", "" } }))["instruments"];
        auto idOf = [&] (const juce::String& n) -> juce::String {
            if (const auto* a = list.getArray())
                for (const auto& e : *a)
                    if (e["name"].toString().equalsIgnoreCase (n)) return e["instrument_id"].toString();
            return {};
        };
        juce::String inst, preset;
        if ((soundId == "piano" || soundId == "keys") && idOf ("FL Keys").isNotEmpty()) inst = idOf ("FL Keys");
        else
        {
            inst = idOf ("Synth");
            preset = soundId == "bell" ? "Bell" : soundId == "lead" ? "Lead" : soundId == "pad" || soundId == "strings" ? "Pad" : soundId == "808" ? "808 Bass" : "Pluck";
        }
        if (inst.isEmpty()) { say ("No instrument to add here."); return; }
        auto args = obj ({ { "instrument_id", inst }, { "name", id == 1009 ? juce::String ("808") : juce::String (soundNames[id - 1001]) } });
        if (preset.isNotEmpty()) args.getDynamicObject()->setProperty ("preset", preset);
        const auto r = tools.run ("add_instrument", args);
        if (r.hasProperty ("error")) { say (r["error"].toString()); return; }
        const auto channel = (int) r["channel"];
        refreshTargets();
        target.setSelectedId (channel + 1, juce::dontSendNotification);
        say ("Added channel " + juce::String (channel + 1) + ".");
    }

    // the chosen channel, made when "New ..." is still picked
    int targetChannel()
    {
        if (target.getSelectedId() > 1000) targetChosen();
        const auto id = target.getSelectedId();
        return id >= 1 && id <= 1000 ? id - 1 : -1;
    }

    // ---- tabs and layout ---------------------------------------------------------------------------------------------
    void showTab (int t)
    {
        tab = t;
        if (t != 0 && live) { liveButton.setToggleState (false, juce::dontSendNotification); setLive (false); }
        if (t != 2) releaseAllPads();
        for (juce::Component* c : { (juce::Component*) &melodyMode, (juce::Component*) &beatboxMode, (juce::Component*) &liveButton, (juce::Component*) &rec4,
                                    (juce::Component*) &rec8, (juce::Component*) &stopRec, (juce::Component*) &snap, (juce::Component*) &octave,
                                    (juce::Component*) &meter, (juce::Component*) &humHelp })
            c->setVisible (t == 0);
        for (auto* b : moodButtons) b->setVisible (t == 1);
        for (juce::Component* c : { (juce::Component*) &sound, (juce::Component*) &bars, (juce::Component*) &withChords, (juce::Component*) &withMelody,
                                    (juce::Component*) &withBass, (juce::Component*) &inspireButton, (juce::Component*) &anotherButton,
                                    (juce::Component*) &keepButton, (juce::Component*) &ideaText })
            c->setVisible (t == 1);
        for (auto* p : pads) p->setVisible (t == 2);
        for (juce::Component* c : { (juce::Component*) &padMood, (juce::Component*) &padOctave, (juce::Component*) &spread, (juce::Component*) &strum,
                                    (juce::Component*) &hold, (juce::Component*) &writeButton, (juce::Component*) &clearButton, (juce::Component*) &tapped })
            c->setVisible (t == 2);
        target.setVisible (! (t == 0 && beatboxMode.getToggleState()));
        targetLabel.setVisible (target.isVisible());
        refreshHum();
        say (t == 0 ? "Sing or beatbox into your mic. Headphones stop the beat leaking into the take."
             : t == 1 ? "Pick a mood and a sound, then Inspire me."
                      : "Click a pad or press 1-8. Turn on recording (and play) to record what you tap.");
        if (t == 2) owner.grabKeyboardFocus();
        owner.resized();
    }

    void layout (juce::Rectangle<int> r)
    {
        r = r.reduced (14);
        auto tabs = r.removeFromTop (34);
        const auto w = tabs.getWidth() / 3;
        tabHum.setBounds (tabs.removeFromLeft (w).reduced (2, 0));
        tabInspire.setBounds (tabs.removeFromLeft (w).reduced (2, 0));
        tabPads.setBounds (tabs.reduced (2, 0));
        r.removeFromTop (10);
        auto row = r.removeFromTop (30);
        targetLabel.setBounds (row.removeFromLeft (64));
        target.setBounds (row.removeFromLeft (juce::jmin (260, row.getWidth() / 2)).reduced (0, 1));
        row.removeFromLeft (12);
        keyLabel.setBounds (row.removeFromLeft (34));
        keyBox.setBounds (row.removeFromLeft (180).reduced (0, 1));
        status.setBounds (r.removeFromBottom (24));
        r.removeFromTop (12);
        if (tab == 0)
        {
            auto modes = r.removeFromTop (34);
            melodyMode.setBounds (modes.removeFromLeft (110).reduced (2, 0));
            beatboxMode.setBounds (modes.removeFromLeft (110).reduced (2, 0));
            modes.removeFromLeft (12);
            octave.setBounds (modes.removeFromLeft (150).reduced (0, 3));
            modes.removeFromLeft (10);
            snap.setBounds (modes.removeFromLeft (130));
            r.removeFromTop (12);
            meter.setBounds (r.removeFromTop (36));
            r.removeFromTop (12);
            auto buttons = r.removeFromTop (44);
            liveButton.setBounds (buttons.removeFromLeft (110).reduced (2, 0));
            buttons.removeFromLeft (10);
            rec4.setBounds (buttons.removeFromLeft (150).reduced (2, 0));
            rec8.setBounds (buttons.removeFromLeft (150).reduced (2, 0));
            stopRec.setBounds (buttons.removeFromLeft (90).reduced (2, 0));
            r.removeFromTop (12);
            humHelp.setBounds (r);
        }
        else if (tab == 1)
        {
            auto line = r.removeFromTop (34);
            const auto bw = line.getWidth() / 4;
            for (int i = 0; i < moodButtons.size(); ++i)
            {
                if (i == 4) { r.removeFromTop (6); line = r.removeFromTop (34); }
                moodButtons[i]->setBounds (line.removeFromLeft (bw).reduced (2, 0));
            }
            r.removeFromTop (12);
            auto opts = r.removeFromTop (30);
            sound.setBounds (opts.removeFromLeft (150).reduced (0, 1));
            opts.removeFromLeft (8);
            bars.setBounds (opts.removeFromLeft (100).reduced (0, 1));
            opts.removeFromLeft (12);
            withChords.setBounds (opts.removeFromLeft (84));
            withMelody.setBounds (opts.removeFromLeft (84));
            withBass.setBounds (opts.removeFromLeft (70));
            r.removeFromTop (14);
            auto go = r.removeFromTop (48);
            inspireButton.setBounds (go.removeFromLeft (go.getWidth() / 2).reduced (2, 0));
            anotherButton.setBounds (go.removeFromLeft (go.getWidth() / 2).reduced (2, 0));
            keepButton.setBounds (go.reduced (2, 0));
            r.removeFromTop (10);
            ideaText.setBounds (r.removeFromTop (60));
        }
        else
        {
            auto opts = r.removeFromTop (30);
            padMood.setBounds (opts.removeFromLeft (150).reduced (0, 1));
            opts.removeFromLeft (8);
            padOctave.setBounds (opts.removeFromLeft (100).reduced (0, 1));
            opts.removeFromLeft (12);
            spread.setBounds (opts.removeFromLeft (120));
            strum.setBounds (opts.removeFromLeft (80));
            hold.setBounds (opts.removeFromLeft (70));
            r.removeFromTop (10);
            auto bottom = r.removeFromBottom (34);
            writeButton.setBounds (bottom.removeFromRight (180).reduced (2, 0));
            clearButton.setBounds (bottom.removeFromRight (80).reduced (2, 0));
            tapped.setBounds (bottom);
            r.removeFromBottom (8);
            const auto pw = r.getWidth() / 4, ph = r.getHeight() / 2;
            for (int i = 0; i < pads.size(); ++i)
                pads[i]->setBounds (r.getX() + (i % 4) * pw, r.getY() + (i / 4) * ph, pw, ph);
        }
    }

    // ---- Hum ---------------------------------------------------------------------------------------------------------
    void refreshHum()
    {
        const bool drums = beatboxMode.getToggleState();
        octave.setEnabled (! drums);
        snap.setEnabled (! drums);
        target.setVisible (tab != 0 || ! drums);
        targetLabel.setVisible (target.isVisible());
        rec4.setEnabled (! recording);
        rec8.setEnabled (! recording);
        stopRec.setEnabled (recording);
        humHelp.setText (drums ? juce::String ("Beatbox: \"b\" / \"boom\" plays the kick, \"k\" / \"psh\" the snare, \"ts\" the hat. Live plays a Beatbox kit as you go; "
                                               "Record turns the take into a drum pattern (kick, snare, hat) in a new pattern.")
                               : juce::String ("Melody: sing, hum or whistle one note at a time. Live plays the chosen channel as you sing (pick the octave to sing a bass); "
                                               "Record counts in one bar over your pattern and the click, then turns the take into notes in a new pattern, "
                                               "snapped to the grid. Live and Record work together."),
                         juce::dontSendNotification);
        owner.resized();
    }

    bool startInput()
    {
        if (inputOn) return true;
        if (! engine.hasAudioInput())
        {
            if (const auto result = engine.openAudioInput(); result.issue != AudioEngine::InputIssue::none)
            {
                say (result.detail.isNotEmpty() ? result.detail : juce::String ("No microphone: pick one in Options > Audio settings."));
                return false;
            }
            openedInput = true;
        }
        auto* device = engine.getDeviceManager().getCurrentAudioDevice();
        if (device == nullptr || device->getActiveInputChannels().countNumberOfSetBits() == 0)
        {
            say ("No microphone: pick an input in Options > Audio settings (macOS may ask to allow the microphone).");
            if (std::exchange (openedInput, false)) engine.releaseAudioInputIfUnused();
            return false;
        }
        rate = device->getCurrentSampleRate();
        tracker.prepare (rate);
        beatbox.prepare (rate);
        follower.release();
        engine.getMeters().capture.setSource (AudioCapture::input);
        inputOn = true;
        startTimerHz (60);
        return true;
    }

    void stopInput()
    {
        if (! inputOn) return;
        stopTimer();
        for (const auto& e : follower.release())
            if (liveChannel >= 0) engine.sendGuiNote (liveChannel, e.key, 0.0f, false);
        engine.getMeters().capture.setSource (AudioCapture::off);
        if (std::exchange (openedInput, false)) engine.releaseAudioInputIfUnused();
        inputOn = false;
        meter.db = -90.0f;
        meter.note = {};
        meter.repaint();
    }

    void setLive (bool on)
    {
        live = on;
        if (on)
        {
            if (beatboxMode.getToggleState()) ensureKit();
            else liveChannel = targetChannel();
            if (! startInput())
            {
                live = false;
                liveButton.setToggleState (false, juce::dontSendNotification);
                return;
            }
            say (beatboxMode.getToggleState() ? "Live: beatbox into the mic." : "Live: sing into the mic.");
        }
        else
        {
            for (const auto& e : follower.release())
                if (liveChannel >= 0) engine.sendGuiNote (liveChannel, e.key, 0.0f, false);
            if (! recording) stopInput();
            say ({});
        }
    }

    // the live beatbox kit: three channels (Kick, Snare, Hat), made once
    void ensureKit()
    {
        const auto& s = engine.getSong();
        static const char* const names[3] { "Beatbox Kick", "Beatbox Snare", "Beatbox Hat" };
        static const char* const insts[3] { "Kick", "Snare", "Hat" };
        juce::var list;
        for (int i = 0; i < 3; ++i)
        {
            if (kit[(std::size_t) i] >= 0 && kit[(std::size_t) i] < (int) s.channels.size() && juce::String (s.channels[(std::size_t) kit[(std::size_t) i]].name) == names[i])
                continue;
            kit[(std::size_t) i] = -1;
            for (int c = 0; c < (int) engine.getSong().channels.size(); ++c)
                if (juce::String (engine.getSong().channels[(std::size_t) c].name) == names[i]) kit[(std::size_t) i] = c;
            if (kit[(std::size_t) i] >= 0) continue;
            if (list.isVoid()) list = tools.run ("find_instruments", obj ({ { "query", "" } }))["instruments"];
            if (const auto* a = list.getArray())
                for (const auto& e : *a)
                    if (e["name"].toString() == insts[i])
                    {
                        const auto r = tools.run ("add_instrument", obj ({ { "instrument_id", e["instrument_id"] }, { "name", names[i] } }));
                        if (r.hasProperty ("channel")) kit[(std::size_t) i] = (int) r["channel"];
                        break;
                    }
        }
        refreshTargets();
    }

    std::vector<int> scalePcs()
    {
        const auto [root, minor] = currentKey (true);
        std::vector<int> pcs;
        for (auto iv : idealab::scale (minor)) pcs.push_back ((root + iv) % 12);
        return pcs;
    }

    void timerCallback() override
    {
        std::vector<float> l, r;
        engine.getMeters().capture.pull (l, r);
        if (l.empty()) return;
        std::vector<float> mono (l.size());
        for (std::size_t i = 0; i < l.size(); ++i) mono[i] = 0.5f * (l[i] + (i < r.size() ? r[i] : l[i]));
        // the meter
        double sum = 0.0;
        for (auto v : mono) sum += (double) v * v;
        meter.db = juce::jmax (meter.db - 3.0f, (float) (10.0 * std::log10 (sum / (double) mono.size() + 1e-12)) + 3.0f);
        // live
        if (live)
        {
            if (beatboxMode.getToggleState())
            {
                std::vector<idealab::BeatboxDetector::Hit> hits;
                beatbox.push (mono.data(), (int) mono.size(), hits);
                for (auto h : hits)
                {
                    const auto ch = kit[(std::size_t) h];
                    if (ch < 0) continue;
                    engine.sendGuiNote (ch, 60, h == idealab::BeatboxDetector::hat ? 0.7f : 0.95f, true);
                    juce::Timer::callAfterDelay (90, [e = &engine, ch] { e->sendGuiNote (ch, 60, 0.0f, false); });
                    meter.note = h == 0 ? "KICK" : h == 1 ? "SNARE" : "HAT";
                }
            }
            else if (liveChannel >= 0)
            {
                follower.transpose = (octave.getSelectedId() - 3) * 12;
                tracker.push (mono.data(), (int) mono.size());
                const auto snapTo = snap.getToggleState() ? scalePcs() : std::vector<int>();
                for (auto m : tracker.takeEstimates())
                    for (const auto& e : follower.feed (m, snapTo))
                    {
                        engine.sendGuiNote (liveChannel, e.key, e.on ? 0.85f : 0.0f, e.on);
                        meter.note = e.on ? noteText (e.key) : juce::String();
                    }
            }
        }
        meter.repaint();
        // recording
        if (recording)
        {
            for (auto v : mono)
            {
                if (skip > 0) { --skip; continue; }
                take.push_back (v);
            }
            const auto counting = skip > 0;
            say (counting ? "Count-in..." : "Recording... " + juce::String ((int) (100.0 * (double) take.size() / (double) juce::jmax<std::int64_t> (1, wantFrames))) + "%");
            if ((std::int64_t) take.size() >= wantFrames) finishRecording (true);
        }
    }

    void startRecording (int barCount)
    {
        if (recording) return;
        const bool drums = beatboxMode.getToggleState();
        const auto channel = drums ? -1 : targetChannel();
        if (! drums && channel < 0) { say ("Pick the channel the melody plays on."); return; }
        if (! startInput()) return;
        auto& s = engine.getSong();
        const auto bpm = juce::jmax (30.0, s.bpm);
        const auto barSeconds = 60.0 / bpm * juce::jmax (1, s.beatsPerBar);
        // the count-in bar, and the round trip: the click comes out late and the voice comes in late
        std::int64_t latency = 0;
        if (auto* device = engine.getDeviceManager().getCurrentAudioDevice())
            latency = device->getInputLatencyInSamples() + device->getOutputLatencyInSamples();
        engine.getMeters().capture.setSource (AudioCapture::input); // (drops what was waiting: frame 0 = now)
        skip = (std::int64_t) std::llround (barSeconds * rate) + latency;
        wantFrames = (std::int64_t) std::llround (barSeconds * barCount * rate);
        take.clear();
        take.reserve ((std::size_t) wantFrames);
        metronomeBefore = engine.getTransport().metronome.load();
        engine.getTransport().metronome.store (true);
        engine.stop();
        engine.editSong ([] (Song& song) { song.mode = PlayMode::pattern; }, false);
        engine.seek (0.0);
        engine.play();
        recording = true;
        refreshHum();
        say ("Count-in...");
    }

    void finishRecording (bool convert)
    {
        if (! recording) return;
        recording = false;
        engine.stop();
        engine.getTransport().metronome.store (metronomeBefore);
        if (! live) stopInput();
        refreshHum();
        if (! convert) return;
        if (take.size() < (std::size_t) (rate * 0.5))
        {
            say ("Nothing was recorded.");
            return;
        }
        auto mono = std::move (take);
        take.clear();
        juce::Component::SafePointer<IdeaLab> safe (&owner);
        if (beatboxMode.getToggleState())
        {
            say ("Turning your beatbox into drums...");
            convertAudioToMidi (engine, std::move (mono), rate, a2m::Mode::drums, "Beatbox", [this, safe] (int notes) {
                if (safe == nullptr) return;
                refreshTargets();
                say (notes > 0 ? "Done: " + juce::String (notes) + " hits in a new pattern (kick, snare, hat). Play it with Space." : juce::String ("I didn't hear any hits. Try again a little louder."));
            });
            return;
        }
        const auto channel = targetChannel();
        a2m::ConvertOptions o;
        o.polyphonic = false;
        o.quantize = true;
        o.gridTicks = ppq / 4;
        o.channel = channel;
        o.minNoteMs = 90.0;
        const auto shift = (octave.getSelectedId() - 3) * 12;
        const auto snapTo = snap.getToggleState() ? scalePcs() : std::vector<int>();
        say ("Turning your melody into notes...");
        convertAudioToMidi (engine, std::move (mono), rate, o, "Hummed melody", [this, safe, channel, shift, snapTo] (int notes) {
            if (safe == nullptr) return;
            if (notes > 0 && (shift != 0 || ! snapTo.empty()))
                engine.editSong ([channel, shift, snapTo] (Song& s) {
                    if (s.currentPattern < 0 || s.currentPattern >= (int) s.patterns.size()) return;
                    for (auto& n : s.patterns[(std::size_t) s.currentPattern].notes)
                    {
                        if (n.channel != channel) continue;
                        n.key = juce::jlimit (0, 127, n.key + shift);
                        if (! snapTo.empty() && std::find (snapTo.begin(), snapTo.end(), n.key % 12) == snapTo.end())
                        {
                            // the nearest scale note (down first: a sung note between two is usually reaching up)
                            for (int d = 1; d <= 2; ++d)
                            {
                                if (std::find (snapTo.begin(), snapTo.end(), (n.key - d + 12) % 12) != snapTo.end()) { n.key -= d; break; }
                                if (std::find (snapTo.begin(), snapTo.end(), (n.key + d) % 12) != snapTo.end()) { n.key += d; break; }
                            }
                        }
                    }
                });
            say (notes > 0 ? "Done: " + juce::String (notes) + " notes in a new pattern on channel " + juce::String (channel + 1) + ". Play it with Space; edit it in the Piano Roll."
                           : juce::String ("I couldn't hear notes in that take. Sing a little louder, closer to the mic."));
        });
    }

    // ---- Inspire -----------------------------------------------------------------------------------------------------
    void inspire (bool anotherTake)
    {
        const auto& m = idealab::moodById (mood.toStdString());
        const auto [root, minor] = currentKey (m.minor);
        const auto soundId = juce::String (soundIds[juce::jmax (0, sound.getSelectedId() - 1)]);
        if (soundId != ideaSound && ideaChannels.isObject()) ideaChannels.getDynamicObject()->removeProperty ("chords"); // (a new sound: a new chords channel)
        static const char* const names[12] { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };
        auto in = obj ({ { "mood", mood }, { "sound", soundId }, { "bars", bars.getSelectedId() }, { "chords", withChords.getToggleState() },
                         { "melody", withMelody.getToggleState() }, { "bass", withBass.getToggleState() } });
        if (keyBox.getSelectedId() >= 100 || projectkey::get (engine.getSong()))
            in.getDynamicObject()->setProperty ("key", juce::String (names[root]) + (minor ? " minor" : " major"));
        juce::ignoreUnused (anotherTake); // (Inspire me and Another take both replace the idea until it's kept)
        if (ideaPattern >= 0)
        {
            in.getDynamicObject()->setProperty ("pattern", ideaPattern);
            if (ideaChannels.isObject()) in.getDynamicObject()->setProperty ("channels", ideaChannels);
        }
        const auto r = tools.run ("inspire_idea", in);
        if (r.hasProperty ("error")) { say (r["error"].toString()); return; }
        ideaPattern = (int) r["pattern"];
        ideaChannels = r["channels"];
        ideaSound = soundId;
        ideaText.setText (r["mood"].toString() + "  -  " + r["key"].toString() + "\n" + r["progression"].toString(), juce::dontSendNotification);
        say ("Looping in pattern " + juce::String (ideaPattern + 1) + ". Another take replaces it; Keep it saves it.");
        refreshTargets();
    }

    void keepIdea()
    {
        if (ideaPattern < 0) { say ("Make an idea first."); return; }
        say ("Kept in pattern " + juce::String (ideaPattern + 1) + ". The next idea gets its own pattern.");
        ideaPattern = -1;
        ideaChannels = juce::var();
        ideaText.setText ({}, juce::dontSendNotification);
    }

    // ---- Chord pads --------------------------------------------------------------------------------------------------
    void refreshPads()
    {
        releaseAllPads();
        const auto& m = idealab::moods()[(std::size_t) juce::jlimit (0, (int) idealab::moods().size() - 1, padMood.getSelectedId() - 1)];
        const auto [root, minor] = currentKey (m.minor);
        juce::ignoreUnused (minor);
        chords = idealab::padChords (m.id, root, padOctave.getSelectedId(), spread.getToggleState());
        for (int i = 0; i < pads.size() && i < (int) chords.size(); ++i)
        {
            pads[i]->name = juce::String (chords[(std::size_t) i].name);
            pads[i]->roman = juce::String::fromUTF8 (chords[(std::size_t) i].roman.c_str());
            pads[i]->repaint();
        }
    }

    void padDown (int i)
    {
        if (i < 0 || i >= (int) chords.size() || sounding.count (i) > 0) return;
        if (hold.getToggleState() && heldPad >= 0) stopPad (heldPad);
        const auto channel = targetChannel();
        if (channel < 0) return;
        auto notes = chords[(std::size_t) i].notes;
        sounding[i] = notes;
        heldPad = i;
        pads[i]->lit = true;
        pads[i]->repaint();
        for (std::size_t n = 0; n < notes.size(); ++n)
        {
            const auto key = notes[n];
            const auto vel = 0.78f - 0.04f * (float) n;
            if (strum.getToggleState() && n > 0)
            {
                juce::Component::SafePointer<IdeaLab> safe (&owner);
                juce::Timer::callAfterDelay ((int) n * 28, [this, safe, channel, key, vel, i] {
                    if (safe != nullptr && sounding.count (i) > 0) engine.sendGuiNote (channel, key, vel, true);
                });
            }
            else
                engine.sendGuiNote (channel, key, vel, true);
        }
        taps.push_back (i);
        if (taps.size() > 32) taps.erase (taps.begin());
        refreshTapped();
        // (the pads keep the channel: "Plays on" stays)
        channelOfPads = channel;
    }

    int channelOfPads = -1;

    void stopPad (int i)
    {
        const auto it = sounding.find (i);
        if (it == sounding.end()) return;
        for (auto key : it->second) engine.sendGuiNote (channelOfPads, key, 0.0f, false);
        sounding.erase (it);
        if (heldPad == i) heldPad = -1;
        if (i >= 0 && i < pads.size())
        {
            pads[i]->lit = false;
            pads[i]->repaint();
        }
    }

    void padUp (int i)
    {
        if (! hold.getToggleState()) stopPad (i);
    }

    void releaseAllPads()
    {
        std::vector<int> playing;
        for (const auto& [i, keys] : sounding) playing.push_back (i);
        for (auto i : playing) stopPad (i);
    }

    void refreshTapped()
    {
        juce::StringArray names;
        for (auto t : taps)
            if (t >= 0 && t < (int) chords.size()) names.add (juce::String (chords[(std::size_t) t].name));
        tapped.setText (names.isEmpty() ? juce::String ("Tap pads to build a progression") : names.joinIntoString (" - "), juce::dontSendNotification);
        writeButton.setEnabled (! names.isEmpty());
    }

    void writeTaps()
    {
        if (taps.empty()) return;
        const auto channel = targetChannel();
        if (channel < 0) return;
        const auto barsNeeded = (int) taps.size();
        const auto p = tools.run ("new_pattern", obj ({ { "name", "Chord pads" }, { "bars", barsNeeded } }));
        if (p.hasProperty ("error")) { say (p["error"].toString()); return; }
        juce::Array<juce::var> notes;
        for (int b = 0; b < (int) taps.size(); ++b)
            if (taps[(std::size_t) b] >= 0 && taps[(std::size_t) b] < (int) chords.size())
                for (auto k : chords[(std::size_t) taps[(std::size_t) b]].notes)
                    notes.add (obj ({ { "note", k }, { "start", b * 4.0 }, { "length", 3.9 }, { "velocity", 0.72 } }));
        tools.run ("write_notes", obj ({ { "pattern", p["pattern"] }, { "channel", channel }, { "notes", notes }, { "mode", "replace" } }));
        tools.run ("play", obj ({ { "what", "pattern" }, { "pattern", p["pattern"] } }));
        say ("Wrote " + juce::String ((int) taps.size()) + " chords (a bar each) in pattern " + juce::String ((int) p["pattern"] + 1) + ", playing now.");
        taps.clear();
        refreshTapped();
    }

    bool key (const juce::KeyPress& k)
    {
        if (tab != 2) return false;
        const auto c = k.getTextCharacter();
        if (c >= '1' && c <= '8' && ! k.getModifiers().isAnyModifierKeyDown())
        {
            const auto i = (int) (c - '1');
            if (! keyDown[(std::size_t) i])
            {
                keyDown[(std::size_t) i] = true;
                padDown (i);
            }
            return true;
        }
        return false;
    }

    bool keyState()
    {
        if (tab != 2) return false;
        bool any = false;
        for (int i = 0; i < 8; ++i)
            if (keyDown[(std::size_t) i] && ! juce::KeyPress::isKeyCurrentlyDown ('1' + i))
            {
                keyDown[(std::size_t) i] = false;
                padUp (i);
                any = true;
            }
        return any;
    }
};

IdeaLab::IdeaLab (AudioEngine& e, int tab) : impl (std::make_unique<Impl> (*this, e, tab))
{
    setWantsKeyboardFocus (true);
    setSize (680, 470);
}

IdeaLab::~IdeaLab() = default;

void IdeaLab::open (AudioEngine& engine, int tab)
{
    // (the same key closes a window already open: a fresh one on the tab asked for)
    openToolWindow (std::make_unique<IdeaLab> (engine, tab), "Idea Lab: hum, inspire, chord pads", "idealab", false);
}

void IdeaLab::paint (juce::Graphics& g)
{
    g.fillAll (theme::colour::bg2);
    g.setColour (skahRed);
    g.fillRect (getLocalBounds().removeFromTop (3));
}

void IdeaLab::resized() { impl->layout (getLocalBounds()); }
bool IdeaLab::keyPressed (const juce::KeyPress& k) { return impl->key (k); }
bool IdeaLab::keyStateChanged (bool) { return impl->keyState(); }
void IdeaLab::visibilityChanged()
{
    if (isShowing()) impl->refreshTargets();
}
} // namespace lynx
