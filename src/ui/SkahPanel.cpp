#include <cstring>
#include "ui/SkahPanel.h"

#include "ui/SkahBrain.h"
#include "ui/SkahFlip.h"
#include "ui/SkahGen.h"
#include "ui/IdeaLab.h"
#include "engine/SampleLibrary.h"
#include "ui/SkahLocal.h"
#include "ui/SkahListen.h"
#include "ui/SkahMixEngineer.h"
#include "ui/SkahMind.h"
#include "ui/SkahVoice.h"
#include "ui/SkahChatView.h"
#include "ui/SkahPro.h"
#include "ui/SkahSongs.h"
#include "ui/SkahLibrary.h"
#include "ui/StemExtract.h"
#include "core/ProjectKey.h"
#include "engine/AudioEngine.h"
#include "core/MusicKnowledge.h"
#include "ui/SkahTools.h"
#include "ui/Theme.h"

#include "ScattahArt.h"

namespace lynx
{
namespace
{
// 1.7.2: a song is sung in English unless the person names its language ("a Spanish song", "in Hindi", "urdu vocals").
// The engine's language model otherwise picks one from the style, and a song nobody asked to be in another language
// came out in Hindi and Urdu. Returns the engine's language code.
std::string songLanguage (const juce::String& said)
{
    const auto t = " " + said.toLowerCase().replaceCharacters (",.;:!?()[]\"'", "            ") + " ";
    static const std::pair<const char*, const char*> names[] {
        { "english", "en" }, { "spanish", "es" }, { "espanol", "es" }, { "french", "fr" }, { "portuguese", "pt" }, { "brazilian", "pt" },
        { "german", "de" }, { "italian", "it" }, { "dutch", "nl" }, { "russian", "ru" }, { "ukrainian", "uk" }, { "polish", "pl" },
        { "turkish", "tr" }, { "arabic", "ar" }, { "persian", "fa" }, { "farsi", "fa" }, { "hindi", "hi" }, { "urdu", "ur" },
        { "punjabi", "pa" }, { "bengali", "bn" }, { "tamil", "ta" }, { "telugu", "te" }, { "japanese", "ja" }, { "korean", "ko" },
        { "chinese", "zh" }, { "mandarin", "zh" }, { "cantonese", "yue" }, { "vietnamese", "vi" }, { "thai", "th" }, { "indonesian", "id" },
        { "malay", "ms" }, { "tagalog", "tl" }, { "filipino", "tl" }, { "swahili", "sw" }, { "yoruba", "yo" }, { "greek", "el" },
        { "hebrew", "he" }, { "swedish", "sv" }, { "norwegian", "no" }, { "danish", "da" }, { "finnish", "fi" }, { "somali", "so" } };
    for (const auto& [name, code] : names)
        if (t.contains (" " + juce::String (name) + " ")) return code;
    return "en";
}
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

// 0.11: Sk@H is black and white liquid glass. A plate of it: dark enough to read on, whatever moves behind
// 1.7.3: the glass listens. 0..1, the music's level (fast up, slow down), set by the bar's live wave
float glassPulse = 0.0f;

void paintGlass (juce::Graphics& g, juce::Rectangle<float> r, float round, float dark, float bright = 1.0f)
{
    juce::Path p;
    p.addRoundedRectangle (r, round);
    const auto pulse = glassPulse;
    // the sound's light around the glass: a soft halo, cool blue through violet to pink, breathing with the level
    if (pulse > 0.02f)
        for (int i = 3; i >= 1; --i)
        {
            const auto grow = (float) i * (2.0f + 3.0f * pulse);
            juce::ColourGradient halo (juce::Colour (0xff5ad8ff).withAlpha (0.10f * pulse * (float) (4 - i)), r.getX(), r.getY(),
                                       juce::Colour (0xffff5ac8).withAlpha (0.10f * pulse * (float) (4 - i)), r.getRight(), r.getBottom(), false);
            halo.addColour (0.5, juce::Colour (0xffa07aff).withAlpha (0.10f * pulse * (float) (4 - i)));
            g.setGradientFill (halo);
            g.drawRoundedRectangle (r.expanded (grow * 0.5f), round + grow * 0.5f, grow);
        }
    // more see-through than before (what is behind shows), a little deeper on loud moments so the words still read
    g.setColour (juce::Colour (0xff08070c).withAlpha (juce::jlimit (0.0f, 1.0f, dark * 0.68f + 0.06f * pulse)));
    g.fillPath (p);
    juce::ColourGradient sheen (juce::Colours::white.withAlpha (0.20f * bright), r.getX(), r.getY(), juce::Colours::white.withAlpha (0.03f), r.getX(), r.getBottom(), false);
    sheen.addColour (0.42, juce::Colours::white.withAlpha (0.045f * bright));
    sheen.addColour (0.90, juce::Colours::white.withAlpha (0.03f));
    g.setGradientFill (sheen);
    g.fillPath (p);
    // the rim: light from the top left, a softer one coming back at the bottom right
    juce::ColourGradient rim (juce::Colours::white.withAlpha (juce::jmin (1.0f, (0.80f + 0.2f * pulse) * bright)), r.getX(), r.getY(),
                              juce::Colour (0xffd8ecff).withAlpha ((0.42f + 0.4f * pulse) * bright), r.getRight(), r.getBottom(), false);
    rim.addColour (0.5, juce::Colours::white.withAlpha ((0.16f + 0.3f * pulse) * bright));
    g.setGradientFill (rim);
    g.drawRoundedRectangle (r.reduced (0.7f), juce::jmax (1.0f, round - 0.7f), 1.3f + 0.9f * pulse);
}

// a move or a step on the glass: white words, a tick when it is done, a ring while it runs
class Pill final : public juce::Button
{
public:
    enum class Kind { move, done, running, said };
    Kind kind = Kind::move;
    explicit Pill (const juce::String& text) : juce::Button (text)
    {
        setButtonText (text);
        setMouseClickGrabsKeyboardFocus (false);
    }
    int idealWidth() const { return juce::roundToInt (theme::font (13.0f, true).getStringWidthFloat (getButtonText())) + (kind == Kind::done || kind == Kind::running ? 44 : 28); }
    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        auto r = getLocalBounds().toFloat().reduced (1.0f);
        paintGlass (g, r, r.getHeight() * 0.5f, down ? 0.35f : over ? 0.45f : 0.62f, over && kind == Kind::move ? 1.0f : 0.7f);
        r.reduce (12.0f, 0.0f);
        if (kind == Kind::done || kind == Kind::running)
        {
            const auto i = r.removeFromLeft (16.0f).withSizeKeepingCentre (11.0f, 11.0f).translated (-2.0f, 0.0f);
            juce::Path p;
            if (kind == Kind::done)
            {
                p.startNewSubPath (i.getX() + 1.0f, i.getCentreY() + 0.5f);
                p.lineTo (i.getX() + 4.2f, i.getBottom() - 1.5f);
                p.lineTo (i.getRight(), i.getY() + 1.5f);
            }
            else
                p.addCentredArc (i.getCentreX(), i.getCentreY(), 5.0f, 5.0f, (float) (juce::Time::getMillisecondCounter() % 100000) / 130.0f, 0.0f, 4.2f, true);
            g.setColour (juce::Colours::white);
            g.strokePath (p, juce::PathStrokeType (1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
        g.setColour (juce::Colours::white.withAlpha (isEnabled() ? 1.0f : 0.5f));
        g.setFont (theme::font (13.0f, true));
        g.drawText (getButtonText(), r, kind == Kind::move || kind == Kind::said ? juce::Justification::centred : juce::Justification::centredLeft, true);
    }
};

// the bar's round buttons, drawn: white lines on the glass, or black on a white disc (send)
class GlassButton final : public juce::Button
{
public:
    enum class Shape { plus, send, stop, expand, shrink, chat, songs, close };
    Shape shape;
    bool solid = false, lit = false;
    GlassButton (Shape s, const juce::String& name) : juce::Button (name), shape (s)
    {
        setTitle (name);
        setTooltip (name);
        setMouseClickGrabsKeyboardFocus (false);
    }
    void setShape (Shape s) { if (shape != s) { shape = s; repaint(); } }
    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        const auto r = getLocalBounds().toFloat().reduced (1.5f);
        const auto c = r.getCentre();
        const auto u = r.getWidth() / 36.0f;
        const auto on = solid || lit;
        if (solid || lit)
        {
            g.setColour (juce::Colours::white.withAlpha (isEnabled() ? (down ? 0.75f : over ? 1.0f : 0.94f) : 0.35f));
            g.fillEllipse (r);
        }
        else if (over || shape == Shape::plus)
        {
            g.setColour (juce::Colours::white.withAlpha (down ? 0.32f : over ? 0.22f : 0.10f));
            g.fillEllipse (r);
        }
        if (shape == Shape::plus && ! on)
        {
            g.setColour (juce::Colours::white.withAlpha (0.85f));
            g.drawEllipse (r.reduced (0.6f), 1.4f);
        }
        g.setColour (on ? juce::Colour (0xff08070c) : juce::Colours::white);
        juce::Path p;
        const auto line = [&] (float x0, float y0, float x1, float y1) { p.startNewSubPath (c.x + x0 * u, c.y + y0 * u); p.lineTo (c.x + x1 * u, c.y + y1 * u); };
        switch (shape)
        {
            case Shape::plus: line (-8, 0, 8, 0); line (0, -8, 0, 8); break;
            case Shape::close: line (-6, -6, 6, 6); line (-6, 6, 6, -6); break;
            case Shape::send: line (0, 8, 0, -8); p.startNewSubPath (c.x - 7 * u, c.y - 1 * u); p.lineTo (c.x, c.y - 8 * u); p.lineTo (c.x + 7 * u, c.y - 1 * u); break;
            case Shape::stop: g.fillRoundedRectangle (juce::Rectangle<float> (13.0f * u, 13.0f * u).withCentre (c), 2.5f * u); return;
            case Shape::expand:
            case Shape::shrink:
            {
                const auto a = shape == Shape::expand ? 9.0f : 3.5f, b = shape == Shape::expand ? 3.5f : 9.0f;
                for (const auto sx : { -1.0f, 1.0f })
                    for (const auto sy : { -1.0f, 1.0f })
                    {
                        p.startNewSubPath (c.x + sx * b * u, c.y + sy * a * u);
                        p.lineTo (c.x + sx * a * u, c.y + sy * a * u);
                        p.lineTo (c.x + sx * a * u, c.y + sy * b * u);
                    }
                break;
            }
            case Shape::chat:
                p.addRoundedRectangle (c.x - 10 * u, c.y - 8.5f * u, 20 * u, 14 * u, 4 * u);
                line (-4, 5.5f, -6.5f, 9.5f); line (-6.5f, 9.5f, 0.5f, 5.5f);
                break;
            case Shape::songs:
                g.fillEllipse (c.x - 8.5f * u, c.y + 3 * u, 7 * u, 5.5f * u);
                g.fillEllipse (c.x + 2.5f * u, c.y + 1 * u, 7 * u, 5.5f * u);
                line (-2, 5.5f, -2, -7); line (-2, -7, 9, -9); line (9, -9, 9, 3.5f);
                break;
        }
        g.strokePath (p, juce::PathStrokeType (2.0f * juce::jmax (0.8f, u), juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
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
    juce::TextButton talk { "Talk" };
    // 0.7: the one-click way to Sk@H's full brain, shown while it isn't downloaded
    juce::TextButton brainCta { "Turn on Sk@H's full AI brain (free, one download)" };
    juce::ToggleButton handsFreeToggle { "Hands-free: say \"Hey Scattah\" (Sk@H listens while this window is open)" };
    juce::ToggleButton speakToggle { "Say every answer out loud (answers to what you say are always spoken)" };
    bool spokenTurn = false; // the AI brain on this Mac is starting for a message
    bool offeredBrain = false;

    juce::Label status;
    skah::ChatView chat;   // 0.7.4: the conversation as glass cards (ui/SkahChatView.h)
    juce::TextEditor input;
    // 0.7.4: what Sk@H sees right now (tempo, channels, patterns, playing), and three moves it suggests from it
    juce::String seeing, seeingForBrain;
    juce::OwnedArray<Pill> smartChips;
    int seeTick = 0;
    // 0.11: the bar along the bottom of the main window, and the sheet of glass that opens over it
    enum class Page { none, chat, songs, settings };
    Page page = Page::none;
    bool full = false;             // the sheet takes the whole window
    juce::Rectangle<int> pillArea, sheetArea, captionArea, waveArea;
    juce::String asked;            // the message Sk@H is on (or was)
    juce::StringArray turnSteps;   // what it did for it, for the chips
    bool mixedThisTurn = false;
    double newsAt = -1.0e9;        // when something was last said or done: the subtitles rest a while after
    std::array<float, 30> wave {}; // the live wave in the bar
    std::array<float, 2048> scope {};
    GlassButton plus { GlassButton::Shape::plus, "Add a sample, or more things Sk@H does" }, go { GlassButton::Shape::send, "Send" },
        bigger { GlassButton::Shape::expand, "Full screen: what you are working in" }, chatPage { GlassButton::Shape::chat, "The conversation" },
        songsPage { GlassButton::Shape::songs, "Sk@H Studio: songs and the library" }, closeSheet { GlassButton::Shape::close, "Close" };
    // 0.7.4: Sk@H Songs (Suno's Create + Library)
    std::unique_ptr<skah::SongsView> songs;

    // a library song in the project: on the Playlist, on its own track (then split into stems)
    void addSong (const juce::File& f, bool split)
    {
        const auto s = skah::library::read (f);
        const auto clip = skah::placeSampleOnPlaylist (engine, f, true);
        if (clip < 0)
        {
            append ("Sk@H", "I couldn't open \"" + s.title + "\".", theme::colour::textPrimary);
            return;
        }
        engine.editSong ([clip, name = s.title.toStdString()] (Song& song) {
            if (clip < (int) song.playlist.size() && song.playlist[(std::size_t) clip].channel < (int) song.channels.size())
                song.channels[(std::size_t) song.playlist[(std::size_t) clip].channel].name = name;
        });
        append ("Sk@H", "\"" + s.title + "\" is on the Playlist, on its own track from bar 1" + (split ? juce::String (". Splitting it into stems now: they land on their own tracks.") : juce::String (".")), theme::colour::textPrimary);
        if (split) extractStemsFromClip (engine, clip, nullptr);
    }
    juce::String askedMind, rulesTake, quickAsked; // the message the AI brain has, the one the rules take over, the one they did at once
    juce::StringArray quickSaid;
    bool brainWorked = false;
    bool brainAlive = false; // 0.7.5: the AI brain has shown a sign of life this turn (words, a step, a tool)
    int mindTurn = 0;
    juce::OwnedArray<Pill> starterButtons;

    // settings view
    juce::Component settingsView;
    juce::Label engineLabel, keyLabel, modelLabel, keyHelp, musicEngineInfo, qualityLabel { {}, "Sk@H Basic: made on this computer, free and offline" };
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
        // (0.7.5: Sk@H doesn't talk or listen: `voice` stays empty)
        talk.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff1b2a3a));
        talk.setTooltip ("Talk to Sk@H: say what you want, it stops listening when you pause");
        talk.onClick = [this] { toggleTalk(); };
        brain = std::make_unique<skah::Brain> (
            [this] (const juce::String& name, const juce::var& in) { brainWorked = true; brainAlive = true; return tools.run (name, in); },
            [] (const juce::String& name, const juce::var& in) { return skah::Tools::describe (name, in); },
            skah::Tools::definitions(),
            skah::Brain::Callbacks {
                [this] (const juce::String& t) { finishStream (t); },
                [this] (const juce::String& a) { brainAlive = true; endStream(); setStatus (a + "..."); activity (a); },
                [this] (const juce::String& err) {
                    endStream();
                    if (askedMind.isNotEmpty() && ! brainWorked) // (it couldn't think: the rules do it, and it starts fresh next time)
                    {
                        rulesTake = askedMind;
                        if (err.contains ("HTTP 401") || err.contains ("isn't answering") || err.contains ("HTTP 5")) skah::LocalMind::get().shutdown();
                        return;
                    }
                    append ("Sk@H", err, theme::colour::warning);
                },
                [this] {
                    endStream();
                    // 0.7.5: the AI brain answered an action with words only (or nothing): the rules do the action
                    if (askedMind.isNotEmpty() && ! brainWorked && rulesTake.isEmpty() && looksLikeAction (askedMind)) rulesTake = askedMind;
                    askedMind = {};
                    const auto text = std::exchange (rulesTake, juce::String());
                    if (text.isNotEmpty())
                    {
                        juce::Component::SafePointer<SkahPanel> safe (&owner);
                        juce::MessageManager::callAsync ([this, safe, text] {
                            if (safe == nullptr) return;
                            local->send (text);
                            setBusy (busy());
                        });
                        return;
                    }
                    setBusy (false);
                },
                [this] (const juce::String& partial) { brainAlive = true; streamText (partial); } });
        local = std::make_unique<skah::LocalBrain> (
            [this] (const juce::String& name, const juce::var& in) { return tools.run (name, in); },
            skah::LocalBrain::Callbacks {
                [this] (const juce::String& t) {
                    if (produceDone != nullptr) produceSaid.add (t);
                    else append ("Sk@H", t, theme::colour::textPrimary);
                    if (quickAsked.isNotEmpty()) quickSaid.add (t);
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
                    if (quickAsked.isNotEmpty()) brain->remember (quickAsked, quickSaid.joinIntoString ("\n"));
                    quickAsked = {};
                    quickSaid.clear();
                    setBusy (false);
                } });
        local->teach = settings.teach;
        local->teachChanged = [this] (bool on) { settings.teach = on; settings.save(); };
        local->hearBeat = [this] (std::function<void (juce::var, juce::String)> then) { skah::listenToMix (engine, false, std::move (then), 8); };
        local->listenMix = [this] (std::function<void (juce::var, juce::String)> then) { skah::listenToMix (engine, false, std::move (then)); };
        local->mixLike = [this] (const juce::String& style, std::function<void (juce::var, juce::String)> then) { startMixLike (style, false, std::move (then)); };
        local->compareMix = [this] (const juce::String& which) { return skah::compareMix (engine, which); };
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
            if (name == "mix_like")
            {
                // 0.7.5: the mix engineer (ui/SkahMixEngineer): the graph card goes in the chat, the result to the brain
                startMixLike (in["style"].toString(), in["what"].toString() == "pattern", [done] (juce::var result, juce::String) { done (result); });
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
                // 0.10: its stems and notes only when asked for (another minute or more of work)
                if (std::exchange (midiCopyPending, false) && ok)
                    append ("Sk@H", "Say \"stems and MIDI\" and I'll put its parts on their own tracks with editable notes; the audio stays.", theme::colour::textPrimary);
                owner.repaint();
            },
            [this] (const juce::File& f) { if (songs != nullptr) songs->landed (f); } });
        tools.longTools = [this] (const juce::String& name, const juce::var& in) -> juce::var {
            auto error = [] (const juce::String& why) { auto* o = new juce::DynamicObject(); o->setProperty ("error", why); return juce::var (o); };
            auto started = [] (const juce::String& note) { auto* o = new juce::DynamicObject(); o->setProperty ("started", true); o->setProperty ("note", note); return juce::var (o); };
            const int clip = in.hasProperty ("clip") ? (int) in["clip"] : -1;
            if (name == "beat_around_sample")
            {
                local->beatAround (clip, in["style"].toString(), (bool) in["chords"]);
                return started ("Building the beat around the sample now");
            }
            if (name == "extend_song" || name == "replace_part")
            {
                // a song of the library: the one named, else the newest
                const auto all = skah::library::all();
                const skah::LibrarySong* song = nullptr;
                const auto wanted = in["song"].toString();
                for (const auto& s : all)
                    if (song == nullptr && (wanted.isEmpty() || skah::library::matches (s, wanted))) song = &s;
                if (song == nullptr) return error (all.empty() ? "There are no songs in the library yet (generate_song or the Songs page makes one)" : "No song in the library matches \"" + wanted + "\"");
                const auto parts = acegen::sections (song->instrumental ? std::string() : song->lyrics.toStdString(), song->seconds, song->bpm);
                acegen::EditRequest r;
                r.caption = knowledge::engineCaption ((in["style"].toString().isEmpty() ? song->styles : in["style"].toString()).toStdString());
                r.lyrics = in["lyrics"].toString().toStdString();
                r.songSeconds = song->seconds;
                r.bpm = song->bpm;
                r.key = song->key.toStdString();
                auto words = song->lyrics;
                if (name == "extend_song")
                {
                    r.start = song->seconds;
                    r.end = song->seconds + juce::jlimit (5.0, 240.0, in.hasProperty ("seconds") ? (double) in["seconds"] : 30.0);
                    if (! r.lyrics.empty()) words = words.trimEnd() + "\n\n" + juce::String (r.lyrics);
                    r.instrumental = r.lyrics.empty();
                    gen->edit (song->file, r, true, words);
                    return started ("\"" + song->title + "\" goes on for " + juce::String (juce::roundToInt (r.end - r.start)) + " more seconds; the new version lands in the library (Songs)");
                }
                const auto part = in["part"].toString().toLowerCase();
                if (in.hasProperty ("from") && in.hasProperty ("to")) r.start = (double) in["from"], r.end = (double) in["to"];
                else
                {
                    for (const auto& p : parts)
                        if (r.end <= 0.0 && part.isNotEmpty() && juce::String (p.name).toLowerCase().contains (part))
                        {
                            r.start = p.start, r.end = p.end;
                            if (r.lyrics.empty()) r.lyrics = "[" + p.name + "]\n" + p.words;
                            else words = words.replace (juce::String::fromUTF8 (p.words.c_str()), juce::String (r.lyrics));
                        }
                    if (r.end <= 0.0)
                    {
                        juce::StringArray names;
                        for (const auto& p : parts) names.add (juce::String (p.name));
                        return error ("Say which part: " + (names.isEmpty() ? juce::String ("give from and to in seconds") : names.joinIntoString (", ") + ", or from and to in seconds"));
                    }
                }
                r.instrumental = r.lyrics.empty();
                gen->edit (song->file, r, false, words);
                return started ("That part of \"" + song->title + "\" is being made again; the rest stays the same recording. The new version lands in the library (Songs)");
            }
            if (gen->running()) return error ("The music engine is already making something; it runs one at a time (say cancel to stop it)");
            if (name == "generate_song")
            {
                acegen::SongRequest r;
                r.caption = knowledge::engineCaption (in["prompt"].toString().toStdString());
                r.lyrics = in["lyrics"].toString().toStdString();
                r.instrumental = (bool) in["instrumental"];
                r.seconds = in.hasProperty ("seconds") ? (double) in["seconds"] : 60.0;
                if ((bool) in["wild"]) r.weirdness = 0.95;
                r.key = in["key"].toString().toStdString();
                r.language = in.hasProperty ("language") && in["language"].toString().isNotEmpty() ? in["language"].toString().toStdString()
                                                                                                    : songLanguage (in["prompt"].toString() + " " + in["lyrics"].toString());
                gen->song (r);
                return started (juce::String (skah::pro::ready() ? "The song is being made online by Sk@H Pro (a minute or two);" : "The song is cooking on this computer (a few minutes);") + " it lands on the Playlist and Sk@H tells the person when it's done");
            }
            if (name == "sample_to_song")
            {
                acegen::SampleSongRequest r;
                r.caption = knowledge::engineCaption (in["prompt"].toString().toStdString());
                r.lyrics = in["lyrics"].toString().toStdString();
                r.instrumental = (bool) in["instrumental"];
                r.seconds = in.hasProperty ("seconds") ? (double) in["seconds"] : 90.0;
                r.language = in.hasProperty ("language") && in["language"].toString().isNotEmpty() ? in["language"].toString().toStdString()
                                                                                                    : songLanguage (in["prompt"].toString() + " " + in["lyrics"].toString());
                gen->sampleToSong (clip, r, in.hasProperty ("stems") ? (bool) in["stems"] : true);
                return started (juce::String (skah::pro::ready() ? "The sample is being turned into a new record online by Sk@H Pro (a minute or two);" : "The song is being built around the sample on this computer (20+ minutes on a laptop);") + " it lands on the Playlist, then splits into stems, and Sk@H tells the person when it's done");
            }
            if (name == "remix_sample")
            {
                acegen::RemixRequest r;
                r.caption = knowledge::engineCaption (in["style"].toString().toStdString());
                r.close = ! (bool) in["loose"];
                r.strength = in.hasProperty ("amount") ? juce::jlimit (0.0, 1.0, (double) in["amount"]) : 0.5;
                gen->remixClip (clip, r);
                return started (juce::String (skah::pro::ready() ? "The remix is being made online by Sk@H Pro (a minute or two);" : "The remix is cooking on this computer (a few minutes);") + " it lands under the original");
            }
            return error ("Unknown tool " + name);
        };
        // 0.7: new beats are real AI audio (the music engine), then an editable MIDI copy (the flip, keeping the audio)
        local->aiBeats = [] { return skah::pro::ready() || skah::MusicGen::programsPresent(); };
        local->pro = [] { return skah::pro::ready(); };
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
                if ((bool) in["wild"]) r.weirdness = 0.95;
                r.acapella = (bool) in["acapella"];
                gen->sampleToSong ((int) in["clip"], r, false);
            }
            else
            {
                acegen::SongRequest r;
                r.caption = caption;
                r.instrumental = true;
                r.seconds = (double) in["seconds"];
                r.key = in["key"].toString().toStdString();
                if ((bool) in["wild"]) r.weirdness = 0.95;
                gen->song (r);
            }
        };
        local->midiCopy = [this] {
            append ("Sk@H", "Making the editable copy: stems first, then notes on Scattah's instruments. The audio keeps playing.", theme::colour::textSecondary);
            flip->start (false, true, true);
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

        status.setFont (theme::font (12.5f));
        status.setColour (juce::Label::textColourId, theme::colour::textSecondary);
        owner.addChildComponent (chat);
        for (int i = 0; i < 6; ++i)
        {
            auto* c = smartChips.add (new Pill ({}));
            c->onClick = [this, c] { chipClicked (*c); };
            owner.addChildComponent (c);
        }

        input.setMultiLine (true, true);
        input.setReturnKeyStartsNewLine (false); // (Return sends; Shift+Return makes a new line)
        input.setFont (theme::font (17.0f));
        input.setTitle ("Message to Sk@H");
        input.setScrollbarsShown (false);
        for (const auto id : { juce::TextEditor::backgroundColourId, juce::TextEditor::outlineColourId, juce::TextEditor::focusedOutlineColourId, juce::TextEditor::shadowColourId })
            input.setColour (id, juce::Colours::transparentBlack);
        input.setColour (juce::TextEditor::textColourId, juce::Colours::white);
        input.setColour (juce::CaretComponent::caretColourId, juce::Colours::white);
        input.setTextToShowWhenEmpty ("Ask Sk@H for anything", juce::Colours::white.withAlpha (0.72f));
        input.addListener (this);
        owner.addAndMakeVisible (input);

        go.solid = true;
        go.onClick = [this] {
            if (busy() || (gen->running() && input.getText().trim().isEmpty())) { brain->stop(); local->stop(); gen->cancel(); skah::LocalMind::get().cancel(); setStatus ("Stopping after this step..."); }
            else submit();
        };
        plus.onClick = [this] { showPlusMenu(); };
        bigger.onClick = [this] {
            // the sheet when one is open, else the window being worked in (the Playlist, the Mixer...)
            if (page != Page::none) { full = ! full; owner.resized(); owner.repaint(); }
            else if (owner.onFullScreen) owner.onFullScreen();
        };
        chatPage.onClick = [this] { showPage (page == Page::chat ? Page::none : Page::chat); };
        songsPage.onClick = [this] { showPage (page == Page::songs ? Page::none : Page::songs); };
        closeSheet.onClick = [this] { showPage (Page::none); };
        for (auto* b : { &plus, &go, &bigger, &chatPage, &songsPage }) owner.addAndMakeVisible (b);
        owner.addChildComponent (closeSheet);
        // 0.9, Sk@H Studio: its songs go to the library; the project only changes when the person adds one
        skah::SongsView::Hooks h;
        h.create = [this] (acegen::SongRequest r) {
            append ("You", "Create: " + juce::String (r.caption) + (r.instrumental ? " (instrumental)" : ""), theme::colour::textPrimary);
            gen->create (std::move (r));
        };
        h.edit = [this] (const juce::File& f, acegen::EditRequest r, bool extend, const juce::String& lyrics) {
            append ("You", (extend ? "Extend \"" : "Replace a part of \"") + skah::library::read (f).title + "\"", theme::colour::textPrimary);
            gen->edit (f, std::move (r), extend, lyrics);
        };
        h.remix = [this] (const juce::File& f, acegen::RemixRequest r) {
            append ("You", "Remix \"" + skah::library::read (f).title + "\" as " + juce::String (r.caption), theme::colour::textPrimary);
            gen->remix (f, std::move (r));
        };
        h.writeLyrics = [this] (acegen::SongRequest r, std::function<void (const juce::String&, const juce::String&)> ready) { gen->writeLyrics (std::move (r), std::move (ready)); };
        h.songAround = [this] (const juce::File& f) {
            if (gen->running())
            {
                append ("Sk@H", "I'm making a song right now; ask me again when it's done.", theme::colour::textPrimary);
                return;
            }
            const auto clip = skah::placeSampleOnPlaylist (engine, f, true);
            if (clip < 0) return;
            acegen::SampleSongRequest r;
            r.caption = "a full polished song built around this, drums, bass, keys, vocals";
            r.seconds = 120.0;
            append ("You", "Build a whole song around \"" + skah::library::read (f).title + "\"", theme::colour::textPrimary);
            gen->sampleToSong (clip, r, false);
        };
        h.makeBeat = [this] (const juce::File& f) {
            if (busy())
            {
                append ("Sk@H", "I'm on something already; ask me again when it's done.", theme::colour::textPrimary);
                return;
            }
            const auto clip = skah::placeSampleOnPlaylist (engine, f, true);
            if (clip < 0) return;
            append ("You", "Make a beat from \"" + skah::library::read (f).title + "\"", theme::colour::textPrimary);
            showPage (Page::none); // (the bar says what it does)
            setBusy (true);
            local->beatAround (clip, {}, false);
        };
        h.addToSong = [this] (const juce::File& f) { addSong (f, false); };
        h.stems = [this] (const juce::File& f) { addSong (f, true); };
        h.play = [this] (const juce::File& f, double from) {
            if (f == juce::File()) engine.previewFile (f);
            else engine.previewFile (f, from, true);
        };
        h.playing = [this] { return engine.getPreviewPosition(); };
        h.doing = [this] { return gen->doing(); };
        h.progress = [this] { return gen->progress(); };
        h.waiting = [this] { return gen->waiting(); };
        h.project = [this] {
            const auto& song = engine.getSong();
            const auto k = projectkey::get (song);
            return std::pair<double, juce::String> { song.bpm, k ? juce::String (acegen::keyText (k->root, projectkey::isMinor (*k))) : juce::String() };
        };
        songs = std::make_unique<skah::SongsView> (std::move (h));
        owner.addChildComponent (*songs);
        for (const auto* s : starters)
        {
            auto* p = starterButtons.add (new Pill (s));
            p->onClick = [this, text = juce::String (s)] { input.setText (text); submit(); };
            owner.addChildComponent (p);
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
        startTimer (50); // (the live wave; the slower work below counts ticks)
        juce::MessageManager::callAsync ([this, safe = juce::Component::SafePointer<SkahPanel> (&owner)] { if (safe != nullptr) updateHandsFree(); });
    }

    // "Hey Scattah": Sk@H waits for its name while the window is open (hands-free on, its ears downloaded)
    void updateHandsFree()
    {
        if (voice == nullptr) return; // (0.7.5: no voice)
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
        ++seeTick;
        if (owner.isShowing()) moveWave();
        if (seeTick % 10 != 0) return; // (the rest: twice a second, as before)
        if (showingSettings) refreshBrainInfo();
        if (seeTick % 30 == 0 && ! showingSettings && owner.isShowing()) watchSession(); // (every 1.5 s)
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
                        "New: I make whole songs with vocals right on this Mac (\"Make a song\"), and you can drop a sample on the bar: "
                        "I'll remix it with AI, build a beat around it, chop it into pads, warp it or flip it. Say \"session view\" to perform your sections live. "
                        "Say \"check my mix\" and I'll listen and tell you what to fix; ask me to plan a whole song; turn on teach mode and I'll show you how I do it. "
                        "You can also ask me how to do anything in Scattah Studio, or to run any part of it. Everything I do can be undone (Cmd+Z).",
                theme::colour::textPrimary);
    }

