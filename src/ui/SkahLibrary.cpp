#include "ui/SkahLibrary.h"

#include "core/AceGen.h"
#include "core/LoopAnalysis.h"
#include "engine/SampleLibrary.h"
#include "ui/Theme.h"

#include "ScattahArt.h"

#include <map>
#include <thread>

namespace lynx::skah
{
namespace
{
juce::String text (const juce::var& v) { return v.isVoid() || v.isUndefined() ? juce::String() : v.toString(); }

juce::var planOf (const juce::File& audio)
{
    const auto v = juce::JSON::parse (audio.withFileExtension (".json"));
    return v.isArray() && v.size() > 0 ? v[0] : v;
}

// what the file name says when there is no saved title: "<caption> (Sk@H) 2026-12-29 153012"
juce::String nameTitle (const juce::File& f)
{
    const auto name = f.getFileNameWithoutExtension();
    const auto at = juce::jmax (name.lastIndexOf (" (Sk@H"), name.lastIndexOf (" (Upload)"));
    const auto t = (at > 0 ? name.substring (0, at) : name).trim();
    return t.isEmpty() ? juce::String ("Untitled") : t.substring (0, 1).toUpperCase() + t.substring (1);
}
} // namespace

namespace library
{
juce::File folder() { return juce::File::getSpecialLocation (juce::File::userMusicDirectory).getChildFile ("Scattah Studio").getChildFile ("Sk@H"); }

juce::String clock (double seconds)
{
    const auto s = juce::jmax (0, juce::roundToInt (std::floor (seconds)));
    return juce::String (s / 60) + ":" + juce::String (s % 60).paddedLeft ('0', 2);
}

LibrarySong read (const juce::File& f)
{
    LibrarySong s;
    s.file = f;
    s.made = f.getLastModificationTime();
    juce::WavAudioFormat wav;
    if (std::unique_ptr<juce::AudioFormatReader> r (wav.createReaderFor (f.createInputStream().release(), true)); r != nullptr && r->sampleRate > 0.0)
    {
        s.rate = r->sampleRate;
        s.seconds = (double) r->lengthInSamples / r->sampleRate;
    }
    const auto plan = planOf (f);
    const auto own = plan["scattah"];
    s.styles = text (own["styles"]);
    if (s.styles.isEmpty()) s.styles = text (plan["caption"]);
    s.lyrics = text (own["lyrics"]);
    if (s.lyrics.isEmpty()) s.lyrics = text (plan["lyrics"]);
    s.instrumental = s.lyrics.trim().isEmpty() || s.lyrics.trim().equalsIgnoreCase ("[instrumental]");
    s.bpm = (double) plan["bpm"];
    s.key = text (plan["keyscale"]);
    s.favourite = (bool) own["favourite"];
    s.kind = text (own["kind"]);
    if (s.kind.isEmpty())
        s.kind = f.getFileName().contains ("(Sk@H remix)") ? "remix" : f.getFileName().contains ("(Sk@H sample song)") ? "around" : "song";
    s.parent = text (own["parent"]);
    s.take = (int) own["take"];
    s.title = text (own["title"]).trim();
    if (s.title.isEmpty()) s.title = juce::String (acegen::songTitle (s.instrumental ? std::string() : s.lyrics.toStdString(), {}));
    if (s.title.isEmpty()) s.title = nameTitle (f);
    if (const auto made = (juce::int64) own["made"]; made > 0) s.made = juce::Time (made);
    return s;
}

std::vector<LibrarySong> all (const juce::File& from)
{
    std::vector<LibrarySong> out;
    for (const auto& f : from.findChildFiles (juce::File::findFiles, false, "*.wav")) out.push_back (read (f));
    std::sort (out.begin(), out.end(), [] (const LibrarySong& a, const LibrarySong& b) { return a.made > b.made; });
    return out;
}

juce::String stamp (const juce::File& from)
{
    juce::String s;
    for (const auto& f : from.findChildFiles (juce::File::findFiles, false, "*.wav;*.json"))
        s << f.getFileName() << f.getLastModificationTime().toMilliseconds() << ";";
    return s;
}

bool save (const LibrarySong& s)
{
    auto plan = planOf (s.file);
    if (! plan.isObject()) plan = juce::var (new juce::DynamicObject());
    auto* o = plan.getDynamicObject();
    auto own = o->getProperty ("scattah");
    if (! own.isObject()) own = juce::var (new juce::DynamicObject());
    auto* w = own.getDynamicObject();
    w->setProperty ("title", s.title);
    w->setProperty ("favourite", s.favourite);
    w->setProperty ("kind", s.kind);
    if (s.parent.isNotEmpty()) w->setProperty ("parent", s.parent);
    if (s.take > 0) w->setProperty ("take", s.take);
    w->setProperty ("styles", s.styles);
    w->setProperty ("lyrics", s.lyrics);
    w->setProperty ("made", s.made.toMilliseconds());
    if (s.bpm > 0.0) o->setProperty ("bpm", s.bpm);
    if (s.key.isNotEmpty()) o->setProperty ("keyscale", s.key);
    o->setProperty ("scattah", own);
    return s.file.withFileExtension (".json").replaceWithText (juce::JSON::toString (plan));
}

juce::File bringIn (const juce::File& source, const juce::File& to, juce::String& error)
{
    const auto name = source.getFileName();
    if (! source.existsAsFile()) { error = "\"" + name + "\" isn't there any more"; return {}; }
    if (! SampleLibrary::isSampleFile (source)) { error = "\"" + name + "\" isn't audio I can read (WAV, MP3, AIFF, FLAC, OGG, M4A)"; return {}; }
    const auto data = SampleLibrary().load (source.getFullPathName());
    if (data == nullptr || data->frames() < 2 || data->sampleRate <= 0.0) { error = "I can't read \"" + name + "\" as audio"; return {}; }
    const auto seconds = (double) data->frames() / data->sampleRate;
    if (seconds > 900.0) { error = "\"" + name + "\" is longer than 15 minutes. Cut the part you want first"; return {}; }
    to.createDirectory();
    auto title = source.getFileNameWithoutExtension().replaceCharacter ('_', ' ').trim();
    if (title.isEmpty()) title = "Upload";
    auto safe = juce::File::createLegalFileName (title).trim().substring (0, 60);
    if (safe.isEmpty()) safe = "Upload";
    const auto f = to.getNonexistentChildFile (safe + " (Upload) " + juce::Time::getCurrentTime().formatted ("%Y-%m-%d %H%M%S"), ".wav", false);
    bool full = false;
    {
        juce::WavAudioFormat wav;
        auto stream = std::make_unique<juce::FileOutputStream> (f);
        if (! stream->openedOk()) { error = "I can't write into " + to.getFullPathName(); return {}; }
        const std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (stream.get(), data->sampleRate, 2u, 24, {}, 0));
        if (w == nullptr) { error = "I can't write into " + to.getFullPathName(); return {}; }
        stream.release();
        const float* channels[] { data->leftData(), data->rightData() };
        full = ! w->writeFromFloatArrays (channels, 2, (int) data->frames());
    }
    if (full) { f.deleteFile(); error = "The disk is full"; return {}; }
    const auto found = loopanalysis::analyse (*data, source.getFileName().toStdString());
    LibrarySong s;
    s.file = f;
    s.title = title;
    s.kind = "upload";
    s.lyrics = "[Instrumental]";
    s.bpm = found.bpm > 0.0 ? std::round (found.bpm * 10.0) / 10.0 : 0.0;
    if (found.key) s.key = juce::String (loopanalysis::keyText (found, false));
    s.made = juce::Time::getCurrentTime();
    if (! save (s)) { f.deleteFile(); error = "I can't write into " + to.getFullPathName(); return {}; }
    return f;
}

bool remove (const LibrarySong& s)
{
    s.file.withFileExtension (".json").moveToTrash();
    return s.file.moveToTrash();
}

bool matches (const LibrarySong& s, const juce::String& query)
{
    const auto all = (s.title + " " + s.styles + " " + s.lyrics + " " + s.key + " " + juce::String (juce::roundToInt (s.bpm)) + " " + s.kind).toLowerCase();
    juce::StringArray words;
    words.addTokens (query.toLowerCase(), " ,", "");
    words.removeEmptyStrings();
    for (const auto& w : words)
        if (! all.contains (w)) return false;
    return true;
}
} // namespace library

