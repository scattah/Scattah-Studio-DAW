#include "ui/MangoFinder.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <map>
#include <set>
#include <thread>

#include "ScattahArt.h"
#include "core/EffectPresets.h"
#include "core/Instruments.h"
#include "core/LynxBanks.h"
#include "core/NativeEngines.h"
#include "core/PluginKnowledge.h"
#include "ui/PluginThumbs.h"
#include "ui/QuickPick.h"
#include "ui/Theme.h"

namespace lynx::mango
{
namespace
{
juce::Image picture() { return juce::ImageCache::getFromMemory (scattahart::scattahmango_png, scattahart::scattahmango_pngSize); }
// the mango at a height in pixels, brought down by halves (one big step frays its pattern)
juce::Image pictureAt (int high)
{
    static std::map<int, juce::Image> kept;
    high = juce::jlimit (8, 400, high);
    auto& out = kept[high];
    if (out.isValid()) return out;
    out = picture().convertedToFormat (juce::Image::ARGB);
    while (out.getHeight() / 2 >= high) out = out.rescaled (out.getWidth() / 2, out.getHeight() / 2, juce::Graphics::highResamplingQuality);
    if (out.getHeight() != high) out = out.rescaled (juce::jmax (1, out.getWidth() * high / out.getHeight()), high, juce::Graphics::highResamplingQuality);
    return out;
}
void drawMango (juce::Graphics& g, juce::Rectangle<float> where)
{
    const auto scale = juce::jmax (1.0f, (float) g.getInternalContext().getPhysicalPixelScaleFactor());
    const auto m = pictureAt (juce::roundToInt (where.getHeight() * scale));
    g.setOpacity (1.0f);
    g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
    g.drawImage (m, where, juce::RectanglePlacement::centred);
}

struct Folder
{
    const char* name;
    bool effects;
    const char* words; // a sound or an effect with one of these belongs here (the first folder that fits)
};
// (in the order they are tried; shown in this order too)
const Folder folders[] {
    { "808 & Bass", false, "808 bass sub reese log" },
    { "Drums", false, "drum drums kit kick snare clap hat hats percussion perc tabla dhol" },
    { "Bells", false, "bell bells glockenspiel musicbox celesta chime vibes marimba kalimba mallet" },
    { "Keys & Piano", false, "piano keys rhodes organ clav harpsichord wurli epiano electric" },
    { "Leads", false, "lead leads supersaw solo hook arp sequence seq" },
    { "Pads", false, "pad pads atmosphere ambient drone texture evolving soundscape" },
    { "Plucks & Guitar", false, "pluck plucks guitar harp koto banjo nylon" },
    { "Strings", false, "string strings violin cello orchestra ensemble" },
    { "Choir & Voice", false, "choir voice voices vocal vox" },
    { "Brass & Wind", false, "brass horn horns trumpet sax flute wind reed clarinet" },
    { "World", false, "santoor oud ney saz sarangi setar tar sitar bansuri rubab daf world duduk" },
    { "Sound FX", false, "fx riser noise impact sweep transition sfx" },
    { "Reverb", true, "reverb verb room hall plate reverberate convolver space" },
    { "Delay & Echo", true, "delay echo" },
    { "EQ & Filter", true, "eq equalizer equo filter wah shelf tone" },
    { "Compress & Limit", true, "compressor compress limiter limit maximizer maximus gate transient glue dynamics loudness" },
    { "Distort & Warm", true, "distortion distort overdrive drive saturation saturator fuzz clip clipper bitcrush crush crusher tape vinyl amp squeeze waveshaper warm" },
    { "Vocal", true, "vocal voice tune pitch autotune deess desser deesser formant vocoder harmony" },
    { "Movement", true, "chorus flanger phaser phase tremolo pan panner lfo ensemble rotary vibrato gross stutter glitch repeat gater" },
    { "Stereo & Tools", true, "stereo width wide meter analyser analyzer scope gain balance mono utility monitor wave" },
};
constexpr int folderCount = (int) std::size (folders);

juce::StringArray wordsOf (const juce::String& s)
{
    juce::StringArray out;
    out.addTokens (s.toLowerCase().replaceCharacters ("-_/&(),.:'\"", "           "), " ", "");
    out.removeEmptyStrings();
    return out;
}

juce::String folderFor (const juce::String& first, const juce::String& rest, bool effects)
{
    // its own category and name count before its tags
    for (const auto* text : { &first, &rest })
    {
        const auto have = wordsOf (*text);
        for (const auto& f : folders)
            if (f.effects == effects)
                for (const auto& w : wordsOf (f.words))
                    for (const auto& h : have)
                        if (h == w || (w.length() > 4 && h.contains (w)))
                            return f.name;
    }
    return effects ? "More effects" : "More sounds";
}

struct Catalog
{
    std::vector<Item> items;
    std::size_t plugins = 0; // how many the menus listed when it was made
    double looked = 0.0;
};
Catalog& catalog() { static Catalog c; return c; }

void build (AudioEngine& engine, Catalog& c)
{
    c.items.clear();
    auto& host = engine.getPluginHost();
    const auto generators = quickpick::generatorEntries (engine);
    const auto effects = quickpick::effectEntries (engine);
    std::map<InstrumentKind, std::pair<juce::String, std::string>> named; // (an engine's menu name and picture)
    for (const auto& g : generators)
    {
        if (! g.available || ! g.make || host.isHidden (g.key)) continue;
        Item i;
        i.name = quickpick::shownName (engine, g.key, g.label);
        i.kind = Kind::instrument;
        i.native = g.folder != 3;
        i.yours = ! i.native && g.manufacturer != "chokehold"; // (those come with Scattah Studio)
        i.inside = ! i.yours ? "Instrument" : (g.manufacturer.isNotEmpty() ? g.manufacturer : juce::String ("Your plugin"));
        i.group = folderFor (i.name, g.detail, false);
        i.words = (i.name + " " + g.label + " " + g.detail + " instrument synth plugin").toLowerCase();
        i.picture = g.key;
        i.makeChannel = g.make;
        if (i.native && named.count (g.kind) == 0) named[g.kind] = { i.name, g.key };
        c.items.push_back (std::move (i));
    }
    for (const auto& f : effects)
    {
        if (! f.available || ! f.make || host.isHidden (f.key)) continue;
        Item i;
        i.name = quickpick::shownName (engine, f.key, f.label);
        i.kind = Kind::effect;
        i.native = f.folder != 3;
        i.yours = ! i.native && ! f.detail.contains ("chokehold");
        i.inside = ! i.yours ? "Effect" : (f.detail.isNotEmpty() ? f.detail : juce::String ("Your plugin"));
        i.group = folderFor (i.name, f.detail, true);
        i.words = (i.name + " " + f.label + " " + f.detail + " effect plugin").toLowerCase();
        i.picture = f.key;
        i.makeEffect = f.make;
        c.items.push_back (std::move (i));
    }
    // the sounds inside the instruments
    for (const auto kind : banks::kindsWithBanks())
    {
        const auto it = named.find (kind);
        if (it == named.end()) continue; // (an engine that can't be made here)
        const auto& bank = banks::bankOf (kind);
        for (int n = 0; n < (int) bank.size(); ++n)
        {
            const auto& p = bank[(std::size_t) n];
            Item i;
            i.name = juce::String::fromUTF8 (p.name.c_str());
            i.inside = it->second.first;
            i.kind = Kind::sound;
            juce::StringArray tags;
            for (const auto& t : p.tags) tags.add (juce::String::fromUTF8 (t.c_str()));
            i.group = kind == InstrumentKind::drummer ? juce::String ("Drums") : folderFor (juce::String (p.category) + " " + i.name, tags.joinIntoString (" "), false);
            i.words = (i.name + " " + juce::String (p.category) + " " + tags.joinIntoString (" ") + " " + i.inside + " sound preset").toLowerCase();
            i.picture = it->second.second;
            i.makeChannel = [kind, n, label = p.name]() -> std::optional<ChannelDef> {
                auto fresh = natives::makeChannel (kind, flStudioAccess());
                if (! fresh) fresh = banks::defaultChannel (kind, label);
                if (! fresh) return std::nullopt;
                auto made = banks::withPreset (*fresh, n);
                if (made) made->name = label;
                return made;
            };
            c.items.push_back (std::move (i));
        }
    }
    // the presets inside the effects
    std::map<EffectKind, const quickpick::EffectEntry*> byKind;
    for (const auto& f : effects)
        if (f.available && f.make && f.folder != 3)
            if (const auto slot = f.make(); slot && byKind.count (slot->kind) == 0) byKind[slot->kind] = &f;
    for (const auto kind : presets::kindsWithFactoryPresets())
    {
        const auto it = byKind.find (kind);
        if (it == byKind.end()) continue;
        const auto plugin = quickpick::shownName (engine, it->second->key, it->second->label);
        const auto& list = presets::factory (kind);
        for (int n = 0; n < (int) list.size(); ++n)
        {
            const auto& p = list[(std::size_t) n];
            Item i;
            i.name = juce::String::fromUTF8 (p.name.c_str());
            i.inside = plugin;
            i.kind = Kind::effectPreset;
            i.group = folderFor (plugin, juce::String (p.folder) + " " + i.name, true);
            i.words = (i.name + " " + juce::String (p.folder) + " " + plugin + " effect preset").toLowerCase();
            i.picture = it->second->key;
            i.makeEffect = [kind, n, make = it->second->make]() -> std::optional<EffectSlot> {
                auto slot = make();
                const auto& all = presets::factory (kind);
                if (! slot || n >= (int) all.size()) return slot;
                slot->params = presets::apply (kind, all[(std::size_t) n]);
                if (presets::savesState (kind) && ! all[(std::size_t) n].state.empty()) slot->state = all[(std::size_t) n].state;
                return slot;
            };
            c.items.push_back (std::move (i));
        }
    }
    std::stable_sort (c.items.begin(), c.items.end(), [] (const Item& a, const Item& b) {
        if (a.yours != b.yours) return a.yours;
        if (a.native != b.native) return a.native; // (what the person installed comes first)
        if (a.kind != b.kind) return (int) a.kind < (int) b.kind;
        return a.name.compareNatural (b.name) < 0;
    });
    c.plugins = generators.size() + effects.size();
}

// what people type, and what the sounds are called here
const std::pair<const char*, const char*> same[] { { "electric piano", "rhodes" }, { "e piano", "rhodes" }, { "music box", "musicbox" }, { "steel drum", "steeldrum" }, { "steelpan", "steeldrum" },
    { "glockenspiel", "bell" }, { "vibraphone", "vibes" }, { "trumpet", "brass" }, { "horns", "brass" }, { "violin", "strings" }, { "orchestra", "strings" }, { "vocals", "vocal" }, { "voices", "choir" },
    { "bansuri", "flute" }, { "santur", "santoor" }, { "super saw", "supersaw" }, { "equaliser", "eq" }, { "equalizer", "eq" }, { "autotune", "tune" }, { "auto tune", "tune" }, { "echo", "delay" },
    { "loud", "limiter" }, { "louder", "limiter" }, { "wider", "stereo" }, { "wide", "stereo" }, { "warmth", "saturation" }, { "lofi", "lo fi" }, { "lo-fi", "lo fi" }, { "space", "reverb" } };

// how well one word fits an item (0 = it doesn't)
int fit (const Item& i, const juce::String& lowName, const juce::String& w)
{
    if (lowName == w) return 60;
    if (lowName.startsWith (w)) return 40;
    if ((" " + lowName).contains (" " + w)) return 30;
    if ((" " + i.inside.toLowerCase()).contains (" " + w)) return 18;
    if (i.group.toLowerCase().contains (w)) return 14;
    if ((" " + i.words).contains (" " + w)) return 10;
    if (w.length() > 3 && i.words.contains (w)) return 5;
    return 0;
}

std::vector<const Item*> ranked (const std::vector<Item>& items, const juce::StringArray& words, int limit, bool everyWord)
{
    std::vector<std::pair<int, const Item*>> hits;
    for (const auto& i : items)
    {
        const auto low = i.name.toLowerCase();
        int score = low == words.joinIntoString (" ") ? 100 : 0, matched = 0;
        for (const auto& w : words)
        {
            const auto s = fit (i, low, w);
            matched += s > 0 ? 1 : 0;
            score += s;
        }
        if (matched == 0 || (everyWord && matched < words.size())) continue;
        score += matched * 20 + (i.yours ? 12 : 0) + (i.kind == Kind::instrument || i.kind == Kind::effect ? 6 : 0);
        hits.push_back ({ score, &i });
    }
    std::stable_sort (hits.begin(), hits.end(), [] (const auto& a, const auto& b) { return a.first > b.first; });
    std::vector<const Item*> out;
    for (const auto& h : hits)
        if ((int) out.size() < limit) out.push_back (h.second);
    return out;
}
} // namespace

const std::vector<Item>& all (AudioEngine& engine)
{
    auto& c = catalog();
    const auto now = juce::Time::getMillisecondCounterHiRes();
    if (c.items.empty()) build (engine, c);
    else if (now - c.looked > 4000.0 && quickpick::generatorEntries (engine).size() + quickpick::effectEntries (engine).size() != c.plugins)
        build (engine, c); // (a scan found or lost some)
    c.looked = now;
    return c.items;
}

Found find (AudioEngine& engine, const juce::String& text, int limit)
{
    Found out;
    const auto& items = all (engine);
    auto asked = " " + wordsOf (text).joinIntoString (" ") + " ";
    if (asked.trim().isEmpty()) return out;
    auto words = wordsOf (asked);
    // the words that only join the others
    if (words.size() > 1)
        for (const auto* w : { "a", "an", "the", "some", "something", "find", "me", "for", "my", "like", "with", "want", "need", "that", "sounds", "sound", "of", "to", "in", "is", "i", "please", "get" })
            if (words.size() > 1) words.removeString (w);
    out.items = ranked (items, words, limit, true);
    // a plugin people know, by its name: the installed one if it is here, else what does its job
    if (const auto* known = plugins::find (asked.trim().toStdString()); known != nullptr && (! known->ordinary || out.items.empty()))
    {
        const auto title = juce::String::fromUTF8 (known->name);
        const auto plain = [] (const juce::String& x) { return x.toLowerCase().retainCharacters ("abcdefghijklmnopqrstuvwxyz0123456789"); };
        std::vector<const Item*> yours;
        for (const auto& i : items)
            if (i.yours)
                for (const auto* a : known->aliases)
                    if (juce::String (a).length() > 2 && plain (i.name).startsWith (plain (a))) { yours.push_back (&i); break; }
        if (! yours.empty())
        {
            for (const auto* i : out.items)
                if (std::find (yours.begin(), yours.end(), i) == yours.end()) yours.push_back (i);
            out.items = std::move (yours);
        }
        else
        {
            std::vector<const Item*> jobs;
            const auto add = [&jobs] (const std::vector<const Item*>& more, int most) {
                for (const auto* i : more)
                    if (most > 0 && std::find (jobs.begin(), jobs.end(), i) == jobs.end()) { jobs.push_back (i); --most; }
            };
            if (known->instrument)
                for (const auto* s : known->sounds)
                {
                    std::vector<const Item*> some;
                    for (const auto* i : ranked (items, wordsOf (s), 60, false))
                        if (i->kind == Kind::sound) some.push_back (i);
                    add (some, 12);
                }
            else if (*known->effect != 0)
            {
                std::vector<const Item*> some;
                for (const auto* i : ranked (items, wordsOf (known->effect), 60, true))
                    if (i->isEffect()) some.push_back (i);
                add (some, 40);
            }
            if (! jobs.empty())
            {
                out.note = title + (known->instrument ? " isn't on this Mac. These sounds do its job:" : " isn't on this Mac. These do its job:");
                add (out.items, limit);
                out.items = std::move (jobs);
                return out;
            }
        }
    }
    if (out.items.size() < 24)
    {
        auto meant = asked;
        for (const auto& [from, to] : same) meant = meant.replace (" " + juce::String (from) + " ", " " + juce::String (to) + " ");
        const auto merge = [&out, limit] (const std::vector<const Item*>& more) {
            for (const auto* i : more)
                if ((int) out.items.size() < limit && std::find (out.items.begin(), out.items.end(), i) == out.items.end()) out.items.push_back (i);
        };
        auto other = wordsOf (meant);
        for (const auto* w : { "a", "an", "the", "for", "my", "like", "with", "sound", "sounds", "of" })
            if (other.size() > 1) other.removeString (w);
        if (meant != asked) merge (ranked (items, other, limit, true));
        const auto exact = out.items.size();
        merge (ranked (items, other, 60, false)); // (and the nearest there is, after them)
        if (exact == 0 && ! out.items.empty()) out.note = "Nothing by exactly those words. The closest:";
    }
    return out;
}

bool load (const Item& item, const Targets& targets)
{
    if (item.makeChannel)
    {
        if (auto c = item.makeChannel(); c && targets.addInstrument) { targets.addInstrument (std::move (*c)); return true; }
    }
    else if (item.makeEffect)
        if (auto s = item.makeEffect(); s && targets.addEffect) { targets.addEffect (std::move (*s)); return true; }
    return false;
}

void hear (AudioEngine& engine, const Item& item)
{
    static std::atomic<int> latest { 0 };
    const auto ticket = ++latest;
    if (! item.native || ! item.makeChannel) return;
    auto made = item.makeChannel();
    if (! made) return;
    const auto key = item.group == "808 & Bass" ? 36 : 60;
    std::thread ([&engine, c = std::move (*made), key, ticket] {
        auto play = makeInstrument (c.instrument);
        if (play == nullptr || ticket != latest.load()) return;
        constexpr double rate = 48000.0;
        play->prepare (rate);
        play->configure (c, 120.0);
        auto sample = std::make_shared<SampleData>();
        sample->sampleRate = rate;
        const auto total = (int) (rate * 1.8), held = (int) (rate * 0.8);
        sample->left.assign ((std::size_t) total, 0.0f);
        sample->right.assign ((std::size_t) total, 0.0f);
        play->noteOn (key, 0.8f);
        for (int at = 0; at < total; at += 256)
        {
            if (at >= held && at - 256 < held) play->noteOff (key);
            play->render (sample->left.data() + at, sample->right.data() + at, std::min (256, total - at), 1.0f, 1.0f);
        }
        float top = 0.0f;
        for (const auto* side : { &sample->left, &sample->right })
            for (const auto v : *side) top = std::max (top, std::abs (v));
        if (! std::isfinite (top) || top < 1.0e-4f) return;
        for (auto* side : { &sample->left, &sample->right })
            for (int n = 0; n < total; ++n) (*side)[(std::size_t) n] *= 0.6f / top * std::min (1.0f, (float) (total - n) / 9600.0f);
        juce::MessageManager::callAsync ([&engine, sample, ticket] { if (ticket == latest.load()) engine.previewSample (sample); });
    }).detach();
}

juce::Image blurred (const juce::Image& source)
{
    if (! source.isValid()) return {};
    // small, softened, and stretched back: the same as a wide blur, in a few milliseconds
    const auto w = juce::jmax (8, source.getWidth() / 10), h = juce::jmax (8, source.getHeight() / 10);
    auto small = source.rescaled (w, h, juce::Graphics::mediumResamplingQuality).convertedToFormat (juce::Image::RGB);
    juce::ImageConvolutionKernel soft (7);
    soft.createGaussianBlur (2.4f);
    auto out = small.createCopy();
    soft.applyToImage (out, small, small.getBounds());
    return out;
}

// ---- the mango ----------------------------------------------------------------------------------------------------------
Button::Button()
{
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
    setTitle ("Mango finder");
    setTooltip ("Mango finder: every plugin and every sound you have");
}

void Button::timerCallback()
{
    const auto want = isMouseOver (true) ? 1.0f : 0.0f;
    lift += (want - lift) * 0.18f;
    phase += 0.09f;
    if (want == 0.0f && lift < 0.004f) { lift = 0.0f; stopTimer(); }
    repaint();
}

void Button::paint (juce::Graphics& g)
{
    const auto b = getLocalBounds().toFloat();
    const auto c = b.getCentre();
    if (lift > 0.0f)
    {
        juce::ColourGradient glow (juce::Colour (0xff39ff7a).withAlpha (0.42f * lift), c, juce::Colour (0x0039ff7a), c.translated (b.getHeight() * 0.62f, 0.0f), true);
        g.setGradientFill (glow);
        g.fillEllipse (b.expanded (6.0f));
    }
    const auto m = pictureAt (juce::roundToInt (b.getHeight() * juce::jmax (1.0f, (float) g.getInternalContext().getPhysicalPixelScaleFactor())));
    if (! m.isValid()) return;
    const auto side = b.getHeight() * (0.88f + 0.12f * lift), k = side / (float) m.getHeight();
    g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
    g.drawImageTransformed (m, juce::AffineTransform::translation (-(float) m.getWidth() * 0.5f, -(float) m.getHeight() * 0.5f)
                                   .scaled (k)
                                   .rotated (lift * 0.16f * std::sin (phase))
                                   .translated (c.x, c.y));
}

// ---- the finder ---------------------------------------------------------------------------------------------------------
namespace
{
juce::Colour colourOf (const Item& i)
{
    switch (i.kind)
    {
        case Kind::instrument: return juce::Colour (0xffff3b58);
        case Kind::sound: return juce::Colour (0xffffb02a);
        case Kind::effect: return juce::Colour (0xff2aa8ff);
        default: return juce::Colour (0xff39e08a);
    }
}
juce::String kindOf (const Item& i)
{
    if (i.yours) return i.isEffect() ? "Your effect" : "Your instrument";
    return i.kind == Kind::instrument ? "Instrument" : i.kind == Kind::sound ? "Sound" : i.kind == Kind::effect ? "Effect" : "Effect preset";
}

class Finder final : public juce::Component, private juce::TextEditor::Listener, private juce::Timer
{
public:
    Finder (AudioEngine& e, Targets t, const juce::Image& back, const juce::String& text) : engine (e), targets (std::move (t)), behind (blurred (back))
    {
        setOpaque (true);
        setWantsKeyboardFocus (true);
        setTitle ("Mango finder");
        for (const auto& i : all (engine)) ++counts[i.group];
        for (const auto& i : all (engine))
        {
            if (i.yours) ++counts["*yours"];
            ++counts[i.kind == Kind::instrument ? "*instruments" : i.kind == Kind::sound ? "*sounds" : i.kind == Kind::effect ? "*effects" : "*presets"];
        }
        rail.push_back ({ "Everything", "" });
        if (counts["*yours"] > 0) rail.push_back ({ "Your plugins", "*yours" });
        rail.push_back ({ "Instruments", "*instruments" });
        rail.push_back ({ "Effects", "*effects" });
        rail.push_back ({ "SOUNDS", "-" });
        for (const auto& f : folders)
            if (! f.effects && counts[f.name] > 0) rail.push_back ({ f.name, f.name });
        rail.push_back ({ "EFFECTS", "-" });
        for (const auto& f : folders)
            if (f.effects && counts[f.name] > 0) rail.push_back ({ f.name, f.name });
        for (const auto* more : { "More sounds", "More effects" })
            if (counts[more] > 0) rail.push_back ({ more, more });

        input.setFont (theme::font (20.0f));
        input.setTextToShowWhenEmpty ("Search every plugin and sound: dark bell, 808, Serum, wide reverb...", juce::Colours::white.withAlpha (0.5f));
        input.setColour (juce::TextEditor::backgroundColourId, juce::Colours::transparentBlack);
        input.setColour (juce::TextEditor::outlineColourId, juce::Colours::transparentBlack);
        input.setColour (juce::TextEditor::focusedOutlineColourId, juce::Colours::transparentBlack);
        input.setColour (juce::TextEditor::textColourId, juce::Colours::white);
        input.setText (text, juce::dontSendNotification);
        input.addListener (this);
        input.setEscapeAndReturnKeysConsumed (false);
        addAndMakeVisible (input);
        addAndMakeVisible (view);
        view.setViewedComponent (&grid, false);
        view.setScrollBarsShown (true, false);
        addAndMakeVisible (railView);
        railView.setViewedComponent (&side, false);
        railView.setScrollBarsShown (true, false);
        railView.setScrollBarThickness (6);
        pluginthumbs::ensureRendering();
        refresh();
        startTimerHz (4); // (the pictures that are still being drawn)
    }
    ~Finder() override { workers.removeAllJobs (true, 3000); }