    // 0.7.5: the mix engineer, with its steps in the chat and its before / after card
    void startMixLike (const juce::String& style, bool pattern, std::function<void (juce::var, juce::String)> then)
    {
        skah::mixLike (
            engine, [this] (const juce::String& n, const juce::var& in) { return tools.run (n, in); }, style, pattern,
            [this] (const juce::String& a) { setStatus (a + "..."); activity (a); },
            [this, then] (juce::var result, juce::String text, std::shared_ptr<skah::MixCard> card) {
                setStatus ({});
                if (card != nullptr) { chat.addCard (*card); mixedThisTurn = true; }
                if (then) then (result, text);
                owner.repaint();
            });
    }

    void append (const juce::String& who, const juce::String& text, juce::Colour colour, bool speakIt = true)
    {
        if (voice != nullptr && speakIt && who == "Sk@H" && colour != theme::colour::textSecondary && (spokenTurn || settings.speakAll)) voice->speak (text);
        chat.endStreaming();
        chat.add (who == "You" ? skah::ChatView::Kind::you
                  : colour == theme::colour::warning ? skah::ChatView::Kind::warning
                  : colour == theme::colour::textSecondary ? skah::ChatView::Kind::note : skah::ChatView::Kind::skah,
                  text);
        news();
    }

    // the brain's answer as it's written: one message that grows, then the final text in its place
    int streamStart = -1;
    void streamText (const juce::String& partial)
    {
        streamStart = 1;
        chat.setStreaming (partial);
        news();
    }
    void finishStream (const juce::String& text)
    {
        if (streamStart < 0) { append ("Sk@H", text, theme::colour::textPrimary); return; }
        streamText (text);
        chat.endStreaming();
        streamStart = -1;
        if (voice != nullptr && (spokenTurn || settings.speakAll)) voice->speak (text);
    }
    void endStream() { streamStart = -1; chat.endStreaming(); }

