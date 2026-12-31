#pragma once

// The mango finder (Scattah Studio 1.5): everything that can be loaded, in one place. A search that reads like a dictionary:
// plugins (built in and installed), every sound inside every built-in instrument, every preset of every built-in effect, and
// the well-known plugins by name (core/PluginKnowledge.h: "Serum" finds the installed Serum, or what does its job here).
//  - the mango at the top of the Browser opens it over the whole window, which blurs behind it: folders on the left, a card
//    with a picture for everything on the right
//  - the box at the bottom of the Browser finds the same things without leaving the Browser

#include <functional>
#include <memory>
#include <optional>
#include <vector>

#include <juce_gui_basics/juce_gui_basics.h>

#include "engine/AudioEngine.h"

namespace lynx::mango
{
enum class Kind { instrument, sound, effect, effectPreset };

struct Item
{
    juce::String name, inside;   // "Glass Cathedral", "Scattah Nova" (a sound's or a preset's plugin; else what it is)
    juce::String group;          // its folder: "Bells", "Reverb"...
    juce::String words;          // lower case, what the search reads
    std::string picture;         // the plugin whose picture it shows (ui/PluginThumbs.h)
    Kind kind = Kind::instrument;
    bool native = true;          // false = a hosted plugin (its picture is a captured one)
    bool yours = false;          // the person installed it
    std::function<std::optional<ChannelDef>()> makeChannel;
    std::function<std::optional<EffectSlot>()> makeEffect;
    bool isEffect() const noexcept { return kind == Kind::effect || kind == Kind::effectPreset; }
};

struct Found
{
    std::vector<const Item*> items; // the best first
    juce::String note;              // "Serum isn't on this Mac. These do its job:" (empty = nothing to say)
};

// Everything there is, made on the first use and again when the installed plugins changed
const std::vector<Item>& all (AudioEngine& engine);
Found find (AudioEngine& engine, const juce::String& text, int limit = 400);

struct Targets
{
    std::function<void (ChannelDef)> addInstrument;
    std::function<void (EffectSlot)> addEffect;
    std::function<void()> close;
};
bool load (const Item& item, const Targets& targets); // false = it can't load on this computer

void hear (AudioEngine& engine, const Item& item); // plays a note of a built-in sound, nothing is loaded

// The window: a child that covers its owner. `behind`: the owner's picture before it opened
std::unique_ptr<juce::Component> makeFinder (AudioEngine& engine, Targets targets, const juce::Image& behind, const juce::String& text = {});
juce::Image blurred (const juce::Image& picture);

// The mango itself, a button: it leans and lights up under the mouse
class Button final : public juce::Component, public juce::SettableTooltipClient, private juce::Timer
{
public:
    Button();
    std::function<void()> onClick;
    void paint (juce::Graphics& g) override;
    void mouseEnter (const juce::MouseEvent&) override { startTimerHz (60); }
    void mouseExit (const juce::MouseEvent&) override { startTimerHz (60); }
    void mouseUp (const juce::MouseEvent& e) override { if (contains (e.getPosition()) && onClick) onClick(); }

private:
    void timerCallback() override;
    float lift = 0.0f, phase = 0.0f;
};

// The Browser's box: type, and the answers open upwards over the list
class Box final : public juce::Component, private juce::TextEditor::Listener
{
public:
    explicit Box (AudioEngine& engine);
    Targets targets;
    std::function<void (juce::String)> openFinder; // "See everything"
    std::function<void()> changed;                 // its height did
    static constexpr int rowHeight = 34, boxHeight = 36;
    int wantedHeight (int most) const;
    void setText (const juce::String& text);
    void paint (juce::Graphics& g) override;
    void resized() override;
    void mouseMove (const juce::MouseEvent& e) override;
    void mouseExit (const juce::MouseEvent&) override { over = -1; repaint(); }
    void mouseUp (const juce::MouseEvent& e) override;
    bool keyPressed (const juce::KeyPress& key) override;

private:
    void textEditorTextChanged (juce::TextEditor&) override;
    void textEditorReturnKeyPressed (juce::TextEditor&) override;
    void textEditorEscapeKeyPressed (juce::TextEditor&) override;
    void take (int row);
    int rowsShown() const;
    AudioEngine& engine;
    juce::TextEditor input;
    Found found;
    int over = -1;
};
} // namespace lynx::mango
