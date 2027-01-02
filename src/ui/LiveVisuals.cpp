#include "ui/LiveVisuals.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <utility>

#include "engine/AudioEngine.h"
#include "platform/Paths.h"
#include "ui/I18n.h"
#include "ui/Theme.h"

#include "ScattahArt.h"

namespace lynx
{
namespace
{
struct Stop { float at; juce::uint32 rgb; };
// blue only at the cold end, then yellow, orange, red (the website's heat); all fire; fire with a blue and violet edge
constexpr Stop thermalStops[] { { 0, 0x05030a }, { .16f, 0x14104a }, { .30f, 0x2347e8 }, { .42f, 0x16b6d8 }, { .54f, 0xffd23c }, { .68f, 0xff8a1a }, { .84f, 0xff2a3a }, { 1, 0xfff3e6 } };
constexpr Stop fireStops[] { { 0, 0x070204 }, { .22f, 0x3a0613 }, { .45f, 0xa80f22 }, { .64f, 0xff2a1f }, { .80f, 0xff8a1a }, { .92f, 0xffd23c }, { 1, 0xfffbe8 } };
constexpr Stop edgeStops[] { { 0, 0x05030a }, { .14f, 0x101a5c }, { .26f, 0x2a5bff }, { .36f, 0x7a1fa8 }, { .50f, 0xe8203f }, { .68f, 0xff6a1a }, { .84f, 0xffc23c }, { 1, 0xffffff } };

// Scattah's own set: the heat goes blue, orange, a little yellow, red; the rings purple and cyan; the levels green and yellow;
// the wave green, and red while recording
constexpr Stop heatStops[] { { 0, 0x05040c }, { .10f, 0x0a1450 }, { .24f, 0x1f4dff }, { .33f, 0x3f8dff }, { .42f, 0xff7418 }, { .58f, 0xff961c }, { .68f, 0xffd83c }, { .77f, 0xff5c1c }, { .90f, 0xff1a30 }, { 1, 0xff4a5a } };
constexpr Stop ringStops[] { { 0, 0x1a0633 }, { .35f, 0x7a1cff }, { .54f, 0xb030ff }, { .66f, 0x6a6cff }, { .76f, 0x19c8f0 }, { 1, 0x7ff6ff } };
constexpr Stop levelStops[] { { 0, 0x04240f }, { .22f, 0x0f8a3a }, { .55f, 0x2ee05a }, { .72f, 0xb4ec3a }, { .84f, 0xffe23c }, { .90f, 0xff8a20 }, { .94f, 0xff2438 }, { 1, 0xff3a48 } };
constexpr Stop greenStops[] { { 0, 0x03120a }, { .36f, 0x17b84f }, { .66f, 0x2ff07a }, { 1, 0xd2ffe0 } };
// 1.7.5, the themes' own heat: Scattah Night's cool mood, electric blue into cyan and white (the wave stays green);
// Scattah Light's warm mood, the heat in negative, deep green into orange on black, and the wave pink crimson
constexpr Stop coolHeatStops[] { { 0, 0x02040c }, { .12f, 0x06124a }, { .28f, 0x0f3dff }, { .44f, 0x1f8fff }, { .60f, 0x19d8ff }, { .76f, 0x7ff4ff }, { .90f, 0xd8fbff }, { 1, 0xffffff } };
constexpr Stop negativeHeatStops[] { { 0, 0x020302 }, { .12f, 0x06240c }, { .28f, 0x0f8a2e }, { .42f, 0x3ee05a }, { .56f, 0xff7a12 }, { .70f, 0xff9a1c }, { .84f, 0xffb43c }, { 1, 0xfff0d8 } };
constexpr Stop crimsonStops[] { { 0, 0x140308 }, { .36f, 0xdc1f4c }, { .66f, 0xff3d78 }, { 1, 0xffd6e4 } };
constexpr Stop redStops[] { { 0, 0x140306 }, { .36f, 0xd01230 }, { .66f, 0xff2a45 }, { 1, 0xffd0d6 } };

constexpr double pi = 3.14159265358979323846;
constexpr int fftSize = 4096;

void transform (std::vector<float>& re, std::vector<float>& im)
{
    static const auto turns = [] {
        std::vector<std::complex<float>> t (fftSize / 2);
        for (int i = 0; i < fftSize / 2; ++i) t[(std::size_t) i] = std::polar (1.0f, (float) (-2.0 * pi * i / fftSize));
        return t;
    }();
    for (int i = 1, j = 0; i < fftSize; ++i)
    {
        auto bit = fftSize >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) { std::swap (re[(std::size_t) i], re[(std::size_t) j]); std::swap (im[(std::size_t) i], im[(std::size_t) j]); }
    }
    for (int len = 2; len <= fftSize; len <<= 1)
        for (int i = 0; i < fftSize; i += len)
            for (int k = 0; k < len / 2; ++k)
            {
                const auto w = turns[(std::size_t) (k * (fftSize / len))];
                const auto a = (std::size_t) (i + k), b = (std::size_t) (i + k + len / 2);
                const auto r = re[b] * w.real() - im[b] * w.imag(), m = re[b] * w.imag() + im[b] * w.real();
                re[b] = re[a] - r; im[b] = im[a] - m;
                re[a] += r; im[a] += m;
            }
}

// how loud the ear finds `hz` (BS.1770's K weighting, as power)
double ear (double hz) noexcept
{
    const auto shelf = 1.0 + 1.512 / (1.0 + std::pow (1650.0 / std::max (1.0, hz), 4.0)); // (+4 dB above ~2 kHz)
    const auto low = std::pow (hz, 4.0) / (std::pow (hz, 4.0) + std::pow (38.0, 4.0));
    return shelf * low;
}

class VisualsWindow final : public juce::DocumentWindow
{
public:
    explicit VisualsWindow (AudioEngine& e) : DocumentWindow (tr ("Live visuals"), juce::Colours::black, closeButton | maximiseButton)
    {
        setUsingNativeTitleBar (true);
        auto* c = new LiveVisuals (e, true);
        c->setSize (1180, 360);
        setContentOwned (c, true);
        setResizable (true, false);
        setResizeLimits (480, 140, 8000, 4000);
        centreWithSize (getWidth(), getHeight());
        setVisible (true);
    }
    void closeButtonPressed() override { current().reset(); }
    static std::unique_ptr<VisualsWindow>& current()
    {
        static std::unique_ptr<VisualsWindow> w;
        return w;
    }
};
} // namespace