juce::Colour heat (float v)
{
    struct Stop { float at; juce::uint32 colour; };
    static const Stop stops[] { { 0.0f, 0xff0a1046 }, { 0.2f, 0xff1b4fc8 }, { 0.36f, 0xff2f9ad6 }, { 0.5f, 0xffffdc46 }, { 0.66f, 0xffff9620 }, { 0.84f, 0xfff4441a }, { 1.0f, 0xffc00e24 } };
    v = juce::jlimit (0.0f, 1.0f, v);
    for (std::size_t i = 1; i < std::size (stops); ++i)
        if (v <= stops[i].at)
            return juce::Colour (stops[i - 1].colour).interpolatedWith (juce::Colour (stops[i].colour), (v - stops[i - 1].at) / (stops[i].at - stops[i - 1].at));
    return juce::Colour (stops[std::size (stops) - 1].colour);
}

// ---- covers -----------------------------------------------------------------------------------------------------------
namespace
{
struct Palette
{
    juce::Colour back, deep, main, light;
};

Palette paletteFor (const LibrarySong& s, juce::Random& dice)
{
    // (a colour in the title is the colour of the cover)
    struct Hue { const char* word; float hue, sat; };
    static const Hue hues[] { { "red", 0.98f, 0.85f }, { "blue", 0.6f, 0.8f }, { "green", 0.36f, 0.7f }, { "purple", 0.77f, 0.7f }, { "violet", 0.75f, 0.6f }, { "pink", 0.92f, 0.55f }, { "gold", 0.115f, 0.75f }, { "golden", 0.115f, 0.75f },
                              { "yellow", 0.14f, 0.8f }, { "orange", 0.07f, 0.85f }, { "black", 0.0f, 0.0f }, { "white", 0.6f, 0.08f }, { "silver", 0.6f, 0.1f }, { "chrome", 0.58f, 0.18f } };
    const auto words = " " + s.title.toLowerCase().retainCharacters ("abcdefghijklmnopqrstuvwxyz ") + " ";
    for (const auto& c : hues)
        if (words.contains (" " + juce::String (c.word) + " "))
            return { juce::Colour::fromHSV (c.hue, c.sat * 0.8f, 0.06f, 1.0f), juce::Colour::fromHSV (c.hue, c.sat, 0.32f, 1.0f), juce::Colour::fromHSV (c.hue, c.sat, 0.92f, 1.0f), juce::Colour::fromHSV (c.hue, c.sat * 0.25f, 1.0f, 1.0f) };
    const auto t = s.styles.toLowerCase();
    auto has = [&t] (std::initializer_list<const char*> words) {
        for (auto w : words)
            if (t.contains (w)) return true;
        return false;
    };
    auto of = [] (juce::uint32 a, juce::uint32 b, juce::uint32 c, juce::uint32 d) { return Palette { juce::Colour (a), juce::Colour (b), juce::Colour (c), juce::Colour (d) }; };
    if (has ({ "persian", "santoor", "sarangi", "oud", "arab", "world", "indian", "bollywood" })) return of (0xff1a0a11, 0xff6b1023, 0xffd8a13a, 0xfff6e3b4);
    if (has ({ "love", "romantic", "r&b", "soul", "ballad" })) return of (0xff1b0714, 0xff7a1348, 0xffff5e8a, 0xffffd0c2);
    if (has ({ "summer", "tropical", "afro", "happy", "uplifting", "amapiano", "reggaeton", "house" })) return of (0xff2a0f1e, 0xffc93a2b, 0xffff9d2e, 0xffffe58a);
    if (has ({ "chill", "lo-fi", "lofi", "jazz", "nostalgic", "ambient" })) return of (0xff0e1420, 0xff2f4a5e, 0xffd79b6a, 0xfff3e2c6);
    if (has ({ "aggressive", "hype", "rage", "phonk", "drill", "rock", "metal" })) return of (0xff0b0506, 0xff5a0410, 0xffff2a2a, 0xffffc7a8);
    if (has ({ "dark", "moody", "eerie", "xo", "night", "sad", "trap" })) return of (0xff06070f, 0xff231455, 0xffd1204a, 0xffa9c4ff);
    if (has ({ "synth", "wave", "future", "edm", "techno", "hyperpop", "space", "dream" })) return of (0xff07061a, 0xff3a1fae, 0xff24d3ee, 0xfff7a8ff);
    if (has ({ "hip hop", "boom bap", "rap", "west coast", "funk" })) return of (0xff140d0a, 0xff4a2417, 0xffe8963a, 0xfff7e3bd);
    if (has ({ "melodic", "pop", "sad", "emotional" })) return of (0xff0a0b1e, 0xff2a2f7a, 0xff7c6bff, 0xffffd2ee);
    const auto h = dice.nextFloat();
    return { juce::Colour::fromHSV (h, 0.7f, 0.08f, 1.0f), juce::Colour::fromHSV (h, 0.8f, 0.45f, 1.0f), juce::Colour::fromHSV (std::fmod (h + 0.45f, 1.0f), 0.75f, 0.95f, 1.0f),
             juce::Colour::fromHSV (std::fmod (h + 0.52f, 1.0f), 0.25f, 1.0f, 1.0f) };
}

void grain (juce::Image& img, juce::Random& dice, float amount)
{
    juce::Image::BitmapData px (img, juce::Image::BitmapData::readWrite);
    for (int y = 0; y < px.height; ++y)
        for (int x = 0; x < px.width; ++x)
            px.setPixelColour (x, y, px.getPixelColour (x, y).brighter (0.0f).withMultipliedBrightness (1.0f + amount * (dice.nextFloat() - 0.5f)));
}

void heatCover (juce::Image& img, const Palette& p, juce::Random& dice)
{
    const auto n = img.getWidth();
    const auto a = dice.nextFloat() * 6.0f, b = dice.nextFloat() * 6.0f, c = 3.0f + dice.nextFloat() * 5.0f, lean = dice.nextFloat() * 2.0f - 1.0f;
    juce::Image::BitmapData px (img, juce::Image::BitmapData::writeOnly);
    for (int y = 0; y < n; ++y)
        for (int x = 0; x < n; ++x)
        {
            const auto u = (float) x / (float) n, v = (float) y / (float) n;
            const auto bend = 0.10f * std::sin (v * c + a) + 0.05f * std::sin (v * c * 2.7f + b);
            const auto beat = std::fmod (u + bend + lean * v * 0.2f + 2.0f, 1.0f / 7.0f) * 7.0f;
            auto e = 0.55f * std::exp (-beat * 3.0f) + 0.75f * std::pow (v, 2.2f) + 0.25f * std::sin (u * 5.0f + a) * std::sin (v * 6.0f + b);
            e = juce::jlimit (0.0f, 1.0f, e);
            px.setPixelColour (x, y, e < 0.33f ? p.back.interpolatedWith (p.deep, e * 3.0f) : e < 0.66f ? p.deep.interpolatedWith (p.main, (e - 0.33f) * 3.0f) : p.main.interpolatedWith (p.light, (e - 0.66f) * 3.0f));
        }
}

void rugCover (juce::Graphics& g, float n, const Palette& p, juce::Random& dice)
{
    g.fillAll (p.deep);
    const juce::Point<float> c (n / 2, n / 2);
    // borders
    auto r = juce::Rectangle<float> (n, n);
    for (const auto& [colour, inset] : { std::pair { p.back, 0.02f }, { p.main, 0.075f }, { p.back, 0.085f } })
    {
        g.setColour (colour);
        g.fillRect (r.reduced (n * inset));
    }
    g.setColour (p.deep);
    g.fillRect (r.reduced (n * 0.13f));
    g.setColour (p.light);
    for (int side = 0; side < 4; ++side)
        for (int i = 0; i < 17; ++i)
        {
            juce::Path d;
            const auto t = n * (0.09f + 0.82f * ((float) i + 0.5f) / 17.0f), e = n * 0.107f, s = n * 0.014f;
            d.addQuadrilateral (t - s, e, t, e - s, t + s, e, t, e + s);
            g.fillPath (d, juce::AffineTransform::rotation ((float) side * juce::MathConstants<float>::halfPi, c.x, c.y));
        }
    // the medallion: petals round the middle, layer on layer
    const auto fold = 8 + 4 * dice.nextInt (3);
    for (int layer = 0; layer < 5; ++layer)
    {
        const auto reach = n * (0.34f - 0.058f * (float) layer), wide = reach * (0.24f + 0.08f * dice.nextFloat());
        g.setColour (layer % 3 == 0 ? p.back : layer % 3 == 1 ? p.main : p.light);
        for (int k = 0; k < fold; ++k)
        {
            juce::Path petal;
            petal.startNewSubPath (c.x, c.y);
            petal.quadraticTo (c.x - wide, c.y - reach * 0.6f, c.x, c.y - reach);
            petal.quadraticTo (c.x + wide, c.y - reach * 0.6f, c.x, c.y);
            g.fillPath (petal, juce::AffineTransform::rotation (juce::MathConstants<float>::twoPi * ((float) k + 0.5f * (float) (layer % 2)) / (float) fold, c.x, c.y));
        }
    }
    g.setColour (p.back);
    g.fillEllipse (juce::Rectangle<float> (n * 0.1f, n * 0.1f).withCentre (c));
    g.setColour (p.light);
    g.fillEllipse (juce::Rectangle<float> (n * 0.05f, n * 0.05f).withCentre (c));
    // the corners
    g.setColour (p.main);
    for (int k = 0; k < 4; ++k)
        for (int j = 0; j < 3; ++j)
        {
            juce::Path q;
            const auto e = n * 0.135f, s = n * (0.17f - 0.05f * (float) j);
            q.addTriangle (e, e, e + s, e, e, e + s);
            g.setColour (j % 2 == 0 ? p.main : p.back);
            g.fillPath (q, juce::AffineTransform::rotation ((float) k * juce::MathConstants<float>::halfPi, c.x, c.y));
        }
}

void sunCover (juce::Graphics& g, float n, const Palette& p, juce::Random& dice)
{
    g.setGradientFill ({ p.back, 0, 0, p.deep, 0, n * 0.72f, false });
    g.fillAll();
    g.setColour (p.light.withAlpha (0.8f));
    for (int i = 0; i < 70; ++i)
    {
        const auto s = n * (0.001f + 0.004f * dice.nextFloat() * dice.nextFloat());
        g.fillEllipse (dice.nextFloat() * n, dice.nextFloat() * n * 0.6f, s, s);
    }
    const auto side = n * (0.46f + 0.12f * dice.nextFloat());
    const auto sun = juce::Rectangle<float> (side, side).withCentre ({ n * (0.35f + 0.3f * dice.nextFloat()), n * 0.5f });
    g.setGradientFill ({ p.light, sun.getCentreX(), sun.getY(), p.main, sun.getCentreX(), sun.getBottom(), false });
    g.fillEllipse (sun);
    g.setColour (p.deep);
    for (int i = 0; i < 6; ++i)
        g.fillRect (sun.getX(), sun.getY() + side * (0.5f + 0.085f * (float) i), side, side * (0.008f + 0.007f * (float) i));
    // hills, or a sound wave seen from the side
    for (int layer = 0; layer < 5; ++layer)
    {
        juce::Path hill;
        const auto base = n * (0.66f + 0.07f * (float) layer), a = dice.nextFloat() * 6.0f, f = 5.0f + dice.nextFloat() * 9.0f;
        hill.startNewSubPath (0, n);
        for (int x = 0; x <= 80; ++x)
        {
            const auto u = (float) x / 80.0f;
            hill.lineTo (u * n, base - n * 0.055f * (std::sin (u * f + a) + 0.5f * std::abs (std::sin (u * f * 3.1f + a))));
        }
        hill.lineTo (n, n);
        hill.closeSubPath();
        g.setColour (p.deep.interpolatedWith (p.back, 0.25f + 0.18f * (float) layer));
        g.fillPath (hill);
        g.setColour (p.main.withAlpha (0.55f - 0.09f * (float) layer));
        g.strokePath (hill, juce::PathStrokeType (n * 0.004f));
    }
}

void discCover (juce::Graphics& g, float n, const Palette& p, juce::Random& dice)
{
    static const auto disc = juce::ImageCache::getFromMemory (scattahart::scattahdischd_png, scattahart::scattahdischd_pngSize);
    const juce::Point<float> c (n / 2, n / 2);
    g.setGradientFill ({ p.deep, c.x, c.y, p.back, 0, 0, true });
    g.fillAll();
    for (int i = 10; i > 0; --i)
    {
        g.setColour (p.main.withAlpha (0.035f));
        g.fillEllipse (juce::Rectangle<float> (n * (0.66f + 0.045f * (float) i), n * (0.66f + 0.045f * (float) i)).withCentre (c));
    }
    if (disc.isValid())
    {
        juce::Graphics::ScopedSaveState s (g);
        g.addTransform (juce::AffineTransform::rotation (dice.nextFloat() * juce::MathConstants<float>::twoPi, c.x, c.y));
        g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
        g.setOpacity (1.0f);
        g.drawImage (disc, juce::Rectangle<float> (n * 0.78f, n * 0.78f).withCentre (c), juce::RectanglePlacement::centred);
    }
    g.setGradientFill ({ p.main.withAlpha (0.42f), 0, 0, p.light.withAlpha (0.10f), n, n, false });
    g.fillEllipse (juce::Rectangle<float> (n * 0.78f, n * 0.78f).withCentre (c));
}

// ---- 0.9: a cover from the song itself: its genre and vibe choose the scene, the words of its title what is in it, and an
// uploaded sound is drawn from its own wave
bool saysAny (const juce::String& text, std::initializer_list<const char*> words)
{
    for (auto w : words)
        if (text.contains (w)) return true;
    return false;
}
// the whole word ("rain", not "train")
bool names (const juce::String& title, std::initializer_list<const char*> words)
{
    const auto t = " " + title.toLowerCase().retainCharacters ("abcdefghijklmnopqrstuvwxyz ") + " ";
    for (auto w : words)
        if (t.contains (" " + juce::String (w) + " ") || t.contains (" " + juce::String (w) + "s ")) return true;
    return false;
}

void starsOn (juce::Graphics& g, float n, juce::Random& dice, juce::Colour c, int count, float down)
{
    g.setColour (c.withAlpha (0.8f));
    for (int i = 0; i < count; ++i)
    {
        const auto s = n * (0.0015f + 0.004f * dice.nextFloat() * dice.nextFloat());
        g.fillEllipse (dice.nextFloat() * n, dice.nextFloat() * n * down, s, s);
    }
}

void moonOn (juce::Graphics& g, float n, juce::Point<float> at, float size, juce::Colour c)
{
    for (int i = 8; i > 0; --i)
    {
        g.setColour (c.withAlpha (0.03f));
        g.fillEllipse (juce::Rectangle<float> (n * (size + 0.045f * (float) i), n * (size + 0.045f * (float) i)).withCentre (at));
    }
    g.setColour (c);
    g.fillEllipse (juce::Rectangle<float> (n * size, n * size).withCentre (at));
}

// a city at night, its windows lit, the road's lights below
void cityCover (juce::Graphics& g, float n, const Palette& p, juce::Random& dice)
{
    g.setGradientFill ({ p.back, 0, 0, p.deep.interpolatedWith (p.main, 0.35f), 0, n * 0.8f, false });
    g.fillAll();
    starsOn (g, n, dice, p.light, 60, 0.5f);
    moonOn (g, n, { n * (0.25f + 0.5f * dice.nextFloat()), n * 0.24f }, 0.13f + 0.07f * dice.nextFloat(), p.light);
    for (int layer = 0; layer < 3; ++layer)
    {
        const auto wall = p.back.interpolatedWith (p.deep, 0.55f - 0.25f * (float) layer);
        auto x = -n * 0.05f * dice.nextFloat();
        while (x < n)
        {
            const auto w = n * (0.06f + 0.08f * dice.nextFloat()), top = n * (0.36f + 0.13f * (float) layer + 0.2f * dice.nextFloat());
            g.setColour (wall);
            g.fillRect (x, top, w, n - top);
            if (dice.nextInt (5) == 0) g.fillRect (x + w * 0.46f, top - n * 0.09f, w * 0.06f, n * 0.09f);
            const auto cell = n * 0.0145f;
            for (auto wy = top + cell; wy < n * 0.9f; wy += cell * 1.7f)
                for (auto wx = x + cell * 0.7f; wx < x + w - cell; wx += cell * 1.4f)
                    if (dice.nextFloat() < 0.13f + 0.1f * (float) layer)
                    {
                        g.setColour ((dice.nextInt (4) == 0 ? p.main : p.light).withAlpha (0.35f + 0.55f * dice.nextFloat()));
                        g.fillRect (wx, wy, cell * 0.62f, cell * 0.85f);
                    }
            x += w + n * 0.004f;
        }
    }
    g.setGradientFill ({ p.main.withAlpha (0.0f), 0, n * 0.72f, p.main.withAlpha (0.55f), 0, n, false });
    g.fillRect (0.0f, n * 0.72f, n, n * 0.28f);
}

// a neon road into a setting sun
void gridCover (juce::Graphics& g, float n, const Palette& p, juce::Random& dice)
{
    const auto line = n * 0.6f;
    g.setGradientFill ({ p.back, 0, 0, p.deep, 0, line, false });
    g.fillAll();
    starsOn (g, n, dice, p.light, 80, 0.5f);
    const auto side = n * 0.5f;
    const auto sun = juce::Rectangle<float> (side, side).withCentre ({ n * 0.5f, line - side * 0.22f });
    {
        juce::Graphics::ScopedSaveState keep (g);
        g.reduceClipRegion (0, 0, (int) n, (int) line);
        g.setGradientFill ({ p.light, 0, sun.getY(), p.main, 0, line, false });
        g.fillEllipse (sun);
        g.setColour (p.deep);
        for (int i = 0; i < 7; ++i) g.fillRect (sun.getX(), sun.getY() + side * (0.36f + 0.07f * (float) i), side, side * (0.006f + 0.005f * (float) i));
    }
    g.setGradientFill ({ p.deep.darker (0.5f), 0, line, p.back, 0, n, false });
    g.fillRect (0.0f, line, n, n - line);
    g.setColour (p.main.withAlpha (0.85f));
    for (int i = -14; i <= 14; ++i) g.drawLine (n * 0.5f + (float) i * n * 0.035f, line, n * 0.5f + (float) i * n * 0.26f, n, n * 0.0035f);
    for (int i = 0; i < 11; ++i)
    {
        const auto y = line + (n - line) * std::pow ((float) i / 10.0f, 2.1f);
        g.drawLine (0, y, n, y, n * (0.0018f + 0.0004f * (float) i));
    }
    // mountains each side
    for (const auto left : { true, false })
    {
        juce::Path m;
        const auto edge = left ? 0.0f : n;
        m.startNewSubPath (edge, line);
        for (int i = 0; i <= 6; ++i) m.lineTo (left ? n * 0.06f * (float) i : n - n * 0.06f * (float) i, line - n * (0.15f - 0.022f * (float) i) * (0.5f + dice.nextFloat()));
        m.lineTo (left ? n * 0.38f : n * 0.62f, line);
        m.closeSubPath();
        g.setColour (p.back);
        g.fillPath (m);
        g.setColour (p.main.withAlpha (0.8f));
        g.strokePath (m, juce::PathStrokeType (n * 0.003f));
    }
}

// a record turning (hip hop, boom bap, lo-fi, jazz)
void vinylCover (juce::Graphics& g, float n, const Palette& p, juce::Random& dice)
{
    g.setGradientFill ({ p.deep, 0, 0, p.back, n, n, false });
    g.fillAll();
    g.setColour (p.main.withAlpha (0.9f));
    g.fillRect (n * 0.08f, 0.0f, n * 0.05f, n);
    g.setColour (p.light.withAlpha (0.9f));
    g.fillRect (n * 0.145f, 0.0f, n * 0.016f, n);
    const juce::Point<float> c (n * (0.56f + 0.06f * dice.nextFloat()), n * 0.52f);
    const auto r = n * 0.41f;
    g.setColour (juce::Colours::black.withAlpha (0.35f));
    g.fillEllipse (juce::Rectangle<float> (r * 2, r * 2).withCentre (c.translated (n * 0.012f, n * 0.018f)));
    g.setColour (juce::Colour (0xff0b0b0d));
    g.fillEllipse (juce::Rectangle<float> (r * 2, r * 2).withCentre (c));
    for (int i = 0; i < 26; ++i)
    {
        g.setColour (juce::Colours::white.withAlpha (0.03f + 0.05f * dice.nextFloat()));
        const auto q = r * (0.42f + 0.56f * (float) i / 26.0f);
        g.drawEllipse (juce::Rectangle<float> (q * 2, q * 2).withCentre (c), n * 0.0014f);
    }
    // the light on it
    for (const auto turn : { 0.6f, 0.6f + juce::MathConstants<float>::pi })
    {
        juce::Path w;
        w.addPieSegment (juce::Rectangle<float> (r * 1.96f, r * 1.96f).withCentre (c), turn, turn + 0.42f, 0.42f);
        g.setColour (juce::Colours::white.withAlpha (0.09f));
        g.fillPath (w);
    }
    g.setColour (p.main);
    g.fillEllipse (juce::Rectangle<float> (r * 0.76f, r * 0.76f).withCentre (c));
    g.setColour (p.light);
    g.drawEllipse (juce::Rectangle<float> (r * 0.6f, r * 0.6f).withCentre (c), n * 0.006f);
    g.setColour (p.back);
    g.fillEllipse (juce::Rectangle<float> (r * 0.07f, r * 0.07f).withCentre (c));
}

// beams over a floor (house, techno, edm, amapiano)
void clubCover (juce::Graphics& g, float n, const Palette& p, juce::Random& dice)
{
    g.setGradientFill ({ p.back, 0, 0, p.deep, 0, n, false });
    g.fillAll();
    const juce::Point<float> ball (n * 0.5f, n * 0.27f);
    const auto beams = 16;
    const auto turn = dice.nextFloat();
    for (int i = 0; i < beams; ++i)
    {
        juce::Path b;
        const auto a = juce::MathConstants<float>::twoPi * ((float) i + turn) / (float) beams, w = 0.045f + 0.06f * dice.nextFloat();
        b.addTriangle (ball.x, ball.y, ball.x + std::cos (a - w) * n * 1.4f, ball.y + std::sin (a - w) * n * 1.4f, ball.x + std::cos (a + w) * n * 1.4f, ball.y + std::sin (a + w) * n * 1.4f);
        g.setGradientFill ({ (i % 2 == 0 ? p.main : p.light).withAlpha (0.6f), ball.x, ball.y, p.main.withAlpha (0.0f), ball.x + n * 0.9f, ball.y, true });
        g.fillPath (b);
    }
    // the mirror ball
    const auto r = n * 0.17f;
    juce::Path round;
    round.addEllipse (juce::Rectangle<float> (r * 2, r * 2).withCentre (ball));
    {
        juce::Graphics::ScopedSaveState keep (g);
        g.reduceClipRegion (round);
        g.setColour (p.back);
        g.fillPath (round);
        for (int row = -7; row <= 7; ++row)
            for (int col = -9; col <= 9; ++col)
            {
                const auto v = (float) row / 7.5f, u = (float) col / 9.5f;
                const auto half = std::sqrt (juce::jmax (0.0f, 1.0f - v * v));
                const auto x = ball.x + r * std::sin (u * 1.45f) * half, y = ball.y + r * v;
                const auto s = r * 0.115f;
                g.setColour (p.deep.interpolatedWith (dice.nextInt (3) == 0 ? p.light : p.main, dice.nextFloat()));
                g.fillRect (x - s * 0.42f * std::cos (u * 1.4f), y - s * 0.42f, s * 0.86f * std::cos (u * 1.4f), s * 0.86f);
            }
    }
    // hands up
    g.setColour (juce::Colours::black.withAlpha (0.9f));
    for (int i = 0; i < 26; ++i)
    {
        const auto x = n * dice.nextFloat(), h = n * (0.08f + 0.13f * dice.nextFloat()), s = n * 0.045f;
        g.fillEllipse (x, n - h, s, s * 1.15f);
        g.fillRoundedRectangle (x - s * 0.5f, n - h + s, s * 2.0f, h, s * 0.6f);
        if (i % 2 == 0) g.drawLine (x + s * 1.3f, n - h + s * 1.5f, x + s * (1.4f + dice.nextFloat()), n - h - s * 2.0f, s * 0.34f);
    }
}

// liquid colour (psychedelic, spacey, dreamy)
void liquidCover (juce::Image& img, const Palette& p, juce::Random& dice)
{
    const auto n = img.getWidth();
    const auto a = dice.nextFloat() * 6.0f, b = dice.nextFloat() * 6.0f, c = 2.0f + 2.0f * dice.nextFloat();
    juce::Image::BitmapData px (img, juce::Image::BitmapData::writeOnly);
    for (int y = 0; y < n; ++y)
        for (int x = 0; x < n; ++x)
        {
            auto u = (float) x / (float) n - 0.5f, v = (float) y / (float) n - 0.5f;
            for (int k = 1; k < 5; ++k)
            {
                const auto f = (float) k;
                const auto nu = u + 0.16f / f * std::sin (f * c * v * 3.0f + a + f), nv = v + 0.16f / f * std::cos (f * c * u * 3.0f + b + f);
                u = nu, v = nv;
            }
            const auto e = 0.5f + 0.5f * std::sin (9.0f * std::sqrt (u * u + v * v) + 3.0f * u + a);
            auto colour = e < 0.33f ? p.back.interpolatedWith (p.deep, e * 3.0f) : e < 0.66f ? p.deep.interpolatedWith (p.main, (e - 0.33f) * 3.0f) : p.main.interpolatedWith (p.light, (e - 0.66f) * 3.0f);
            px.setPixelColour (x, y, colour);
        }
}

// the sound itself, round a centre: every upload has its own
void waveCover (juce::Graphics& g, float n, const Palette& p, const SoundMap& map)
{
    const juce::Point<float> c (n / 2, n / 2);
    g.setGradientFill ({ p.deep, c.x, c.y, p.back, 0, 0, true });
    g.fillAll();
    const auto count = (int) map.columns.size();
    for (int i = 0; i < count; ++i)
    {
        const auto& q = map.columns[(std::size_t) i];
        const auto a = juce::MathConstants<float>::twoPi * (float) i / (float) count - juce::MathConstants<float>::halfPi;
        const auto from = n * (0.20f - 0.05f * q.body), to = n * (0.215f + 0.245f * q.peak);
        g.setColour (heat (0.12f + 1.2f * q.body + 0.34f * q.bright));
        g.drawLine (c.x + std::cos (a) * from, c.y + std::sin (a) * from, c.x + std::cos (a) * to, c.y + std::sin (a) * to, juce::jmax (1.0f, n * 0.0075f));
    }
    g.setColour (p.light);
    g.fillEllipse (juce::Rectangle<float> (n * 0.035f, n * 0.035f).withCentre (c));
}

// what the title talks about, over the scene
void titleOn (juce::Graphics& g, float n, const Palette& p, const juce::String& title, juce::Random& dice)
{
    if (names (title, { "rain", "rainy", "storm", "tear", "cry", "crying" }))
    {
        g.setColour (p.light.withAlpha (0.38f));
        for (int i = 0; i < 150; ++i)
        {
            const auto x = dice.nextFloat() * n * 1.1f, y = dice.nextFloat() * n, l = n * (0.03f + 0.05f * dice.nextFloat());
            g.drawLine (x, y, x - l * 0.28f, y + l, n * 0.0025f);
        }
    }
    if (names (title, { "snow", "snowy", "winter", "cold", "ice", "icy", "frozen" }))
    {
        for (int i = 0; i < 160; ++i)
        {
            const auto s = n * (0.003f + 0.011f * dice.nextFloat() * dice.nextFloat());
            g.setColour (juce::Colours::white.withAlpha (0.45f + 0.5f * dice.nextFloat()));
            g.fillEllipse (dice.nextFloat() * n, dice.nextFloat() * n, s, s);
        }
    }
    const auto middle = [&] (juce::Path shape, float size) {
        const auto area = juce::Rectangle<float> (n * size, n * size).withCentre ({ n * 0.5f, n * 0.5f });
        shape.applyTransform (shape.getTransformToScaleToFit (area, true));
        for (int i = 6; i > 0; --i)
        {
            g.setColour (p.main.withAlpha (0.07f));
            g.strokePath (shape, juce::PathStrokeType (n * 0.014f * (float) i, juce::PathStrokeType::curved));
        }
        g.setGradientFill ({ p.light, 0, area.getY(), p.main, 0, area.getBottom(), false });
        g.fillPath (shape);
    };
    if (names (title, { "love", "heart", "hearts", "baby", "kiss", "lover" }))
    {
        juce::Path h;
        h.startNewSubPath (0.5f, 0.95f);
        h.cubicTo (-0.25f, 0.45f, 0.08f, -0.15f, 0.5f, 0.22f);
        h.cubicTo (0.92f, -0.15f, 1.25f, 0.45f, 0.5f, 0.95f);
        h.closeSubPath();
        middle (h, 0.36f);
    }
    else if (names (title, { "king", "queen", "crown", "royal", "gold", "golden", "rich", "money" }))
    {
        juce::Path k;
        k.startNewSubPath (0.0f, 1.0f);
        for (auto q : { juce::Point<float> (0.0f, 0.3f), { 0.25f, 0.62f }, { 0.5f, 0.1f }, { 0.75f, 0.62f }, { 1.0f, 0.3f }, { 1.0f, 1.0f } }) k.lineTo (q);
        k.closeSubPath();
        for (auto q : { juce::Point<float> (0.0f, 0.24f), { 0.5f, 0.04f }, { 1.0f, 0.24f } }) k.addEllipse (juce::Rectangle<float> (0.11f, 0.11f).withCentre (q));
        middle (k, 0.36f);
    }
    else if (names (title, { "star", "stars", "fame", "wish" }))
    {
        juce::Path k;
        k.addStar ({ 0.5f, 0.5f }, 5, 0.22f, 0.5f);
        middle (k, 0.34f);
    }
    else if (names (title, { "rose", "flower", "bloom", "garden", "petal" }))
    {
        for (int layer = 0; layer < 4; ++layer)
            for (int k = 0; k < 9 - layer; ++k)
            {
                juce::Path petal;
                const auto reach = n * (0.23f - 0.05f * (float) layer);
                petal.addEllipse (n * 0.5f - reach * 0.32f, n * 0.5f - reach, reach * 0.64f, reach);
                g.setColour (p.main.interpolatedWith (p.light, 0.12f + 0.24f * (float) layer).withAlpha (0.92f));
                g.fillPath (petal, juce::AffineTransform::rotation (juce::MathConstants<float>::twoPi * ((float) k + 0.4f * (float) layer) / (float) (9 - layer), n * 0.5f, n * 0.5f));
            }
        g.setColour (p.back);
        g.fillEllipse (juce::Rectangle<float> (n * 0.05f, n * 0.05f).withCentre ({ n * 0.5f, n * 0.5f }));
    }
}
} // namespace