    void visibilityChanged() override { if (isShowing()) input.grabKeyboardFocus(); }
    void parentHierarchyChanged() override
    {
        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<Finder> (this)] { if (safe != nullptr && safe->isShowing()) safe->input.grabKeyboardFocus(); });
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colour (0xff0b0710));
        if (behind.isValid())
        {
            g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
            g.drawImage (behind, getLocalBounds().toFloat(), juce::RectanglePlacement::stretchToFit);
        }
        g.fillAll (juce::Colour (0x960c0812));
        const auto b = box().toFloat();
        g.setColour (juce::Colour (0x26ffffff));
        g.fillRoundedRectangle (b, b.getHeight() * 0.5f);
        g.setColour (juce::Colours::white.withAlpha (input.hasKeyboardFocus (true) ? 0.75f : 0.35f));
        g.drawRoundedRectangle (b.reduced (0.75f), b.getHeight() * 0.5f, 1.5f);
        g.setColour (juce::Colours::white.withAlpha (0.8f));
        const auto lens = juce::Rectangle<float> (14.0f, 14.0f).withCentre ({ b.getX() + 26.0f, b.getCentreY() - 1.5f });
        g.drawEllipse (lens, 2.0f);
        g.drawLine ({ lens.getRight() - 1.5f, lens.getBottom() - 1.5f, lens.getRight() + 4.5f, lens.getBottom() + 4.5f }, 2.4f);
        drawMango (g, juce::Rectangle<float> ((float) margin, 12.0f, (float) railWidth, 96.0f));
        g.setFont (theme::font (13.0f));
        g.setColour (juce::Colours::white.withAlpha (0.72f));
        g.drawText (message(), heading(), juce::Justification::centredLeft, true);
        // close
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
        const auto b = box();
        input.setBounds (b.withTrimmedLeft (46).withTrimmedRight (18).withSizeKeepingCentre (b.getWidth() - 64, 30).translated (14, 0));
        const auto top = 132;
        railView.setBounds (margin, top - 16, railWidth, getHeight() - top + 4);
        side.setSize (railWidth - 8, (int) rail.size() * railRow + 12);
        view.setBounds (margin + railWidth + 18, top, getWidth() - margin * 2 - railWidth - 18, getHeight() - top - 12);
        layout();
    }

    bool keyPressed (const juce::KeyPress& key) override
    {
        if (key == juce::KeyPress::escapeKey) { leave(); return true; }
        if (key == juce::KeyPress::returnKey) { take (chosen); return true; }
        const auto step = key == juce::KeyPress::downKey ? columns : key == juce::KeyPress::upKey ? -columns : 0;
        if (step != 0)
        {
            chosen = juce::jlimit (0, juce::jmax (0, (int) shown.size() - 1), chosen + step);
            const auto r = cell (chosen);
            if (r.getY() < view.getViewPositionY()) view.setViewPosition (0, r.getY() - 8);
            else if (r.getBottom() > view.getViewPositionY() + view.getHeight()) view.setViewPosition (0, r.getBottom() - view.getHeight() + 8);
            grid.repaint();
            return true;
        }
        return true; // (the studio behind keeps still)
    }
    void mouseMove (const juce::MouseEvent&) override { repaint (closeBox()); }
    void mouseUp (const juce::MouseEvent& e) override { if (closeBox().contains (e.getPosition())) leave(); }

