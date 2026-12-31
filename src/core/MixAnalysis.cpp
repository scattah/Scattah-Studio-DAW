#include "core/MixAnalysis.h"

#include "core/Loudness.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <memory>
#include <sstream>

namespace lynx::mixanalysis
{
namespace
{
struct Biquad
{
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    double run (double x) noexcept
    {
        const double y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }
};

// RBJ low / high pass, Q = 1/sqrt(2) (Butterworth)
Biquad pass (double f, double sr, bool high)
{
    const double w = 2.0 * 3.14159265358979323846 * std::min (f, sr * 0.45) / sr, c = std::cos (w), alpha = std::sin (w) / (2.0 * 0.7071067811865476);
    const double a0 = 1.0 + alpha;
    Biquad q;
    if (high) { q.b0 = (1.0 + c) / 2.0; q.b1 = -(1.0 + c); q.b2 = (1.0 + c) / 2.0; }
    else      { q.b0 = (1.0 - c) / 2.0; q.b1 = 1.0 - c;    q.b2 = (1.0 - c) / 2.0; }
    q.b0 /= a0; q.b1 /= a0; q.b2 /= a0;
    q.a1 = -2.0 * c / a0;
    q.a2 = (1.0 - alpha) / a0;
    return q;
}

// a 4th order band: two high passes at `lo` (if > 0) then two low passes at `hi` (if > 0)
struct Band
{
    std::vector<Biquad> stages;
    Band (double lo, double hi, double sr)
    {
        if (lo > 0) { stages.push_back (pass (lo, sr, true)); stages.push_back (pass (lo, sr, true)); }
        if (hi > 0) { stages.push_back (pass (hi, sr, false)); stages.push_back (pass (hi, sr, false)); }
    }
    double run (double x) noexcept
    {
        for (auto& s : stages) x = s.run (x);
        return x;
    }
};

double db (double power) { return power > 1e-12 ? 10.0 * std::log10 (power) : -120.0; }

std::string fmt (double v, int decimals = 1)
{
    std::ostringstream o;
    o.setf (std::ios::fixed);
    o.precision (decimals);
    o << v;
    return o.str();
}

std::string lower (std::string s)
{
    for (auto& c : s) c = (char) std::tolower ((unsigned char) c);
    return s;
}

bool has (const std::string& s, std::initializer_list<const char*> words)
{
    for (auto w : words)
        if (s.find (w) != std::string::npos) return true;
    return false;
}

// the low end below 150 Hz, per 20 ms block (energy)
std::vector<double> lowEnvelope (const Signal& s, double sr)
{
    Band low (0, 150, sr);
    const long block = std::max (1L, (long) std::lround (sr * 0.02));
    std::vector<double> out;
    double acc = 0;
    long n = 0;
    for (long i = 0; i < s.frames; ++i)
    {
        const double x = low.run (0.5 * ((double) s.left[i] + (double) s.right[i]));
        acc += x * x;
        if (++n == block) { out.push_back (acc / (double) n); acc = 0; n = 0; }
    }
    if (n > 0) out.push_back (acc / (double) n);
    return out;
}
// --- 0.7.5: the spectrum, frame by frame (4096-point Hann windows, hop 4096), on the mid signal
constexpr double pi = 3.14159265358979323846;
constexpr int fftOrder = 12, fftSize = 1 << fftOrder;
const double regionEdges[regions + 1] = { 40.0, 150.0, 500.0, 2000.0, 5000.0, 14000.0 };

void fft (std::vector<std::complex<double>>& a)
{
    const int n = (int) a.size();
    for (int i = 1, j = 0; i < n; ++i)
    {
        int bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap (a[(std::size_t) i], a[(std::size_t) j]);
    }
    for (int len = 2; len <= n; len <<= 1)
    {
        const double ang = -2.0 * pi / len;
        const std::complex<double> wl (std::cos (ang), std::sin (ang));
        for (int i = 0; i < n; i += len)
        {
            std::complex<double> w (1.0, 0.0);
            for (int k = 0; k < len / 2; ++k)
            {
                const auto u = a[(std::size_t) (i + k)], v = a[(std::size_t) (i + k + len / 2)] * w;
                a[(std::size_t) (i + k)] = u + v;
                a[(std::size_t) (i + k + len / 2)] = u - v;
                w *= wl;
            }
        }
    }
}

struct Spectral
{
    std::array<double, spectrumBands> band {};                 // summed power per band over the frames
    std::vector<std::array<double, spectrumBands>> frames;     // per frame, per band (for the clashes)
    long count = 0;
};

// at most 4 minutes are read (every frame of a longer song would only repeat what they say)
Spectral spectral (const Signal& s, double sr)
{
    Spectral out;
    if (s.frames < fftSize / 2 || s.left == nullptr) return out;
    const float* right = s.right != nullptr ? s.right : s.left;
    static const auto window = [] { std::vector<double> w ((std::size_t) fftSize); for (int i = 0; i < fftSize; ++i) w[(std::size_t) i] = 0.5 - 0.5 * std::cos (2.0 * pi * i / (fftSize - 1)); return w; }();
    double wsum = 0.0;
    for (auto v : window) wsum += v;
    const double norm = 2.0 / (wsum * wsum); // a full-scale sine: 1 (its RMS squared × 2)
    // the bins of each band
    std::array<int, spectrumBands + 1> edge {};
    for (int b = 0; b <= spectrumBands; ++b) edge[(std::size_t) b] = std::clamp ((int) std::lround (spectrumEdgeHz (b) * fftSize / sr), 1, fftSize / 2);
    std::vector<std::complex<double>> buf ((std::size_t) fftSize);
    const long last = std::min (s.frames, (long) (sr * 240.0));
    for (long at = 0; at + fftSize / 2 <= last; at += fftSize)
    {
        for (int i = 0; i < fftSize; ++i)
        {
            const long k = at + i;
            const double x = k < s.frames ? 0.5 * ((double) s.left[k] + (double) right[k]) : 0.0;
            buf[(std::size_t) i] = { x * window[(std::size_t) i], 0.0 };
        }
        fft (buf);
        std::array<double, spectrumBands> f {};
        for (int b = 0; b < spectrumBands; ++b)
        {
            double p = 0.0;
            for (int k = edge[(std::size_t) b]; k < std::max (edge[(std::size_t) b] + 1, edge[(std::size_t) b + 1]); ++k) p += std::norm (buf[(std::size_t) k]);
            f[(std::size_t) b] = p * norm;
            out.band[(std::size_t) b] += f[(std::size_t) b];
        }
        out.frames.push_back (f);
        ++out.count;
    }
    return out;
}

void fillSpectrum (Measures& m, const Spectral& sp)
{
    if (sp.count == 0) return;
    double total = 0.0, region[regions] {};
    for (int b = 0; b < spectrumBands; ++b)
    {
        const double p = sp.band[(std::size_t) b] / (double) sp.count;
        m.spectrumDb[b] = db (p);
        total += p;
        const double hz = spectrumHz (b);
        for (int r = 0; r < regions; ++r)
            if (hz >= regionEdges[r] && hz < regionEdges[r + 1]) region[r] += p;
    }
    for (int r = 0; r < regions; ++r) m.regionShare[r] = total > 1e-15 ? region[r] / total : 0.0;
}

bool isDrum (const std::string& role) { return role == "kick" || role == "snare" || role == "hats" || role == "perc"; }
} // namespace

double spectrumEdgeHz (int edge) { return 25.0 * std::pow (16000.0 / 25.0, (double) std::clamp (edge, 0, spectrumBands) / spectrumBands); }
double spectrumHz (int band) { return std::sqrt (spectrumEdgeHz (band) * spectrumEdgeHz (band + 1)); }
const char* regionName (int region)
{
    static const char* n[] = { "low end", "low mids", "mids", "presence", "air" };
    return n[std::clamp (region, 0, regions - 1)];
}
double regionLoHz (int region) { return regionEdges[std::clamp (region, 0, regions - 1)]; }
double regionHiHz (int region) { return regionEdges[std::clamp (region, 0, regions - 1) + 1]; }

int leadRank (const std::string& role, int region)
{
    // who leads where: the kick and the 808 own the low end, the vocal the mids and the presence, the hats the air
    static const std::array<std::pair<const char*, std::array<int, regions>>, 10> ranks { {
        { "kick",  { 9, 6, 3, 5, 2 } }, { "bass",  { 8, 5, 2, 2, 1 } }, { "vocal", { 3, 8, 9, 9, 8 } },
        { "snare", { 4, 7, 6, 8, 6 } }, { "lead",  { 2, 4, 7, 7, 6 } }, { "keys",  { 2, 3, 5, 5, 4 } },
        { "hats",  { 1, 1, 2, 6, 9 } }, { "pad",   { 1, 2, 3, 3, 3 } }, { "perc",  { 2, 3, 4, 5, 5 } }, { "other", { 2, 3, 4, 4, 4 } } } };
    for (const auto& [name, r] : ranks)
        if (role == name) return r[(std::size_t) std::clamp (region, 0, regions - 1)];
    return 3;
}

std::string roleOf (const std::string& channelName)
{
    const auto n = lower (channelName);
    if (has (n, { "marimba", "vibraphone", "vibes", "trap bell", "trap lead", "trap pluck" })) return "lead"; // (not a "rap" vocal)
    if (has (n, { "808", "sub", "bass", "reese" })) return "bass";
    if (has (n, { "kick", "bd", "bassdrum" })) return "kick";
    if (has (n, { "snare", "clap", "rim", "snap" })) return "snare";
    if (has (n, { "hat", "hh", "cymbal", "ride", "shaker" })) return "hats";
    if (has (n, { "perc", "tom", "conga", "bongo" })) return "perc";
    if (has (n, { "vocal", "vox", "voice", "sing", "rap", "adlib" })) return "vocal";
    if (has (n, { "key", "piano", "rhodes", "organ", "chord", "epiano" })) return "keys";
    if (has (n, { "pad", "string", "choir", "atmos" })) return "pad";
    if (has (n, { "transition", "riser", "impact", "sfx" })) return "fx";
    if (has (n, { "lead", "melod", "bell", "pluck", "synth", "guitar", "flute", "arp", "supersaw", "brass", "stab", "harp", "kalimba", "marimba", "music box", "vibraphone", "sitar", "santoor", "oud" })) return "lead";
    return "other";
}

Measures measure (const Signal& s, double sr)
{
    Measures m;
    m.name = s.name;
    if (s.frames <= 0 || s.left == nullptr) return m;
    const float* right = s.right != nullptr ? s.right : s.left;

    auto meter = std::make_unique<loudness::Meter>();
    meter->prepare (sr);
    for (long at = 0; at < s.frames; at += 4096)
        meter->process (s.left + at, right + at, (int) std::min<long> (4096, s.frames - at));
    meter->flushTruePeak();
    m.lufs = meter->integratedLoudness();
    m.truePeakDb = meter->truePeakDb();
    m.samplePeakDb = meter->samplePeakDb();

    std::vector<Band> bands;
    bands.emplace_back (0, 60, sr);
    bands.emplace_back (60, 250, sr);
    bands.emplace_back (250, 2000, sr);
    bands.emplace_back (2000, 6000, sr);
    bands.emplace_back (6000, 0, sr);
    Band below150 (0, 150, sr);
    double e[5] {}, low150 = 0, sum = 0, ll = 0, rr = 0, lr = 0, mid = 0, side = 0;
    for (long i = 0; i < s.frames; ++i)
    {
        const double l = s.left[i], r = right[i];
        if (std::abs (l) >= 0.9999 || std::abs (r) >= 0.9999) ++m.clipped;
        ll += l * l; rr += r * r; lr += l * r;
        const double md = 0.5 * (l + r), sd = 0.5 * (l - r);
        mid += md * md; side += sd * sd;
        for (int b = 0; b < 5; ++b) { const double y = bands[(std::size_t) b].run (md); e[b] += y * y; }
        const double y = below150.run (md);
        low150 += y * y;
        sum += md * md;
    }
    const double total = e[0] + e[1] + e[2] + e[3] + e[4];
    for (int b = 0; b < 5; ++b) m.bands[b] = total > 1e-12 ? e[b] / total : 0.0;
    m.lowShare150 = total > 1e-12 ? std::min (1.0, low150 / total) : 0.0;
    m.rmsDb = db ((ll + rr) / (2.0 * (double) s.frames));
    m.crestDb = std::max (0.0, m.samplePeakDb - m.rmsDb);
    m.correlation = ll > 1e-12 && rr > 1e-12 ? lr / std::sqrt (ll * rr) : 1.0;
    m.sideDb = side > 1e-12 && mid > 1e-12 ? 10.0 * std::log10 (side / mid) : -120.0;
    m.silent = m.samplePeakDb < -70.0;
    (void) sum;
    if (! m.silent) fillSpectrum (m, spectral (s, sr));
    return m;
}

Report analyze (const Signal& mixSignal, const std::vector<Signal>& stemSignals, double sr, double clashOverlap)
{
    Report r;
    r.mix = measure (mixSignal, sr);
    const auto& mix = r.mix;
    auto add = [&r] (int p, std::string what, std::string fix, std::string channel = {}, std::string action = {}) {
        r.findings.push_back ({ p, std::move (what), std::move (fix), std::move (channel), std::move (action) });
    };

    if (mix.silent)
    {
        r.summary = "The render is silent: nothing plays in it yet.";
        add (1, "No sound came out of the render.", "Make sure the Playlist has patterns on it (or render the pattern), and that no channel is muted.");
        return r;
    }

    for (const auto& s : stemSignals)
    {
        auto m = measure (s, sr);
        if (! m.silent) r.stems.push_back (m);
    }

    // --- the mix: loudness and peaks
    if (mix.clipped > 0)
        add (1, "The mix clips: " + std::to_string (mix.clipped) + " samples hit 0 dBFS (sample peak " + fmt (mix.samplePeakDb) + " dB), which crackles.",
             "Turn the loudest channels down a little, or put a limiter on the master (master_it does it).", {}, "master");
    else if (mix.truePeakDb > -0.3)
        add (2, "The true peak is " + fmt (mix.truePeakDb) + " dBTP: it can distort after MP3 / streaming conversion.",
             "Keep the true peak under -1 dBTP: a limiter on the master with its ceiling at -1 dB (master_it does it).", {}, "master");
    if (mix.lufs < -20.0)
        add (2, "It's quiet: " + fmt (mix.lufs) + " LUFS integrated (released rap and trap sit around -9 to -12 LUFS, streaming plays at about -14).",
             "Master it (master_it with the loud style) once the balance is right.", {}, "master");
    else if (mix.lufs > -7.0)
        add (2, "It's very loud: " + fmt (mix.lufs) + " LUFS integrated, with " + fmt (mix.crestDb) + " dB between the peaks and the average: likely squashed.",
             "Ease the limiter or the master's gain back 2-3 dB; the drums will punch more.");

    // --- the mix: tonal balance
    const double lows = mix.bands[0] + mix.bands[1];
    if (lows > 0.85)
        add (2, "The low end dominates: " + fmt (lows * 100.0, 0) + "% of the energy is under 250 Hz, so it can sound boomy and hide the melody on small speakers.",
             "Turn the 808 / bass down 2-3 dB, or cut under 30 Hz and a little around 100-200 Hz on the melodic channels.");
    else if (lows < 0.25)
        add (2, "It's thin: only " + fmt (lows * 100.0, 0) + "% of the energy is under 250 Hz.", "Bring the kick and the 808 / bass up, or add a sub layer.");
    if (mix.bands[2] > 0.45)
        add (2, "The low mids (250 Hz - 2 kHz) are crowded (" + fmt (mix.bands[2] * 100.0, 0) + "% of the energy): it can sound muddy or boxy.",
             "Cut 2-4 dB around 300-500 Hz on the chords / pads, or thin out the chord voicings.");
    if (mix.bands[4] < 0.004 && mix.bands[3] < 0.03)
        add (3, "It's dark: almost nothing above 6 kHz.", "Brighten the hats or the melody (a high shelf), or add an exciter on the master.");
    else if (mix.bands[4] + mix.bands[3] > 0.25)
        add (2, "It's bright, maybe harsh: " + fmt ((mix.bands[3] + mix.bands[4]) * 100.0, 0) + "% of the energy is above 2 kHz.",
             "Turn the hats down or soften them (a low pass around 12 kHz), and check the snare / clap's 3-5 kHz.");

    // --- the mix: stereo
    if (mix.correlation < 0.0)
        add (1, "The left and right are out of phase (correlation " + fmt (mix.correlation, 2) + "): parts can vanish on a phone or a club's mono speakers.",
             "Find the stereo widener or the inverted channel and narrow it; keep the kick, 808 and vocal in the center.");
    else if (mix.sideDb < -30.0)
        add (3, "The mix is almost mono (the sides are " + (mix.sideDb <= -119.0 ? std::string ("silent") : fmt (-mix.sideDb, 0) + " dB under the center") + ").",
             "Pan the hats, percussion and pads a little (±0.15-0.35), or add a stereo reverb on the melody, for width.");

    // --- the stems: levels
    if (! r.stems.empty())
    {
        auto loudest = std::max_element (r.stems.begin(), r.stems.end(), [] (const Measures& a, const Measures& b) { return a.lufs < b.lufs; });
        const auto loudRole = roleOf (loudest->name);
        double kick = -120.0, bass = -120.0, hats = -120.0, snare = -120.0, vocal = -120.0;
        std::string kickName, bassName, hatsName;
        for (const auto& m : r.stems)
        {
            const auto role = roleOf (m.name);
            if (role == "kick" && m.lufs > kick) { kick = m.lufs; kickName = m.name; }
            if (role == "bass" && m.lufs > bass) { bass = m.lufs; bassName = m.name; }
            if (role == "hats" && m.lufs > hats) { hats = m.lufs; hatsName = m.name; }
            if (role == "snare") snare = std::max (snare, m.lufs);
            if (role == "vocal") vocal = std::max (vocal, m.lufs);
        }
        const bool beatHasLowEnd = kick > -100.0 || bass > -100.0;
        if (beatHasLowEnd && (loudRole == "hats" || loudRole == "perc" || loudRole == "pad"))
            add (2, "\"" + loudest->name + "\" is the loudest thing in the mix (" + fmt (loudest->lufs) + " LUFS), louder than the kick and the 808.",
                 "Turn \"" + loudest->name + "\" down 3-5 dB: the kick, 808 and snare should lead.", loudest->name, "down 4");
        if (hats > -100.0 && kick > -100.0 && hats > kick - 2.0 && loudRole != "hats")
            add (2, "The hats (\"" + hatsName + "\", " + fmt (hats) + " LUFS) are about as loud as the kick (" + fmt (kick) + " LUFS).",
                 "Bring the hats down 3-4 dB so they sit behind the kick and snare.", hatsName, "down 3");
        if (vocal > -100.0 && vocal < mix.lufs - 9.0)
            add (1, "The vocal is buried: " + fmt (mix.lufs - vocal) + " LU under the whole mix.", "Turn the vocal up, or the beat down 2-3 dB under it; a vocal preset helps it cut through.");
        for (const auto& m : r.stems)
            if (m.lufs < mix.lufs - 24.0 && roleOf (m.name) != "perc" && roleOf (m.name) != "other")
                add (3, "\"" + m.name + "\" is barely there (" + fmt (mix.lufs - m.lufs, 0) + " LU under the mix).", "Turn it up, or mute it if it's not needed.", m.name, "up 4");
        for (const auto& m : r.stems)
            if (m.clipped > 0)
                add (2, "\"" + m.name + "\" clips on its own (" + std::to_string (m.clipped) + " samples at 0 dBFS).", "Turn its channel down before the mixer, or check its instrument's output level.", m.name, "down 3");
        // the melody under the low end, both centered on 808s and keys, is not a finding; but a melodic channel full of lows is
        for (const auto& m : r.stems)
        {
            const auto role = roleOf (m.name);
            if ((role == "keys" || role == "pad" || role == "lead") && m.lowShare150 > 0.35 && m.lufs > mix.lufs - 14.0)
                add (2, "\"" + m.name + "\" has a lot of low end (" + fmt (m.lowShare150 * 100.0, 0) + "% under 150 Hz) that fights the 808 and the kick.",
                     "Put a high pass around 120-180 Hz on \"" + m.name + "\" (EQ), or play its chords an octave higher.", m.name);
        }
        (void) snare;

        // --- the low end: who fights whom
        struct Low { std::string name; std::vector<double> env; double peak; };
        std::vector<Low> lows;
        for (std::size_t i = 0; i < stemSignals.size(); ++i)
        {
            const auto m = std::find_if (r.stems.begin(), r.stems.end(), [&] (const Measures& x) { return x.name == stemSignals[i].name; });
            if (m == r.stems.end() || m->lowShare150 < 0.3 || m->lufs < mix.lufs - 18.0) continue;
            Low l { stemSignals[i].name, lowEnvelope (stemSignals[i], sr), 0.0 };
            for (auto v : l.env) l.peak = std::max (l.peak, v);
            if (l.peak > 0.0) lows.push_back (std::move (l));
        }
        for (std::size_t a = 0; a < lows.size(); ++a)
            for (std::size_t b = a + 1; b < lows.size(); ++b)
            {
                const auto n = std::min (lows[a].env.size(), lows[b].env.size());
                long loudA = 0, loudB = 0, both = 0;
                for (std::size_t i = 0; i < n; ++i)
                {
                    const bool x = lows[a].env[i] > lows[a].peak * 0.063, y = lows[b].env[i] > lows[b].peak * 0.063; // (within 12 dB of each one's peak)
                    loudA += x; loudB += y; both += x && y;
                }
                const auto least = std::min (loudA, loudB);
                if (least > 0 && (double) both / (double) least > clashOverlap)
                {
                    r.clashes.push_back ({ lows[a].name, lows[b].name });
                    add (1, "\"" + lows[a].name + "\" and \"" + lows[b].name + "\" fight in the low end: they're loud under 150 Hz at the same moments " + fmt (100.0 * (double) both / (double) least, 0) + "% of the time, so the bottom gets muddy and loses punch.",
                         "Sidechain the 808 / bass to the kick (it ducks on each hit), shorten one of them, or let the 808 play between the kicks; a kick with less sub (high pass ~40 Hz) also helps.");
                }
            }
    }

    // --- 0.7.5: clashes in every region (who masks whom, where): the stems loud in the same band at the same moments
    {
        struct Live { const Signal* sig; const Measures* m; std::string role; Spectral sp; };
        std::vector<Live> live;
        for (const auto& sig : stemSignals)
        {
            const auto m = std::find_if (r.stems.begin(), r.stems.end(), [&] (const Measures& x) { return x.name == sig.name; });
            if (m == r.stems.end() || m->lufs < mix.lufs - 20.0) continue;
            live.push_back ({ &sig, &*m, roleOf (sig.name), spectral (sig, sr) });
        }
        for (std::size_t i = 0; i < live.size(); ++i)
            for (std::size_t j = i + 1; j < live.size(); ++j)
            {
                auto& A = live[i]; auto& B = live[j];
                if (isDrum (A.role) && isDrum (B.role)) continue; // a kit's parts are written to sit together
                const auto n = std::min (A.sp.frames.size(), B.sp.frames.size());
                if (n < 4) continue;
                ClashSpot best;
                for (int reg = 0; reg < regions; ++reg)
                {
                    if (A.m->regionShare[reg] < (reg == 0 ? 0.2 : 0.1) || B.m->regionShare[reg] < (reg == 0 ? 0.2 : 0.1)) continue;
                    // the region's level per frame, and each one's loud moments (within 12 dB of its own 95th percentile)
                    auto level = [&] (const Live& L, std::size_t f) { double p = 0.0; for (int b = 0; b < spectrumBands; ++b) { const auto hz = spectrumHz (b); if (hz >= regionEdges[reg] && hz < regionEdges[reg + 1]) p += L.sp.frames[f][(std::size_t) b]; } return p; };
                    std::vector<double> la (n), lb (n);
                    for (std::size_t f = 0; f < n; ++f) { la[f] = level (A, f); lb[f] = level (B, f); }
                    auto loud = [] (std::vector<double> v) { std::sort (v.begin(), v.end()); return v[(std::size_t) ((double) (v.size() - 1) * 0.95)] * 0.063; };
                    const double ta = loud (la), tb = loud (lb);
                    if (ta <= 1e-12 || tb <= 1e-12) continue;
                    long na = 0, nb = 0, both = 0;
                    for (std::size_t f = 0; f < n; ++f)
                    {
                        const bool x = la[f] > ta, y = lb[f] > tb;
                        na += x; nb += y;
                        // both loud, and within 12 dB of each other: one can hide the other
                        both += x && y && std::abs (db (la[f]) - db (lb[f])) < 12.0;
                    }
                    const long least = std::min (na, nb);
                    if (least < 3) continue;
                    const double overlap = (double) both / (double) least;
                    if (overlap < 0.4 || overlap <= best.overlap) continue;
                    // where in the region: the band both are loudest in
                    int at = -1; double top = -1e9;
                    for (int b = 0; b < spectrumBands; ++b)
                    {
                        const auto hz = spectrumHz (b);
                        if (hz < regionEdges[reg] || hz >= regionEdges[reg + 1]) continue;
                        const double both2 = std::min (A.m->spectrumDb[b], B.m->spectrumDb[b]);
                        if (both2 > top) { top = both2; at = b; }
                    }
                    if (at < 0) continue;
                    const bool aLeads = leadRank (A.role, reg) >= leadRank (B.role, reg);
                    const auto& lead = aLeads ? A : B; const auto& room = aLeads ? B : A;
                    best = { lead.sig->name, room.sig->name, reg, spectrumHz (at), overlap, lead.m->spectrumDb[at], room.m->spectrumDb[at] };
                }
                if (best.overlap > 0.0) r.spots.push_back (best);
            }
        std::sort (r.spots.begin(), r.spots.end(), [] (const ClashSpot& a, const ClashSpot& b) { return a.overlap > b.overlap; });
        for (const auto& s : r.spots)
        {
            if (s.region == 0) continue; // the low end's are said above
            add (2, "\"" + s.b + "\" masks \"" + s.a + "\" in the " + regionName (s.region) + " around " + (s.centreHz >= 1000.0 ? fmt (s.centreHz / 1000.0, 1) + " kHz" : fmt (s.centreHz, 0) + " Hz")
                        + " (" + fmt (s.overlap * 100.0, 0) + "% of the time they're both loud there).",
                 "Cut 2-4 dB around there on \"" + s.b + "\" (a bell, or a dynamic band that only dips while \"" + s.a + "\" plays); \"mix it\" does it.", s.b);
        }
    }

    std::stable_sort (r.findings.begin(), r.findings.end(), [] (const Finding& a, const Finding& b) { return a.priority < b.priority; });
    std::string s = "The mix is at " + fmt (mix.lufs) + " LUFS, peaking at " + fmt (mix.truePeakDb) + " dBTP";
    if (r.findings.empty()) s += ": the balance, the low end and the peaks look healthy.";
    else
    {
        int first = 0;
        for (const auto& f : r.findings) first += f.priority == 1;
        s += "; " + std::to_string (r.findings.size()) + " thing" + (r.findings.size() == 1 ? "" : "s") + " to look at" + (first > 0 ? " (" + std::to_string (first) + " to fix first)" : std::string()) + ".";
    }
    r.summary = s;
    return r;
}
} // namespace lynx::mixanalysis