    void activity (const juce::String& what)
    {
        chat.addStep (what);
        if (turnSteps.isEmpty() || turnSteps[turnSteps.size() - 1] != what) turnSteps.add (what);
        news();
    }

    void setStatus (const juce::String& s) { if (status.getText() == s) return; status.setText (s, juce::dontSendNotification); news(); }

    // the round button: Stop while something runs, but Send as soon as there are words (1.4.2: a download was cancelled by it)
    void showGo (bool busy)
    {
        const auto cooking = busy || (gen != nullptr && gen->running() && input.getText().trim().isEmpty());
        go.setShape (cooking ? GlassButton::Shape::stop : GlassButton::Shape::send);
        go.setTooltip (cooking ? "Stop" : "Send");
    }
    bool countedBusy = false;
    void setBusy (bool busy)
    {
        if (busy != countedBusy)
        {
            workingPanels += busy ? 1 : -1;
            countedBusy = busy;
        }
        chat.getProperties().set ("working", busy);
        chat.repaint();
        showGo (busy);
        input.setReadOnly (false);
        setStatus (busy ? (useMind() || waitingForMind ? "Sk@H is thinking on this Mac..." : "Sk@H is working...")
                        : (settings.engine != "local" && skah::LocalMind::programPresent() && ! skah::LocalMind::installed()
                               ? "Quick mode: download Sk@H's brain in Settings for the full Sk@H." : ""));
        if (! busy && genStatus.isNotEmpty()) setStatus (genStatus);
        brainCta.setVisible (page == Page::chat && skah::LocalMind::programPresent() && ! skah::LocalMind::installed() && settings.engine != "local"
                             && skah::LocalMind::get().state() != skah::LocalMind::State::downloading);
        owner.resized();
    }

