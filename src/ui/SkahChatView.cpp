#include "ui/SkahChatView.h"

#include "ui/Theme.h"

namespace lynx::skah
{
namespace
{
constexpr int pad = 14, cardPad = 12, gap = 12, stepH = 20, graphH = 140, statsH = 34, moveH = 17;
const juce::Colour skahRed { 0xffe0203f };

juce::AttributedString bodyText (const juce::String& text, juce::Colour colour, float size)
{
    juce::AttributedString a;
    a.setJustification (juce::Justification::topLeft);
    a.setWordWrap (juce::AttributedString::byWord);
    a.append (text.trim(), theme::font (size), colour);
    return a;
}

// the mix card: before / after spectra (24 bands, 25 Hz to 16 kHz) and the numbers that changed
void paintCard (juce::Graphics& g, juce::Rectangle<float> r, const MixCard& c, juce::Colour accent, juce::Colour partner)
{
    // the stats row: loudness, clashes, peak
    auto stats = r.removeFromTop ((float) statsH);
    auto cell = [&] (juce::Rectangle<float> box, const juce::String& label, const juce::String& value, juce::Colour col) {
        g.setColour (juce::Colours::white.withAlpha (0.05f));
        g.fillRoundedRectangle (box.reduced (2.0f), 7.0f);
        g.setFont (theme::font (10.0f, true));
        g.setColour (theme::colour::textDisabled);
        g.drawText (label.toUpperCase(), box.reduced (8.0f, 3.0f).removeFromTop (12.0f), juce::Justification::centredLeft);
        g.setFont (theme::font (13.0f, true));
        g.setColour (col);
        g.drawText (value, box.reduced (8.0f, 3.0f).removeFromBottom (16.0f), juce::Justification::centredLeft);
    };
    const auto w3 = stats.getWidth() / 3.0f;
    const auto arrow = juce::String::fromUTF8 (" â ");
    cell (stats.removeFromLeft (w3), "Loudness", juce::String (c.lufsBefore, 1) + arrow + juce::String (c.lufsAfter, 1) + " LUFS", accent.brighter (0.3f));
    cell (stats.removeFromLeft (w3), "Clashes", juce::String (c.clashesBefore) + arrow + juce::String (c.clashesAfter), c.clashesAfter < c.clashesBefore ? juce::Colour (0xff4dff9a) : theme::colour::textPrimary);
    cell (stats, "Peak", juce::String (c.peakAfter, 1) + " dBTP", juce::Colour (0xffffd23a));
    r.removeFromTop (6.0f);
    // the graph
    auto graph = r.removeFromTop ((float) graphH);
    g.setColour (juce::Colour (0xff0b0508));
    g.fillRoundedRectangle (graph, 8.0f);
    const auto plot = graph.reduced (8.0f, 10.0f).withTrimmedBottom (12.0f);
    float top = -200.0f;
    for (auto v : c.before) top = juce::jmax (top, v);
    for (auto v : c.after) top = juce::jmax (top, v);
    top = std::ceil ((top + 3.0f) / 6.0f) * 6.0f;
    const float range = 54.0f;
    auto yOf = [&] (float db) { return plot.getY() + plot.getHeight() * juce::jlimit (0.0f, 1.0f, (top - db) / range); };
    auto xOf = [&] (int b) { return plot.getX() + plot.getWidth() * ((float) b + 0.5f) / 24.0f; };
    g.setColour (juce::Colours::white.withAlpha (0.06f));
    for (float d = top; d >= top - range; d -= 12.0f) g.drawHorizontalLine ((int) yOf (d), plot.getX(), plot.getRight());
    g.setFont (theme::font (9.0f));
    g.setColour (theme::colour::textDisabled);
    const char* marks[] = { "50", "100", "200", "500", "1k", "2k", "5k", "10k" };
    const float markHz[] = { 50, 100, 200, 500, 1000, 2000, 5000, 10000 };
    for (int k = 0; k < 8; ++k)
    {
        const float x = plot.getX() + plot.getWidth() * (float) (std::log (markHz[k] / 25.0) / std::log (16000.0 / 25.0));
        g.setColour (juce::Colours::white.withAlpha (0.05f));
        g.drawVerticalLine ((int) x, plot.getY(), plot.getBottom());
        g.setColour (theme::colour::textDisabled);
        g.drawText (marks[k], juce::Rectangle<float> (x - 14.0f, plot.getBottom() + 1.0f, 28.0f, 11.0f), juce::Justification::centred);
    }
    auto curve = [&] (const std::array<float, 24>& v) {
        juce::Path p;
        for (int b = 0; b < 24; ++b)
        {
            const auto pt = juce::Point<float> (xOf (b), yOf (v[(std::size_t) b]));
            if (b == 0) p.startNewSubPath (pt);
            else
            {
                const auto prev = juce::Point<float> (xOf (b - 1), yOf (v[(std::size_t) b - 1]));
                p.cubicTo ({ (prev.x + pt.x) * 0.5f, prev.y }, { (prev.x + pt.x) * 0.5f, pt.y }, pt);
            }
        }
        return p;
    };
    // after: a glowing gradient fill; before: a thin grey line over it
    auto after = curve (c.after);
    auto fill = after;
    fill.lineTo (xOf (23), plot.getBottom());
    fill.lineTo (xOf (0), plot.getBottom());
    fill.closeSubPath();
    g.setGradientFill (juce::ColourGradient (accent.withAlpha (0.55f), plot.getX(), plot.getY(), partner.withAlpha (0.12f), plot.getRight(), plot.getBottom(), false));
    g.fillPath (fill);
    g.setGradientFill (juce::ColourGradient (accent.brighter (0.3f), plot.getX(), 0, partner.brighter (0.2f), plot.getRight(), 0, false));
    g.strokePath (after, juce::PathStrokeType (2.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setColour (juce::Colours::white.withAlpha (0.55f));
    juce::Path dashed;
    const float dashes[] = { 4.0f, 3.0f };
    juce::PathStrokeType (1.3f).createDashedStroke (dashed, curve (c.before), dashes, 2);
    g.fillPath (dashed);
    g.setFont (theme::font (10.0f, true));
    g.setColour (juce::Colours::white.withAlpha (0.6f));
    g.drawText ("- - before", plot.withHeight (12.0f).withTrimmedRight (60.0f), juce::Justification::topRight);
    g.setColour (accent.brighter (0.3f));
    g.drawText ("after", plot.withHeight (12.0f), juce::Justification::topRight);
    r.removeFromTop (8.0f);
    // the main moves
    g.setFont (theme::font (12.0f));
    for (const auto& mv : c.moves)
    {
        auto row = r.removeFromTop ((float) moveH);
        g.setColour (accent);
        g.fillEllipse (row.removeFromLeft (10.0f).withSizeKeepingCentre (5.0f, 5.0f));
        g.setColour (theme::colour::textSecondary);
        g.drawText (mv, row.withTrimmedLeft (4.0f), juce::Justification::centredLeft, true);
    }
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
        const auto accent = juce::Colour (0xffd9dbe2), partner = juce::Colours::white; // (0.11: black and white, as the glass)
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
                g.setGradientFill (juce::ColourGradient (accent.withAlpha (0.26f), box.getX(), box.getY(), partner.withAlpha (0.16f), box.getRight(), box.getBottom(), false));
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
                if (m.card != nullptr)
                {
                    g.setFont (theme::font (15.0f, true));
                    g.setColour (theme::colour::textPrimary);
                    g.drawText (m.card->title, inner.removeFromTop (20.0f), juce::Justification::centredLeft, true);
                    inner.removeFromTop (6.0f);
                    paintCard (g, inner.removeFromTop ((float) (statsH + 6 + graphH + 8 + m.card->moves.size() * moveH)), *m.card, accent, partner);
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
    if (m.card != nullptr) h += 26 + statsH + 6 + graphH + 8 + m.card->moves.size() * moveH + 4;
    return h;
}

void ChatView::addCard (const MixCard& card)
{
    Message m;
    m.kind = Kind::skah;
    m.card = std::make_shared<MixCard> (card);
    m.time = juce::Time::getCurrentTime().toString (false, true, false, true);
    messages.push_back (std::move (m));
    pinnedToBottom = true;
    relayout();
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
    juce::ignoreUnused (g); // (0.11: the sheet of glass is its ground)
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