LiveVisuals::Options LiveVisuals::Options::load()
{
    Options o;
    const auto f = platform::settingsFile ("live-visuals.json");
    if (const auto v = juce::JSON::parse (f); v.isObject())
    {
        o.shown = (bool) v.getProperty ("shown", true);
        o.glass = (bool) v.getProperty ("glass", true);
        o.height = juce::jlimit (leastHeight, mostHeight, (int) v.getProperty ("height", o.height));
        o.colours = (Colours) juce::jlimit (0, (int) Colours::count - 1, (int) v.getProperty ("colours", 0));
        o.barPage = juce::jlimit (0, 2, (int) v.getProperty ("barPage", o.barPage));
        if ((int) v.getProperty ("format", 1) < 2 && o.height >= 190) o.height = 166; // (1.7.1, once: a tall one had the bar's room in it; smaller, so that the tracks show)
    }
    return o;
}
void LiveVisuals::Options::save() const
{
    auto* o = new juce::DynamicObject();
    o->setProperty ("shown", shown);
    o->setProperty ("glass", glass);
    o->setProperty ("height", height);
    o->setProperty ("colours", (int) colours);
    o->setProperty ("barPage", barPage);
    o->setProperty ("format", 2);
    const auto f = platform::settingsFile ("live-visuals.json");
    f.getParentDirectory().createDirectory();
    f.replaceWithText (juce::JSON::toString (juce::var (o)), false, false, "\n");
}
LiveVisuals::Options& LiveVisuals::options()
{
    static auto o = Options::load();
    return o;
}

LiveVisuals::LiveVisuals (AudioEngine& e, bool inWindow) : engine (e), window (inWindow), wave (size), sides (size), window2048 (size), re (fftSize), im (fftSize)
{
    for (int i = 0; i < size; ++i)
        window2048[(std::size_t) i] = (float) (0.5 - 0.5 * std::cos (2.0 * pi * i / size));
    setOpaque (true);
    startTimerHz (30);
}
LiveVisuals::~LiveVisuals() { stopTimer(); }

void LiveVisuals::makeColours()
{
    madeFor = options().colours;
    madeForMood = (int) theme::colourMood;
    const auto fill = [] (std::array<Tone, 256>& table, const Stop* s, int n) {
        for (int i = 0; i < 256; ++i)
        {
            const auto x = (float) i / 255.0f;
            auto k = 0;
            while (k < n - 2 && x > s[k + 1].at) ++k;
            const auto f = juce::jlimit (0.0f, 1.0f, (x - s[k].at) / (s[k + 1].at - s[k].at));
            const auto mix = [&] (int shift) {
                const auto a = (float) ((s[k].rgb >> shift) & 255), b = (float) ((s[k + 1].rgb >> shift) & 255);
                return (int) (a + (b - a) * f);
            };
            table[(std::size_t) i] = { mix (16), mix (8), mix (0) };
        }
    };
    fill (redTable, redStops, (int) std::size (redStops));
    if (madeFor == Colours::scattah)
    {
        const auto mood = theme::colourMood;
        if (mood == theme::ColourMood::cool) fill (tables[0], coolHeatStops, (int) std::size (coolHeatStops));
        else if (mood == theme::ColourMood::warm) fill (tables[0], negativeHeatStops, (int) std::size (negativeHeatStops));
        else fill (tables[0], heatStops, (int) std::size (heatStops));
        fill (tables[1], ringStops, (int) std::size (ringStops));
        fill (tables[2], levelStops, (int) std::size (levelStops));
        if (mood == theme::ColourMood::warm) fill (tables[3], crimsonStops, (int) std::size (crimsonStops));
        else fill (tables[3], greenStops, (int) std::size (greenStops));
        return;
    }
    for (auto& t : tables)
        if (madeFor == Colours::fire) fill (t, fireStops, (int) std::size (fireStops));
        else if (madeFor == Colours::fireBlue) fill (t, edgeStops, (int) std::size (edgeStops));
        else fill (t, thermalStops, (int) std::size (thermalStops));
}

void LiveVisuals::timerCallback()
{
    const auto now = juce::Time::getMillisecondCounterHiRes();
    const auto seconds = lastMs > 0.0 ? juce::jlimit (0.005, 0.25, (now - lastMs) / 1000.0) : 1.0 / 30.0;
    lastMs = now;
    if (! isShowing() && ! listening)
        return;
    std::array<float, size> m, s;
    engine.copyScope (m.data(), size);
    engine.copyScopeSide (s.data(), size);
    for (int i = 0; i < size; ++i) // (a plugin's NaN is silence here)
    {
        if (! std::isfinite (m[(std::size_t) i])) m[(std::size_t) i] = 0.0f;
        if (! std::isfinite (s[(std::size_t) i])) s[(std::size_t) i] = 0.0f;
    }
    // the samples stay in the engine's ring when the sound stops: the same ones twice are silence
    const auto same = std::equal (m.begin(), m.end(), wave.begin()) && std::equal (s.begin(), s.end(), sides.begin());
    if (same) { m.fill (0.0f); s.fill (0.0f); }
    auto rate = 48000.0;
    if (auto* d = engine.getDeviceManager().getCurrentAudioDevice()) rate = d->getCurrentSampleRate() > 0.0 ? d->getCurrentSampleRate() : rate;
    const auto rested = still;
    const auto wasRecording = std::exchange (recording, engine.isRecording());
    step (m.data(), s.data(), rate, seconds);
    if (! (rested && still) || wasRecording != recording || madeFor != options().colours || madeForMood != (int) theme::colourMood) // (nothing moves: nothing is drawn)
        repaint();
}