    bool transcriptIsJustTheGreeting() const { return ! chat.hasYou(); }

    // 0.7.5: what's an action (the rules do it now) and what wants the AI brain's thinking (questions, ideas, words)
    // "can you make me a NAV type beat?" is an order, not a question: the polite start and the "?" come off
    static juce::String asOrder (const juce::String& raw)
    {
        auto t = raw.trim().toLowerCase().trimCharactersAtEnd ("?!. ");
        for (bool again = true; again;)
        {
            again = false;
            for (auto p : { "can you ", "could you ", "can u ", "could u ", "would you ", "will you ", "please ", "pls ", "plz ", "yo ", "hey ", "sk@h ", "skah ", "bro ",
                            "i want you to ", "i want ", "i need ", "i'd like ", "id like ", "let's ", "lets ", "lemme get ", "give me ", "gimme " })
                if (t.startsWith (p)) { t = (juce::String (p).startsWith ("give") || juce::String (p).startsWith ("gimme") ? "make " : "") + t.substring ((int) std::strlen (p)).trimStart(); again = true; }
        }
        return t;
    }

    static bool looksLikeAction (const juce::String& raw)
    {
        const auto t = asOrder (raw);
        static const juce::StringArray verbs { "make", "cook", "create", "build", "produce", "give", "change", "put", "pan", "mute", "unmute", "turn", "undo", "play", "stop",
                                               "master", "mix", "flip", "chop", "another", "new", "add", "remove", "take", "check", "listen", "fix", "faster", "slower", "louder",
                                               "quieter", "swap", "switch", "transpose", "bring", "open", "autotune", "load", "set", "drop", "more", "less", "split", "warp", "slice",
                                               "generate", "remix", "extend", "arrange", "record", "export", "bounce", "clean", "tune", "sidechain", "eq", "compress", "boost", "cut" };
        const auto first = t.upToFirstOccurrenceOf (" ", false, false).removeCharacters (",.!");
        if (verbs.contains (first)) return true;
        for (auto w : { "beat", "type beat", "instrumental", "mix it", "mix this", "a/b", "808", "hats", "drums", "melody", "chords", "song" })
            if (t.contains (w)) return true;
        return false;
    }
    static bool wantsThinking (const juce::String& raw)
    {
        const auto t = raw.trim().toLowerCase();
        if (t.endsWithChar ('?') && ! looksLikeAction (raw)) return true;
        for (auto w : { "why ", "explain", "what is", "what's the", "how do", "how does", "how can", "teach me", "lyrics", "write me", "write a", "ideas", "opinion", "compare", "difference between" })
            if (t.contains (w)) return true;
        return false;
    }

