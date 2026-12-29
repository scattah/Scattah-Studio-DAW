#pragma once

// Idea Lab (Scattah Studio 0.5): three ways to get an idea down fast, Scattah's own takes on what paid plugins sell.
//  - Hum: sing a melody or beatbox into the mic. Live, a pitch tracker and a hit detector play an instrument (or drums)
//    as you go; recorded, the take is turned into accurate notes afterwards (Basic Pitch / the drum detector).
//  - Inspire: one click gives a chord progression, a melody and a bass line in a mood and key, ready to keep.
//  - Chord pads: pick a mood and a key, each pad (or key 1-8) plays a full chord.
// This part has no JUCE: the music (moods, chords, the idea generator) and the live analysis (PitchTracker,
// NoteFollower, BeatboxDetector), each fed mono audio in blocks. ui/IdeaLab is the window.

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lynx::idealab
{
// ---- the music ------------------------------------------------------------------------------------------------------

struct MoodInfo
{
    const char* id;    // "dark"
    const char* name;  // "Dark"
    bool minor;
    int extension;     // 3 triads, 4 sevenths, 5 ninths
    std::vector<std::vector<int>> progressions; // scale degrees 0..6, four chords each
    std::vector<const char*> melodyRhythms;     // one bar of 16ths ("x" note, "-" rest or hold)
    bool stabs;        // chords as rhythmic stabs (else held)
};
const std::vector<MoodInfo>& moods();
const MoodInfo& moodById (const std::string& id); // (unknown: the first)

// The scale's intervals (natural minor or major)
const std::array<int, 7>& scale (bool minor);
// "A minor", "F# major"
std::string keyName (int root, bool minor);
// The chord on `degree` of the key as MIDI notes, root position from `rootKey` up, with `extension` notes (3, 4 or 5)
std::vector<int> chordOn (int root, bool minor, int degree, int extension, int rootKey);
// "Am7", "Fmaj7", "G", "Bdim"
std::string chordName (int root, bool minor, int degree, int extension);
// "i", "VI", "iv7"
std::string romanName (bool minor, int degree);

// Chord pads: eight chords of a mood in a key, voiced around `octave` (4: middle C), close (spread false) or open.
struct PadChord
{
    std::string name, roman;
    std::vector<int> notes;
};
std::vector<PadChord> padChords (const std::string& mood, int root, int octave = 4, bool spread = false);

// Inspire: a 4-bar (or 8) idea. Notes in beats (a beat = a quarter note) from the pattern's start.
struct IdeaNote
{
    int key = 60;
    double start = 0.0, length = 1.0;
    float velocity = 0.8f;
};
struct Idea
{
    int root = 9;
    bool minor = true;
    std::string mood, progression; // "Am - F - C - G"
    std::vector<IdeaNote> chords, melody, bass;
};
// root -1: a key producers reach for; minorFlag -1: the mood's
Idea inspire (const std::string& mood, int root, int minorFlag, std::uint32_t seed, int bars = 4);

// ---- live analysis --------------------------------------------------------------------------------------------------

// Monophonic pitch (YIN on a 2x decimated signal): 70 Hz .. 1 kHz, a voice or a whistle. push() any block size.
class PitchTracker
{
public:
    void prepare (double sampleRate);
    // Feeds samples; returns true when a new estimate is ready (every hop, ~11 ms)
    bool push (const float* mono, int n);
    // the latest estimate: MIDI note as a real number (69 = A4), or < 0 when unvoiced / too quiet
    double midi() const noexcept { return current; }
    float levelDb() const noexcept { return level; }
    float gateDb = -42.0f; // quieter than this is silence
    // the estimates since the last call (the UI may pull several hops at once)
    std::vector<double> takeEstimates();

private:
    double rate = 44100.0, decimated = 22050.0;
    std::vector<float> ring;     // decimated history
    std::size_t filled = 0;
    int sinceHop = 0;
    float pendingHalf = 0.0f;
    bool odd = false;
    double current = -1.0;
    float level = -120.0f;
    std::vector<double> estimates;
    double estimate();
};

// A pitch stream into notes: a note starts once a pitch holds for two hops, a new note when another pitch holds,
// and it ends after three unvoiced hops. Events: key and on/off.
class NoteFollower
{
public:
    struct Event
    {
        int key;
        bool on;
    };
    // `midi` < 0: unvoiced. `snap`: the scale's pitch classes to snap to (empty: chromatic)
    std::vector<Event> feed (double midi, const std::vector<int>& snap = {});
    std::vector<Event> release(); // ends a sounding note
    int sounding() const noexcept { return playing; }
    int transpose = 0; // semitones added to the sung pitch (e.g. -12: an octave down for a bass)

private:
    int playing = -1, candidate = -1, held = 0, silent = 0;
};

// Beatbox hits: an onset detector on short frames with a three-way guess from the sound's colour — kick (low boom),
// snare (noisy mid "psh / ka"), hat (high "ts"). push() any block size; hits come back in order.
class BeatboxDetector
{
public:
    enum Hit : int { kick = 0, snare = 1, hat = 2 };
    void prepare (double sampleRate);
    void push (const float* mono, int n, std::vector<Hit>& hits);
    float gateDb = -38.0f;
    float sensitivity = 0.5f; // 0..1: higher catches softer hits

private:
    double rate = 44100.0;
    int frame = 256, inFrame = 0, refractory = 0, pending = 0;
    float lowState = 0.0f, prev = 0.0f, average = 0.0f;
    double eAll = 0.0, eLow = 0.0, eHigh = 0.0, pAll = 0.0, pLow = 0.0, pHigh = 0.0;
    void endFrame (std::vector<Hit>& hits);
};
} // namespace lynx::idealab