void LiveVisuals::step (const float* mid, const float* side, double rate, double seconds)
{
    std::copy (mid, mid + size, wave.begin());
    std::copy (side, side + size, sides.begin());
    // both transforms at once: the middle as the real part, the side as the imaginary one
    std::fill (re.begin(), re.end(), 0.0f);
    std::fill (im.begin(), im.end(), 0.0f);
    float pl = 0.0f, pr = 0.0f;
    for (int i = 0; i < size; ++i)
    {
        const auto k = (std::size_t) i;
        re[k] = wave[k] * window2048[k];
        im[k] = sides[k] * window2048[k];
        pl = std::max (pl, std::abs (wave[k] + sides[k]));
        pr = std::max (pr, std::abs (wave[k] - sides[k]));
    }
    const auto fall = (float) std::exp (-seconds * 3.2);
    peakL = std::max (pl, peakL * fall);
    peakR = std::max (pr, peakR * fall);
    transform (re, im);
    // |M|² + |S|² of a bin = (|Z(k)|² + |Z(-k)|²) / 2
    static thread_local std::array<float, fftSize / 2> both;
    auto heard = 0.0;
    for (int k = 1; k < fftSize / 2; ++k)
    {
        const auto a = (std::size_t) k, b = (std::size_t) (fftSize - k);
        const auto p = 0.5f * (re[a] * re[a] + im[a] * im[a] + re[b] * re[b] + im[b] * im[b]);
        both[a] = p;
        heard += p * ear (k * rate / fftSize);
    }
    both[0] = both[1];
    // L² + R² = 2 (M² + S²); the window keeps 3/8 of the energy
    const auto mean = 2.0 * heard * 2.0 / fftSize / (0.375 * size);
    power += (mean - power) * (1.0 - std::exp (-seconds / 0.35));
    lufs = (float) (power > 1.0e-7 ? -0.691 + 10.0 * std::log10 (power) : -70.0);

    const auto up = (float) (1.0 - std::exp (-seconds * 36.0)), down = (float) (1.0 - std::exp (-seconds * 7.5));
    auto most = 0.0f;
    for (int b = 0; b < bands; ++b)
    {
        const auto hz = 24.0 * std::pow (20000.0 / 24.0, (double) b / (bands - 1));
        const auto next = hz * std::pow (20000.0 / 24.0, 1.0 / (bands - 1));
        const auto at = std::min (hz * fftSize / rate, fftSize / 2 - 2.0), to = std::min (next * fftSize / rate, fftSize / 2 - 1.0);
        auto p = 0.0f;
        if (to - at < 1.0)
        {
            const auto i = (std::size_t) at;
            p = both[i] + (both[i + 1] - both[i]) * (float) (at - (double) i);
        }
        else
            for (auto i = (std::size_t) at; i <= (std::size_t) to; ++i) p = std::max (p, both[i]);
        const auto db = 10.0 * std::log10 (p * 16.0 / ((double) size * size) + 1.0e-14) + 2.9 * std::log2 (hz / 1000.0);
        const auto v = (float) juce::jlimit (0.0, 1.0, (db + 62.0) / 58.0);
        auto& l = level[(std::size_t) b];
        l += (v - l) * (v > l ? up : down);
        auto& h = held[(std::size_t) b];
        h = std::max (h - (float) seconds * 0.22f, l);
        most = std::max (most, h);
    }
    // the body of the heat: each band warms the ones around it, and it cools slowly
    // (0.11: all the way across: the highs are quieter than the lows in every song, so they get a lift, and while there is
    // sound no part of it is left without its blue)
    auto body = 0.0f;
    for (const auto l : level) body += l / (float) bands;
    const auto least = 0.30f * std::min (1.0f, body * 2.4f);
    std::array<float, bands> wide {}, soft {};
    for (int b = 0; b < bands; ++b)
    {
        auto top = 0.0f, sum = 0.0f;
        for (int k = std::max (0, b - 12); k <= std::min (bands - 1, b + 12); ++k) top = std::max (top, level[(std::size_t) k]);
        for (int k = -9; k <= 9; ++k) sum += level[(std::size_t) juce::jlimit (0, bands - 1, b + k)];
        const auto across = (float) b / (float) (bands - 1);
        wide[(std::size_t) b] = std::max (least * (0.85f + 0.15f * (float) std::sin (clock * 1.3 + across * 9.0)), std::pow (0.75f * top + 0.25f * sum / 19.0f, 1.0f - 0.32f * across));
    }
    for (int pass = 0; pass < 2; ++pass)
    {
        for (int b = 0; b < bands; ++b)
        {
            auto sum = 0.0f;
            for (int k = -11; k <= 11; ++k) sum += wide[(std::size_t) juce::jlimit (0, bands - 1, b + k)];
            soft[(std::size_t) b] = sum / 23.0f;
        }
        wide = soft;
    }
    const auto follow = (float) (1.0 - std::exp (-seconds * 15.0));
    for (int b = 0; b < bands; ++b)
        warm[(std::size_t) b] += (0.93f * soft[(std::size_t) b] - warm[(std::size_t) b]) * follow;
    clock += seconds;

    // the disc: a turn every four bars while there is sound; the kick (the lowest bands jumping up) pushes it and lights it
    {
        auto low = 0.0f;
        for (int b = 0; b < bands / 5; ++b) low = std::max (low, level[(std::size_t) b]);
        if (low - lowWas > 0.10f && low > 0.35f) push = std::min (1.0f, push + 0.7f);
        lowWas = low;
        push *= (float) std::exp (-seconds * 5.5);
        const auto bpm = juce::jlimit (40.0, 220.0, engine.getSong().bpm);
        if (most > 0.01f) turned = (float) std::fmod (turned + seconds * (bpm / 60.0 / 16.0) * 2.0 * pi * (0.75 + 1.5 * push), 2.0 * pi);
    }

    still = most < 0.004f && peakL < 0.002f && peakR < 0.002f;
}