juce::Image coverArt (const LibrarySong& s, int side)
{
    side = juce::jlimit (16, 3000, side);
    // (the first song of a family gives its look: a remix or an extension resembles nothing else)
    const auto key = s.file.getFileNameWithoutExtension() + "|" + s.title + "|" + s.styles + "|" + juce::String (side);
    static std::map<juce::String, juce::Image> kept;
    if (const auto it = kept.find (key); it != kept.end()) return it->second;
    if (kept.size() > 400) kept.clear();
    juce::Random dice (s.file.getFileNameWithoutExtension().hashCode64());
    // the vibe: what its styles say, else what its title says, else its tempo
    auto song = s;
    if (song.styles.isEmpty()) song.styles = s.title;
    if (song.styles.isEmpty() || (s.kind == "upload" && ! saysAny (song.styles.toLowerCase(), { "trap", "house", "r&b", "drill", "lofi", "lo-fi", "jazz", "persian", "rock" })))
        song.styles << (s.bpm > 0.0 && s.bpm < 95.0 ? ", chill" : s.bpm > 117.0 && s.bpm < 131.0 ? ", house" : ", dark");
    const auto p = paletteFor (song, dice);
    juce::Image img (juce::Image::ARGB, side, side, true);
    const auto t = song.styles.toLowerCase();
    const auto n = (float) side;
    enum Scene { disc, heatwave, rug, sun, city, grid, vinyl, club, liquid, wave };
    std::shared_ptr<const SoundMap> map;
    int scene = dice.nextInt (2) == 0 ? disc : heatwave;
    if (s.kind == "upload")
    {
        juce::WavAudioFormat wav;
        if (std::unique_ptr<juce::AudioFormatReader> r (wav.createReaderFor (s.file.createInputStream().release(), true)); r != nullptr) map = makeSoundMap (*r, 200);
        if (map != nullptr && ! map->columns.empty()) scene = wave;
    }
    // (the more telling words first)
    else if (saysAny (t, { "persian", "santoor", "setar", "oud", "sarangi", "arab", "desi", "bollywood", "qawwali" })) scene = rug;
    else if (names (s.title, { "city", "street", "streetlight", "downtown", "midnight", "awake" })) scene = city;
    else if (names (s.title, { "road", "drive", "highway", "neon", "ride" }) || saysAny (t, { "80s", "synthwave", "synth-wave", "synth wave", "retro" })) scene = grid;
    else if (names (s.title, { "fire", "burn", "burning", "flame", "hell", "heat" })) scene = heatwave;
    else if (names (s.title, { "sun", "summer", "sunday", "sunset", "sunrise", "beach", "ocean", "sea", "island" })) scene = sun;
    else if (saysAny (t, { "psychedelic", "utopia", "spacey", "space", "dreamy", "hyperpop", "cloud rap", "ambient" })) scene = liquid;
    else if (saysAny (t, { "afro", "reggaeton", "dancehall", "tropical", "summer", "country" })) scene = sun;
    else if (saysAny (t, { "house", "techno", "edm", "amapiano", "garage", "club", "dance", "disco" })) scene = club;
    else if (saysAny (t, { "boom bap", "hip hop", "lo-fi", "lofi", "jazz", "soul", "west coast", "vinyl", "funk" })) scene = vinyl;
    else if (saysAny (t, { "trapwave", "wavey", "toronto", "r&b", "xo", "night", "drill", "moody", "melodic rap" })) scene = dice.nextInt (3) == 0 ? disc : city;
    else if (saysAny (t, { "phonk", "rage", "rock", "metal", "aggressive" })) scene = heatwave;
    if (scene == heatwave) heatCover (img, p, dice);
    if (scene == liquid) liquidCover (img, p, dice);
    {
        juce::Graphics g (img);
        switch (scene)
        {
            case rug: rugCover (g, n, p, dice); break;
            case sun: sunCover (g, n, p, dice); break;
            case city: cityCover (g, n, p, dice); break;
            case grid: gridCover (g, n, p, dice); break;
            case vinyl: vinylCover (g, n, p, dice); break;
            case club: clubCover (g, n, p, dice); break;
            case wave: waveCover (g, n, p, *map); break;
            case disc: discCover (g, n, p, dice); break;
            default: break;
        }
        if (scene != rug && scene != wave) titleOn (g, n, p, s.title, dice);
    }
    if (side >= 200) grain (img, dice, 0.10f);
    kept[key] = img;
    return img;
}