    // the mic: listen, then send what was said
    void toggleTalk()
    {
        if (voice == nullptr) { input.grabKeyboardFocus(); return; } // (0.7.5: no voice)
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
        asked = text;
        turnSteps.clear();
        mixedThisTurn = false;
        append ("You", text, theme::colour::textPrimary);
        setBusy (true);
        if (useClaude())
        {
            brain->send (text, seeingForBrain, settings);
            return;
        }
        // 0.9: what the rules know for sure happens at once; everything else the AI brain thinks about
        if (useMind())
        {
            quickAsked = text;
            quickSaid.clear();
            if (local->sendIfSure (text))
            {
                if (! local->busy()) setBusy (false);
                return;
            }
            quickAsked = {};
        }
        // 0.7.5: an action ("make", "mix it like", "add", a style...) is done by the rules straight away; the AI brain is
        // for questions, ideas and writing. (On a laptop without a graphics card it can think for minutes before acting.)
        if (useMind() && looksLikeAction (text) && ! wantsThinking (text))
        {
            local->send (asOrder (text));
            if (! local->busy()) setBusy (false);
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
                    askedMind = text;
                    brainWorked = false;
                    brainAlive = false;
                    const int turn = ++mindTurn;
                    brain->send (text, seeingForBrain, mindSettings());
                    if (! brain->busy()) setBusy (false);
                    // 0.7.5: the watchdog: no word or step in 20 s, and the rules take over (it never just "thinks")
                    juce::Timer::callAfterDelay (20000, [this, safe, turn, text] {
                        if (safe == nullptr || turn != mindTurn || brainAlive || ! brain->busy()) return;
                        rulesTake = text;
                        brain->stop();
                        skah::LocalMind::get().shutdown(); // (ends the request it's stuck in; it starts again when needed)
                        append ("Sk@H", "That was taking too long on this Mac, so I'm doing it with my quick engine.", theme::colour::textSecondary);
                    });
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
        page = show ? Page::settings : Page::chat;
        setBusy (busy());
        owner.repaint();
    }

    // ---- 0.11: the bar -----------------------------------------------------------------------------------------------
    static double nowMs() { return juce::Time::getMillisecondCounterHiRes(); }

    // something was said or done: the subtitles are back
    void news()
    {
        const auto resting = ! captionShown();
        newsAt = nowMs();
        if (resting) owner.resized();
        owner.repaint();
    }
    bool captionShown() const { return page == Page::none && (busy() || nowMs() - newsAt < 16000.0 || input.hasKeyboardFocus (true) || owner.isMouseOver (true)); }

    void showPage (Page p)
    {
        if (p == Page::settings) { showSettings (true); return; }
        showingSettings = false;
        page = p;
        if (p == Page::none) full = false;
        if (p == Page::songs && songs != nullptr) songs->refresh();
        setBusy (busy());
        owner.repaint();
        if (p != Page::songs && input.isShowing()) input.grabKeyboardFocus();
    }

    void showPlusMenu()
    {
        juce::PopupMenu m;
        const juce::Component::SafePointer<SkahPanel> safe (&owner);
        const auto then = [safe] (std::function<void()> f) { return [safe, f] { if (safe != nullptr) f(); }; };
        m.addItem ("Add a sample or a song...", then ([this] { pickFiles(); }));
        m.addItem ("Flip a sample", ! busy(), false, then ([this] {
            append ("You", "Flip a sample", theme::colour::textPrimary);
            setBusy (true);
            local->send ("flip a sample");
        }));
        m.addItem ("Idea Lab: hum it, tap it, chord pads", then ([this] { IdeaLab::open (engine, 1); }));
        m.addSeparator();
        m.addItem ("New chat", ! busy(), false, then ([this] {
            brain->newChat();
            local->newChat();
            chat.clear();
            asked = {};
            turnSteps.clear();
            greet();
            setBusy (false);
        }));
        m.addItem ("Sk@H's settings...", then ([this] { showSettings (true); }));
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (plus));
    }

