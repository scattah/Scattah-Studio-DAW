#pragma once

// Sk@H Music Engine (Scattah Studio 0.5): songs and remixes made on this computer by ACE-Step 1.5, the MIT-licensed
// music model by ACE Studio and StepFun, run by acestep.cpp (MIT, C++17 / GGML, CPU on Intel Macs). The two programs
// (ace-lm: caption -> lyrics, tempo, key and audio codes; ace-synth: codes or a source file -> audio) ship inside the
// app; the four model files are downloaded once, after the person agrees, from a pinned revision and checked by size
// and SHA-256 (what was agreed to is what runs).
//
// This part has no JUCE: the model list, the request JSON the programs read, the progress they print, and the names of
// the files they write. ui/SkahGen runs the programs and puts the result on the Playlist.

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lynx::acegen
{
struct ModelFile
{
    const char* file;
    std::int64_t bytes;
    const char* sha256;
    const char* what; // for the consent dialog
};

// How good (and how big and slow) the engine is. Serveurperso/ACE-Step-1.5-GGUF at revision 666ac70 (MIT); every level
// has the Qwen3 text encoder and the VAE, plus:
//  - fast: the 0.6B songwriter and the turbo DiT at Q4_K_M (~3.3 GB; the smallest set that sings)
//  - high: the 4B songwriter and the turbo DiT at Q8_0: acestep.cpp's own recommended set (~8.1 GB, 8 GB of RAM)
//  - best: the 4B songwriter and the XL (4B) turbo DiT at Q8_0 (~10.9 GB, 16 GB of RAM)
enum class Quality { fast, high, best };
const char* qualityId (Quality);            // "fast", "high", "best"
const char* qualityName (Quality);          // "Fast", "High", "Best"
std::optional<Quality> qualityFromId (const std::string&);
// the level a computer with this much memory should start on
// (0.10: `gpu` false, an Intel Mac or a PC without one: always "fast". The bigger models take hours on a processor alone,
// however much memory there is.)
Quality defaultQuality (std::int64_t ramMegabytes, bool gpu = true);
// Time left of a job from how far it is (0..1) and how long it has run: "about 4 min left"; empty while it is too early to say
std::string timeLeft (double fraction, double secondsSoFar);
const std::vector<ModelFile>& models (Quality = Quality::high);
const char* lmFile (Quality);
const char* ditFile (Quality);
inline constexpr const char* modelRevision = "666ac70204440867d8c01ba4b119cc79c95b370a";
inline constexpr const char* modelRepo = "Serveurperso/ACE-Step-1.5-GGUF";
std::string modelUrl (const ModelFile& m);
std::int64_t totalBytes (Quality = Quality::high);

// --- requests ----------------------------------------------------------------------------------------------------------

struct SongRequest
{
    std::string caption;           // style, mood, instruments ("dark trap, eerie piano, hard 808s, male rap vocal")
    std::string lyrics;            // empty: the model writes them; "[Instrumental]": no vocals
    bool instrumental = false;     // (sets lyrics to "[Instrumental]")
    double bpm = 0.0;              // 0: the model picks; Sk@H passes the project tempo so the song sits on the grid
    double seconds = 0.0;          // 0: the model picks (10..600); Sk@H rounds to whole bars
    std::string key;               // "A minor", "F# major"; empty: the model picks
    std::string language;          // "en"...; empty: detected
    std::int64_t seed = -1;        // -1: random
    Quality quality = Quality::high;
    // Scattah Studio 0.9, Sk@H Studio
    std::string exclude;           // styles and sounds to keep out ("autotune, guitar"): the songwriter steers away from them
    double weirdness = 0.5;        // 0 safe .. 1 wild: how freely the songwriter picks (0.5: the engine's own setting)
    double styleInfluence = 0.5;   // 0 loose .. 1 strict: how closely it follows the style (0.5: the engine's own setting)
    std::string title;             // its name in the library; empty: from its words
    int takes = 1;                 // how many different songs from this one request (1..4)
};

struct RemixRequest
{
    std::string caption;           // the new style
    bool close = true;             // true: stays close to the source (cover-nofsq + the source as timbre reference);
                                   // false: a free reinterpretation (cover)
    double strength = 0.5;         // how much of the source the model follows (0..1)
    bool keepVocals = false;       // false: "[Instrumental]"
    std::string lyrics;            // with keepVocals: the words to sing (0.9)
    std::int64_t seed = -1;
    Quality quality = Quality::high;
};

// Scattah Studio 0.9, editing a song that is already there: a part of it is made again (new words, another sound) or it
// goes on past its end. ACE-Step's "repaint" task: the engine hears the whole song and writes only the region.
struct EditRequest
{
    std::string caption;           // the song's style (or a new one for this part)
    std::string lyrics;            // the words of this part; empty: no words given, instrumental: "[Instrumental]"
    bool instrumental = false;
    double start = 0.0;            // seconds into the song
    double end = 0.0;              // past the song's length: it is extended to there
    double songSeconds = 0.0;      // the song's length
    double bpm = 0.0;
    std::string key;
    std::int64_t seed = -1;
    Quality quality = Quality::high;
};
std::string editJson (const EditRequest&);
// Seconds snapped to the nearest bar (bpm 0: unchanged)
double toBar (double seconds, double bpm, int beatsPerBar = 4);
// A region that is fit to be made again: inside the song (or going on past its end when `extend`), 2 s at least, on bars
// when the tempo is known, and never longer than the engine's 600 s in all
void fitRegion (EditRequest&, bool extend, int beatsPerBar = 4);
// The song outside the region stays the original recording, sample for sample; the engine's audio comes in and goes out
// over `fade` frames at the region's edges. `original` and `made` are one channel each at the same rate.
std::vector<float> splice (const std::vector<float>& original, const std::vector<float>& made, std::int64_t from, std::int64_t to, std::int64_t fade);

// Words only, quickly: the songwriter writes lyrics (and picks a tempo and key) for a description, no audio
std::string lyricsJson (const SongRequest&);

// The parts of a song's lyrics by their [Verse] / [Chorus] tags, spread over its length by their number of lines
struct Section
{
    std::string name;              // "Verse 1", "Chorus"
    std::string words;             // without the tag
    double start = 0.0, end = 0.0; // seconds (an estimate)
};
std::vector<Section> sections (const std::string& lyrics, double seconds, double bpm = 0.0);

// Scattah Studio 0.6, sample to song (Suno's "add instrumental / add vocals"): the sample is looped to the song's
// length and ACE-Step's "complete" task writes the whole song around it (the sample stays in it), with the songwriter
// planning lyrics and structure. The stem tasks need the base DiT (not turbo): base Q4_K_M at fast, base Q8_0 at high,
// XL base Q8_0 at best, beside the quality level's songwriter, text reader and audio decoder.
struct SampleSongRequest
{
    std::string caption;           // the style and what to add ("dark R&B, soft drums, sub bass, female vocals")
    std::string lyrics;            // empty: the songwriter writes them (when vocals are added)
    bool instrumental = false;
    double bpm = 0.0;              // the sample's tempo
    double seconds = 90.0;         // the song's length (the sample is looped to it, whole bars)
    std::string key;               // the sample's key ("A minor"), empty: not known
    std::vector<std::string> tracks; // what to add (acestep's names: drums, bass, keyboard, synth, guitar, strings,
                                     // percussion, vocals, backing_vocals, brass, woodwinds, fx); empty: from the caption
    std::int64_t seed = -1;
    Quality quality = Quality::high;
    double weirdness = 0.5;        // 1.4: 0 safe .. 1 wild (Sk@H Pro)
    bool acapella = false;         // 1.4 (Sk@H Pro): the sample is a voice alone: it stays as it was sung, a beat is made to go under it
    std::string language;          // 1.7.2: the vocals' language ("en"...); empty: detected
};
const char* stemDitFile (Quality);
// the files a sample song needs at this quality (the songwriter, text reader, decoder and the base DiT)
std::vector<ModelFile> sampleSongModels (Quality);
// What to add around a sample for this caption (drums and bass always; vocals unless instrumental)
std::vector<std::string> tracksFor (const std::string& caption, bool instrumental);
// The JSON for ace-lm (then ace-synth with --src-audio = the looped sample)
std::string sampleSongJson (const SampleSongRequest&);
// DiT steps on the base model at this quality (it isn't distilled: more steps, more detail)
int stemSteps (Quality);

// The JSON ace-lm reads (it writes back request0.json with the lyrics, tempo, key and audio codes filled in)
std::string songJson (const SongRequest&);
// The JSON ace-synth reads for a remix of --src-audio (no language model: the source gives the structure)
std::string remixJson (const RemixRequest&);

// Whole bars of `beatsPerBar` at `bpm` closest to `seconds`, at least one bar, within the model's 10..600 s
double wholeBars (double seconds, double bpm, int beatsPerBar = 4);

// "A minor" / "F# major" from a root (0 = C) and minor flag, as the model's keyscale field wants it
std::string keyText (int root, bool minor);

// --- the programs' output ----------------------------------------------------------------------------------------------

// The file a program writes: ace-lm request.json -> request0.json; ace-synth requestN.json -> requestN0.wav
std::string lmOutput (const std::string& requestPath, int take = 0);
std::string synthOutput (const std::string& requestPath, bool wav = true);

// Progress over a whole job read from the programs' stderr lines. A song runs the language model (writing lyrics, then
// ~5 audio codes a second of music) then the DiT's denoising steps and the VAE's tiles; a remix runs the DiT and VAE.
class Progress
{
public:
    explicit Progress (bool withLanguageModel, double expectedSeconds = 120.0);

    // Reads one line. Returns true when the shown state changed.
    bool line (const std::string& text);

    double fraction() const noexcept { return value; } // 0..1
    const std::string& phase() const noexcept { return label; }
    bool failed() const noexcept { return ! error.empty(); }
    const std::string& failure() const noexcept { return error; }

private:
    bool lm;
    double expectedCodes;
    double value = 0.0;
    std::string label = "Starting the engine";
    std::string error;
    void set (double v, const std::string& l);
};

// A title for a song: the first short line of its chorus (or its first line) in title case; no words: from the caption's own words
std::string songTitle (const std::string& lyrics, const std::string& caption);

// A friendly caption for a request ("dark trap at 140 BPM"), for clip names
std::string clipName (const std::string& caption, std::size_t maxChars = 28);
} // namespace lynx::acegen
