#pragma once

// Scattah Studio 0.7.4: Sk@H's conversation, drawn as a futuristic chat: Sk@H's answers on glass cards with a neon edge
// and its live work as a checklist of steps (the newest one spinning), your messages in accent bubbles on the right.
// It replaces the plain text box. Scrolls itself to the newest message unless you scrolled up to read.

#include "ui/SkahMixEngineer.h"

#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>

namespace lynx::skah
{
class ChatView final : public juce::Component, private juce::Timer
{
public:
    enum class Kind { you, skah, warning, note };

    ChatView();
    ~ChatView() override;

    void add (Kind kind, const juce::String& text);
    // the newest Sk@H message grows as it's written (adds one if the last isn't Sk@H's)
    void setStreaming (const juce::String& text);
    void endStreaming();
    // a step of Sk@H's work under its newest message: shown spinning until the next step or the answer
    void addStep (const juce::String& what);
    // 0.7.5: the mix engineer's before / after card (loudness, clashes, the two spectra, the main moves)
    void addCard (const MixCard&);
    void clear();

    bool hasYou() const;      // anything said by the person
    juce::String lastSkah() const;  // Sk@H's newest words (the hologram's caption)
    juce::String lastStep() const;  // the step it's on ("" = none)
    juce::String allText() const;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    struct Message
    {
        Kind kind = Kind::skah;
        juce::String text;
        juce::StringArray steps;
        std::shared_ptr<MixCard> card;
        bool streaming = false;
        juce::String time;
        int height = 0; // laid out
    };
    struct Content;
    std::vector<Message> messages;
    std::unique_ptr<Content> content;
    juce::Viewport viewport;
    bool pinnedToBottom = true;
    float spin = 0.0f;

    void relayout();
    int measure (Message& m, int width) const;
    void timerCallback() override;
    bool working() const;
};
} // namespace lynx::skah