    void pickFiles()
    {
        sampleChooser = std::make_unique<juce::FileChooser> ("Add a sample or a song", juce::File::getSpecialLocation (juce::File::userMusicDirectory), "*.wav;*.mp3;*.aif;*.aiff;*.flac;*.ogg;*.m4a");
        const juce::Component::SafePointer<SkahPanel> safe (&owner);
        sampleChooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [safe] (const juce::FileChooser& fc) {
            if (safe != nullptr && fc.getResult() != juce::File()) safe->filesDropped ({ fc.getResult().getFullPathName() }, 0, 0);
        });
    }

    void chipClicked (Pill& c)
    {
        const auto say = c.getProperties()["say"].toString();
        if (say == "#undo")
        {
            tools.run ("undo", juce::var (new juce::DynamicObject()));
            append ("Sk@H", "Took the last change back. Undo again for the one before.", theme::colour::textPrimary);
            return;
        }
        if (say == "#ab")
        {
            const auto r = skah::compareMix (engine, "toggle");
            append ("Sk@H", r.hasProperty ("error") ? r["error"].toString() : "Playing " + r["playing"].toString() + " now.", theme::colour::textPrimary);
            return;
        }
        if (say.isEmpty() || busy()) return;
        input.setText (say);
        submit();
    }

    // the chips: what Sk@H is on, then what it did (with undo), else what fits this session
    struct Chip { juce::String label, say; Pill::Kind kind = Pill::Kind::move; };
    std::vector<Chip> moves; // (watchSession)
    std::vector<Chip> chipsNow() const
    {
        std::vector<Chip> list;
        const auto shorter = [] (const juce::String& s) { return s.length() > 34 ? s.substring (0, 32).trimEnd() + "..." : s; };
        if (busy())
        {
            const auto n = turnSteps.size();
            for (int i = juce::jmax (0, n - 3); i < n - 1; ++i) list.push_back ({ shorter (turnSteps[i]), {}, Pill::Kind::done });
            list.push_back ({ n > 0 ? shorter (turnSteps[n - 1]) : juce::String ("Thinking"), {}, Pill::Kind::running });
            return list;
        }
        if (genStatus.isNotEmpty()) list.push_back ({ genStatus, {}, Pill::Kind::running });
        if (! turnSteps.isEmpty() && nowMs() - newsAt < 60000.0)
        {
            for (int i = juce::jmax (0, turnSteps.size() - 3); i < turnSteps.size(); ++i) list.push_back ({ shorter (turnSteps[i]), {}, Pill::Kind::done });
            if (mixedThisTurn) list.push_back ({ "A/B", "#ab" });
            list.push_back ({ "Undo", "#undo" });
            return list;
        }
        for (const auto& m : moves)
            if (list.size() < 3) list.push_back (m);
        return list;
    }

    // the wave: the sound now, at rest a row of dots; a slow swell runs through it while Sk@H works
    void moveWave()
    {
        std::array<float, 2048> s;
        engine.copyScope (s.data(), (int) s.size());
        const auto same = s == scope; // (nothing new was played)
        scope = s;
        auto moved = false;
        const auto part = s.size() / wave.size();
        for (std::size_t i = 0; i < wave.size(); ++i)
        {
            auto peak = 0.0f;
            if (! same)
                for (std::size_t k = i * part; k < (i + 1) * part; ++k)
                    if (std::isfinite (s[k])) peak = juce::jmax (peak, std::abs (s[k]));
            auto want = juce::jmin (1.0f, std::pow (peak, 0.7f) * 1.15f);
            if (busy()) want = juce::jmax (want, 0.20f + 0.20f * std::sin ((float) (nowMs() / 170.0 - (double) i * 0.45)));
            const auto next = want > wave[i] ? wave[i] + (want - wave[i]) * 0.7f : wave[i] + (want - wave[i]) * 0.28f;
            if (std::abs (next - wave[i]) > 0.004f) moved = true;
            wave[i] = next;
        }
        if (moved) owner.repaint (waveArea.expanded (2));
        // 1.7.3: the whole glass reacts: the level of what is playing (fast attack, slow release); only the glass is
        // repainted, and only while the level moves
        {
            auto peak = 0.0f;
            if (! same)
                for (auto x : s)
                    if (std::isfinite (x)) peak = juce::jmax (peak, std::abs (x));
            const auto want = juce::jmin (1.0f, std::pow (peak, 0.6f));
            const auto next = want > glassPulse ? glassPulse + (want - glassPulse) * 0.6f : glassPulse * 0.86f;
            if (std::abs (next - glassPulse) > 0.012f || (next < 0.02f && glassPulse >= 0.02f))
            {
                glassPulse = next < 0.02f ? 0.0f : next;
                for (auto a : { pillArea, captionArea, sheetArea })
                    if (! a.isEmpty()) owner.repaint (a.expanded (14));
            }
        }
        if (seeTick % 2 == 0)
            for (auto* c : smartChips)
                if (c->isVisible() && c->kind == Pill::Kind::running) c->repaint();
        // the subtitles come and go
        if (const auto shown = captionShown(); shown != captionWas) { captionWas = shown; owner.resized(); owner.repaint(); }
    }
    bool captionWas = false;

    // the last answer as a headline and a line or two
    std::pair<juce::String, juce::String> subtitles() const
    {
        if (transcriptIsJustTheGreeting() && ! busy()) return { "What are we making?", "Say it in your own words, drop a sample on the bar, or start with one of these." };
        auto words = chat.lastSkah().replace ("**", "").trim();
        if (words.isEmpty()) return { busy() ? juce::String ("On it...") : juce::String(), {} };
        auto end = words.length();
        for (const auto* stop : { ". ", "\n", "! ", "? ", ": " })
            if (const auto at = words.indexOf (stop); at > 8) end = juce::jmin (end, at + (stop[0] == '\n' ? 0 : 1));
        auto head = words.substring (0, end).trim().trimCharactersAtEnd (":");
        auto rest = words.substring (end).trim().replace ("\n- ", "  \xc2\xb7  ").replaceCharacter ('\n', ' ').trimCharactersAtStart ("- ").trim();
        if (head.length() > 110) { rest = head.substring (108) + " " + rest; head = head.substring (0, 108) + "..."; }
        if (rest.length() > 230) rest = rest.substring (0, 227).trimEnd() + "...";
        return { head, rest };
    }

    void layout (juce::Rectangle<int> area)
    {
        const auto place = [] (juce::Component& c, juce::Rectangle<int> b) { c.setVisible (! b.isEmpty()); c.setBounds (b); };
        // the bar: in the foot the live visuals keep for it, else at the bottom
        auto spot = owner.barSpot != nullptr ? owner.barSpot() : juce::Rectangle<int>();
        const auto clear = owner.clearAbove != nullptr && ! spot.isEmpty() ? owner.clearAbove() : -1; // (the visuals' top: the words go over it, not on them)
        if (spot.isEmpty()) spot = area.removeFromBottom (74).reduced (20, 0);
        const auto lines = juce::jlimit (1, 6, (input.getTextHeight() + 6) / juce::jmax (12, juce::roundToInt (input.getFont().getHeight())));
        const auto height = 54 + (lines - 1) * juce::roundToInt (input.getFont().getHeight());
        const auto width = juce::jmin (880, spot.getWidth() - 24);
        pillArea = juce::Rectangle<int> (width, height).withCentre (spot.getCentre()).withBottomY (spot.getCentreY() + 27);
        {
            auto p = pillArea.reduced (8, 0);
            const auto round = [&p] (int size, bool right) {
                auto b = right ? p.removeFromRight (size) : p.removeFromLeft (size);
                return juce::Rectangle<int> (size, size).withCentre ({ b.getCentreX(), p.getBottom() - 27 });
            };
            place (plus, round (38, false));
            p.removeFromLeft (10);
            place (go, round (38, true));
            p.removeFromRight (6);
            place (bigger, round (26, true));
            p.removeFromRight (6);
            place (songsPage, round (30, true));
            p.removeFromRight (2);
            place (chatPage, round (30, true));
            p.removeFromRight (8);
            waveArea = p.getWidth() > 420 ? p.removeFromRight (160).withTrimmedTop (p.getHeight() - 54) : juce::Rectangle<int>();
            p.removeFromRight (8);
            const auto text = juce::roundToInt (input.getFont().getHeight()) * lines + 8;
            place (input, p.withSizeKeepingCentre (p.getWidth(), text));
        }
        chatPage.lit = page == Page::chat;
        songsPage.lit = page == Page::songs;
        bigger.setShape (page != Page::none ? (full ? GlassButton::Shape::shrink : GlassButton::Shape::expand)
                                            : (owner.isFullScreen != nullptr && owner.isFullScreen() ? GlassButton::Shape::shrink : GlassButton::Shape::expand));

        auto above = area.withBottom (page == Page::none && clear > 140 ? juce::jmin (clear, pillArea.getY()) - 6 : pillArea.getY() - 10);
        // the chips
        const auto caption = captionShown();
        const auto chips = page == Page::none ? (caption ? chipsNow() : std::vector<Chip>()) : page == Page::chat && (busy() || transcriptHasNews()) ? chipsNow() : std::vector<Chip>();
        auto row = chips.empty() ? juce::Rectangle<int>() : above.removeFromBottom (32).withX (pillArea.getX() + 8).withWidth (pillArea.getWidth() - 16);
        for (int i = 0; i < smartChips.size(); ++i)
        {
            auto* c = smartChips[i];
            const auto have = i < (int) chips.size();
            if (have)
            {
                const auto& chip = chips[(std::size_t) i];
                c->kind = chip.kind;
                if (c->getButtonText() != chip.label) c->setButtonText (chip.label);
                c->getProperties().set ("say", chip.say);
                c->setTooltip (chip.say.isNotEmpty() && ! chip.say.startsWithChar ('#') ? "Ask Sk@H: \"" + chip.say + "\"" : juce::String());
                c->setInterceptsMouseClicks (chip.kind == Pill::Kind::move, false);
            }
            const auto w = have ? c->idealWidth() : 0;
            place (*c, have && w <= row.getWidth() ? row.removeFromLeft (w).reduced (0, 1) : juce::Rectangle<int>());
            row.removeFromLeft (8);
        }
        if (! chips.empty()) above.removeFromBottom (10);

        // the subtitles
        captionArea = {};
        if (caption)
        {
            const auto [head, rest] = subtitles();
            if ((head.isNotEmpty() || asked.isNotEmpty()) && (busy() || ! transcriptIsJustTheGreeting())) // (before anything is asked: the moves alone)
            {
                const auto w = pillArea.getWidth();
                const auto h = 26 + (asked.isNotEmpty() ? 22 : 0) + heightOf (head, 20.0f, true, w - 36) + (rest.isNotEmpty() ? 4 + heightOf (rest, 15.0f, false, w - 36) : 0);
                captionArea = above.removeFromBottom (juce::jmin (h, above.getHeight())).withX (pillArea.getX()).withWidth (w);
            }
        }

        // the sheet
        sheetArea = {};
        if (page != Page::none)
        {
            const auto wide = page == Page::songs ? 1180 : page == Page::settings ? 760 : 900, tall = page == Page::songs ? 760 : 620;
            const auto room = area.withBottom (above.getBottom()).reduced (full ? 8 : 16, full ? 8 : 10);
            sheetArea = full ? room : juce::Rectangle<int> (juce::jmin (wide, room.getWidth()), juce::jmin (tall, room.getHeight())).withCentre ({ pillArea.getCentreX(), 0 }).withBottomY (room.getBottom());
            sheetArea = sheetArea.constrainedWithin (room);
        }
        auto r = sheetArea.reduced (14);
        const auto header = r.removeFromTop (30);
        place (closeSheet, page == Page::none ? juce::Rectangle<int>() : header.withLeft (header.getRight() - 28).withSizeKeepingCentre (28, 28));
        r.removeFromTop (8);
        settingsView.setVisible (page == Page::settings);
        if (songs != nullptr) place (*songs, page == Page::songs ? r : juce::Rectangle<int>());
        const auto start = page == Page::chat && ! busy() && transcriptIsJustTheGreeting();
        if (page == Page::chat && brainCta.isVisible()) { brainCta.setBounds (r.removeFromBottom (38).withSizeKeepingCentre (juce::jmin (460, r.getWidth()), 34)); r.removeFromBottom (6); }
        if (start)
        {
            const auto rows = (starterButtons.size() + 1) / 2;
            auto pills = r.removeFromBottom (rows * 38);
            for (int l = 0; l < rows; ++l)
            {
                auto line = pills.removeFromTop (38);
                for (int k = 0; k < 2; ++k)
                    if (auto* b = starterButtons[l * 2 + k]) place (*b, line.removeFromLeft (line.getWidth() / (k == 0 ? 2 : 1)).reduced (3, 3));
            }
            r.removeFromBottom (8);
        }
        else
            for (auto* p : starterButtons) p->setVisible (false);
        place (chat, page == Page::chat ? r : juce::Rectangle<int>());
        if (page != Page::settings) return;

        settingsView.setBounds (r);
        auto s = settingsView.getLocalBounds();
        // (what makes the music comes first)
        qualityLabel.setBounds (s.removeFromTop (22));
        qualityBox.setBounds (s.removeFromTop (32).withWidth (juce::jmin (s.getWidth(), 560)));
        musicEngineInfo.setBounds (s.removeFromTop (38));
        s.removeFromTop (8);
        engineLabel.setBounds (s.removeFromTop (22));
        engineBox.setBounds (s.removeFromTop (32).withWidth (juce::jmin (440, s.getWidth())));
        s.removeFromTop (10);
        keyHelp.setBounds (s.removeFromTop (54));
        s.removeFromTop (6);
        brainLabel.setBounds (s.removeFromTop (22));
        {
            auto line = s.removeFromTop (32);
            brainBox.setBounds (line.removeFromLeft (juce::jmin (380, line.getWidth() - 170)));
            line.removeFromLeft (8);
            brainDownload.setBounds (line.withWidth (160));
        }
        brainInfo.setBounds (s.removeFromTop (40));
        teachToggle.setBounds (s.removeFromTop (26));
        speakToggle.setVisible (false); // (0.7.5: no voice)
        handsFreeToggle.setVisible (false);
        s.removeFromTop (10);
        auto buttons = s.removeFromTop (36);
        saveSettings.setBounds (buttons.removeFromLeft (110));
        buttons.removeFromLeft (8);
        cancelSettings.setBounds (buttons.removeFromLeft (110));
    }
    bool transcriptHasNews() const { return ! turnSteps.isEmpty() || genStatus.isNotEmpty(); }

    static juce::TextLayout laidOut (const juce::String& text, float size, bool bold, float alpha, int width)
    {
        juce::AttributedString a;
        a.setWordWrap (juce::AttributedString::byWord);
        a.append (text, theme::font (size, bold), juce::Colours::white.withAlpha (alpha));
        juce::TextLayout l;
        l.createLayout (a, (float) juce::jmax (60, width));
        return l;
    }
    static int heightOf (const juce::String& text, float size, bool bold, int width) { return text.isEmpty() ? 0 : (int) std::ceil (laidOut (text, size, bold, 1.0f, width).getHeight()); }

    void paintBar (juce::Graphics& g)
    {
        if (! sheetArea.isEmpty())
        {
            paintGlass (g, sheetArea.toFloat(), 22.0f, 0.90f, 0.75f);
            auto head = sheetArea.reduced (18, 14).removeFromTop (30).toFloat();
            g.setColour (juce::Colours::white);
            g.setFont (theme::font (19.0f, true));
            const juce::String name (page == Page::songs ? "Sk@H Studio" : page == Page::settings ? "Sk@H's settings" : "Sk@H");
            const auto w = g.getCurrentFont().getStringWidthFloat (name) + 14.0f;
            g.drawText (name, head.removeFromLeft (w), juce::Justification::centredLeft);
            g.setFont (theme::font (12.5f));
            g.setColour (juce::Colours::white.withAlpha (0.6f));
            g.drawText (page == Page::chat && seeing.isNotEmpty() ? seeing : page == Page::songs ? status.getText() : juce::String(), head.withTrimmedRight (34.0f), juce::Justification::centredLeft, true);
        }
        if (! captionArea.isEmpty())
        {
            paintGlass (g, captionArea.toFloat(), 18.0f, 0.72f, 0.45f);
            auto a = captionArea.reduced (18, 13);
            const auto [head, rest] = subtitles();
            if (asked.isNotEmpty())
            {
                g.setColour (juce::Colours::white.withAlpha (0.6f));
                g.setFont (theme::font (14.0f));
                g.drawText (asked.replaceCharacter ('\n', ' '), a.removeFromTop (22), juce::Justification::topLeft, true);
            }
            if (head.isNotEmpty())
            {
                const auto l = laidOut (head, 20.0f, true, 1.0f, a.getWidth());
                l.draw (g, a.removeFromTop ((int) std::ceil (l.getHeight())).toFloat());
                a.removeFromTop (4);
            }
            if (rest.isNotEmpty()) laidOut (rest, 15.0f, false, 0.86f, a.getWidth()).draw (g, a.toFloat());
        }
        paintGlass (g, pillArea.toFloat(), juce::jmin (27.0f, (float) pillArea.getHeight() * 0.5f), 0.58f);
        if (! waveArea.isEmpty())
        {
            const auto step = (float) waveArea.getWidth() / (float) wave.size();
            g.setColour (juce::Colours::white.withAlpha (0.95f));
            for (std::size_t i = 0; i < wave.size(); ++i)
            {
                const auto h = juce::jmax (2.6f, wave[i] * 36.0f);
                g.fillRoundedRectangle (juce::Rectangle<float> (2.6f, h).withCentre ({ (float) waveArea.getX() + ((float) i + 0.5f) * step, (float) waveArea.getCentreY() }), 1.3f);
            }
        }
    }

    void textEditorTextChanged (juce::TextEditor&) override { showGo (busy()); if (input.getTextHeight() != inputHeight) { inputHeight = input.getTextHeight(); owner.resized(); owner.repaint(); } }
    int inputHeight = 0;
    void textEditorEscapeKeyPressed (juce::TextEditor&) override
    {
        if (full) { full = false; owner.resized(); owner.repaint(); }
        else if (page != Page::none) showPage (Page::none);
        else if (owner.onClose) owner.onClose();
    }

    // --- 0.7.4: Sk@H watches the session: what it sees, and the moves that fit it --------------------------------------
    void watchSession()
    {
        juce::var s;
        try { s = tools.run ("get_session", juce::var (new juce::DynamicObject())); }
        catch (...) { return; }
        const auto bpm = (double) s["bpm"];
        const auto playing = (bool) s["playing"];
        const auto* channels = s["channels"].getArray();
        const auto* patterns = s["patterns"].getArray();
        const auto* clips = s["playlist_pattern_clips"].getArray();
        const auto nChannels = channels != nullptr ? channels->size() : 0;
        auto notes = 0;
        if (patterns != nullptr)
            for (const auto& p : *patterns) notes += (int) p["notes"];
        const auto nClips = clips != nullptr ? clips->size() : 0;
        auto hasVocal = false, hasDrums = false, has808 = false;
        juce::StringArray names;
        if (channels != nullptr)
            for (const auto& c : *channels)
            {
                const auto n = c["name"].toString();
                names.add (n);
                const auto l = n.toLowerCase();
                hasVocal |= l.contains ("vocal") || l.contains ("vox") || l.contains ("voice");
                hasDrums |= l.contains ("kick") || l.contains ("snare") || l.contains ("hat") || l.contains ("drum") || l.contains ("clap");
                has808 |= l.contains ("808") || l.contains ("bass");
            }
        const auto sel = engine.getSelectedChannel();
        const auto selName = juce::isPositiveAndBelow (sel, names.size()) ? names[sel] : juce::String();
        const auto dot = juce::String::fromUTF8 ("  \xc2\xb7  ");
        seeing = juce::String (juce::roundToInt (bpm)) + " BPM" + dot + juce::String (nChannels) + " channels" + dot + juce::String (nClips) + " clips"
                 + (selName.isNotEmpty() ? dot + "on " + selName : juce::String()) + (playing ? dot + "playing" : juce::String());
        seeingForBrain = "studio right now: " + juce::String (bpm, 1) + " BPM, " + (playing ? "playing" : "stopped") + ", channels: "
                         + (names.isEmpty() ? juce::String ("none") : names.joinIntoString (", ")) + "; " + juce::String (notes) + " notes in patterns, "
                         + juce::String (nClips) + " clips on the Playlist" + (selName.isNotEmpty() ? "; selected channel: " + selName : juce::String());

        // the moves: what a producer would do next with this session
        const auto before = moves;
        moves.clear();
        if (nChannels == 0 || notes == 0)
        {
            moves.push_back ({ "Make me a beat", "make a dark melodic trap beat at 140 bpm" });
            moves.push_back ({ "Make a full song", "make a song about late nights in Toronto, dark R&B" });
            moves.push_back ({ "Flip a sample", "flip a sample" });
        }
        else
        {
            if (! hasDrums) moves.push_back ({ "Add drums", "add hard trap drums that fit this" });
            if (! has808) moves.push_back ({ "Add an 808", "add a sliding 808 that follows the chords" });
            if (selName.isNotEmpty()) moves.push_back ({ "Make it darker", "make the " + selName + " darker and more spacey" });
            moves.push_back ({ "Check my mix", "check my mix and tell me what to fix" });
            if (hasVocal) moves.push_back ({ "Wavey vocal chain", "make my vocal wavey like nav" });
            if (nClips < 3) moves.push_back ({ "Arrange a full song", "plan a full song from this with intro, hook, verse and outro" });
            moves.push_back ({ "Master it", "master it loud and clean" });
        }
        if (! std::equal (moves.begin(), moves.end(), before.begin(), before.end(), [] (const Chip& a, const Chip& b) { return a.label == b.label; })) owner.resized();
        if (page == Page::chat) owner.repaint (sheetArea.withHeight (50));
    }
};