private:
    static constexpr int margin = 26, railWidth = 184, railRow = 28, cardWidth = 196, cardHeight = 142, gap = 12;
    struct Line { juce::String name, group; };

    juce::Rectangle<int> box() const { return { margin + railWidth + 18, 34, juce::jmin (820, getWidth() - margin * 2 - railWidth - 18 - 64), 50 }; }
    juce::Rectangle<int> heading() const { return { margin + railWidth + 22, 96, getWidth() - margin * 2 - railWidth - 30, 24 }; }
    juce::Rectangle<int> closeBox() const { return { getWidth() - margin - 38, 40, 38, 38 }; }
    juce::String message() const
    {
        if (note.isNotEmpty()) return note;
        if (shown.empty()) return "Nothing by that name. Try what it sounds like: warm pad, plucked, punchy kick.";
        return juce::String ((int) shown.size()) + (shown.size() == 1 ? " match" : " to choose from") + ". Click a sound to hear it, double-click to load it.";
    }

    void refresh()
    {
        const auto text = input.getText().trim();
        shown.clear();
        note = {};
        std::vector<const Item*> from;
        if (text.isNotEmpty())
        {
            auto f = find (engine, text, 600);
            from = std::move (f.items);
            note = f.note;
        }
        else
            for (const auto& i : all (engine)) from.push_back (&i);
        for (const auto* i : from)
            if (group.isEmpty() || group == i->group || (group == "*yours" && i->yours) || (group == "*instruments" && i->kind == Kind::instrument) || (group == "*effects" && i->kind == Kind::effect))
                shown.push_back (i);
        chosen = 0;
        view.setViewPosition (0, 0);
        layout();
        repaint();
    }
    void layout()
    {
        const auto w = juce::jmax (cardWidth, view.getWidth() - 12);
        columns = juce::jmax (1, (w + gap) / (cardWidth + gap));
        const auto rows = ((int) shown.size() + columns - 1) / columns;
        grid.setSize (w, juce::jmax (view.getHeight(), rows * (cardHeight + gap)));
        grid.repaint();
    }
    juce::Rectangle<int> cell (int i) const
    {
        const auto w = (grid.getWidth() - gap * (columns - 1)) / columns;
        return { (i % columns) * (w + gap), (i / columns) * (cardHeight + gap), w, cardHeight };
    }
    int cardAt (juce::Point<int> p) const
    {
        for (int i = juce::jmax (0, p.y / (cardHeight + gap) * columns); i < juce::jmin ((int) shown.size(), (p.y / (cardHeight + gap) + 1) * columns); ++i)
            if (cell (i).contains (p)) return i;
        return -1;
    }
    void take (int i)
    {
        if (! juce::isPositiveAndBelow (i, (int) shown.size())) return;
        const auto item = *shown[(std::size_t) i];
        const auto to = targets;
        if (! load (item, to)) { note = item.name + " can't load on this Mac."; repaint(); return; }
        if (to.close) to.close(); // (this window is gone after it)
    }
    void leave() { if (const auto close = targets.close) close(); }
    void textEditorTextChanged (juce::TextEditor&) override { refresh(); }
    void textEditorReturnKeyPressed (juce::TextEditor&) override { take (chosen); }
    void textEditorEscapeKeyPressed (juce::TextEditor&) override
    {
        if (input.isEmpty()) leave();
        else { input.clear(); refresh(); }
    }
    void timerCallback() override { if (missing) { missing = false; looked.clear(); grid.repaint(); } }

    // a plugin's picture, read away from the screen's thread
    juce::Image thumb (const Item& i)
    {
        if (const auto it = thumbs.find (i.picture); it != thumbs.end()) return it->second;
        if (looked.insert (i.picture).second)
        {
            const auto file = pluginthumbs::fileFor (i.picture, i.native);
            workers.addJob ([safe = juce::Component::SafePointer<Finder> (this), file, key = i.picture] {
                auto image = juce::ImageFileFormat::loadFrom (file);
                juce::MessageManager::callAsync ([safe, image, key] {
                    if (safe == nullptr) return;
                    if (image.isValid()) { safe->thumbs[key] = image; safe->grid.repaint(); }
                    else safe->missing = true;
                });
            });
        }
        return {};
    }

    struct Grid final : juce::Component
    {
        explicit Grid (Finder& f) : finder (f) {}
        void paint (juce::Graphics& g) override
        {
            const auto clip = g.getClipBounds();
            const auto from = juce::jmax (0, clip.getY() / (cardHeight + gap) * finder.columns);
            for (int i = from; i < (int) finder.shown.size(); ++i)
            {
                const auto r = finder.cell (i);
                if (r.getY() > clip.getBottom()) break;
                finder.paintCard (g, r.toFloat(), *finder.shown[(std::size_t) i], i == finder.chosen, i == over);
            }
        }
        void mouseMove (const juce::MouseEvent& e) override
        {
            if (const auto o = finder.cardAt (e.getPosition()); o != over) { over = o; repaint(); }
            setMouseCursor (over >= 0 ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
        }
        void mouseExit (const juce::MouseEvent&) override { over = -1; repaint(); }
        void mouseDown (const juce::MouseEvent& e) override { if (const auto i = finder.cardAt (e.getPosition()); i >= 0) { finder.chosen = i; repaint(); if (! plus (finder.cell (i).toFloat()).contains (e.position) && e.getNumberOfClicks() == 1) hear (finder.engine, *finder.shown[(std::size_t) i]); } }
        void mouseUp (const juce::MouseEvent& e) override
        {
            // the round + of the card under the mouse loads at once
            if (const auto i = finder.cardAt (e.getPosition()); i >= 0 && plus (finder.cell (i).toFloat()).contains (e.position)) finder.takeLater (i);
        }
        void mouseDoubleClick (const juce::MouseEvent& e) override { if (const auto i = finder.cardAt (e.getPosition()); i >= 0) finder.takeLater (i); }
        static juce::Rectangle<float> plus (juce::Rectangle<float> r) { return { r.getRight() - 38.0f, r.getY() + 8.0f, 30.0f, 30.0f }; }
        Finder& finder;
        int over = -1;
    };
    struct Side final : juce::Component
    {
        explicit Side (Finder& f) : finder (f) {}
        void paint (juce::Graphics& g) override
        {
            for (int i = 0; i < (int) finder.rail.size(); ++i)
            {
                const auto& l = finder.rail[(std::size_t) i];
                const auto r = juce::Rectangle<int> (0, i * railRow, getWidth(), railRow).reduced (0, 1).toFloat();
                if (l.group == "-")
                {
                    g.setFont (theme::font (11.0f, true));
                    g.setColour (juce::Colours::white.withAlpha (0.45f));
                    g.drawText (l.name, r.withTrimmedLeft (12.0f).withTrimmedTop (8.0f), juce::Justification::centredLeft, false);
                    continue;
                }
                const auto on = finder.group == l.group;
                if (on || i == over)
                {
                    g.setColour (on ? juce::Colour (0xffe01f42) : juce::Colours::white.withAlpha (0.12f));
                    g.fillRoundedRectangle (r, 8.0f);
                }
                g.setFont (theme::font (13.5f, on));
                g.setColour (juce::Colours::white.withAlpha (on ? 1.0f : 0.86f));
                g.drawText (l.name, r.withTrimmedLeft (12.0f).withTrimmedRight (44.0f), juce::Justification::centredLeft, true);
                g.setFont (theme::font (11.0f));
                g.setColour (juce::Colours::white.withAlpha (on ? 0.9f : 0.5f));
                const auto n = l.group.isEmpty() ? (int) all (finder.engine).size() : finder.counts[l.group];
                g.drawText (juce::String (n), r.withTrimmedRight (10.0f), juce::Justification::centredRight, false);
            }
        }
        int rowAt (const juce::MouseEvent& e) const
        {
            const auto i = e.y / railRow;
            return juce::isPositiveAndBelow (i, (int) finder.rail.size()) && finder.rail[(std::size_t) i].group != "-" ? i : -1;
        }
        void mouseMove (const juce::MouseEvent& e) override { if (const auto o = rowAt (e); o != over) { over = o; repaint(); } }
        void mouseExit (const juce::MouseEvent&) override { over = -1; repaint(); }
        void mouseUp (const juce::MouseEvent& e) override { if (const auto i = rowAt (e); i >= 0) { finder.group = finder.rail[(std::size_t) i].group; finder.refresh(); repaint(); } }
        Finder& finder;
        int over = -1;
    };
    void takeLater (int i) { juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<Finder> (this), i] { if (safe != nullptr) safe->take (i); }); }

    void paintCard (juce::Graphics& g, juce::Rectangle<float> r, const Item& i, bool on, bool hover)
    {
        const auto colour = colourOf (i);
        g.setColour (juce::Colour (hover ? 0xf0281d33 : 0xdc1a1322));
        g.fillRoundedRectangle (r, 12.0f);
        auto art = r.reduced (6.0f).withHeight (84.0f);
        g.setColour (juce::Colour (0xff0d0912));
        g.fillRoundedRectangle (art, 8.0f);
        if (const auto t = thumb (i); t.isValid())
        {
            juce::Graphics::ScopedSaveState s (g);
            juce::Path p;
            p.addRoundedRectangle (art, 8.0f);
            g.reduceClipRegion (p);
            g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
            g.drawImage (t, art, juce::RectanglePlacement::centred);
        }
        else
        {
            g.setColour (colour.withAlpha (0.75f));
            g.setFont (theme::font (30.0f, true));
            g.drawText (i.name.substring (0, 1).toUpperCase(), art, juce::Justification::centred, false);
        }
        auto text = r.withTrimmedTop (94.0f).reduced (10.0f, 0.0f);
        g.setFont (theme::font (14.0f, true));
        g.setColour (juce::Colours::white);
        g.drawText (i.name, text.removeFromTop (20.0f), juce::Justification::centredLeft, true);
        const auto dot = juce::Rectangle<float> (7.0f, 7.0f).withCentre ({ text.getX() + 3.5f, text.getY() + 9.0f });
        g.setColour (colour);
        g.fillEllipse (dot);
        g.setFont (theme::font (11.5f));
        g.setColour (juce::Colours::white.withAlpha (0.7f));
        const auto inside = i.kind == Kind::sound || i.kind == Kind::effectPreset;
        g.drawText (inside ? kindOf (i) + " in " + i.inside : ! i.yours ? kindOf (i) : kindOf (i) + (i.inside.isNotEmpty() ? ", " + i.inside : juce::String()),
                    text.removeFromTop (18.0f).withTrimmedLeft (13.0f), juce::Justification::centredLeft, true);
        if (on || hover)
        {
            g.setColour (on ? colour : juce::Colours::white.withAlpha (0.4f));
            g.drawRoundedRectangle (r.reduced (1.0f), 12.0f, on ? 2.0f : 1.2f);
        }
        if (hover)
        {
            const auto p = Grid::plus (r);
            g.setColour (juce::Colour (0xffe01f42));
            g.fillEllipse (p);
            g.setColour (juce::Colours::white);
            g.drawLine ({ p.getCentreX() - 6.0f, p.getCentreY(), p.getCentreX() + 6.0f, p.getCentreY() }, 2.2f);
            g.drawLine ({ p.getCentreX(), p.getCentreY() - 6.0f, p.getCentreX(), p.getCentreY() + 6.0f }, 2.2f);
        }
    }

    AudioEngine& engine;
    Targets targets;
    juce::Image behind;
    juce::TextEditor input;
    std::vector<Line> rail;
    std::map<juce::String, int> counts;
    juce::String group, note;
    std::vector<const Item*> shown;
    int chosen = 0, columns = 1;
    std::map<std::string, juce::Image> thumbs;
    std::set<std::string> looked;
    bool missing = false;
    Grid grid { *this };
    Side side { *this };
    juce::Viewport view, railView;
    juce::ThreadPool workers { 1 };
};
} // namespace