// The tracks under the strip as thick glass shows them: blurred, bent at the rim, a little darker, with the light on its edge
void LiveVisuals::makeGlass (int W, int H, float scale)
{
    const auto started = juce::Time::getMillisecondCounterHiRes();
    constexpr auto q = 1.0f / 3.0f; // (it is blurred: a third of the size holds all there is to see)
    const auto w = getWidth(), h = getHeight(), sw = (int) std::ceil ((float) w * q) + 1, sh = (int) std::ceil ((float) h * q) + 1;
    juce::Image small (juce::Image::ARGB, sw, sh, true, juce::SoftwareImageType());
    {
        juce::Graphics g (small);
        g.fillAll (juce::Colour (0xff0a0710));
        g.addTransform (juce::AffineTransform::scale (q));
        g.setImageResamplingQuality (juce::Graphics::lowResamplingQuality);
        behind (g);
    }
    glassSeen = juce::Time::getMillisecondCounterHiRes() - started;
    // two box blurs each way, in whole numbers
    std::vector<std::uint16_t> other ((std::size_t) (juce::jmax (sw, sh) * 3));
    {
        juce::Image::BitmapData px (small, juce::Image::BitmapData::readWrite);
        const auto blur = [&other] (juce::uint8* first, int n, int step) { // (BGRA bytes; radius 1 ends clamped, 5 wide)
            for (int pass = 0; pass < 2; ++pass)
                for (int c = 0; c < 3; ++c)
                {
                    auto* p = first + c;
                    const auto at = [&] (int k) { return (int) p[(k < 0 ? 0 : k >= n ? n - 1 : k) * step]; };
                    auto sum = at (0) * 3 + at (1) + at (2);
                    for (int k = 0; k < n; ++k)
                    {
                        other[(std::size_t) k] = (std::uint16_t) ((sum * 13108) >> 16);
                        sum += at (k + 3) - at (k - 2);
                    }
                    for (int k = 0; k < n; ++k) p[k * step] = (juce::uint8) other[(std::size_t) k];
                }
        };
        for (int y = 0; y < sh; ++y) blur (px.getLinePointer (y), sw, px.pixelStride);
        for (int x = 0; x < sw; ++x) blur (px.getPixelPointer (x, 0), sh, px.lineStride);
    }

    if (ground.getWidth() != W || ground.getHeight() != H) ground = juce::Image (juce::Image::ARGB, W, H, false, juce::SoftwareImageType());
    const juce::Rectangle<float> plate (6.0f, 4.0f, (float) w - 12.0f, (float) h - 9.0f);
    const auto round = juce::jmin (20.0f, plate.getHeight() * 0.5f);
    constexpr auto rim = 18.0f;
    {
        // the middle of the plate: the picture, darker, with the light falling on its upper half; and up to its full size,
        // a row at a time, two colours at once in one number
        juce::Image lit = small.createCopy();
        {
            juce::Image::BitmapData px (lit, juce::Image::BitmapData::readWrite);
            for (int y = 0; y < sh; ++y)
            {
                const auto gloss = 0.10f * std::pow (juce::jlimit (0.0f, 1.0f, 1.0f - ((float) y / q - plate.getY()) / (plate.getHeight() * 0.5f)), 1.5f);
                auto* row = reinterpret_cast<juce::PixelARGB*> (px.getLinePointer (y));
                const auto keep = (int) (256.0f * 0.66f * (1.0f - gloss)), add = (int) (256.0f * (3.0f + gloss * 252.0f));
                for (int x = 0; x < sw; ++x)
                    row[x].setARGB (255, (juce::uint8) juce::jmin (255, (row[x].getRed() * keep + add) >> 8), (juce::uint8) juce::jmin (255, (row[x].getGreen() * keep + add) >> 8), (juce::uint8) juce::jmin (255, (row[x].getBlue() * keep + add + 512) >> 8));
            }
        }
        const juce::Image::BitmapData in (lit, juce::Image::BitmapData::readOnly);
        juce::Image::BitmapData to (ground, juce::Image::BitmapData::writeOnly);
        std::vector<std::uint32_t> line ((std::size_t) sw + 1);
        std::vector<std::pair<int, std::uint32_t>> where ((std::size_t) W);
        const auto place = [&] (int at, int size) {
            const auto f = juce::jlimit (0.0f, (float) size - 1.001f, ((float) at + 0.5f) * q / scale - 0.5f);
            return std::pair<int, std::uint32_t> { (int) f, (std::uint32_t) ((f - std::floor (f)) * 256.0f) };
        };
        const auto blend = [] (std::uint32_t a, std::uint32_t b, std::uint32_t k) {
            const auto rb = (((a & 0xff00ffu) * (256u - k) + (b & 0xff00ffu) * k) >> 8) & 0xff00ffu;
            const auto ag = (((a >> 8) & 0xff00ffu) * (256u - k) + ((b >> 8) & 0xff00ffu) * k) & 0xff00ff00u;
            return rb | ag;
        };
        for (int x = 0; x < W; ++x) where[(std::size_t) x] = place (x, sw);
        for (int y = 0; y < H; ++y)
        {
            const auto [iy, v] = place (y, sh);
            const auto* a = reinterpret_cast<const std::uint32_t*> (in.getLinePointer (iy));
            const auto* b = reinterpret_cast<const std::uint32_t*> (in.getLinePointer (juce::jmin (sh - 1, iy + 1)));
            for (int x = 0; x < sw; ++x) line[(std::size_t) x] = blend (a[x], b[x], v);
            line[(std::size_t) sw] = line[(std::size_t) sw - 1];
            auto* row = reinterpret_cast<std::uint32_t*> (to.getLinePointer (y));
            for (int x = 0; x < W; ++x)
            {
                const auto& [ix, u] = where[(std::size_t) x];
                row[x] = blend (line[(std::size_t) ix], line[(std::size_t) ix + 1], u) | 0xff000000u;
            }
        }
    }
    // its rim, bent and lit, and its shadow outside: pixel by pixel, round the edge only
    juce::Image::BitmapData out (ground, juce::Image::BitmapData::readWrite);
    const juce::Image::BitmapData from (small, juce::Image::BitmapData::readOnly);
    const auto one = 1.0f / scale;
    const auto cx = plate.getCentreX(), cy = plate.getCentreY(), hx = plate.getWidth() * 0.5f - round, hy = plate.getHeight() * 0.5f - round;
    const auto inLeft = (int) ((plate.getX() + round + 2.0f) * scale), inRight = (int) ((plate.getRight() - round - 2.0f) * scale);
    for (int y = 0; y < H; ++y)
    {
        auto* row = reinterpret_cast<juce::PixelARGB*> (out.getLinePointer (y));
        const auto ly = ((float) y + 0.5f) * one;
        const auto level2 = juce::jmin (ly - plate.getY(), plate.getBottom() - ly) > rim; // (a row that only touches the rim at its ends)
        const auto gloss = 0.10f * std::pow (juce::jlimit (0.0f, 1.0f, 1.0f - (ly - plate.getY()) / (plate.getHeight() * 0.5f)), 1.5f);
        for (int x = 0; x < W; ++x)
        {
            if (level2 && x == inLeft && inRight > inLeft) x = inRight;
            const auto lx = ((float) x + 0.5f) * one;
            // how far from the plate's edge (inside: below 0) and which way out
            const auto dx = std::abs (lx - cx) - hx, dy = std::abs (ly - cy) - hy;
            const auto corner = dx > 0.0f && dy > 0.0f;
            const auto far = corner ? std::sqrt (dx * dx + dy * dy) : std::max (dx, dy);
            const auto d = far - round;
            if (d <= -rim) continue;
            auto nx = 0.0f, ny = 0.0f;
            if (corner) nx = dx / far, ny = dy / far;
            else if (dx > dy) nx = 1.0f;
            else ny = 1.0f;
            if (lx < cx) nx = -nx;
            if (ly < cy) ny = -ny;
            auto fx = lx, fy = ly, light = 0.0f, shade = 0.66f;
            if (d <= 0.0f)
            {
                const auto t = 1.0f + d / rim, bend = t * t * 16.0f;
                fx -= nx * bend;
                fy -= ny * bend;
                const auto facing = -(nx * 0.55f + ny * 0.83f);
                const auto lit = std::max (0.0f, facing) + 0.55f * std::max (0.0f, -facing) + 0.12f;
                const auto thin = (d + 1.1f) / 0.75f, soft = (d + 4.0f) / 3.5f;
                light = lit * ((thin * thin < 9.0f ? 0.95f * std::exp (-thin * thin) : 0.0f) + (soft * soft < 7.0f ? 0.15f * std::exp (-soft * soft) : 0.0f));
            }
            else shade = 0.55f + 0.09f * std::min (6.0f, d); // (outside: its shadow)
            const auto sx = juce::jlimit (0.0f, (float) sw - 1.001f, fx * q - 0.5f), sy = juce::jlimit (0.0f, (float) sh - 1.001f, fy * q - 0.5f);
            const auto ix = (int) sx, iy = (int) sy;
            const auto u = sx - (float) ix, v = sy - (float) iy;
            const auto* a = reinterpret_cast<const juce::PixelARGB*> (from.getLinePointer (iy)) + ix;
            const auto* b = reinterpret_cast<const juce::PixelARGB*> (from.getLinePointer (iy + 1)) + ix;
            const auto white = d <= 0.0f ? light + gloss * (1.0f - light) : 0.0f;
            const auto mix = [&] (int a0, int a1, int b0, int b1, float lift) {
                const auto top = (float) a0 + (float) (a1 - a0) * u, low = (float) b0 + (float) (b1 - b0) * u;
                const auto under = (top + (low - top) * v) * shade + (d <= 0.0f ? lift : 0.0f);
                return (juce::uint8) juce::jlimit (0.0f, 255.0f, under + white * (255.0f - under));
            };
            row[x].setARGB (255, mix (a[0].getRed(), a[1].getRed(), b[0].getRed(), b[1].getRed(), 2.5f), mix (a[0].getGreen(), a[1].getGreen(), b[0].getGreen(), b[1].getGreen(), 2.5f),
                            mix (a[0].getBlue(), a[1].getBlue(), b[0].getBlue(), b[1].getBlue(), 4.5f));
        }
    }
    glassCost = juce::Time::getMillisecondCounterHiRes() - started;
}

