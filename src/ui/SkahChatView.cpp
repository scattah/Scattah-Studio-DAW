#include "ui/SkahChatView.h"

#include "ui/Theme.h"

namespace lynx::skah
{
namespace
{
constexpr int pad = 14, cardPad = 12, gap = 12, stepH = 20;
const juce::Colour skahRed { 0xffe0203f };

juce::AttributedString bodyText (const juce::String& text, juce::Colour colour, float size)
{
    juce::AttributedString a;
    a.setJustification (juce::Justification::topLeft);
    a.setWordWrap (juce::AttributedString::byWord);
    a.append (text.trim(), theme::font (size), colour);
    return a;
}

float textHeight (const juce::AttributedString& a, float width)
{
    juce::TextLayout layout;
    layout.createLayout (a, width);
    return layout.getHeight();
}
} // namespace

struct ChatView::Content final : public juce::Component
{
    ChatView& owner;
    explicit Content (ChatView& o) : owner (o) { setInterceptsMouseClicks (false, false); }

    void paint (juce::Graphics& g) override
    {
        auto y = pad;
        const auto w = getWidth();
        const auto accent = theme::colour::accent, partner = theme::neonPartner();
        for (std::size_t i = 0; i < owner.messages.size(); ++i)
        {
            const auto& m = owner.messages[i];
            const auto newest = i + 1 == owner.messages.size();
            if (m.kind == Kind::you)
            {
                // your message: an accent glass bubble on the right
                const auto maxW = (float) w * 0.78f;
                const auto a = bodyText (m.text, juce::Colours::white, 15.0f);
                juce::TextLayout layout;
                layout.createLayout (a, maxW - 2.0f * cardPad);
                auto lineW = 0.0f;
                for (int l = 0; l < layout.getNumLines(); ++l)
                    lineW = juce::jmax (lineW, layout.getLine (l).getLineBoundsX().getLength());
                const auto bw = juce::jmin (maxW, lineW + 2.0f * cardPad + 4.0f);
                const juce::Rectangle<float> box ((float) w - pad - bw, (float) y, bw, (float) m.height);
                g.setGradientFill (juce::ColourGradient (accent.withAlpha (0.55f), box.getX(), box.getY(), partner.withAlpha (0.40f), box.getRight(), box.getBottom(), false));
                g.fillRoundedRectangle (box, 14.0f);
                g.setGradientFill (juce::ColourGradient (juce::Colours::white.withAlpha (0.16f), box.getCentreX(), box.getY(), juce::Colours::white.withAlpha (0.0f), box.getCentreX(), box.getY() + 18.0f, false));
                g.fillRoundedRectangle (box.withHeight (juce::jmin (box.getHeight(), 20.0f)), 14.0f);
                g.setColour (juce::Colours::white.withAlpha (0.25f));
                g.drawRoundedRectangle (box.reduced (0.5f), 14.0f, 1.0f);
                layout.draw (g, box.reduced ((float) cardPad, (float) cardPad - 3.0f));
            }
            else if (m.kind == Kind::note)
            {
                const auto a = bodyText (m.text, theme::colour::textSecondary, 13.0f);
                juce::TextLayout layout;
                layout.createLayout (a, (float) (w - 2 * pad - 20));
                layout.draw (g, juce::Rectangle<float> ((float) pad + 10.0f, (float) y, (float) (w - 2 * pad - 20), (float) m.height));
            }
            else
            {
                // Sk@H: a dark glass card with a neon edge, its name and time, the text, then its steps
                const juce::Rectangle<float> box ((float) pad, (float) y, (float) (w - 2 * pad), (float) m.height);
                const auto warn = m.kind == Kind::warning;
                const auto edge = warn ? theme::colour::warning : accent;
                g.setGradientFill (juce::ColourGradient (theme::colour::bg3.withAlpha (0.92f), box.getX(), box.getY(), theme::colour::bg1.withAlpha (0.92f), box.getX(), box.getBottom(), false));
                g.fillRoundedRectangle (box, 12.0f);
                g.setGradientFill (juce::ColourGradient (juce::Colours::white.withAlpha (0.07f), box.getCentreX(), box.getY(), juce::Colours::white.withAlpha (0.0f), box.getCentreX(), box.getY() + 26.0f, false));
                g.fillRoundedRectangle (box.withHeight (juce::jmin (box.getHeight(), 28.0f)), 12.0f);
                g.setGradientFill (juce::ColourGradient (edge.withAlpha (0.65f), box.getX(), box.getY(), (warn ? edge : partner).withAlpha (0.25f), box.getRight(), box.getBottom(), false));
                g.drawRoundedRectangle (box.reduced (0.5f), 12.0f, 1.0f);
                // the neon bar down its left edge (glowing while Sk@H writes or works)
                const auto live = newest && (m.streaming || owner.working());
                const auto bar = juce::Rectangle<float> (box.getX() + 1.0f, box.getY() + 10.0f, 3.0f, box.getHeight() - 20.0f);
                g.setGradientFill (juce::ColourGradient (edge, bar.getX(), bar.getY(), warn ? edge : partner, bar.getX(), bar.getBottom(), false));
                g.fillRoundedRectangle (bar, 1.5f);
                if (live)
                {
                    g.setColour (edge.withAlpha (0.18f + 0.12f * std::sin (owner.spin * 2.0f)));
                    g.fillRoundedRectangle (bar.expanded (3.0f, 2.0f), 4.0f);
                }
                auto inner = box.reduced ((float) cardPad).withTrimmedLeft (6.0f);
                // the header: a small orb, "Sk@H", the time
                auto head = inner.removeFromTop (18.0f);
                const auto dot = head.removeFromLeft (14.0f).withSizeKeepingCentre (9.0f, 9.0f);
                g.setGradientFill (juce::ColourGradient (accent.brighter (0.4f), dot.getX(), dot.getY(), partner, dot.getRight(), dot.getBottom(), false));
                g.fillEllipse (dot);
                g.setColour (accent.withAlpha (0.3f));
                g.drawEllipse (dot.expanded (2.5f), 1.0f);
                head.removeFromLeft (4.0f);
                g.setFont (theme::font (13.0f, true));
                g.setColour (warn ? theme::colour::warning : accent.brighter (0.25f));
                g.drawText (warn ? "Sk@H  ·  heads up" : "Sk@H", head, juce::Justification::centredLeft);
                g.setFont (theme::font (11.0f));
                g.setColour (theme::colour::textDisabled);
                g.drawText (m.time, head, juce::Justification::centredRight);
                inner.removeFromTop (6.0f);
                if (m.text.isNotEmpty())
                {
                    const auto a = bodyText (m.text + (m.streaming ? juce::String::fromUTF8 (" \u258d") : juce::String()), theme::colour::textPrimary, 15.0f);
                    juce::TextLayout layout;
                    layout.createLayout (a, inner.getWidth());
                    layout.draw (g, inner.removeFromTop (layout.getHeight()));
                    inner.removeFromTop (m.steps.isEmpty() ? 0.0f : 8.0f);
                }
                // the steps: a check for each done, a spinning ring on the one running
                for (int s = 0; s < m.steps.size(); ++s)
                {
                    auto row = inner.removeFromTop ((float) stepH);
                    const auto running = newest && s == m.steps.size() - 1 && owner.working();
                    const auto icon = row.removeFromLeft (16.0f).withSizeKeepingCentre (11.0f, 11.0f);
                    if (running)
                    {
                        juce::Path arc;
                        arc.addCentredArc (icon.getCentreX(), icon.getCentreY(), 5.0f, 5.0f, owner.spin * 3.0f, 0.0f, 4.2f, true);
                        g.setColour (partner);
                        g.strokePath (arc, juce::PathStrokeType (1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                    }
                    else
                    {
                        g.setColour (accent.withAlpha (0.85f));
                        juce::Path tick;
                        tick.startNewSubPath (icon.getX() + 1.5f, icon.getCentreY());
                        tick.lineTo (icon.getX() + 4.5f, icon.getBottom() - 2.0f);
                        tick.lineTo (icon.getRight() - 1.0f, icon.getY() + 2.0f);
                        g.strokePath (tick, juce::PathStrokeType (1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                    }
                    row.removeFromLeft (6.0f);
                    g.setFont (theme::font (13.0f));
                    g.setColour (running ? theme::colour::textPrimary : theme::colour::textSecondary);
                    g.drawText (m.steps[s], row, juce::Justification::centredLeft, true);
                }
            }
            y += m.height + gap;
        }
    }
};

ChatView::ChatView() : content (std::make_unique<Content> (*this))
{
    viewport.setViewedComponent (content.get(), false);
    viewport.setScrollBarsShown (true, false);
    viewport.setScrollBarThickness (8);
    addAndMakeVisible (viewport);
    setTitle ("Sk@H conversation");
    startTimerHz (30);
}

ChatView::~ChatView() = default;

int ChatView::measure (Message& m, int width) const
{
    if (m.kind == Kind::you)
        return (int) std::ceil (textHeight (bodyText (m.text, juce::Colours::white, 15.0f), (float) width * 0.78f - 2.0f * cardPad)) + 2 * cardPad - 6;
    if (m.kind == Kind::note)
        return (int) std::ceil (textHeight (bodyText (m.text, juce::Colours::white, 13.0f), (float) (width - 2 * pad - 20)));
    const auto innerW = (float) (width - 2 * pad - 2 * cardPad - 6);
    auto h = 2 * cardPad + 18 + 6;
    if (m.text.isNotEmpty())
        h += (int) std::ceil (textHeight (bodyText (m.text + " X", juce::Colours::white, 15.0f), innerW)) + (m.steps.isEmpty() ? 0 : 8);
    h += m.steps.size() * stepH;
    return h;
}

void ChatView::relayout()
{
    const auto width = juce::jmax (120, viewport.getMaximumVisibleWidth());
    auto total = pad;
    for (auto& m : messages)
        total += (m.height = measure (m, width)) + gap;
    const auto atBottom = pinnedToBottom || viewport.getViewPositionY() + viewport.getViewHeight() >= content->getHeight() - 30;
    content->setSize (width, juce::jmax (total + pad, viewport.getHeight()));
    if (atBottom)
        viewport.setViewPosition (0, juce::jmax (0, content->getHeight() - viewport.getViewHeight()));
    content->repaint();
}

void ChatView::add (Kind kind, const juce::String& text)
{
    Message m;
    m.kind = kind;
    m.text = text.trim();
    m.time = juce::Time::getCurrentTime().toString (false, true, false, true);
    // a step note before any answer: Sk@H's steps go under its last card
    messages.push_back (std::move (m));
    pinnedToBottom = true;
    relayout();
}

void ChatView::setStreaming (const juce::String& text)
{
    if (messages.empty() || messages.back().kind != Kind::skah || ! messages.back().streaming)
    {
        add (Kind::skah, {});
        messages.back().streaming = true;
    }
    messages.back().text = text.trim();
    relayout();
}

void ChatView::endStreaming()
{
    if (! messages.empty())
        messages.back().streaming = false;
    relayout();
}

void ChatView::addStep (const juce::String& what)
{
    if (messages.empty() || messages.back().kind == Kind::you)
        add (Kind::skah, {});
    auto& steps = messages.back().steps;
    if (steps.isEmpty() || steps[steps.size() - 1] != what)
        steps.add (what);
    relayout();
}

void ChatView::clear()
{
    messages.clear();
    relayout();
}

bool ChatView::hasYou() const
{
    for (const auto& m : messages)
        if (m.kind == Kind::you) return true;
    return false;
}

juce::String ChatView::lastSkah() const
{
    for (auto it = messages.rbegin(); it != messages.rend(); ++it)
        if (it->kind == Kind::skah || it->kind == Kind::warning)
        {
            if (it->text.isNotEmpty()) return it->text;
        }
        else if (it->kind == Kind::you)
            return {};
    return {};
}

juce::String ChatView::lastStep() const
{
    if (messages.empty() || messages.back().steps.isEmpty()) return {};
    return messages.back().steps[messages.back().steps.size() - 1];
}

juce::String ChatView::allText() const
{
    juce::String s;
    for (const auto& m : messages)
        s << (m.kind == Kind::you ? "You: " : "Sk@H: ") << m.text << "\n";
    return s;
}

bool ChatView::working() const
{
    return isEnabled() && getProperties()["working"];
}

void ChatView::paint (juce::Graphics& g)
{
    // the glass well the chat sits in, with a faint grid of light
    const auto r = getLocalBounds().toFloat();
    g.setGradientFill (juce::ColourGradient (theme::colour::bg0.withAlpha (0.85f), r.getCentreX(), r.getY(), theme::colour::bg0, r.getCentreX(), r.getBottom(), false));
    g.fillRoundedRectangle (r, 14.0f);
    g.setColour (theme::colour::accent.withAlpha (0.035f));
    for (auto x = r.getX() + 24.0f; x < r.getRight(); x += 24.0f) g.drawVerticalLine ((int) x, r.getY() + 2.0f, r.getBottom() - 2.0f);
    for (auto y = r.getY() + 24.0f; y < r.getBottom(); y += 24.0f) g.drawHorizontalLine ((int) y, r.getX() + 2.0f, r.getRight() - 2.0f);
    g.setGradientFill (juce::ColourGradient (theme::colour::accent.withAlpha (0.4f), r.getX(), r.getY(), theme::neonPartner().withAlpha (0.25f), r.getRight(), r.getBottom(), false));
    g.drawRoundedRectangle (r.reduced (0.5f), 14.0f, 1.0f);
}

void ChatView::resized()
{
    viewport.setBounds (getLocalBounds().reduced (2));
    relayout();
}

void ChatView::timerCallback()
{
    // the scroll position: the person scrolled up to read? stop following the newest message until they come back down
    pinnedToBottom = viewport.getViewPositionY() + viewport.getViewHeight() >= content->getHeight() - 30;
    if (! working() && (messages.empty() || ! messages.back().streaming))
        return;
    spin += 0.12f;
    content->repaint();
}
} // namespace lynx::skah