std::unique_ptr<juce::Component> makeFinder (AudioEngine& engine, Targets targets, const juce::Image& behind, const juce::String& text)
{
    return std::make_unique<Finder> (engine, std::move (targets), behind, text);
}

// ---- the Browser's box --------------------------------------------------------------------------------------------------
Box::Box (AudioEngine& e) : engine (e)
{
    input.setFont (theme::font (13.0f));
    input.setTextToShowWhenEmpty ("Find any plugin or sound", juce::Colours::white.withAlpha (0.55f));
    for (const auto id : { juce::TextEditor::backgroundColourId, juce::TextEditor::outlineColourId, juce::TextEditor::focusedOutlineColourId })
        input.setColour (id, juce::Colours::transparentBlack);
    input.addListener (this);
    input.setEscapeAndReturnKeysConsumed (true);
    input.setTitle ("Find any plugin or sound");
    addAndMakeVisible (input);
}

int Box::rowsShown() const { return juce::jmax (0, (getHeight() - boxHeight) / rowHeight); }
int Box::wantedHeight (int most) const
{
    if (input.getText().trim().isEmpty()) return boxHeight;
    const auto rows = juce::jmin (7, (int) found.items.size()) + 1; // (and "See everything")
    return boxHeight + rowHeight * juce::jlimit (1, juce::jmax (1, (most - boxHeight) / rowHeight), rows);
}
void Box::setText (const juce::String& text) { input.setText (text, true); textEditorTextChanged (input); }