void LiveVisuals::render (juce::Image& image, float scale, int height, bool onGlass)
{
    if (madeFor != options().colours || madeForMood != (int) theme::colourMood) makeColours();
    const std::array<Tone, 256>* now = &tables[0];
    const auto tone = [&now] (float x) { return (*now)[(std::size_t) juce::jlimit (0, 255, (int) (x * 255.0f))]; };
    const int W = image.getWidth(), H = height;
    auto held2 = std::make_unique<juce::Image::BitmapData> (image, juce::Image::BitmapData::readWrite);
    const auto line = [&held2] (int y) { return held2->getLinePointer (y); };
    if (onGlass)
    {
        const juce::Image::BitmapData from (ground, juce::Image::BitmapData::readOnly);
        for (int y = 0; y < image.getHeight(); ++y) std::memcpy (line (y), from.getLinePointer (y), (std::size_t) W * sizeof (juce::PixelARGB));
    }
    else
    for (int y = 0; y < image.getHeight(); ++y)
    {
        auto* row = reinterpret_cast<juce::PixelARGB*> (line (y));
        const juce::PixelARGB ground (255, 7, 5, 10);
        std::fill (row, row + W, ground);
    }
    const auto put = [&] (int x, int y, Tone c, float amount) { // light adds up
        if (x < 0 || y < 0 || x >= W || y >= H) return;
        auto& p = reinterpret_cast<juce::PixelARGB*> (line (y))[x];
        const auto k = (int) (amount * 256.0f);
        p.setARGB (255, (juce::uint8) std::min (255, p.getRed() + (c.r * k >> 8)), (juce::uint8) std::min (255, p.getGreen() + (c.g * k >> 8)), (juce::uint8) std::min (255, p.getBlue() + (c.b * k >> 8)));
    };
    // (on glass the heat covers what is behind it, so that its colours stay its own)
    const auto cover = [&] (int x, int y, Tone c, float amount) {
        if (x < 0 || y < 0 || x >= W || y >= H) return;
        auto& p = reinterpret_cast<juce::PixelARGB*> (line (y))[x];
        const auto k = (int) (amount * 256.0f), rest = 256 - (int) (amount * 240.0f);
        p.setARGB (255, (juce::uint8) std::min (255, (p.getRed() * rest + c.r * k) >> 8), (juce::uint8) std::min (255, (p.getGreen() * rest + c.g * k) >> 8), (juce::uint8) std::min (255, (p.getBlue() * rest + c.b * k) >> 8));
    };
    const auto s = [scale] (float v) { return (int) std::lround (v * scale); };
    const int edge = s (onGlass ? 20 : 10), bottom = H - s (onGlass ? 14 : 9), tall = H - s (onGlass ? 29 : 20), glow = std::max (3, s (6));
    // a glowing upright stroke from y0 to y1 at x
    const auto stroke = [&] (int x, float y0, float y1, Tone c, float power2) {
        const auto thick = 0.8f * scale;
        const auto a = std::min (y0, y1) - thick, b = std::max (y0, y1) + thick;
        for (int y = (int) std::floor (a) - glow; y <= (int) std::ceil (b) + glow; ++y)
        {
            const auto away = y < a ? a - (float) y : y > b ? (float) y - b : 0.0f;
            const auto light = away < 1.0f ? 1.0f - 0.55f * away : 0.42f * (1.0f - (away - 1.0f) / (float) glow);
            if (light > 0.0f) put (x, y, c, (away < 1.0f ? light : light * light * 1.5f) * power2);
        }
    };
    const Tone grey { 96, 84, 92 };

    // the places: the spectrum, the rings, the levels, the wave
    const int ring = tall, levels = s (92), gap = s (16);
    const int spectrumW = std::max (s (120), (int) ((float) (W - ring - levels - 2 * edge - 3 * gap) * 0.52f));
    const int ringX = edge + spectrumW + gap, levelX = ringX + ring + gap, waveX = levelX + levels + gap, waveW = W - edge - waveX;

    // ---- 1. the heat spectrum
    const auto at = [] (const std::array<float, bands>& v, float x) {
        const auto f = juce::jlimit (0.0f, (float) bands - 1.001f, x * (float) (bands - 1));
        const auto i = (std::size_t) f;
        return v[i] + (v[i + 1] - v[i]) * (f - (float) i);
    };
    // The heat itself, as a thermal camera sees it: hot in the core, cooling to blue at its edge, always moving and folding
    // into itself. (The shapes are measured on a field 470 x 246, whatever the strip's size.)
    {
        static const auto wavy = [] {
            std::array<float, 1024> t {};
            for (int i = 0; i < 1024; ++i) t[(std::size_t) i] = (float) std::sin (2.0 * pi * i / 1024.0);
            return t;
        }();
        const auto sine = [] (float turns) { return wavy[(std::size_t) ((int) (turns * 162.97466f) & 1023)]; };
        const auto t = (float) std::fmod (clock, 6283.185);
        // worked out every few pixels and melted between them (it is smooth: nobody sees the grid, and it costs a tenth)
        const auto cell = std::max (2, (int) std::lround (3.0f * scale));
        const auto cols = spectrumW / cell + 2, rows = tall / cell + 2;
        field.resize ((std::size_t) (cols * rows));
        for (int j = 0; j < rows; ++j)
            for (int i = 0; i < cols; ++i)
            {
                const auto fx = (float) (i * cell) / (float) spectrumW * 470.0f;
                const auto fy = (float) (j * cell) / (float) tall * 246.0f + 1000.0f; // (positive, so that the table's index is too)
                const auto w1 = sine (fx * .031f + fy * .043f - t * 2.6f) + .6f * sine (fx * .071f - fy * .029f + t * 3.4f) + .45f * sine (fx * .013f + fy * .09f - t * 5.1f);
                // (it closes in blue at both ends, like the rest of its edge)
                const auto end = juce::jlimit (0.0f, 1.0f, juce::jmin ((fx + 4.0f) / 16.0f, (470.0f - fx + w1 * 2.0f) / 34.0f));
                const auto body = at (warm, (fx + w1 * 7.0f) / 470.0f) * end * (2.0f - end);
                auto h = 0.0f;
                if (body >= 0.004f)
                {
                    const auto up = 1.0f - (float) (j * cell) / (float) tall;
                    const auto w2 = sine (fx * .047f - fy * .061f + t * 2.1f) + .5f * sine (fx * .11f + fy * .037f - t * 4.2f);
                    const auto under = body + .035f * w2 * std::min (1.0f, body * 3.0f) - up;
                    const auto rim = .25f * std::min (1.0f, body * 4.0f); // (its blue edge, bright enough to be seen)
                    if (under > 0.0f)
                    {
                        auto core = std::min (1.0f, under / (.10f + .34f * body));
                        core = core * core * (3.0f - 2.0f * core);
                        h = std::max (rim, core * (.36f + .84f * body + .05f * w2 + .045f * w1));
                    }
                    else if (under > -0.35f)
                        h = std::exp (under * 9.0f) * rim;
                }
                field[(std::size_t) (j * cols + i)] = h;
            }
        for (int y = 0; y < tall; ++y)
        {
            const auto j = y / cell;
            const auto fj = (float) (y - j * cell) / (float) cell;
            const auto* a = field.data() + j * cols;
            const auto* b = a + cols;
            for (int i = 0; i * cell < spectrumW; ++i)
            {
                const auto l = a[i] + (b[i] - a[i]) * fj, r = a[i + 1] + (b[i + 1] - a[i + 1]) * fj;
                if (l < 0.012f && r < 0.012f) continue;
                const auto change = (r - l) / (float) cell;
                auto h = l;
                for (int x = i * cell; x < std::min (spectrumW, (i + 1) * cell); ++x, h += change)
                    if (h > 0.012f)
                    {
                        if (onGlass) cover (edge + x, bottom - tall + y, tone (h), std::min (1.0f, h * 5.0f) * std::min (1.0f, (float) (spectrumW - x) / (float) s (14)));
                        else put (edge + x, bottom - tall + y, tone (h), std::min (1.0f, h * 9.0f));
                    }
            }
        }
    }
    auto before = 0.0f, heldBefore = 0.0f;
    for (int x = 0; x < spectrumW; ++x)
    {
        const auto v = at (level, (float) x / (float) spectrumW), h = at (held, (float) x / (float) spectrumW);
        const auto top = (float) bottom - v * (float) tall;
        const auto line = tone (std::min (1.0f, v + 0.2f));
        stroke (edge + x, x == 0 ? top : (float) bottom - before * (float) tall, top, line, v > 0.004f ? 0.62f : 0.25f);
        const auto hy = (float) bottom - h * (float) tall, hb = x == 0 ? hy : (float) bottom - heldBefore * (float) tall;
        if (h > v + 0.01f)
            for (int y = (int) std::min (hy, hb); y <= (int) std::max (hy, hb); ++y) put (edge + x, y, grey, 0.75f);
        before = v;
        heldBefore = h;
    }

    // ---- 2. the Sk@H disc, turning with the song, its black centre alive with the spectrum; and over it the ring scope, the
    // sound itself as dots: straight up is the middle, sideways is width (and the wave a moment ago, so that a note draws its ring)
    now = &tables[1];
    const auto cx = (float) ringX + (float) ring * 0.5f, cy = (float) bottom - (float) tall * 0.5f, radius = (float) ring * 0.5f + (float) s (4);
    held2.reset(); // (the disc is drawn as a picture)
    drawDisc (image, cx, cy, radius);
    discPixels = { cx - radius, cy - radius, radius * 2.0f, radius * 2.0f };
    held2 = std::make_unique<juce::Image::BitmapData> (image, juce::Image::BitmapData::readWrite);
    const auto hub = radius * 0.40f;
    {
        // the rainbow light round the hub, wider on a kick
        const auto reach = radius * (0.10f + 0.16f * push), most = hub + reach;
        for (int y = (int) (cy - most); y <= (int) (cy + most); ++y)
            for (int x = (int) (cx - most); x <= (int) (cx + most); ++x)
            {
                const auto r = std::hypot ((float) x - cx, (float) y - cy);
                if (r < hub || r > most) continue;
                const auto f = 1.0f - (r - hub) / reach;
                const auto c = juce::Colour::fromHSV (std::fmod ((std::atan2 ((float) y - cy, (float) x - cx) + turned) / 6.2831853f + 2.0f, 1.0f), 0.85f, 1.0f, 1.0f);
                put (x, y, { c.getRed(), c.getGreen(), c.getBlue() }, f * f * (still ? 0.25f : 0.55f + 0.45f * push));
            }
    }
    const auto dot = std::max (1, s (1.5f));
    for (int i = size - 1600; i < size; i += 3)
    {
        const auto m = wave[(std::size_t) i], d = sides[(std::size_t) i] * 1.6f + wave[(std::size_t) (i - 90)] * 0.6f;
        const auto far = std::hypot (m, d);
        if (far < 0.0015f) continue;
        const auto out = std::min (1.0f, std::pow (far, 0.55f)), r = hub + out * (radius - hub) * 0.97f;
        const auto x = (int) std::lround (cx + d / far * r), y = (int) std::lround (cy - m / far * r);
        const auto c = tone (0.42f + 0.58f * out);
        for (int v = -dot - 1; v <= dot + 1; ++v)
            for (int u = -dot - 1; u <= dot + 1; ++u)
            {
                const auto middle = std::abs (u) < dot && std::abs (v) < dot;
                if (middle) cover (x + u, y + v, c, 0.80f); // (their own colour, whatever part of the disc is under them)
                else put (x + u, y + v, c, 0.05f);
            }
    }

    // ---- 3. the levels
    now = &tables[2];
    const auto bar = [&] (int x, int w, float share) {
        for (int y = bottom - tall; y < bottom; ++y)
        {
            const auto up = (float) (bottom - y) / (float) tall;
            const auto tip = up <= share && up > share - 0.13f; // (its tip is red, wherever it stands)
            const auto fade = juce::jlimit (0.0f, 1.0f, (up - (share - 0.13f)) / 0.05f);
            const auto below = tone (0.22f + 0.60f * up);
            const Tone red { 255, 34, 56 };
            const Tone lit = tip ? Tone { (int) ((float) below.r + (float) (red.r - below.r) * fade), (int) ((float) below.g + (float) (red.g - below.g) * fade), (int) ((float) below.b + (float) (red.b - below.b) * fade) } : below;
            for (int u = 0; u < w; ++u) put (x + u, y, up <= share ? lit : grey, up <= share ? 0.95f : 0.10f);
        }
    };
    const auto share = [] (float peak) { return juce::jlimit (0.0f, 1.0f, (juce::Decibels::gainToDecibels (peak, -60.0f) + 50.0f) / 50.0f); };
    bar (levelX, s (8), share (peakL));
    bar (levelX + s (10), s (8), share (peakR));

    // ---- 4. the wave, from a rising crossing so that it stands still, its body glowing toward the line
    now = recording ? &redTable : &tables[3];
    if (waveW > 20)
    {
        const auto shown = 1500;
        auto from = size - shown;
        for (int i = 1; i < size - shown; ++i)
            if (wave[(std::size_t) i - 1] < 0.0f && wave[(std::size_t) i] >= 0.0f) { from = i; break; }
        const auto middle = (float) bottom - (float) tall * 0.5f, reach = (float) tall * 0.48f;
        for (int x = 0; x < waveW; x += 1) put (waveX + x, (int) middle, grey, 0.22f);
        auto last = middle;
        for (int x = 0; x < waveW; ++x)
        {
            const auto a = from + (int) ((double) x / waveW * shown), b = std::min (size - 1, from + (int) ((double) (x + 1) / waveW * shown));
            auto lo = wave[(std::size_t) a], hi = lo;
            for (int i = a; i <= b; ++i) { lo = std::min (lo, wave[(std::size_t) i]); hi = std::max (hi, wave[(std::size_t) i]); }
            const auto v = juce::jlimit (-1.0f, 1.0f, wave[(std::size_t) a]), y = middle - v * reach;
            const auto size1 = std::abs (v);
            for (int k = (int) std::min (middle, y); k < (int) std::max (middle, y); ++k)
            {
                const auto deep = std::abs ((float) k - middle) / reach;
                put (waveX + x, k, tone (0.08f + deep), 0.12f + 0.5f * deep);
            }
            stroke (waveX + x, std::min ({ last, y, middle - hi * reach }), std::max ({ last, y, middle - lo * reach }), tone (0.36f + 0.62f * std::min (1.0f, size1 * 1.2f)), 0.92f);
            last = y;
        }
    }
}

