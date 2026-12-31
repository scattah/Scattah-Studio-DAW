#include "ui/TouchStrip.h"

#include "core/ProjectKey.h"
#include "core/Song.h"
#include "ui/LiveVisuals.h"
#include "ui/Theme.h"

#include "ScattahArt.h"

namespace lynx
{
namespace
{
const juce::Colour key0 { 0xff2c2c31 };
}

TouchStrip::TouchStrip (Hooks h) : hooks (std::move (h))
{
    disc = juce::ImageCache::getFromMemory (scattahart::scattahdisc_png, scattahart::scattahdisc_pngSize).rescaled (56, 56, juce::Graphics::highResamplingQuality);
}

double TouchStrip::length() const
{
    const auto& s = hooks.song();
    return juce::jmax ((double) s.songLength(), 8.0 * (double) s.barTicks());
}

void TouchStrip::layout (int w)
{
    width = w;
    auto r = juce::Rectangle<float> (0.0f, 0.0f, (float) w, (float) height);
    skahBox = r.removeFromLeft (34.0f);
    r.removeFromLeft (4.0f);
    playBox = r.removeFromLeft (46.0f);
    r.removeFromLeft (6.0f);
    recordBox = r.removeFromLeft (46.0f);
    r.removeFromLeft (10.0f);
    pagerBox = r.removeFromRight (34.0f);
    r.removeFromRight (8.0f);
    body = r;
    mapBox = visualsBox = lowerBox = higherBox = keysBox = {};
    keys.clear();
    if (page == Page::visuals) visualsBox = body;
    else if (page == Page::song)
    {
        visualsBox = body.getWidth() > 420.0f ? r.removeFromRight (120.0f) : juce::Rectangle<float>();
        if (! visualsBox.isEmpty()) r.removeFromRight (8.0f);
        mapBox = r;
    }
    else
    {
        lowerBox = r.removeFromLeft (28.0f);
        r.removeFromLeft (4.0f);
        higherBox = r.removeFromRight (28.0f);
        r.removeFromRight (4.0f);
        keysBox = r;
        // the notes of the song's key (none chosen: C major), from its root nearest C below the middle
        const auto k = projectkey::get (hooks.song());
        auto steps = k ? projectkey::intervals (*k) : std::vector<int>();
        if (steps.empty()) steps = { 0, 2, 4, 5, 7, 9, 11 };
        const auto root = 48 + (k ? (k->root > 6 ? k->root - 12 : k->root) : 0) + 12 * octave;
        const auto count = juce::jmax (5, (int) (keysBox.getWidth() / 34.0f));
        for (int i = 0; i < count; ++i)
        {
            const auto n = root + 12 * (i / (int) steps.size()) + steps[(std::size_t) i % steps.size()];
            keys.push_back (n >= 0 && n <= 127 ? n : -1);
        }
    }
}

TouchStrip::Part TouchStrip::partAt (float x) const
{
    const auto in = [x] (const juce::Rectangle<float>& r, float room = 3.0f) { return ! r.isEmpty() && x >= r.getX() - room && x < r.getRight() + room; };
    if (in (skahBox, 1.0f)) return Part::skah;
    if (in (playBox)) return Part::play;
    if (in (recordBox)) return Part::record;
    if (in (pagerBox)) return Part::pager;
    if (in (lowerBox, 1.0f)) return Part::lower;
    if (in (higherBox, 1.0f)) return Part::higher;
    if (in (keysBox, 0.0f)) return Part::keys;
    if (in (visualsBox)) return Part::visuals;
    if (in (mapBox)) return Part::map;
    return Part::none;
}

int TouchStrip::keyAt (float x) const
{
    if (keys.empty() || ! (x >= keysBox.getX() && x < keysBox.getRight())) return -1;
    return keys[(std::size_t) juce::jlimit (0, (int) keys.size() - 1, (int) ((x - keysBox.getX()) / keysBox.getWidth() * (float) keys.size()))];
}

double TouchStrip::tickAt (float x) const { return juce::jlimit (0.0, 1.0, (double) ((x - mapBox.getX()) / juce::jmax (1.0f, mapBox.getWidth()))) * length(); }

void TouchStrip::touch (int finger, float x, Phase phase)
{
    if (width == 0) return;
    if (phase == Phase::began)
    {
        Finger f;
        f.part = partAt (x);
        if (f.part == Part::keys)
        {
            f.key = keyAt (x);
            if (f.key >= 0) hooks.note (f.key, true);
        }
        else if (f.part == Part::map) hooks.seek (tickAt (x));
        fingers[finger] = f;
        return;
    }
    const auto it = fingers.find (finger);
    if (it == fingers.end()) return;
    auto& f = it->second;
    if (phase == Phase::moved)
    {
        if (f.part == Part::map) hooks.seek (tickAt (x));
        else if (f.part == Part::keys)
            if (const auto k = keyAt (juce::jlimit (keysBox.getX(), keysBox.getRight() - 1.0f, x)); k != f.key) // (a slide plays through the notes)
            {
                if (f.key >= 0) hooks.note (f.key, false);
                f.key = k;
                if (k >= 0) hooks.note (k, true);
            }
        return;
    }
    const auto was = f;
    fingers.erase (it);
    if (was.part == Part::keys)
    {
        if (was.key >= 0) hooks.note (was.key, false);
        return;
    }
    if (was.part != partAt (x)) return; // (slid off the button: nothing)
    switch (was.part)
    {
        case Part::skah: hooks.skah(); break;
        case Part::play: hooks.play(); break;
        case Part::record: hooks.record(); break;
        case Part::pager: letGo(); page = (Page) (((int) page + 1) % (int) Page::count); layout (width); if (hooks.paged) hooks.paged ((int) page); break;
        case Part::visuals: letGo(); page = page == Page::visuals ? Page::song : Page::visuals; layout (width); if (hooks.paged) hooks.paged ((int) page); break;
        case Part::lower: octave = juce::jmax (-3, octave - 1); layout (width); break;
        case Part::higher: octave = juce::jmin (4, octave + 1); layout (width); break;
        case Part::none: case Part::map: case Part::keys: break;
    }
}

void TouchStrip::letGo()
{
    for (const auto& [id, f] : fingers)
        if (f.part == Part::keys && f.key >= 0) hooks.note (f.key, false);
    fingers.clear();
}

void TouchStrip::drawMap (juce::Graphics& g, juce::Rectangle<float> r)
{
    const auto& song = hooks.song();
    const auto total = length();
    const auto w = juce::roundToInt (r.getWidth() * 2.0f), h = height * 2;
    if (map.getWidth() != w || mapState != hooks.songState())
    {
        mapState = hooks.songState();
        map = juce::Image (juce::Image::ARGB, juce::jmax (1, w), h, true, juce::SoftwareImageType());
        juce::Graphics m (map);
        m.setColour (juce::Colour (0xff14111f));
        m.fillRoundedRectangle (map.getBounds().toFloat(), 10.0f);
        std::set<int> used;
        for (const auto& c : song.playlist) used.insert (c.track);
        const auto rows = juce::jmax (1, (int) used.size());
        const auto row = juce::jmin (10.0f, 50.0f / (float) rows);
        const auto top = ((float) h - row * (float) rows) * 0.5f;
        for (const auto& c : song.playlist)
        {
            const auto place = (int) std::distance (used.begin(), used.find (c.track));
            const auto x0 = (float) ((double) c.start / total) * (float) w, x1 = (float) ((double) c.end() / total) * (float) w;
            const auto saved = c.track >= 0 && c.track < (int) song.playlistTracks.size() ? song.playlistTracks[(std::size_t) c.track].colour : 0u;
            m.setColour ((saved != 0 ? juce::Colour (saved).withAlpha (1.0f) : theme::vivid (c.track)).withMultipliedAlpha (c.muted ? 0.3f : 1.0f));
            m.fillRect (x0 + 0.5f, top + row * (float) place + 0.6f, juce::jmax (2.0f, x1 - x0 - 2.0f), juce::jmax (1.5f, row - 1.8f));
        }
    }
    g.drawImage (map, r);
    const auto at = [&] (double tick) { return r.getX() + (float) juce::jlimit (0.0, 1.0, tick / total) * r.getWidth(); };
    // what the Playlist shows, as a frame with its two handles
    if (const auto [from, to] = hooks.view(); to > from && from < total)
    {
        const auto x0 = at (from), x1 = juce::jmax (x0 + 14.0f, at (to));
        g.setColour (juce::Colours::white.withAlpha (0.9f));
        g.drawRoundedRectangle (x0 + 0.75f, 0.75f, x1 - x0 - 1.5f, (float) height - 1.5f, 3.0f, 1.5f);
        g.fillRoundedRectangle (x0, 0.0f, 5.0f, (float) height, 2.0f);
        g.fillRoundedRectangle (x1 - 5.0f, 0.0f, 5.0f, (float) height, 2.0f);
    }
    // the line, burning
    const auto x = at (hooks.playhead());
    for (const auto& [wide, c] : { std::pair<float, juce::uint32> { 9.0f, 0x30ff5a00 }, { 5.0f, 0x80ff7a10 }, { 2.4f, 0xffffb030 }, { 1.0f, 0xfffff4d0 } })
    {
        g.setColour (juce::Colour (c));
        g.fillRect (x - wide * 0.5f, 0.0f, wide, (float) height);
    }
}

void TouchStrip::drawKeys (juce::Graphics& g)
{
    const auto k = projectkey::get (hooks.song());
    const auto root = k ? k->root : 0;
    std::set<int> down;
    for (const auto& [id, f] : fingers)
        if (f.part == Part::keys) down.insert (f.key);
    const auto w = keysBox.getWidth() / (float) keys.size();
    for (std::size_t i = 0; i < keys.size(); ++i)
    {
        const auto n = keys[i];
        const auto r = juce::Rectangle<float> (keysBox.getX() + (float) i * w, 0.0f, w, (float) height).reduced (1.0f, 0.0f);
        const auto first = n >= 0 && n % 12 == root, held = n >= 0 && down.count (n) > 0;
        g.setColour (n < 0 ? key0.withAlpha (0.3f) : held ? theme::vivid ((int) i) : first ? juce::Colour (0xff5a1c36) : key0);
        g.fillRoundedRectangle (r, 5.0f);
        if (n < 0) continue;
        g.setColour (juce::Colours::white.withAlpha (held || first ? 1.0f : 0.8f));
        g.setFont (theme::font (12.0f, true));
        g.drawText (juce::MidiMessage::getMidiNoteName (n, true, first, 5), r, juce::Justification::centred, false);
    }
    g.setFont (theme::font (16.0f, true));
    for (const auto& [box, sign] : { std::pair<juce::Rectangle<float>, const char*> { lowerBox, "-" }, { higherBox, "+" } })
    {
        g.setColour (key0);
        g.fillRoundedRectangle (box, 5.0f);
        g.setColour (juce::Colours::white);
        g.drawText (sign, box, juce::Justification::centred, false);
    }
}

juce::Image TouchStrip::frame (int w)
{
    layout (juce::jlimit (300, 1300, w)); // (the song's key can have changed)
    juce::Image image (juce::Image::ARGB, width * 2, height * 2, true, juce::SoftwareImageType());
    juce::Graphics g (image);
    g.fillAll (juce::Colours::black);
    g.addTransform (juce::AffineTransform::scale (2.0f));
    const auto pressed = [this] (Part p) { for (const auto& [id, f] : fingers) if (f.part == p) return true; return false; };

    if (hooks.skahShown())
    {
        g.setColour (juce::Colours::white);
        g.drawEllipse (skahBox.withSizeKeepingCentre (29.0f, 29.0f), 1.4f);
    }
    g.drawImage (disc, skahBox.withSizeKeepingCentre (26.0f, 26.0f), juce::RectanglePlacement::centred);

    const auto playing = hooks.playing(), recording = hooks.recording();
    g.setColour (pressed (Part::play) ? key0.brighter (0.4f) : key0);
    g.fillRoundedRectangle (playBox, 6.0f);
    g.setColour (playing ? juce::Colour (0xff36e39a) : juce::Colours::white);
    const auto c = playBox.getCentre();
    if (playing) g.fillRoundedRectangle (juce::Rectangle<float> (12.0f, 12.0f).withCentre (c), 2.0f);
    else
    {
        juce::Path p;
        p.addTriangle (c.x - 5.0f, c.y - 7.0f, c.x - 5.0f, c.y + 7.0f, c.x + 7.0f, c.y);
        g.fillPath (p);
    }
    g.setColour (recording ? juce::Colour (0xffff2840) : pressed (Part::record) ? key0.brighter (0.4f) : key0);
    g.fillRoundedRectangle (recordBox, 6.0f);
    g.setColour (recording ? juce::Colours::white : juce::Colour (0xffff3348));
    g.fillEllipse (juce::Rectangle<float> (12.0f, 12.0f).withCentre (recordBox.getCentre()));

    if (! mapBox.isEmpty()) drawMap (g, mapBox);
    if (! visualsBox.isEmpty() && hooks.visuals != nullptr)
    {
        // (the small one: the heat alone, the left part of a wide picture)
        const auto wide = page == Page::visuals ? visualsBox.getWidth() : juce::jmax (visualsBox.getWidth() * 2.6f, 300.0f);
        const auto pw = juce::roundToInt (wide * 2.0f);
        if (small.getWidth() != pw) small = juce::Image (juce::Image::ARGB, pw, height * 2, false, juce::SoftwareImageType());
        hooks.visuals->draw (small, 0.62f);
        const juce::Graphics::ScopedSaveState state (g);
        juce::Path clip;
        clip.addRoundedRectangle (visualsBox, 5.0f);
        g.reduceClipRegion (clip);
        g.drawImage (small, visualsBox.withWidth (wide));
    }
    if (! keysBox.isEmpty()) drawKeys (g);

    // the pages: a dot each, the lit one is this one
    g.setColour (pressed (Part::pager) ? key0.brighter (0.4f) : key0);
    g.fillRoundedRectangle (pagerBox, 6.0f);
    for (int i = 0; i < (int) Page::count; ++i)
    {
        g.setColour (juce::Colours::white.withAlpha (i == (int) page ? 1.0f : 0.35f));
        g.fillEllipse (juce::Rectangle<float> (4.6f, 4.6f).withCentre ({ pagerBox.getCentreX() + (float) (i - 1) * 8.0f, pagerBox.getCentreY() }));
    }
    return image;
}
} // namespace lynx