// ---- the sound as heat ------------------------------------------------------------------------------------------------
std::shared_ptr<const SoundMap> makeSoundMap (juce::AudioFormatReader& reader, int count)
{
    auto map = std::make_shared<SoundMap>();
    if (reader.lengthInSamples < count || count < 1) return map;
    map->columns.resize ((std::size_t) count);
    const auto step = (double) reader.lengthInSamples / count;
    // (long songs: a slice of each column is enough to know how it sounds)
    const auto read = (int) juce::jlimit (64.0, 8192.0, step);
    juce::AudioBuffer<float> b ((int) juce::jmin (2u, reader.numChannels), read);
    float loudest = 1.0e-6f;
    for (int i = 0; i < count; ++i)
    {
        reader.read (&b, 0, read, (juce::int64) (step * i), true, b.getNumChannels() > 1);
        const auto* x = b.getReadPointer (0);
        double sum = 0.0, diff = 0.0;
        for (int k = 0; k < read; ++k)
        {
            sum += (double) x[k] * x[k];
            if (k > 0) diff += (double) (x[k] - x[k - 1]) * (x[k] - x[k - 1]);
        }
        auto& c = map->columns[(std::size_t) i];
        c.peak = b.getMagnitude (0, read);
        c.body = (float) std::sqrt (sum / read);
        // how fast it moves against how big it is: ~2 pi f / rate for a tone at f. 100 Hz -> 0, 6 kHz -> 1
        const auto hz = sum > 1.0e-9 ? std::sqrt (diff / sum) * reader.sampleRate / 6.2831853 : 0.0;
        c.bright = (float) juce::jlimit (0.0, 1.0, std::log2 (juce::jmax (hz, 100.0) / 100.0) / std::log2 (60.0));
        loudest = juce::jmax (loudest, c.peak);
    }
    for (auto& c : map->columns) c.peak /= loudest, c.body /= loudest;
    return map;
}

void soundMap (const juce::File& f, std::function<void (std::shared_ptr<const SoundMap>)> ready)
{
    static std::map<juce::String, std::shared_ptr<const SoundMap>> kept; // (message thread only)
    const auto key = f.getFullPathName() + juce::String (f.getLastModificationTime().toMilliseconds());
    if (const auto it = kept.find (key); it != kept.end())
    {
        ready (it->second);
        return;
    }
    juce::Thread::launch ([f, key, ready = std::move (ready)] {
        juce::WavAudioFormat wav;
        std::shared_ptr<const SoundMap> map;
        if (std::unique_ptr<juce::AudioFormatReader> r (wav.createReaderFor (f.createInputStream().release(), true)); r != nullptr) map = makeSoundMap (*r);
        else map = std::make_shared<SoundMap>();
        juce::MessageManager::callAsync ([key, map, ready] {
            kept[key] = map;
            ready (map);
        });
    });
}
} // namespace lynx::skah