void LiveVisuals::drawDisc (juce::Image& image, float cx, float cy, float radius)
{
    if (! disc.isValid()) disc = juce::ImageCache::getFromMemory (scattahart::scattahdischd_png, scattahart::scattahdischd_pngSize);
    const auto side = juce::jmax (8, juce::roundToInt (radius * 2.0f));
    if (discAt.getWidth() != side) discAt = disc.rescaled (side, side, juce::Graphics::highResamplingQuality).convertedToFormat (juce::Image::ARGB);
    juce::Graphics g (image);
    {
        const juce::Graphics::ScopedSaveState state (g);
        const auto grown = 1.0f + 0.03f * push;
        g.setImageResamplingQuality (juce::Graphics::mediumResamplingQuality);
        g.setOpacity (0.86f);
        g.drawImageTransformed (discAt, juce::AffineTransform::translation (-(float) side * 0.5f, -(float) side * 0.5f).rotated (turned).scaled (grown).translated (cx, cy));
    }
    const auto hub = radius * 0.40f;
    const juce::Point<float> c (cx, cy);
    g.setColour (juce::Colour (0xff020204));
    g.fillEllipse (juce::Rectangle<float> (hub * 2.0f, hub * 2.0f).withCentre (c));
    // the fine lines round the centre: the spectrum three times over, low to high and back, in the disc's own rainbow
    const int lines = juce::jlimit (36, 108, (int) (hub * 2.2f));
    const auto inner = hub * 0.60f, room = hub * 0.36f, thick = juce::jmax (1.0f, hub * 6.2831853f * 0.45f / (float) lines);
    for (int k = 0; k < lines; ++k)
    {
        const auto u = (float) k / (float) lines, part = std::fmod (u * 3.0f, 1.0f), there = part < 0.5f ? part * 2.0f : (1.0f - part) * 2.0f;
        const auto v = level[(std::size_t) juce::jlimit (0, bands - 1, (int) ((0.04f + 0.80f * there) * (float) bands))];
        const auto a = u * 6.2831853f + turned;
        const juce::Point<float> way (std::cos (a), std::sin (a));
        g.setColour (juce::Colour::fromHSV (std::fmod (u + turned / 3.14159265f, 1.0f), 0.85f, 1.0f, 0.6f + 0.4f * v));
        g.drawLine ({ c + way * inner, c + way * (inner + room * juce::jlimit (0.06f, 1.0f, v * 1.15f)) }, thick);
    }
    // 1.4.2: Scattah's mango in the middle: it stays upright while the disc turns, and grows with the kick
    if (const auto mango = juce::ImageCache::getFromMemory (scattahart::scattahcenter_png, scattahart::scattahcenter_pngSize); mango.isValid())
    {
        const auto m = hub * (0.57f + 0.05f * push);
        g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
        g.setOpacity (1.0f);
        g.drawImage (mango, juce::Rectangle<float> (m * 2.0f, m * 2.0f).withCentre (c));
    }
    g.setColour (juce::Colours::white.withAlpha (0.25f + 0.4f * push));
    g.drawEllipse (juce::Rectangle<float> (hub * 2.0f, hub * 2.0f).withCentre (c), juce::jmax (1.0f, radius * 0.012f));
}

