#include "core/IdeaLab.h"

#include <algorithm>
#include <cmath>
#include <numeric>

namespace lynx::idealab
{
// ---- the music ------------------------------------------------------------------------------------------------------

const std::vector<MoodInfo>& moods()
{
    // degrees: 0 = i / I ... 6 = VII / vii
    static const std::vector<MoodInfo> list {
        { "dark", "Dark", true, 3, { { 0, 5, 2, 6 }, { 0, 3, 5, 4 }, { 0, 6, 5, 6 }, { 0, 5, 3, 4 }, { 0, 0, 5, 6 } },
          { "x--x--x---x-----", "x-----x-x--x----", "x--x------x-x---" }, false },
        { "sad", "Sad", true, 4, { { 5, 3, 0, 4 }, { 0, 5, 3, 6 }, { 3, 0, 5, 6 }, { 0, 4, 5, 3 } },
          { "x---x---x-x-----", "x-----x---x---x-", "x---x-x---------" }, false },
        { "dreamy", "Dreamy", false, 5, { { 3, 0, 5, 4 }, { 0, 3, 5, 4 }, { 0, 2, 3, 4 }, { 3, 4, 2, 5 } },
          { "x---x---x-------", "x-----x-----x---", "x---x-x---x-----" }, false },
        { "happy", "Happy", false, 3, { { 0, 4, 5, 3 }, { 0, 5, 3, 4 }, { 3, 4, 0, 5 }, { 0, 3, 4, 3 } },
          { "x-x-x---x-x-x---", "x--x--x-x-x-----", "x-x---x-x---x---" }, true },
        { "hype", "Hype", true, 3, { { 0, 0, 5, 6 }, { 0, 6, 5, 4 }, { 0, 3, 6, 5 }, { 0, 5, 6, 4 } },
          { "x-x-x--x--x-x---", "x--x--x-x--x--x-", "xx-x-x--x-x-----" }, true },
        { "love", "Love / R&B", false, 4, { { 1, 4, 0, 5 }, { 3, 2, 1, 0 }, { 0, 5, 1, 4 }, { 3, 4, 2, 5 } },
          { "x---x-x---x-----", "--x-x---x-x-x---", "x-----x-x---x---" }, false },
        { "epic", "Epic", true, 3, { { 0, 5, 2, 6 }, { 5, 6, 0, 0 }, { 0, 3, 5, 6 }, { 5, 2, 6, 0 } },
          { "x-------x---x---", "x---x---x---x-x-", "x-----x-x-------" }, false },
        { "chill", "Chill / Lo-fi", false, 4, { { 1, 4, 0, 0 }, { 3, 2, 1, 4 }, { 0, 5, 1, 4 }, { 3, 4, 2, 5 } },
          { "x---x-x---------", "--x---x---x-----", "x-x---x-----x---" }, false },
    };
    return list;
}

const MoodInfo& moodById (const std::string& id)
{
    for (const auto& m : moods())
        if (id == m.id) return m;
    return moods().front();
}

const std::array<int, 7>& scale (bool minor)
{
    static const std::array<int, 7> maj { 0, 2, 4, 5, 7, 9, 11 }, min { 0, 2, 3, 5, 7, 8, 10 };
    return minor ? min : maj;
}

namespace
{
bool flatKey (int root, bool minor)
{
    const auto major = minor ? (root + 3) % 12 : root; // (the relative major)
    return major == 5 || major == 10 || major == 3 || major == 8 || major == 1;
}

std::string pcName (int pc, bool flats)
{
    static const char* const sharp[12] { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    static const char* const flat[12] { "C", "Db", "D", "Eb", "E", "F", "Gb", "G", "Ab", "A", "Bb", "B" };
    pc = ((pc % 12) + 12) % 12;
    return flats ? flat[pc] : sharp[pc];
}

// semitones above the key's root of scale step `s` (any integer: wraps by octaves)
int stepSemis (bool minor, int s)
{
    const auto oct = (int) std::floor ((double) s / 7.0);
    return scale (minor)[(std::size_t) (s - oct * 7)] + 12 * oct;
}

struct Rng
{
    std::uint32_t s;
    explicit Rng (std::uint32_t seed) : s (seed * 2654435761u + 0x9e3779b9u) { if (s == 0) s = 1; }
    std::uint32_t next() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; }
    int below (int n) { return n <= 1 ? 0 : (int) (next() % (std::uint32_t) n); }
    double unit() { return (double) (next() & 0xffffff) / (double) 0x1000000; }
};

// the chord's pitch classes on degree d
std::vector<int> chordPcs (int root, bool minor, int degree, int extension)
{
    std::vector<int> pcs;
    for (int i = 0; i < extension; ++i)
        pcs.push_back (((root + stepSemis (minor, degree + 2 * i)) % 12 + 12) % 12);
    return pcs;
}

// a voicing of `pcs` (first = root) within [lo, hi] closest to `previous` (empty: root position from lo)
std::vector<int> voiceLed (const std::vector<int>& pcs, const std::vector<int>& previous, int lo, int hi)
{
    std::vector<std::vector<int>> options;
    for (int inversion = 0; inversion < (int) pcs.size(); ++inversion)
        for (int base = lo - 12; base <= hi; ++base)
        {
            if (((base % 12) + 12) % 12 != pcs[(std::size_t) inversion]) continue;
            std::vector<int> v { base };
            for (int i = 1; i < (int) pcs.size(); ++i)
            {
                const auto pc = pcs[(std::size_t) ((inversion + i) % (int) pcs.size())];
                int n = v.back() + 1;
                while (((n % 12) + 12) % 12 != pc) ++n;
                v.push_back (n);
            }
            if (v.front() >= lo && v.back() <= hi) options.push_back (v);
        }
    if (options.empty())
    {
        std::vector<int> v;
        int n = lo;
        for (auto pc : pcs)
        {
            while (((n % 12) + 12) % 12 != pc) ++n;
            v.push_back (n);
            ++n;
        }
        return v;
    }
    if (previous.empty())
    {
        // root position, as low as fits
        for (const auto& o : options)
            if (((o.front() % 12) + 12) % 12 == pcs.front()) return o;
        return options.front();
    }
    auto cost = [&] (const std::vector<int>& v) {
        double c = 0.0;
        for (auto n : v)
        {
            int best = 1000;
            for (auto p : previous) best = std::min (best, std::abs (n - p));
            c += best;
        }
        const auto mid = (double) std::accumulate (v.begin(), v.end(), 0) / (double) v.size();
        return c + 0.15 * std::abs (mid - (lo + hi) * 0.5);
    };
    return *std::min_element (options.begin(), options.end(), [&] (const auto& a, const auto& b) { return cost (a) < cost (b); });
}
} // namespace

std::string keyName (int root, bool minor) { return pcName (root, flatKey (root, minor)) + (minor ? " minor" : " major"); }

std::vector<int> chordOn (int root, bool minor, int degree, int extension, int rootKey)
{
    const auto pcs = chordPcs (root, minor, degree, std::clamp (extension, 3, 5));
    int n = rootKey;
    while (((n % 12) + 12) % 12 != pcs.front()) ++n;
    std::vector<int> out { n };
    for (std::size_t i = 1; i < pcs.size(); ++i)
    {
        int m = out.back() + 1;
        while (((m % 12) + 12) % 12 != pcs[i]) ++m;
        out.push_back (m);
    }
    return out;
}

std::string chordName (int root, bool minor, int degree, int extension)
{
    const auto pcs = chordPcs (root, minor, degree, std::clamp (extension, 3, 5));
    auto iv = [&] (std::size_t i) { return ((pcs[i] - pcs[0]) % 12 + 12) % 12; };
    const auto third = iv (1), fifth = iv (2);
    std::string q;
    const bool dim = third == 3 && fifth == 6;
    if (pcs.size() >= 4)
    {
        const auto seventh = iv (3);
        if (dim) q = seventh == 9 ? "dim7" : "m7b5";
        else if (third == 4 && seventh == 11) q = pcs.size() >= 5 ? "maj9" : "maj7";
        else if (third == 4) q = pcs.size() >= 5 ? "9" : "7";
        else q = pcs.size() >= 5 ? "m9" : "m7";
        if (pcs.size() >= 5 && iv (4) == 1) q = q == "m9" ? "m7b9" : q; // (phrygian colour)
    }
    else
        q = dim ? "dim" : third == 3 ? "m" : fifth == 8 ? "aug" : "";
    return pcName (pcs[0], flatKey (root, minor)) + q;
}

std::string romanName (bool minor, int degree)
{
    static const char* const upper[7] { "I", "II", "III", "IV", "V", "VI", "VII" };
    static const char* const lower[7] { "i", "ii", "iii", "iv", "v", "vi", "vii" };
    degree = ((degree % 7) + 7) % 7;
    const auto third = ((stepSemis (minor, degree + 2) - stepSemis (minor, degree)) % 12 + 12) % 12;
    const auto fifth = ((stepSemis (minor, degree + 4) - stepSemis (minor, degree)) % 12 + 12) % 12;
    if (third == 4) return upper[degree];
    return std::string (lower[degree]) + (fifth == 6 ? "\xc2\xb0" : "");
}

std::vector<PadChord> padChords (const std::string& moodId, int root, int octave, bool spread)
{
    const auto& m = moodById (moodId);
    std::vector<int> order;
    for (const auto& p : m.progressions)
        for (auto d : p)
            if (std::find (order.begin(), order.end(), d) == order.end()) order.push_back (d);
    for (int d = 0; d < 7; ++d)
        if (std::find (order.begin(), order.end(), d) == order.end()) order.push_back (d);
    // the tonic first, then the mood's chords in the order its progressions use them
    std::stable_sort (order.begin(), order.end(), [] (int a, int b) { return a == 0 && b != 0; });
    order.resize (7);
    const auto rootKey = 12 * (octave + 1) - 5; // (G below the octave's C: chords sit around it)
    std::vector<PadChord> out;
    std::vector<int> previous;
    for (auto d : order)
    {
        PadChord c;
        c.name = chordName (root, m.minor, d, m.extension);
        c.roman = romanName (m.minor, d);
        c.notes = voiceLed (chordPcs (root, m.minor, d, m.extension), previous.empty() ? std::vector<int>() : previous, rootKey, rootKey + 19);
        if (previous.empty()) previous = c.notes;
        out.push_back (std::move (c));
    }
    // pad 8: the colour chord: in minor the major V (the harmonic-minor dominant), in major the borrowed minor iv
    {
        PadChord c;
        const auto pc = m.minor ? (root + 7) % 12 : (root + 5) % 12;
        std::vector<int> pcs { pc, (pc + (m.minor ? 4 : 3)) % 12, (pc + 7) % 12 };
        if (m.extension >= 4) pcs.push_back ((pc + 10) % 12);
        c.name = pcName (pc, flatKey (root, m.minor)) + (m.minor ? (m.extension >= 4 ? "7" : "") : (m.extension >= 4 ? "m7" : "m"));
        c.roman = m.minor ? "V" : "iv";
        c.notes = voiceLed (pcs, previous, rootKey, rootKey + 19);
        out.push_back (std::move (c));
    }
    if (spread)
        for (auto& c : out)
            if (c.notes.size() >= 3)
            {
                c.notes[0] -= 12;            // the root an octave down
                c.notes[2] += 12;            // the 5th / 3rd up: an open spread
                std::sort (c.notes.begin(), c.notes.end());
            }
    return out;
}

Idea inspire (const std::string& moodId, int root, int minorFlag, std::uint32_t seed, int bars)
{
    Rng rng (seed);
    const auto& m = moodById (moodId);
    Idea idea;
    idea.mood = m.id;
    idea.minor = minorFlag < 0 ? m.minor : minorFlag == 1;
    if (root < 0)
    {
        static const int minorRoots[] { 9, 4, 7, 2, 11, 0, 5 };
        static const int majorRoots[] { 0, 7, 5, 2, 9, 10, 3 };
        root = idea.minor ? minorRoots[rng.below (7)] : majorRoots[rng.below (7)];
    }
    idea.root = ((root % 12) + 12) % 12;
    bars = std::max (1, bars);
    const auto& prog = m.progressions[(std::size_t) rng.below ((int) m.progressions.size())];
    // (a mood's progressions are written for its own mode; in the other mode the same degrees still stay in key)
    const bool minor = idea.minor;
    for (std::size_t i = 0; i < prog.size(); ++i)
        idea.progression += (i > 0 ? " - " : "") + chordName (idea.root, minor, prog[i], m.extension);

    // chords: one a bar, voice-led around middle C
    std::vector<int> previous;
    std::vector<std::vector<int>> barChords;
    for (int b = 0; b < bars; ++b)
    {
        const auto degree = prog[(std::size_t) (b % (int) prog.size())];
        auto v = voiceLed (chordPcs (idea.root, minor, degree, m.extension), previous, 55, 76);
        previous = v;
        barChords.push_back (v);
        if (m.stabs)
        {
            static const double hits[] { 0.0, 1.5, 3.0 };
            for (auto h : hits)
                for (auto k : v) idea.chords.push_back ({ k, b * 4.0 + h, 0.9, 0.62f });
        }
        else
            for (auto k : v) idea.chords.push_back ({ k, b * 4.0, 3.9, 0.58f });
        // bass: the root in octave 2
        int bassKey = 36 + ((idea.root + stepSemis (minor, degree)) % 12 + 12) % 12;
        if (bassKey > 45) bassKey -= 12;
        if (m.stabs || std::string (m.id) == "dark" || std::string (m.id) == "epic")
        {
            idea.bass.push_back ({ bassKey, b * 4.0, 1.4, 0.85f });
            idea.bass.push_back ({ bassKey, b * 4.0 + 1.5, 1.0, 0.75f });
            idea.bass.push_back ({ bassKey, b * 4.0 + 3.0, 0.9, 0.7f });
        }
        else
            idea.bass.push_back ({ bassKey, b * 4.0, 3.9, 0.8f });
    }

    // melody: a one-bar motif, repeated with its notes moved to each chord, a new ending in bar 4 that comes home
    const auto rhythm = std::string (m.melodyRhythms[(std::size_t) rng.below ((int) m.melodyRhythms.size())]);
    std::vector<int> onsets;
    for (int i = 0; i < 16; ++i)
        if (rhythm[(std::size_t) i] == 'x') onsets.push_back (i);
    // the melody's register: scale steps from the root in octave 5 (keys ~72..88)
    int base = 72 + idea.root;
    if (base > 79) base -= 12;
    auto keyOf = [&] (int s) { return base + stepSemis (minor, s); };
    // contour of the motif in scale steps (relative moves)
    std::vector<int> moves;
    for (std::size_t i = 0; i < onsets.size(); ++i)
        moves.push_back (i == 0 ? 0 : (rng.below (3) == 0 ? 0 : (rng.below (2) ? 1 : -1) * (1 + rng.below (2))));
    int s = 2 + rng.below (3); // (start on the 3rd .. 5th)
    for (int b = 0; b < bars; ++b)
    {
        const auto degree = prog[(std::size_t) (b % (int) prog.size())];
        const bool last = b == bars - 1;
        const bool vary = (b % 4) == 1 || last;
        for (std::size_t i = 0; i < onsets.size(); ++i)
        {
            auto step = s + moves[i];
            if (vary && i + 1 == onsets.size()) step += rng.below (2) ? 1 : -1;
            // strong beats (1 and 3) land on a chord tone of this bar's chord: the nearest one
            if (onsets[i] % 8 == 0 || (last && i + 1 == onsets.size()))
            {
                int best = step, bestDist = 100;
                for (int c = step - 3; c <= step + 3; ++c)
                {
                    const auto rel = ((c - degree) % 7 + 7) % 7;
                    const bool tone = last && i + 1 == onsets.size() ? ((c % 7 + 7) % 7 == 0 || (c % 7 + 7) % 7 == 2) : (rel == 0 || rel == 2 || rel == 4);
                    if (tone && std::abs (c - step) < bestDist) { best = c; bestDist = std::abs (c - step); }
                }
                step = best;
            }
            step = std::clamp (step, -1, 9);
            s = i + 1 == onsets.size() ? s : step; // (each bar starts from the motif's own start)
            const auto next = i + 1 < onsets.size() ? onsets[i + 1] : 16;
            auto len = (next - onsets[i]) * 0.25;
            if (last && i + 1 == onsets.size()) len = std::max (len, 1.0);
            idea.melody.push_back ({ keyOf (step), b * 4.0 + onsets[i] * 0.25, std::max (0.2, len - 0.03),
                                     (float) (onsets[i] % 4 == 0 ? 0.86 : 0.7) + (float) (rng.unit() * 0.08) });
        }
        s = 2 + (b % 2); // (the next bar's motif starts near the start)
    }
    return idea;
}

// ---- live analysis --------------------------------------------------------------------------------------------------

namespace
{
constexpr int windowSize = 1024;    // decimated samples (~46 ms at 22.05 kHz)
constexpr int hopSize = 256;        // ~11.6 ms
} // namespace

void PitchTracker::prepare (double sampleRate)
{
    rate = sampleRate > 0.0 ? sampleRate : 44100.0;
    decimated = rate * 0.5;
    ring.assign ((std::size_t) windowSize, 0.0f);
    filled = 0;
    sinceHop = 0;
    odd = false;
    current = -1.0;
    level = -120.0f;
    estimates.clear();
}

bool PitchTracker::push (const float* x, int n)
{
    if (ring.empty()) prepare (rate);
    bool any = false;
    for (int i = 0; i < n; ++i)
    {
        if (! odd)
        {
            pendingHalf = x[i];
            odd = true;
            continue;
        }
        odd = false;
        const auto v = 0.5f * (pendingHalf + x[i]); // (2x decimation with a pair average)
        std::rotate (ring.begin(), ring.begin() + 1, ring.end()); // (1024 floats: cheap next to the analysis)
        ring.back() = v;
        if (filled < ring.size()) ++filled;
        if (++sinceHop >= hopSize && filled == ring.size())
        {
            sinceHop = 0;
            current = estimate();
            estimates.push_back (current);
            any = true;
        }
    }
    return any;
}

std::vector<double> PitchTracker::takeEstimates()
{
    std::vector<double> out;
    out.swap (estimates);
    return out;
}

double PitchTracker::estimate()
{
    const auto& x = ring;
    double energy = 0.0;
    for (auto v : x) energy += (double) v * v;
    level = (float) (10.0 * std::log10 (energy / (double) x.size() + 1e-12));
    if (level < gateDb) return -1.0;
    const int tauMin = std::max (2, (int) (decimated / 1000.0));
    const int tauMax = std::min (windowSize / 2 - 1, (int) (decimated / 70.0));
    const int span = windowSize - tauMax;
    std::vector<double> d ((std::size_t) tauMax + 2, 0.0);
    for (int tau = 1; tau <= tauMax + 1; ++tau)
    {
        double sum = 0.0;
        for (int j = 0; j < span; ++j)
        {
            const double diff = (double) x[(std::size_t) j] - (double) x[(std::size_t) (j + tau)];
            sum += diff * diff;
        }
        d[(std::size_t) tau] = sum;
    }
    // cumulative mean normalised difference
    std::vector<double> cm (d.size(), 1.0);
    double running = 0.0;
    for (int tau = 1; tau <= tauMax + 1; ++tau)
    {
        running += d[(std::size_t) tau];
        cm[(std::size_t) tau] = running > 0.0 ? d[(std::size_t) tau] * tau / running : 1.0;
    }
    int found = -1;
    for (int tau = tauMin; tau <= tauMax; ++tau)
        if (cm[(std::size_t) tau] < 0.15)
        {
            while (tau + 1 <= tauMax && cm[(std::size_t) (tau + 1)] < cm[(std::size_t) tau]) ++tau;
            found = tau;
            break;
        }
    if (found < 0)
    {
        int best = tauMin;
        for (int tau = tauMin; tau <= tauMax; ++tau)
            if (cm[(std::size_t) tau] < cm[(std::size_t) best]) best = tau;
        if (cm[(std::size_t) best] > 0.3) return -1.0;
        found = best;
    }
    // parabolic interpolation around the minimum
    double t = found;
    if (found > 1 && found < tauMax)
    {
        const auto a = cm[(std::size_t) (found - 1)], b = cm[(std::size_t) found], c = cm[(std::size_t) (found + 1)];
        const auto den = a - 2.0 * b + c;
        if (std::abs (den) > 1e-12) t = found + 0.5 * (a - c) / den;
    }
    const auto f = decimated / t;
    if (f < 65.0 || f > 1100.0) return -1.0;
    return 69.0 + 12.0 * std::log2 (f / 440.0);
}

std::vector<NoteFollower::Event> NoteFollower::feed (double midi, const std::vector<int>& snap)
{
    std::vector<Event> out;
    if (midi < 0.0)
    {
        candidate = -1;
        held = 0;
        if (playing >= 0 && ++silent >= 3)
        {
            out.push_back ({ playing, false });
            playing = -1;
        }
        return out;
    }
    silent = 0;
    const auto pitched = midi + transpose;
    // vibrato and slides inside a note keep it
    if (playing >= 0 && std::abs (pitched - playing) < 0.65)
    {
        candidate = -1;
        held = 0;
        return out;
    }
    int key = (int) std::lround (pitched);
    if (! snap.empty())
    {
        int best = key;
        double bestDist = 100.0;
        for (int k = key - 6; k <= key + 6; ++k)
            if (std::find (snap.begin(), snap.end(), ((k % 12) + 12) % 12) != snap.end() && std::abs (k - pitched) < bestDist)
                best = k, bestDist = std::abs (k - pitched);
        key = best;
    }
    key = std::clamp (key, 0, 127);
    if (key == candidate)
    {
        if (++held >= 2)
        {
            if (playing >= 0) out.push_back ({ playing, false });
            out.push_back ({ key, true });
            playing = key;
            candidate = -1;
            held = 0;
        }
    }
    else
    {
        candidate = key;
        held = 1;
    }
    return out;
}

std::vector<NoteFollower::Event> NoteFollower::release()
{
    std::vector<Event> out;
    if (playing >= 0) out.push_back ({ playing, false });
    playing = candidate = -1;
    held = silent = 0;
    return out;
}

void BeatboxDetector::prepare (double sampleRate)
{
    rate = sampleRate > 0.0 ? sampleRate : 44100.0;
    frame = std::max (64, (int) std::lround (rate * 0.0058)); // ~5.8 ms
    inFrame = refractory = pending = 0;
    lowState = prev = average = 0.0f;
    eAll = eLow = eHigh = pAll = pLow = pHigh = 0.0;
}

void BeatboxDetector::push (const float* x, int n, std::vector<Hit>& hits)
{
    const auto a = (float) (1.0 - std::exp (-2.0 * 3.14159265358979 * 220.0 / rate)); // (the "boom" below ~220 Hz)
    for (int i = 0; i < n; ++i)
    {
        const auto v = x[i];
        lowState += a * (v - lowState);
        const auto high = v - prev; // (first difference: rises with frequency, the "ts")
        prev = v;
        eAll += (double) v * v;
        eLow += (double) lowState * lowState;
        eHigh += (double) high * high;
        if (++inFrame >= frame)
        {
            endFrame (hits);
            inFrame = 0;
            eAll = eLow = eHigh = 0.0;
        }
    }
}

void BeatboxDetector::endFrame (std::vector<Hit>& hits)
{
    const auto e = (float) (eAll / frame);
    const auto db = 10.0f * std::log10 (e + 1e-12f);
    if (pending > 0)
    {
        pAll += eAll;
        pLow += eLow;
        pHigh += eHigh;
        if (--pending == 0 && pAll > 0.0)
        {
            const auto lowRatio = pLow / pAll;
            const auto highRatio = pHigh / pAll;
            hits.push_back (lowRatio > 0.42 ? kick : highRatio > 0.9 ? hat : snare);
        }
    }
    if (refractory > 0) --refractory;
    const auto jump = 4.0f - 2.5f * std::clamp (sensitivity, 0.0f, 1.0f);
    if (pending == 0 && refractory == 0 && db > gateDb && e > average * jump)
    {
        pending = 3; // (this frame and the next two decide what it was)
        pAll = eAll;
        pLow = eLow;
        pHigh = eHigh;
        --pending;
        refractory = (int) std::lround (0.075 * rate / frame);
    }
    average = 0.85f * average + 0.15f * e;
}
} // namespace lynx::idealab
