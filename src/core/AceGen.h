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

// Serveurperso/ACE-Step-1.5-GGUF at revision 666ac70 (MIT): the smallest set that sings — the 0.6B language model, the
// turbo DiT at Q4_K_M (8 steps), the Qwen3 text encoder and the VAE. ~3.3 GB.
const std::vector<ModelFile>& models();
inline constexpr const char* modelRevision = "666ac70204440867d8c01ba4b119cc79c95b370a";
inline constexpr const char* modelRepo = "Serveurperso/ACE-Step-1.5-GGUF";
std::string modelUrl (const ModelFile& m);
std::int64_t totalBytes();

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
};

struct RemixRequest
{
    std::string caption;           // the new style
    bool close = true;             // true: stays close to the source (cover-nofsq + the source as timbre reference);
                                   // false: a free reinterpretation (cover)
    double strength = 0.5;         // how much of the source the model follows (0..1)
    bool keepVocals = false;       // false: "[Instrumental]"
    std::int64_t seed = -1;
};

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
std::string lmOutput (const std::string& requestPath);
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

// A friendly caption for a request ("dark trap at 140 BPM"), for clip names
std::string clipName (const std::string& caption, std::size_t maxChars = 28);
} // namespace lynx::acegen