void LiveVisuals::paint (juce::Graphics& g)
{
    const auto began = juce::Time::getMillisecondCounterHiRes();
    const auto scale = light ? 1.0f : juce::jlimit (1.0f, 2.0f, (float) g.getInternalContext().getPhysicalPixelScaleFactor());
    const auto w = std::max (1, juce::roundToInt ((float) getWidth() * scale)), h = std::max (1, juce::roundToInt ((float) getHeight() * scale));
    if (picture.getWidth() != w || picture.getHeight() != h)
        picture = juce::Image (juce::Image::ARGB, w, h, false, juce::SoftwareImageType());
    // (a big window's strokes grow with it)
    const auto body = getHeight() - (window ? 0 : foot);
    const auto grow = juce::jlimit (1.0f, 2.2f, (float) body / 260.0f);
    const auto onGlass = glassOn();
    if (onGlass)
    {
        // taken again when what is behind has moved, and never more than a small share of the machine's time
        const auto now = juce::Time::getMillisecondCounterHiRes();
        const auto state = behindState != nullptr ? behindState() : 0;
        if (ground.getWidth() != w || ground.getHeight() != h || (state != groundState && now - groundAt > juce::jmax (150.0, glassCost * 30.0)))
        {
            makeGlass (w, h, scale);
            groundState = state;
            groundAt = now;
        }
    }
    render (picture, scale * grow, juce::roundToInt ((float) body * scale), onGlass);
    discArea = { discPixels.getX() / scale, discPixels.getY() / scale, discPixels.getWidth() / scale, discPixels.getHeight() / scale };
    g.drawImage (picture, getLocalBounds().toFloat());
    if (const auto took = juce::Time::getMillisecondCounterHiRes() - began - (groundAt > began ? glassCost : 0.0); ++drawn > 3)
    {
        drawCost += (took - drawCost) * 0.1;
        if (drawn > 25 && drawCost > 13.0 && ! light) { light = true; drawn = 0; }
        if (drawn % 15 == 0) startTimer (juce::jlimit (33, 110, (int) (drawCost * 3.0)));
    }
    // the loudness on its flag
    const auto s = [grow] (float v) { return v * grow; };
    const auto bottom = (float) body - s (onGlass ? 14 : 9), tall = (float) body - s (onGlass ? 29 : 20);
    const auto ring = tall, gap = s (16), edge = s (onGlass ? 20 : 10), levels = s (92);
    const auto spectrum = std::max (s (120), ((float) getWidth() - ring - levels - 2.0f * edge - 3.0f * gap) * 0.52f);
    const auto x = edge + spectrum + gap + ring + gap + s (22);
    const auto y = juce::jlimit (bottom - tall + s (8), bottom - s (8), bottom - juce::jlimit (0.0f, 1.0f, (lufs + 50.0f) / 50.0f) * tall);
    const auto c = tables[2][(std::size_t) juce::jlimit (90, 235, (int) (255.0f * (lufs + 50.0f) / 50.0f))];
    const juce::Rectangle<float> flag (x, y - s (8), s (70), s (16));
    g.setColour (juce::Colour ((juce::uint8) c.r, (juce::uint8) c.g, (juce::uint8) c.b).withAlpha (still ? 0.25f : 1.0f));
    g.fillRoundedRectangle (flag, s (3));
    g.setColour (still ? juce::Colours::white.withAlpha (0.6f) : juce::Colour (0xff0a0508));
    g.setFont (theme::font (s (10.0f), true));
    g.drawText (lufs > -69.0f ? juce::String (lufs, 1) + " LUFS" : juce::String ("-- LUFS"), flag, juce::Justification::centred, false);
    if (recording)
    {
        g.setColour (juce::Colour (0xffff2840));
        g.fillEllipse ((float) getWidth() - s (50), s (10), s (8), s (8));
        g.setFont (theme::font (s (10.5f), true));
        g.drawText ("REC", juce::Rectangle<float> ((float) getWidth() - s (38), s (6), s (30), s (16)), juce::Justification::centredLeft, false);
    }
    if (! window) // the handle: pull it up for taller visuals
    {
        const auto held = dragFrom >= 0 || (isMouseOver() && getMouseXYRelative().y < grab);
        g.setColour (juce::Colours::white.withAlpha (held ? 0.95f : 0.38f));
        g.fillRoundedRectangle (juce::Rectangle<float> (held ? 64.0f : 44.0f, 4.0f).withCentre ({ (float) getWidth() * 0.5f, 9.0f }), 2.0f);
    }
}
void LiveVisuals::resized() { light = false; drawn = 0; drawCost = 0.0; }

