#include "core/Sarangi.h"

#include "core/Instruments.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace lynx
{
namespace
{
constexpr double twoPi = 6.283185307179586;

// a delay line read at a fractional length (linear interpolation)
struct Delay
{
    std::vector<float> buffer;
    int write = 0;
    void resize (int n) { buffer.assign ((std::size_t) std::max (4, n), 0.0f); write = 0; }
    void clear() { std::fill (buffer.begin(), buffer.end(), 0.0f); }
    float read (double length) const noexcept
    {
        const auto size = (int) buffer.size();
        length = std::clamp (length, 1.0, (double) size - 2.0);
        const auto whole = (int) length;
        const auto frac = (float) (length - whole);
        auto i0 = write - whole;
        if (i0 < 0) i0 += size;
        auto i1 = i0 - 1;
        if (i1 < 0) i1 += size;
        return buffer[(std::size_t) i0] * (1.0f - frac) + buffer[(std::size_t) i1] * frac;
    }
    void push (float v) noexcept
    {
        buffer[(std::size_t) write] = v;
        if (++write >= (int) buffer.size()) write = 0;
    }
};

struct Biquad
{
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    void bandPass (double sr, double hz, double q)
    {
        const auto w = twoPi * hz / sr, alpha = std::sin (w) / (2.0 * q), a0 = 1.0 + alpha;
        b0 = alpha / a0; b1 = 0.0; b2 = -alpha / a0; a1 = -2.0 * std::cos (w) / a0; a2 = (1.0 - alpha) / a0;
    }
    void lowPass (double sr, double hz, double q)
    {
        const auto w = twoPi * hz / sr, alpha = std::sin (w) / (2.0 * q), c = std::cos (w), a0 = 1.0 + alpha;
        b0 = (1.0 - c) * 0.5 / a0; b1 = (1.0 - c) / a0; b2 = b0; a1 = -2.0 * c / a0; a2 = (1.0 - alpha) / a0;
    }
    void peak (double sr, double hz, double q, double db)
    {
        const auto A = std::pow (10.0, db / 40.0), w = twoPi * hz / sr, alpha = std::sin (w) / (2.0 * q), c = std::cos (w);
        const auto a0 = 1.0 + alpha / A;
        b0 = (1.0 + alpha * A) / a0; b1 = -2.0 * c / a0; b2 = (1.0 - alpha * A) / a0; a1 = -2.0 * c / a0; a2 = (1.0 - alpha / A) / a0;
    }
    void highPass (double sr, double hz, double q)
    {
        const auto w = twoPi * hz / sr, alpha = std::sin (w) / (2.0 * q), c = std::cos (w), a0 = 1.0 + alpha;
        b0 = (1.0 + c) * 0.5 / a0; b1 = -(1.0 + c) / a0; b2 = b0; a1 = -2.0 * c / a0; a2 = (1.0 - alpha) / a0;
    }
    float tick (float x) noexcept
    {
        const auto y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return (float) y;
    }
    void reset() noexcept { z1 = z2 = 0.0; }
};

// the match EQ: 1/3-octave bands from 100 Hz to 8 kHz (centres 100·2^(i/3)), gains in dB fitted offline so the long-term
// spectrum of the model follows a reference recording of a real sarangi (MATCH_DB below)
constexpr int matchBands = 20;
inline double matchHz (int i) { return 100.0 * std::pow (2.0, i / 3.0); }
constexpr float matchDb[matchBands] = { 2.9f, -13.8f, -11.2f, -11.0f, 1.4f, -6.9f, 5.8f, -1.2f, -1.3f, 5.1f, 0.1f, -13.3f, -10.4f, -7.6f, 7.0f, 5.7f, 14.8f, 15.0f, 15.0f, 4.3f };

// the friction of the bow on the string: how much of the velocity difference sticks (classic bow table)
inline float bowTable (float dv, float slope) noexcept
{
    const auto s = std::abs ((dv + 0.001f) * slope) + 0.75f;
    const auto inv = 1.0f / s;
    return std::min (1.0f, inv * inv * inv * inv);
}

class SarangiInstrument final : public Instrument
{
public:
    void prepare (double sampleRate) noexcept override
    {
        sr = sampleRate > 0.0 ? sampleRate : 48000.0;
        const auto longest = (int) std::ceil (sr / 40.0) + 8; // (down to about E1)
        neck.resize (longest);
        bridge.resize (longest);
        loss.lowPass (sr, 4200.0, 0.6);
        // the body: a skin belly and a hollow neck, warm and vocal (resonances near 170, 300, 520, 1100 and 2400 Hz;
        // voiced from a reference recording of a real sarangi: most of its energy sits under 650 Hz)
        static const double hz[] = { 170.0, 300.0, 520.0, 1100.0, 2400.0 };
        static const double qs[] = { 2.0, 2.8, 3.5, 4.0, 4.0 };
        for (std::size_t i = 0; i < body.size(); ++i)
            body[i].bandPass (sr, hz[i], qs[i]);
        lowCut.highPass (sr, 75.0, 0.7);
        for (int i = 0; i < matchBands; ++i)
            match[(std::size_t) i].peak (sr, matchHz (i), 4.32, std::clamp ((double) matchDb[i], -15.0, 15.0));
        air.lowPass (sr, 9000.0, 0.7);
        tuneTarabs();
        allNotesOff();
    }

    void noteOn (int key, float velocity) noexcept override
    {
        if (key < 0 || key > 127) return;
        held[(std::size_t) key] = true;
        order.erase (std::remove (order.begin(), order.end(), key), order.end());
        order.push_back (key);
        const auto legato = bowing;
        targetFreq = 440.0 * std::pow (2.0, (key - 69) / 12.0);
        if (! legato || freq <= 0.0)
        {
            freq = targetFreq;
            heldSeconds = 0.0;
        }
        else
            heldSeconds = std::min (heldSeconds, 0.15); // (a new note: its vibrato grows again)
        // meend: a legato note slides over about 110 ms; a fresh bow stroke starts on the note
        glidePerSample = legato ? 1.0 / (0.11 * sr) : 1.0;
        glideFrom = freq;
        glide = legato ? 0.0 : 1.0;
        bowing = true;
        speedTarget = 0.12f + 0.18f * std::clamp (velocity, 0.05f, 1.0f);
        slope = 4.6f - 2.0f * std::clamp (velocity, 0.0f, 1.0f); // (a harder note presses the bow in)
    }

    void noteOff (int key) noexcept override
    {
        if (key < 0 || key > 127) return;
        held[(std::size_t) key] = false;
        order.erase (std::remove (order.begin(), order.end(), key), order.end());
        if (! order.empty()) // the note held before it comes back, gliding
        {
            const auto back = order.back();
            glideFrom = freq;
            targetFreq = 440.0 * std::pow (2.0, (back - 69) / 12.0);
            glide = 0.0;
            glidePerSample = 1.0 / (0.09 * sr);
            return;
        }
        bowing = false; // the bow lifts; the strings ring out
    }

    void allNotesOff() noexcept override
    {
        order.clear();
        held.fill (false);
        bowing = false;
        speed = 0.0f;
        neck.clear();
        bridge.clear();
        loss.reset();
        for (auto& b : body) b.reset();
        for (auto& t : tarabs) { t.line.clear(); t.damp = 0.0f; }
        lowCut.reset();
        air.reset();
        dcInL = dcInR = dcOutL = dcOutR = 0.0f;
        freq = 0.0;
    }

    void controlChange (int cc, float value) noexcept override
    {
        if (cc == 1)
            modWheel = std::clamp (value, 0.0f, 1.0f);
    }

    void render (float* left, float* right, int n, float gl, float gr) noexcept override
    {
        if (freq <= 0.0) return;
        const auto vibRate = 5.6;
        for (int i = 0; i < n; ++i)
        {
            // the bow's speed follows the key: a 60 ms stroke in, a 220 ms lift out
            const auto target = bowing ? speedTarget : 0.0f;
            const auto rate = bowing ? (float) (1.0 / (0.06 * sr)) : (float) (1.0 / (0.22 * sr));
            speed += std::clamp (target - speed, -rate, rate);

            // pitch: the glide, then the gamak (a vibrato that grows in after 0.35 s; the mod wheel deepens it)
            if (glide < 1.0)
            {
                glide = std::min (1.0, glide + glidePerSample);
                const auto s = glide * glide * (3.0 - 2.0 * glide);
                freq = glideFrom * std::pow (targetFreq / glideFrom, s);
            }
            else
                freq = targetFreq;
            heldSeconds += 1.0 / sr;
            vibPhase += vibRate / sr;
            if (vibPhase >= 1.0) vibPhase -= 1.0;
            const auto grow = std::clamp ((heldSeconds - 0.35) / 0.6, 0.0, 1.0);
            const auto cents = (14.0 * grow + 70.0 * modWheel) * std::sin (twoPi * vibPhase);
            const auto f = freq * std::pow (2.0, cents / 1200.0) * std::pow (2.0, wheelCents() / 1200.0);

            // the bowed waveguide: the bow sits 12.7 % of the way from the bridge
            const auto total = std::max (4.0, sr / f - 2.0);
            const auto bridgeLen = total * 0.127, neckLen = total - bridgeLen;
            const auto fromBridge = -0.995f * loss.tick (bridge.read (bridgeLen));
            const auto fromNeck = -neck.read (neckLen);
            const auto stringVel = fromBridge + fromNeck;
            const auto dv = speed - stringVel;
            const auto added = speed > 0.0005f ? dv * bowTable (dv, slope) : 0.0f;
            neck.push (fromBridge + added);
            bridge.push (fromNeck + added);
            const auto strOut = fromBridge;

            // the body
            auto b = strOut * 0.25f;
            static constexpr float gains[] = { 1.2f, 1.7f, 1.1f, 0.25f, 0.1f };
            for (std::size_t k = 0; k < body.size(); ++k)
                b += gains[k] * body[k].tick (strOut);
            b = air.tick (lowCut.tick (b));
            for (auto& m : match) // the tone matched to a real sarangi (1/3-octave peaking filters, fitted offline)
                b = m.tick (b);

            // the sympathetic strings: each a lightly damped comb, fed a little of the body
            auto symL = 0.0f, symR = 0.0f;
            for (std::size_t k = 0; k < tarabs.size(); ++k)
            {
                auto& t = tarabs[k];
                const auto y = t.line.read (t.length);
                t.damp += 0.45f * (y - t.damp); // (a one-pole loss: the higher partials die first)
                t.line.push (b * 0.02f + t.damp * 0.9975f);
                symL += y * t.panL;
                symR += y * t.panR;
            }

            // the soft clip, then a DC blocker (the bowed wave is lopsided: the clip would leave an offset)
            const auto outL = std::tanh ((0.9f * b + 0.85f * symL) * 1.4f) * 0.55f, outR = std::tanh ((0.9f * b + 0.85f * symR) * 1.4f) * 0.55f;
            const auto yl = outL - dcInL + 0.9985f * dcOutL, yr = outR - dcInR + 0.9985f * dcOutR;
            dcInL = outL; dcInR = outR; dcOutL = yl; dcOutR = yr;
            left[i] += yl * gl;
            right[i] += yr * gr;
        }
        // nothing sounding any more: stop working
        if (! bowing && speed <= 0.0f && std::abs (bridge.read (8.0)) < 1.0e-6f)
            silentBlocks = silentBlocks + 1;
        else
            silentBlocks = 0;
        if (silentBlocks > (int) (2.5 * sr / std::max (1, n)))
        {
            freq = 0.0;
            silentBlocks = 0;
        }
    }

private:
    struct Tarab
    {
        Delay line;
        double length = 100.0;
        float damp = 0.0f, panL = 0.7f, panR = 0.7f;
    };

    void tuneTarabs()
    {
        // the key's major-scale notes over two octaves from the key's root at C3 … B4, plus the low root and fifth
        static const int steps[] = { 0, 2, 4, 5, 7, 9, 11 };
        std::array<int, 13> notes {};
        auto k = 0;
        notes[(std::size_t) k++] = 36 + key;     // low Sa
        notes[(std::size_t) k++] = 43 + key;     // low Pa
        for (int oct = 0; oct < 2 && k < (int) notes.size(); ++oct)
            for (auto s : steps)
                if (k < (int) notes.size())
                    notes[(std::size_t) k++] = 48 + 12 * oct + key + s;
        for (std::size_t i = 0; i < tarabs.size(); ++i)
        {
            auto& t = tarabs[i];
            const auto f = 440.0 * std::pow (2.0, (notes[i] - 69) / 12.0);
            t.length = sr / f;
            t.line.resize ((int) std::ceil (t.length) + 4);
            const auto pan = -0.8f + 1.6f * (float) i / (float) (tarabs.size() - 1);
            t.panL = std::sqrt (0.5f * (1.0f - pan));
            t.panR = std::sqrt (0.5f * (1.0f + pan));
        }
    }

    double sr = 48000.0;
    Delay neck, bridge;
    Biquad loss, lowCut, air;
    std::array<Biquad, 5> body;
    std::array<Biquad, matchBands> match;
    std::array<Tarab, 13> tarabs;
    std::array<bool, 128> held {};
    std::vector<int> order = std::vector<int> (0);
    int key = sarangi::defaultKey;
    bool bowing = false;
    float speed = 0.0f, speedTarget = 0.0f, slope = 4.0f, modWheel = 0.0f;
    double freq = 0.0, targetFreq = 0.0, glideFrom = 0.0, glide = 1.0, glidePerSample = 1.0, heldSeconds = 0.0, vibPhase = 0.0;
    int silentBlocks = 0;
    float dcInL = 0.0f, dcInR = 0.0f, dcOutL = 0.0f, dcOutR = 0.0f;
};
} // namespace

std::unique_ptr<Instrument> makeSarangiInstrument()
{
    return std::make_unique<SarangiInstrument>();
}
} // namespace lynx