void Box::resized() { input.setBounds (getLocalBounds().removeFromBottom (boxHeight).reduced (4, 5).withTrimmedLeft (28).withTrimmedRight (6).translated (0, 1)); }

void Box::paint (juce::Graphics& g)
{
    const auto rows = rowsShown();
    if (rows > 0)
    {
        g.setColour (juce::Colour (0xf5160f1d));
        g.fillRoundedRectangle (getLocalBounds().toFloat().reduced (2.0f, 1.0f), 12.0f);
        for (int k = 0; k < rows; ++k)
        {
            const auto r = juce::Rectangle<int> (4, k * rowHeight + 3, getWidth() - 8, rowHeight - 2).toFloat();
            if (k == over || (over < 0 && k == 0 && ! found.items.empty()))
            {
                g.setColour (juce::Colours::white.withAlpha (k == over ? 0.16f : 0.08f));
                g.fillRoundedRectangle (r, 8.0f);
            }
            auto t = r.reduced (9.0f, 0.0f);
            if (k == rows - 1)
            {
                g.setFont (theme::font (12.0f, true));
                g.setColour (juce::Colour (0xffff6f85));
                const auto count = juce::String ((int) found.items.size());
                const auto missing = found.note.upToFirstOccurrenceOf (" isn't", false, false);
                g.drawText (found.items.empty() ? "Nothing yet. Open the finder" : missing != found.note ? "No " + missing + " here. See all " + count + " like it" : "See all " + count + " in the finder", t, juce::Justification::centredLeft, true);
                continue;
            }
            const auto& i = *found.items[(std::size_t) k];
            g.setColour (colourOf (i));
            g.fillEllipse (juce::Rectangle<float> (7.0f, 7.0f).withCentre ({ t.getX() + 3.5f, t.getY() + 10.0f }));
            t.removeFromLeft (14.0f);
            g.setColour (juce::Colours::white);
            g.setFont (theme::font (12.5f, true));
            g.drawText (i.name, t.removeFromTop (18.0f), juce::Justification::centredLeft, true);
            g.setFont (theme::font (10.5f));
            g.setColour (juce::Colours::white.withAlpha (0.65f));
            const auto inside = i.kind == Kind::sound || i.kind == Kind::effectPreset;
            g.drawText (inside ? "in " + i.inside : kindOf (i), t.withHeight (13.0f), juce::Justification::centredLeft, true);
        }
    }
    const auto b = getLocalBounds().removeFromBottom (boxHeight).toFloat().reduced (4.0f, 4.0f);
    g.setColour (juce::Colour (0xff1d1426));
    g.fillRoundedRectangle (b, b.getHeight() * 0.5f);
    g.setColour (input.hasKeyboardFocus (true) ? juce::Colour (0xffff3b58) : juce::Colours::white.withAlpha (0.3f));
    g.drawRoundedRectangle (b.reduced (0.6f), b.getHeight() * 0.5f, 1.2f);
    drawMango (g, juce::Rectangle<float> (b.getX() + 6.0f, b.getY() + 2.0f, 20.0f, b.getHeight() - 4.0f));
}