juce::PopupMenu LiveVisuals::menu (std::function<void()> changed, std::function<void()> openWindow)
{
    juce::PopupMenu m;
    const auto set = [changed] (std::function<void (Options&)> f) {
        return [changed, f] { f (options()); options().save(); if (changed) changed(); };
    };
    m.addItem (tr ("Show in the Playlist"), true, options().shown, set ([] (Options& o) { o.shown = ! o.shown; }));
    m.addItem (tr ("Open in a window"), std::move (openWindow));
    m.addItem (tr ("Liquid glass"), true, options().glass, set ([] (Options& o) { o.glass = ! o.glass; }));
    m.addSeparator();
    static constexpr const char* names[] { TR_NOOP ("Scattah (each its own colour)"), TR_NOOP ("Thermal"), TR_NOOP ("Fire"), TR_NOOP ("Fire and blue") };
    for (int i = 0; i < (int) Colours::count; ++i)
        m.addItem (tr (names[i]), true, (int) options().colours == i, set ([i] (Options& o) { o.colours = (Colours) i; }));
    m.addSeparator();
    static constexpr std::pair<const char*, int> sizes[] { { TR_NOOP ("Small"), 84 }, { TR_NOOP ("Medium"), 118 }, { TR_NOOP ("Large"), 190 }, { TR_NOOP ("Huge"), 340 }, { TR_NOOP ("Most of the Playlist"), 620 } };
    for (const auto& [name, height] : sizes)
        m.addItem (tr (name), true, options().height == height, set ([height] (Options& o) { o.height = height; }));
    return m;
}
void LiveVisuals::openWindow (AudioEngine& engine)
{
    auto& w = VisualsWindow::current();
    if (w == nullptr) w = std::make_unique<VisualsWindow> (engine);
    else w->toFront (true);
}

void LiveVisuals::mouseMove (const juce::MouseEvent& e) { setMouseCursor (! window && e.y < grab ? juce::MouseCursor::UpDownResizeCursor : overDisc (e.getPosition()) ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor); }
void LiveVisuals::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu())
    {
        menu ([safe = juce::Component::SafePointer<LiveVisuals> (this)] { if (safe != nullptr) { if (safe->onChange) safe->onChange(); safe->repaint(); } },
              [this, safe = juce::Component::SafePointer<LiveVisuals> (this)] { if (safe != nullptr) openWindow (engine); })
            .showMenuAsync (juce::PopupMenu::Options().withMousePosition());
        return;
    }
    if (! window && e.y < grab)
    {
        dragFrom = e.getScreenY();
        dragHeight = options().height;
    }
}
void LiveVisuals::mouseDrag (const juce::MouseEvent& e)
{
    if (dragFrom < 0) return;
    options().height = juce::jlimit (leastHeight, mostHeight, dragHeight + dragFrom - e.getScreenY());
    if (onChange) onChange();
}
void LiveVisuals::mouseUp (const juce::MouseEvent& e)
{
    if (dragFrom < 0 && ! e.mods.isPopupMenu() && ! e.mouseWasDraggedSinceMouseDown() && e.getNumberOfClicks() == 1 && overDisc (e.getPosition())) { onDisc(); return; }
    if (dragFrom >= 0) options().save();
    dragFrom = -1;
}
void LiveVisuals::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (! window && e.y >= grab && ! overDisc (e.getPosition())) openWindow (engine);
}
ui::Hint LiveVisuals::hintAt (juce::Point<int> at)
{
    ui::Hint h;
    h.text = overDisc (at) ? tr ("Sk@H: click, then say what you want") : ! window && at.y < grab ? tr ("Drag up: taller live visuals") : tr ("What you hear, live. Double-click: its own window. Right-click: colours and size");
    return h;
}
} // namespace lynx

namespace lynx
{
void LiveVisualsMonitor::visibilityChanged()
{
    const auto on = isVisible() && getWidth() > 40;
    visuals.keepListening (on);
    if (on) startTimerHz (30); else stopTimer();
}

void LiveVisualsMonitor::paint (juce::Graphics& g)
{
    const auto r = getLocalBounds().toFloat().reduced (0.5f);
    if (r.getWidth() < 40.0f || r.getHeight() < 16.0f)
        return;
    const auto scale = (float) juce::jmax (1.0, (double) g.getInternalContext().getPhysicalPixelScaleFactor());
    const auto pw = juce::roundToInt (r.getWidth() * scale), ph = juce::roundToInt (r.getHeight() * scale);
    if (picture.getWidth() != pw || picture.getHeight() != ph)
        picture = juce::Image (juce::Image::ARGB, pw, ph, true, juce::SoftwareImageType());
    visuals.draw (picture, 0.42f * scale); // (smaller marks: the heat, the disc, the levels and the wave all fit in a small monitor)
    juce::Path clip;
    clip.addRoundedRectangle (r, 8.0f);
    g.setColour (juce::Colour (0xff0c0a10));
    g.fillPath (clip);
    {
        const juce::Graphics::ScopedSaveState state (g);
        g.reduceClipRegion (clip);
        g.drawImage (picture, r);
    }
    g.setColour (juce::Colours::white.withAlpha (0.14f));
    g.strokePath (clip, juce::PathStrokeType (1.0f));
}

void LiveVisualsMonitor::mouseUp (const juce::MouseEvent& e)
{
    if (e.mouseWasClicked() && onClick)
        onClick();
}
} // namespace lynx
