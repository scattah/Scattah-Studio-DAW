#include "ui/SkahPanel.h"

#include "ui/SkahBrain.h"
#include "ui/SkahFlip.h"
#include "ui/SkahGen.h"
#include "ui/IdeaLab.h"
#include "engine/SampleLibrary.h"
#include "ui/SkahLocal.h"
#include "ui/SkahListen.h"
#include "ui/SkahMind.h"
#include "ui/SkahVoice.h"
#include "core/MusicKnowledge.h"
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
    "Check my mix and tell me what to fix",
    "Plan a full song: moody R&B at 70 BPM with a bridge",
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

struct SkahPanel::Impl : private juce::TextEditor::Listener, private juce::Timer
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
    // Scattah Studio 0.6: a produce call from the AI brain runs on the beat engine (LocalBrain); its words come back to
    // the brain as the tool's result instead of going to the chat
    std::function<void (juce::var)> produceDone;
    juce::StringArray produceSaid;
    bool waitingForMind = false;
    bool midiCopyPending = false; // an AI beat is cooking: its MIDI copy follows it
    // Sk@H's voice: the disc's hologram, the mic, and saying answers out loud
    std::unique_ptr<skah::Voice> voice;
    skah::SkahOrb orb;
    juce::TextButton talk { "Talk" };
    // 0.7: the one-click way to Sk@H's full brain, shown while it isn't downloaded
    juce::TextButton brainCta { "Turn on Sk@H's full AI brain (free, one download)" };
    juce::ToggleButton handsFreeToggle { "Hands-free: say \"Hey Scattah\" (Sk@H listens while this window is open)" };
    juce::ToggleButton speakToggle { "Say every answer out loud (answers to what you say are always spoken)" };
    bool spokenTurn = false; // the AI brain on this Mac is starting for a message
    bool offeredBrain = false;

    juce::Label title, subtitle, status;
    juce::TextEditor transcript, input;
    juce::TextButton send { "Send" }, stopButton { "Stop" }, newChat { "New chat" }, gear { "Settings" }, flipButton { "Flip a sample" }, songButton { "Make a song" }, ideaButton { "Idea Lab" };
    juce::OwnedArray<Pill> starterButtons;

    // settings view
    juce::Component settingsView;
    juce::Label engineLabel, keyLabel, modelLabel, keyHelp, musicEngineInfo, qualityLabel { {}, "Song quality (music engine)" };
    juce::Label brainLabel { {}, "Sk@H's AI brain on this Mac" }, brainInfo;
    juce::ComboBox brainBox;
    juce::TextButton brainDownload { "Download the brain" };
    juce::ToggleButton teachToggle { "Teach mode: explain each step and how to do it yourself" };
    juce::ComboBox qualityBox;
    juce::TextEditor keyField;
    juce::ComboBox engineBox, modelBox;
    juce::TextButton saveSettings { "Save" }, cancelSettings { "Cancel" };
    juce::HyperlinkButton getKey { "Get an API key at console.anthropic.com", juce::URL ("https://console.anthropic.com/settings/keys") };
    bool showingSettings = false;

    Impl (SkahPanel& o, AudioEngine& e) : owner (o), engine (e), tools (e)
    {
        voice = std::make_unique<skah::Voice> (e);
        orb.levelSource = [this] { return voice->level(); };
        orb.stateSource = [this] { return voice->speaking() ? 3 : (voice->listening() || voice->transcribing()) ? 2 : busy() ? 1 : 0; };
        orb.onClick = [this] { toggleTalk(); };
        orb.setTooltip ("Sk@H. Click to talk (or press Talk)");
        owner.addAndMakeVisible (orb);
        talk.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff1b2a3a));
        talk.setTooltip ("Talk to Sk@H: say what you want, it stops listening when you pause");
        talk.onClick = [this] { toggleTalk(); };
        owner.addAndMakeVisible (talk);
        brain = std::make_unique<skah::Brain> (
            [this] (const juce::String& name, const juce::var& in) { return tools.run (name, in); },
            [] (const juce::String& name, const juce::var& in) { return skah::Tools::describe (name, in); },
            skah::Tools::definitions(),
            skah::Brain::Callbacks {
                [this] (const juce::String& t) { finishStream (t); },
                [this] (const juce::String& a) { endStream(); setStatus (a + "..."); activity (a); },
                [this] (const juce::String& err) { endStream(); append ("Sk@H", err, theme::colour::warning); },
                [this] { endStream(); setBusy (false); },
                [this] (const juce::String& partial) { streamText (partial); } });
        local = std::make_unique<skah::LocalBrain> (
            [this] (const juce::String& name, const juce::var& in) { return tools.run (name, in); },
            skah::LocalBrain::Callbacks {
                [this] (const juce::String& t) {
                    if (produceDone != nullptr) produceSaid.add (t);
                    else append ("Sk@H", t, theme::colour::textPrimary);
                },
                [this] (const juce::String& a) { setStatus (a + "..."); activity (a); },
                [this] (const juce::String& err) {
                    if (produceDone != nullptr) produceSaid.add ("Problem: " + err);
                    else append ("Sk@H", err, theme::colour::warning);
                },
                [this] {
                    if (produceDone != nullptr)
                    {
                        auto done = std::move (produceDone);
                        produceDone = nullptr;
                        auto* o = new juce::DynamicObject();
                        o->setProperty ("beat_engine_said", produceSaid.joinIntoString ("\n"));
                        produceSaid.clear();
                        done (juce::var (o));
                        return;
                    }
                    setBusy (false);
                } });
        local->teach = settings.teach;
        local->teachChanged = [this] (bool on) { settings.teach = on; settings.save(); };
        local->listenMix = [this] (std::function<void (juce::var, juce::String)> then) { skah::listenToMix (engine, false, std::move (then)); };
        // the tools that finish later, for the AI brains: the beat engine, and listening to the mix
        brain->asyncTool = [this] (const juce::String& name, const juce::var& in, std::function<void (juce::var)> done) {
            if (name == "produce")
            {
                if (local->busy())
                {
                    auto* o = new juce::DynamicObject();
                    o->setProperty ("error", "The beat engine is busy; try again in a moment");
                    done (juce::var (o));
                    return true;
                }
                auto request = in["request"].toString().trim();
                if (in["structure"].toString().isNotEmpty()) request << ", structure: " << in["structure"].toString();
                produceSaid.clear();
                produceDone = std::move (done);
                local->send (request.isNotEmpty() ? request : juce::String ("surprise me"));
                return true;
            }
            if (name == "analyze_mix")
            {
                skah::listenToMix (engine, in["what"].toString() == "pattern", [done] (juce::var result, juce::String) { done (result); });
                return true;
            }
            return false;
        };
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
                // the editable MIDI copy of an AI beat: stems, notes, Scattah's instruments (the audio keeps playing)
                if (std::exchange (midiCopyPending, false) && ok)
                {
                    append ("Sk@H", "Now making your editable MIDI copy (stems, then notes on Scattah's instruments)...", theme::colour::textSecondary);
                    flip->start (false, true, true);
                }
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
                r.caption = knowledge::engineCaption (in["prompt"].toString().toStdString());
                r.lyrics = in["lyrics"].toString().toStdString();
                r.instrumental = (bool) in["instrumental"];
                r.seconds = in.hasProperty ("seconds") ? (double) in["seconds"] : 60.0;
                r.key = in["key"].toString().toStdString();
                gen->song (r);
                return started ("The song is cooking on this computer (a few minutes); it lands on the Playlist and Sk@H tells the person when it's done");
            }
            if (name == "sample_to_song")
            {
                acegen::SampleSongRequest r;
                r.caption = knowledge::engineCaption (in["prompt"].toString().toStdString());
                r.lyrics = in["lyrics"].toString().toStdString();
                r.instrumental = (bool) in["instrumental"];
                r.seconds = in.hasProperty ("seconds") ? (double) in["seconds"] : 90.0;
                gen->sampleToSong (clip, r, in.hasProperty ("stems") ? (bool) in["stems"] : true);
                return started ("The song is being built around the sample on this computer (20+ minutes on a laptop); it lands on the Playlist, then splits into stems, and Sk@H tells the person when it's done");
            }
            if (name == "remix_sample")
            {
                acegen::RemixRequest r;
                r.caption = knowledge::engineCaption (in["style"].toString().toStdString());
                r.close = ! (bool) in["loose"];
                r.strength = in.hasProperty ("amount") ? juce::jlimit (0.0, 1.0, (double) in["amount"]) : 0.5;
                gen->remixClip (clip, r);
                return started ("The remix is cooking on this computer (a few minutes); it lands under the original");
            }
            return error ("Unknown tool " + name);
        };
        // 0.7: new beats are real AI audio (the music engine), then an editable MIDI copy (the flip, keeping the audio)
        local->aiBeats = [] { return skah::MusicGen::programsPresent(); };
        local->makeAiBeat = [this] (const juce::var& in) {
            if (gen->running())
            {
                append ("Sk@H", "The music engine is already cooking something; it makes one at a time. Say \"cancel\" to stop it, or wait for it.", theme::colour::textPrimary);
                return;
            }
            const auto caption = knowledge::engineCaption (in["caption"].toString().toStdString());
            midiCopyPending = true;
            if (in["how"].toString() == "sample")
            {
                acegen::SampleSongRequest r;
                r.caption = caption;
                r.instrumental = true;
                r.seconds = (double) in["seconds"];
                gen->sampleToSong ((int) in["clip"], r, false);
            }
            else
            {
                acegen::SongRequest r;
                r.caption = caption;
                r.instrumental = true;
                r.seconds = (double) in["seconds"];
                r.key = in["key"].toString().toStdString();
                gen->song (r);
            }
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
        subtitle.setText ("Your producer: beats, whole songs, mix feedback, remixes, chops, lessons. Free, on your Mac.", juce::dontSendNotification);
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
        stopButton.onClick = [this] { brain->stop(); local->stop(); gen->cancel(); skah::LocalMind::get().cancel(); setStatus ("Stopping after this step..."); };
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
        engineLabel.setText ("Sk@H thinks with", juce::dontSendNotification);
        engineBox.addItem ("Sk@H's AI brain (recommended): understands anything, plans songs, runs the app", 1);
        engineBox.addItem ("Sk@H quick mode: instant answers for simple requests", 3);
        engineBox.setTitle ("Sk@H's brain");
        brainLabel.setFont (theme::font (14.0f, true));
        brainLabel.setColour (juce::Label::textColourId, theme::colour::textPrimary);
        brainInfo.setFont (theme::font (13.0f));
        brainInfo.setColour (juce::Label::textColourId, theme::colour::textSecondary);
        for (auto t : { skahllm::Tier::fast, skahllm::Tier::standard, skahllm::Tier::smart })
            brainBox.addItem (juce::String (skahllm::tierName (t)) + (t == skahllm::Tier::smart ? ", 5.7 GB: the smartest, for Macs with 16 GB or more"
                                                                     : t == skahllm::Tier::fast ? ", 1.3 GB: the quickest answers, for older Macs"
                                                                                                : ", 2.7 GB: recommended, any Mac with 8 GB"), (int) t + 1);
        brainBox.setTitle ("Brain size");
        brainBox.onChange = [this] {
            skah::LocalMind::setTier ((skahllm::Tier) (brainBox.getSelectedId() - 1));
            refreshBrainInfo();
        };
        brainDownload.setColour (juce::TextButton::buttonColourId, skahRed);
        brainCta.setColour (juce::TextButton::buttonColourId, skahRed);
        brainCta.setTooltip ("Sk@H's brain runs on this Mac: it understands anything you say, plans songs and works the whole app");
        brainCta.onClick = [this] { offerBrainDownload (false); };
        owner.addChildComponent (brainCta);
        handsFreeToggle.setColour (juce::ToggleButton::textColourId, theme::colour::textPrimary);
        brainDownload.onClick = [this] { offerBrainDownload (true); };
        teachToggle.setColour (juce::ToggleButton::textColourId, theme::colour::textPrimary);
        speakToggle.setColour (juce::ToggleButton::textColourId, theme::colour::textPrimary);
        keyLabel.setText ("Anthropic API key (only for the Claude option)", juce::dontSendNotification);
        modelLabel.setText ("Claude model", juce::dontSendNotification);
        keyHelp.setText ("Sk@H is its own AI: it thinks right here on your Mac, free, with no account, no key and no internet, and nothing you say "
                         "leaves your computer. Until its brain is downloaded (below), it answers in quick mode.",
                         juce::dontSendNotification);
        keyHelp.setFont (theme::font (13.0f));
        musicEngineInfo.setFont (theme::font (13.0f));
        musicEngineInfo.setColour (juce::Label::textColourId, theme::colour::textSecondary);
        qualityLabel.setFont (theme::font (14.0f, true));
        qualityLabel.setColour (juce::Label::textColourId, theme::colour::textPrimary);
        for (auto q : { acegen::Quality::fast, acegen::Quality::high, acegen::Quality::best })
            qualityBox.addItem (skah::MusicGen::qualityText (q), (int) q + 1);
        qualityBox.setTitle ("Song quality");
        qualityBox.onChange = [this] {
            skah::MusicGen::setQuality ((acegen::Quality) (qualityBox.getSelectedId() - 1));
            musicEngineInfo.setText (skah::MusicGen::about() + " Songs are saved in Music/Scattah Studio/Sk@H.", juce::dontSendNotification);
        };
        keyHelp.setColour (juce::Label::textColourId, theme::colour::textSecondary);
        keyField.setPasswordCharacter ((juce::juce_wchar) 0x2022);
        keyField.setFont (theme::font (15.0f));
        keyField.setTitle ("Anthropic API key");
        int id = 1;
        for (const auto& m : skah::modelChoices()) modelBox.addItem (m.label, id++);
        modelBox.setTitle ("Model");
        saveSettings.setColour (juce::TextButton::buttonColourId, skahRed);
        saveSettings.onClick = [this] {
            settings.engine = engineBox.getSelectedId() == 3 ? "local" : "auto";
            settings.teach = teachToggle.getToggleState();
            settings.speakAll = speakToggle.getToggleState();
            settings.handsFree = handsFreeToggle.getToggleState();
            updateHandsFree();
            local->teach = settings.teach;
            const auto index = -1;
            if (index >= 0) settings.model = skah::modelChoices()[(std::size_t) index].id;
            settings.save();
            showSettings (false);
        };
        cancelSettings.onClick = [this] { showSettings (false); };
        for (juce::Component* c : { (juce::Component*) &engineLabel, (juce::Component*) &engineBox, (juce::Component*) &keyHelp, (juce::Component*) &saveSettings,
                                    (juce::Component*) &cancelSettings, (juce::Component*) &musicEngineInfo,
                                    (juce::Component*) &qualityLabel, (juce::Component*) &qualityBox, (juce::Component*) &brainLabel,
                                    (juce::Component*) &brainInfo, (juce::Component*) &brainBox, (juce::Component*) &brainDownload,
                                    (juce::Component*) &teachToggle, (juce::Component*) &speakToggle, (juce::Component*) &handsFreeToggle })
            settingsView.addAndMakeVisible (c);
        owner.addChildComponent (settingsView);

        greet();
        setBusy (false);
        // the AI brain wakes up in the background, so the first answer is quicker
        if (useMind()) skah::LocalMind::get().whenReady ([this, safe = juce::Component::SafePointer<SkahPanel> (&owner)] (bool ok, juce::String) {
            if (safe != nullptr && ok) warmUp();
        });
        startTimer (500);
        juce::MessageManager::callAsync ([this, safe = juce::Component::SafePointer<SkahPanel> (&owner)] { if (safe != nullptr) updateHandsFree(); });
    }

    // "Hey Scattah": Sk@H waits for its name while the window is open (hands-free on, its ears downloaded)
    void updateHandsFree()
    {
        if (! settings.handsFree || ! skah::Voice::hearingInstalled()) { voice->stopWake(); return; }
        juce::Component::SafePointer<SkahPanel> safe (&owner);
        voice->startWake ([this, safe] (juce::String command) {
            if (safe == nullptr || busy()) return;
            if (command.isEmpty())
            {
                // just the name: Sk@H answers and listens for the request
                setStatus ("Yeah? I'm listening...");
                toggleTalk();
                return;
            }
            input.setText (command);
            submit (true);
        });
    }

    ~Impl() override { stopTimer(); }

    // which brain answers
    // (Sk@H is its own AI: no outside service. The Claude path stays in the code for development only, behind an
    // environment variable.)
    bool useClaude() const { return settings.apiKey.isNotEmpty() && juce::SystemStats::getEnvironmentVariable ("SCATTAH_DEV_CLAUDE", {}) == "1"; }
    bool useMind() const { return ! useClaude() && settings.engine != "local" && skah::LocalMind::available(); }
    bool busy() const { return brain->busy() || local->busy() || waitingForMind; }
    juce::String brainName() const
    {
        if (useClaude()) return "Sk@H (dev)";
        if (useMind()) return "Sk@H's AI brain (on this Mac)";
        return "Sk@H's quick rules";
    }

    skah::Settings mindSettings() const
    {
        auto s = settings;
        s.onThisMac = true;
        s.localEndpoint = skah::LocalMind::get().endpoint();
        s.localKey = skah::LocalMind::get().key();
        return s;
    }

    void warmUp()
    {
        auto prompt = skah::localSystemPrompt();
        if (settings.teach) prompt << "\n\n" << skah::teachPrompt();
        juce::Array<juce::var> hello;
        auto* o = new juce::DynamicObject();
        o->setProperty ("role", "user");
        o->setProperty ("content", "hi");
        hello.add (juce::var (o));
        skah::LocalMind::get().warmUp (skahllm::chatRequest (prompt, skahllm::onlyTools (skah::Tools::definitions(), skah::localToolNames()), hello, 1));
    }

    void refreshBrainInfo()
    {
        auto& mind = skah::LocalMind::get();
        const auto st = mind.status();
        brainInfo.setText (st.isNotEmpty() ? st : skah::LocalMind::about(), juce::dontSendNotification);
        const bool downloading = mind.state() == skah::LocalMind::State::downloading;
        brainDownload.setButtonText (downloading ? "Stop the download" : "Download the brain");
        brainDownload.setVisible (skah::LocalMind::programPresent() && (downloading || ! skah::LocalMind::installed()));
    }

    void timerCallback() override
    {
        auto& mind = skah::LocalMind::get();
        if (showingSettings) refreshBrainInfo();
        if (mind.state() == skah::LocalMind::State::downloading || mind.state() == skah::LocalMind::State::starting)
        {
            const auto st = mind.status();
            if (st.isNotEmpty() && ! brain->busy() && ! local->busy()) setStatus (st);
        }
    }

    // the brain's download, with the person's yes
    void offerBrainDownload (bool fromSettings)
    {
        auto& mind = skah::LocalMind::get();
        if (mind.state() == skah::LocalMind::State::downloading)
        {
            mind.cancel();
            return;
        }
        if (! skah::LocalMind::programPresent() || skah::LocalMind::installed()) return;
        juce::Component::SafePointer<SkahPanel> safe (&owner);
        juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::QuestionIcon, "Sk@H's AI brain", skah::LocalMind::consentText(), "Download", "Not now", nullptr,
                                            juce::ModalCallbackFunction::create ([this, safe, fromSettings] (int result) {
                                                if (safe == nullptr || result != 1) return;
                                                append ("Sk@H", "Downloading my brain (once). Keep working; I'll say when I'm ready. Until then I use my quick rules.", theme::colour::textPrimary);
                                                juce::ignoreUnused (fromSettings);
                                                skah::LocalMind::get().download ([this, safe] (bool ok, juce::String error) {
                                                    if (safe == nullptr) return;
                                                    if (ok)
                                                    {
                                                        append ("Sk@H", "My AI brain is installed. From now on I think right here on your Mac: plain requests, whole-song plans, mix feedback, "
                                                                        "and I can work any part of the app. Ask me anything.", theme::colour::textPrimary);
                                                        if (useMind()) skah::LocalMind::get().whenReady ([this, safe] (bool ready, juce::String) { if (safe != nullptr && ready) warmUp(); });
                                                    }
                                                    else append ("Sk@H", "The brain's download didn't finish: " + error + ". Try again from Settings.", theme::colour::warning);
                                                    refreshBrainInfo();
                                                    setBusy (busy());
                                                });
                                                refreshBrainInfo();
                                            }));
    }

    void greet()
    {
        append ("Sk@H", "Yo, I'm Sk@H, your producer, built into Scattah Studio: free, offline, no account. Tell me what we're making, and the more "
                        "you tell me the better it comes out: the style, artists it should feel like, the mood, tempo, key and the sounds you want. "
                        "I'll build it right here in your session, then we keep tweaking it together. Say \"surprise me\" and I'll just go.\n\n"
                        "New: I make whole songs with vocals right on this Mac (\"Make a song\"), and you can drop a sample on this window: "
                        "I'll remix it with AI, build a beat around it, chop it into pads, warp it or flip it. Say \"session view\" to perform your sections live. "
                        "Say \"check my mix\" and I'll listen and tell you what to fix; ask me to plan a whole song; turn on teach mode and I'll show you how I do it. "
                        "You can also ask me how to do anything in Scattah Studio, or to run any part of it. Everything I do can be undone (Cmd+Z).",
                theme::colour::textPrimary);
    }

    void append (const juce::String& who, const juce::String& text, juce::Colour colour, bool speakIt = true)
    {
        if (speakIt && who == "Sk@H" && colour != theme::colour::textSecondary && (spokenTurn || settings.speakAll)) voice->speak (text);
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

    // the brain's answer as it's written: one message that grows, then the final text in its place
    int streamStart = -1;
    void streamText (const juce::String& partial)
    {
        if (streamStart < 0)
        {
            append ("Sk@H", {}, theme::colour::textPrimary, false);
            streamStart = transcript.getTotalNumChars();
        }
        transcript.setHighlightedRegion ({ streamStart, transcript.getTotalNumChars() });
        transcript.setColour (juce::TextEditor::textColourId, theme::colour::textPrimary);
        transcript.setFont (theme::font (15.0f));
        transcript.insertTextAtCaret (partial.trim());
        transcript.moveCaretToEnd();
    }
    void finishStream (const juce::String& text)
    {
        if (streamStart < 0) { append ("Sk@H", text, theme::colour::textPrimary); return; }
        streamText (text);
        streamStart = -1;
        if (spokenTurn || settings.speakAll) voice->speak (text);
    }
    void endStream() { streamStart = -1; }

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
        setStatus (busy ? (useMind() || waitingForMind ? "Sk@H is thinking on this Mac..." : "Sk@H is working...")
                        : (settings.engine != "local" && skah::LocalMind::programPresent() && ! skah::LocalMind::installed()
                               ? "Quick mode: download Sk@H's brain in Settings for the full Sk@H." : ""));
        flipButton.setEnabled (! busy);
        songButton.setEnabled (! busy);
        if (! busy && genStatus.isNotEmpty()) setStatus (genStatus);
        for (auto* p : starterButtons) p->setVisible (! busy && ! showingSettings && transcriptIsJustTheGreeting());
        brainCta.setVisible (! showingSettings && skah::LocalMind::programPresent() && ! skah::LocalMind::installed() && settings.engine != "local"
                             && skah::LocalMind::get().state() != skah::LocalMind::State::downloading);
        owner.resized();
    }

    bool transcriptIsJustTheGreeting() const { return transcript.getText().startsWith ("Sk@H") && ! transcript.getText().contains ("\nYou\n"); }

    // the mic: listen, then send what was said
    void toggleTalk()
    {
        if (voice->listening()) { voice->stopListening(); return; }
        if (voice->speaking()) { voice->stopSpeaking(); return; }
        if (voice->transcribing() || busy()) return;
        if (! skah::Voice::hearingPresent())
        {
            append ("Sk@H", "My ears (the speech recognizer) aren't in this build of Scattah Studio. Type to me for now.", theme::colour::warning);
            return;
        }
        if (! skah::Voice::hearingInstalled())
        {
            juce::Component::SafePointer<SkahPanel> safe (&owner);
            juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::QuestionIcon, "Talk to Sk@H", skah::Voice::hearingConsent(), "Download", "Not now", nullptr,
                                                juce::ModalCallbackFunction::create ([this, safe] (int result) {
                                                    if (safe == nullptr || result != 1) return;
                                                    setStatus ("Downloading Sk@H's ears (148 MB, once)...");
                                                    voice->downloadHearing ([this, safe] (bool ok, juce::String error) {
                                                        if (safe == nullptr) return;
                                                        setStatus ({});
                                                        if (ok) { append ("Sk@H", "I can hear you now. Press Talk (or click my disc) and tell me what to make.", theme::colour::textPrimary); toggleTalk(); }
                                                        else append ("Sk@H", "The download didn't finish: " + error + ".", theme::colour::warning);
                                                    });
                                                }));
            return;
        }
        juce::Component::SafePointer<SkahPanel> safe (&owner);
        const bool started = voice->startListening (
            [this, safe] (juce::String heard) {
                if (safe == nullptr) return;
                talk.setButtonText ("Talk");
                setStatus ({});
                if (heard.isEmpty()) { setStatus ("I didn't catch anything. Press Talk and try again."); return; }
                input.setText (heard);
                submit (true);
            },
            [this, safe] (juce::String why) {
                if (safe == nullptr) return;
                talk.setButtonText ("Talk");
                append ("Sk@H", "I can't hear you: " + why + ".", theme::colour::warning);
            });
        if (started)
        {
            talk.setButtonText ("Done");
            setStatus ("Listening... talk, then pause (or press Done).");
        }
    }

    void submit (bool spoken = false)
    {
        const auto text = input.getText().trim();
        if (text.isEmpty() || busy()) return;
        spokenTurn = spoken;
        input.clear();
        append ("You", text, theme::colour::textPrimary);
        setBusy (true);
        if (useClaude())
        {
            brain->send (text, {}, settings);
            return;
        }
        if (useMind())
        {
            waitingForMind = true;
            juce::Component::SafePointer<SkahPanel> safe (&owner);
            skah::LocalMind::get().whenReady ([this, safe, text] (bool ok, juce::String error) {
                if (safe == nullptr) return;
                waitingForMind = false;
                if (ok)
                {
                    brain->send (text, {}, mindSettings());
                    if (! brain->busy()) setBusy (false);
                    return;
                }
                append ("Sk@H", "My AI brain didn't start (" + error + "), so I'll use my quick rules for this one.", theme::colour::warning);
                local->send (text);
                if (! local->busy()) setBusy (false);
            });
            return;
        }
        local->send (text);
        // the AI brain, offered once a chat while it isn't downloaded
        if (! offeredBrain && settings.engine != "local" && skah::LocalMind::programPresent() && ! skah::LocalMind::installed()
            && skah::LocalMind::get().state() != skah::LocalMind::State::downloading)
        {
            offeredBrain = true;
            juce::Component::SafePointer<SkahPanel> safe (&owner);
            juce::Timer::callAfterDelay (1500, [this, safe] {
                if (safe == nullptr) return;
                append ("Sk@H", "Tip: I'm in quick mode right now. Download my brain (free, 2.7 GB once; it runs on this Mac with no internet) "
                                "and I'll understand anything you say, plan whole songs and work every part of the app: Settings > Download the brain.",
                        theme::colour::textSecondary);
            });
        }
    }

    void textEditorReturnKeyPressed (juce::TextEditor&) override { submit(); }

    void showSettings (bool show)
    {
        showingSettings = show;
        if (show)
        {
            qualityBox.setSelectedId ((int) skah::MusicGen::quality() + 1, juce::dontSendNotification);
            musicEngineInfo.setText (skah::MusicGen::about() + " Songs are saved in Music/Scattah Studio/Sk@H.", juce::dontSendNotification);
            engineBox.setSelectedId (settings.engine == "local" ? 3 : 1, juce::dontSendNotification);
            brainBox.setSelectedId ((int) skah::LocalMind::tier() + 1, juce::dontSendNotification);
            teachToggle.setToggleState (settings.teach, juce::dontSendNotification);
            speakToggle.setToggleState (settings.speakAll, juce::dontSendNotification);
            handsFreeToggle.setToggleState (settings.handsFree, juce::dontSendNotification);
            refreshBrainInfo();

            int index = 0;
            for (std::size_t i = 0; i < skah::modelChoices().size(); ++i)
                if (settings.model == skah::modelChoices()[i].id) index = (int) i;
            juce::ignoreUnused (index);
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
        orb.setBounds (r.getX() - 4, r.getY() - 6, 64, 64);
        auto header = r.removeFromTop (30);
        header.removeFromLeft (62);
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
        subtitle.setBounds (r.removeFromTop (22).withTrimmedLeft (62));
        r.removeFromTop (8);
        if (showingSettings)
        {
            settingsView.setBounds (r);
            auto s = settingsView.getLocalBounds();
            engineLabel.setBounds (s.removeFromTop (22));
            engineBox.setBounds (s.removeFromTop (32).withWidth (juce::jmin (440, s.getWidth())));
            s.removeFromTop (10);
            keyHelp.setBounds (s.removeFromTop (54));
            s.removeFromTop (4);

            s.removeFromTop (6);

            s.removeFromTop (10);

            s.removeFromTop (14);
            brainLabel.setBounds (s.removeFromTop (22));
            {
                auto row = s.removeFromTop (32);
                brainBox.setBounds (row.removeFromLeft (juce::jmin (380, row.getWidth() - 170)));
                row.removeFromLeft (8);
                brainDownload.setBounds (row.withWidth (160));
            }
            brainInfo.setBounds (s.removeFromTop (40));
            teachToggle.setBounds (s.removeFromTop (26));
            speakToggle.setBounds (s.removeFromTop (26));
            handsFreeToggle.setBounds (s.removeFromTop (26));
            s.removeFromTop (10);
            auto buttons = s.removeFromTop (36);
            s.removeFromTop (12);
            qualityLabel.setBounds (s.removeFromTop (22));
            qualityBox.setBounds (s.removeFromTop (32).withWidth (juce::jmin (s.getWidth(), 560)));
            s.removeFromTop (4);
            musicEngineInfo.setBounds (s.removeFromTop (54));
            saveSettings.setBounds (buttons.removeFromLeft (110));
            buttons.removeFromLeft (8);
            cancelSettings.setBounds (buttons.removeFromLeft (110));
            return;
        }
        auto bottom = r.removeFromBottom (78);
        status.setBounds (bottom.removeFromTop (20));
        auto row = bottom.reduced (0, 4);
        auto buttons = row.removeFromRight (90);
        talk.setBounds (row.removeFromLeft (64).reduced (0, 1));
        talk.setVisible (! showingSettings);
        row.removeFromLeft (8);
        send.setBounds (buttons.removeFromTop (row.getHeight() / 2).reduced (0, 1));
        stopButton.setBounds (buttons.reduced (0, 1));
        row.removeFromRight (8);
        input.setBounds (row);
        r.removeFromBottom (8);
        if (starterButtons.getFirst() != nullptr && starterButtons.getFirst()->isVisible())
        {
            const int lines = (starterButtons.size() + 1) / 2;
            auto pills = r.removeFromBottom (lines * 36 + 6);
            for (int l = 0; l < lines; ++l)
            {
                auto line = pills.removeFromTop (36);
                for (int k = 0; k < 2; ++k)
                    if (auto* b = starterButtons[l * 2 + k]) b->setBounds (line.removeFromLeft (line.getWidth() / (k == 0 ? 2 : 1)).reduced (3, 2));
            }
            r.removeFromBottom (8);
        }
        if (brainCta.isVisible())
        {
            brainCta.setBounds (r.removeFromBottom (40).reduced (40, 2));
            r.removeFromBottom (6);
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