void Box::mouseMove (const juce::MouseEvent& e)
{
    const auto o = e.y / rowHeight < rowsShown() && e.y < getHeight() - boxHeight ? e.y / rowHeight : -1;
    if (o != over) { over = o; repaint(); }
}
void Box::mouseUp (const juce::MouseEvent& e) { if (e.y < getHeight() - boxHeight) take (e.y / rowHeight); }
bool Box::keyPressed (const juce::KeyPress& key)
{
    const auto step = key == juce::KeyPress::downKey ? 1 : key == juce::KeyPress::upKey ? -1 : 0;
    if (step == 0 || rowsShown() == 0) return false;
    over = juce::jlimit (0, rowsShown() - 1, juce::jmax (0, over) + step);
    repaint();
    return true;
}
void Box::take (int row)
{
    const auto text = input.getText().trim();
    const auto last = row >= rowsShown() - 1 || ! juce::isPositiveAndBelow (row, (int) found.items.size());
    if (last) { if (openFinder) openFinder (text); return; }
    const auto item = *found.items[(std::size_t) row];
    if (! load (item, targets)) return;
    input.clear();
    textEditorTextChanged (input);
}
void Box::textEditorTextChanged (juce::TextEditor&)
{
    found = find (engine, input.getText());
    over = -1;
    if (changed) changed();
    repaint();
}
void Box::textEditorReturnKeyPressed (juce::TextEditor&) { if (input.getText().trim().isNotEmpty()) take (juce::jmax (0, over)); else if (openFinder) openFinder ({}); }
void Box::textEditorEscapeKeyPressed (juce::TextEditor&) { input.clear(); textEditorTextChanged (input); giveAwayKeyboardFocus(); input.giveAwayKeyboardFocus(); }
} // namespace lynx::mango