SkahPanel::SkahPanel (AudioEngine& engine)
{
    impl = std::make_unique<Impl> (*this, engine); // (not in the list above: its greeting lays this out, and `impl` has to be empty until then)
    setMouseClickGrabsKeyboardFocus (false);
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
    setTooltip ("Sk@H: your built-in producer. Click: the bar comes and goes.");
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
        if (onClick) onClick();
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

void SkahPanel::paint (juce::Graphics& g) { if (impl != nullptr) impl->paintBar (g); }

// only the glass itself takes the mouse: everything around it is the window below
bool SkahPanel::hitTest (int x, int y)
{
    if (impl == nullptr) return false;
    if (impl->pillArea.contains (x, y) || impl->sheetArea.contains (x, y) || impl->captionArea.contains (x, y)) return true;
    for (auto* c : getChildren())
        if (c->isVisible() && c->getBounds().contains (x, y)) return true;
    return false;
}

void SkahPanel::mouseUp (const juce::MouseEvent& e)
{
    // the subtitles open the whole conversation
    if (impl != nullptr && e.mouseWasClicked() && impl->captionArea.contains (e.getPosition())) impl->showPage (Impl::Page::chat);
    else if (impl != nullptr && impl->pillArea.contains (e.getPosition())) impl->input.grabKeyboardFocus();
}

void SkahPanel::arrive()
{
    if (impl == nullptr) return;
    impl->news();
    resized();
    if (isShowing()) impl->input.grabKeyboardFocus();
}
void SkahPanel::showPageForSnapshot (int page, bool full)
{
    impl->watchSession();
    impl->full = full;
    impl->showPage ((Impl::Page) page);
    impl->newsAt = Impl::nowMs();
    for (std::size_t i = 0; i < impl->wave.size(); ++i) impl->wave[i] = 0.12f + 0.75f * std::abs (std::sin ((float) i * 0.47f) * std::cos ((float) i * 0.19f));
    resized();
}
juce::String SkahPanel::subtitlesForCheck() const { const auto [a, b] = impl->subtitles(); return a + " | " + b; }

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

} // namespace lynx

namespace lynx
{
MangoLogoButton::MangoLogoButton()
{
    mango = juce::ImageCache::getFromMemory (scattahart::scattahmango_png, scattahart::scattahmango_pngSize);
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
    setTitle ("Scattah Studio");
    setDescription ("Opens the Fruit Feature Finder");
    setHelpText ("The Fruit Feature Finder: search every plugin, sound and command");
    setTooltip ("Fruit Feature Finder: search the whole studio");
}

void MangoLogoButton::paint (juce::Graphics& g)
{
    auto area = getLocalBounds().toFloat().reduced (1.0f);
    if (isMouseOver (true))
    {
        g.setColour (theme::colour::accent.withAlpha (0.28f));
        g.fillEllipse (area.withSizeKeepingCentre (area.getWidth() * 1.1f, area.getHeight() * 0.9f));
    }
    if (mango.isValid())
    {
        g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
        g.drawImage (mango, area, juce::RectanglePlacement::centred);
    }
}

void MangoLogoButton::mouseUp (const juce::MouseEvent& e)
{
    if (e.mouseWasClicked() && getLocalBounds().contains (e.getPosition()) && onClick)
        onClick();
}
} // namespace lynx
