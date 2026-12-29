#include "core/AceGen.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <sstream>

namespace lynx::acegen
{
namespace
{
const ModelFile lm06 { "acestep-5Hz-lm-0.6B-Q8_0.gguf", 709846656, "bdaf9e292d4470f31c19cafeaca1b74936a114667e3a85e5d33b65247e9908ec",
                       "the songwriter, small (lyrics, tempo, key, structure)" };
const ModelFile lm4b { "acestep-5Hz-lm-4B-Q8_0.gguf", 4457323648, "972f91147a167f0c041f1b158d67985a82c0f6a852e68cdf70e46030cf08b1bc",
                       "the songwriter, large (lyrics, tempo, key, structure)" };
const ModelFile ditQ4 { "acestep-v15-turbo-Q4_K_M.gguf", 1445710272, "55b4d8514850f3d0f82536f37e99673aaf48df802b5ae5b153eea32a2e2daa5e",
                        "the music generator (turbo, compact)" };
const ModelFile ditQ8 { "acestep-v15-turbo-Q8_0.gguf", 2549528000, "288f708a61cfc241013a98a62f98ba331f83fe34d0d3559acdd9b0f6a2f7cd6b",
                        "the music generator (turbo, full detail)" };
const ModelFile ditXL { "acestep-v15-xl-turbo-Q8_0.gguf", 5305828736, "4f1044fb646374fb5730e10f64325766883eb2fc02a643c1b403f2d61f39dc19",
                        "the music generator (XL turbo, full detail)" };
const ModelFile textEnc { "Qwen3-Embedding-0.6B-Q8_0.gguf", 784144960, "972f23255e46adfe744a0eb9a0039f3c63988f65753b0968d776e8b27168c321",
                          "the text reader" };
// the base DiTs (the stem tasks: complete, lego, extract), revision 666ac70
const ModelFile baseQ4 { "acestep-v15-base-Q4_K_M.gguf", 1445710208, "942ec6a7bc11a40809af5f337063f2af2acc63e4fcd4a92b0cb42dc2bc7c41e8",
                         "the song builder (base, compact)" };
const ModelFile baseQ8 { "acestep-v15-base-Q8_0.gguf", 2549527936, "10329f321010cedc3571c24b6371d002ce49238f48be47def4a1c76bf27ee150",
                         "the song builder (base, full detail)" };
const ModelFile baseXL { "acestep-v15-xl-base-Q8_0.gguf", 5305828704, "45d05b88ccbfa0ea27208ea618d7f0749b2be040b457cfa661d37646ea39f207",
                         "the song builder (XL base, full detail)" };
const ModelFile vae { "vae-BF16.gguf", 337420928, "0599862ac5d15cd308e1d2e368373aea6c02e25ebd1737ad4a4562a0901b0ef8", "the audio decoder" };
} // namespace

// (sizes and SHA-256 from the Hugging Face tree of the pinned revision, 28-29 December 2026)
const std::vector<ModelFile>& models (Quality q)
{
    static const std::vector<ModelFile> fast { lm06, ditQ4, textEnc, vae };
    static const std::vector<ModelFile> high { lm4b, ditQ8, textEnc, vae };
    static const std::vector<ModelFile> best { lm4b, ditXL, textEnc, vae };
    return q == Quality::fast ? fast : q == Quality::best ? best : high;
}

const char* lmFile (Quality q) { return models (q)[0].file; }
const char* ditFile (Quality q) { return models (q)[1].file; }
const char* qualityId (Quality q) { return q == Quality::fast ? "fast" : q == Quality::best ? "best" : "high"; }
const char* qualityName (Quality q) { return q == Quality::fast ? "Fast" : q == Quality::best ? "Best" : "High"; }

std::optional<Quality> qualityFromId (const std::string& id)
{
    if (id == "fast") return Quality::fast;
    if (id == "high") return Quality::high;
    if (id == "best") return Quality::best;
    return std::nullopt;
}

Quality defaultQuality (std::int64_t ramMegabytes)
{
    if (ramMegabytes >= 15 * 1024) return Quality::best;
    if (ramMegabytes >= 7 * 1024) return Quality::high;
    return Quality::fast;
}

std::string modelUrl (const ModelFile& m)
{
    return std::string ("https://huggingface.co/") + modelRepo + "/resolve/" + modelRevision + "/" + m.file;
}

std::int64_t totalBytes (Quality q)
{
    std::int64_t t = 0;
    for (const auto& m : models (q)) t += m.bytes;
    return t;
}

namespace
{
std::string quote (const std::string& s)
{
    std::string out = "\"";
    for (unsigned char c : s)
    {
        switch (c)
        {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20)
                {
                    char buf[8];
                    std::snprintf (buf, sizeof buf, "\\u%04x", c);
                    out += buf;
                }
                else
                    out += (char) c;
        }
    }
    return out + "\"";
}

std::string number (double v)
{
    char buf[32];
    std::snprintf (buf, sizeof buf, "%.3f", v);
    std::string s = buf;
    while (! s.empty() && s.back() == '0') s.pop_back();
    if (! s.empty() && s.back() == '.') s.pop_back();
    return s.empty() ? "0" : s;
}

std::string trim (std::string s)
{
    const auto a = s.find_first_not_of (" \t\r\n");
    if (a == std::string::npos) return {};
    const auto b = s.find_last_not_of (" \t\r\n");
    return s.substr (a, b - a + 1);
}

bool startsWith (const std::string& s, const char* prefix) { return s.rfind (prefix, 0) == 0; }

// the first two integers after `marker` in `s` ("Step 3/8" -> 3, 8); -1 when missing
std::pair<int, int> twoInts (const std::string& s, const char* marker)
{
    const auto at = s.find (marker);
    if (at == std::string::npos) return { -1, -1 };
    int a = -1, b = -1;
    const char* p = s.c_str() + at + std::char_traits<char>::length (marker);
    char* end = nullptr;
    a = (int) std::strtol (p, &end, 10);
    if (end == p) return { -1, -1 };
    if (*end == '/' || *end == ',')
    {
        const char* q = end + 1;
        while (*q == ' ') ++q;
        char* end2 = nullptr;
        b = (int) std::strtol (q, &end2, 10);
        if (end2 == q) b = -1;
    }
    return { a, b };
}
} // namespace

std::string songJson (const SongRequest& r)
{
    std::ostringstream o;
    o << "{\n  \"caption\": " << quote (trim (r.caption));
    const auto lyrics = r.instrumental ? std::string ("[Instrumental]") : trim (r.lyrics);
    o << ",\n  \"lyrics\": " << quote (lyrics);
    if (r.bpm > 0.0) o << ",\n  \"bpm\": " << (int) std::lround (std::clamp (r.bpm, 30.0, 300.0));
    if (r.seconds > 0.0) o << ",\n  \"duration\": " << number (std::clamp (r.seconds, 10.0, 600.0));
    if (! trim (r.key).empty()) o << ",\n  \"keyscale\": " << quote (trim (r.key));
    o << ",\n  \"timesignature\": \"4\"";
    if (! trim (r.language).empty()) o << ",\n  \"vocal_language\": " << quote (trim (r.language));
    o << ",\n  \"seed\": " << r.seed;
    o << ",\n  \"output_format\": \"wav16\"";
    o << ",\n  \"lm_model\": " << quote (lmFile (r.quality));
    o << ",\n  \"synth_model\": " << quote (ditFile (r.quality));
    o << "\n}\n";
    return o.str();
}

const char* stemDitFile (Quality q) { return q == Quality::fast ? baseQ4.file : q == Quality::best ? baseXL.file : baseQ8.file; }

int stemSteps (Quality q) { return q == Quality::fast ? 24 : q == Quality::best ? 50 : 32; }

std::vector<ModelFile> sampleSongModels (Quality q)
{
    std::vector<ModelFile> out;
    for (const auto& m : models (q))
        if (std::string (m.file) != ditFile (q)) out.push_back (m);
    out.push_back (q == Quality::fast ? baseQ4 : q == Quality::best ? baseXL : baseQ8);
    return out;
}

std::vector<std::string> tracksFor (const std::string& caption, bool instrumental)
{
    std::string c = caption;
    for (auto& ch : c) ch = (char) std::tolower ((unsigned char) ch);
    auto has = [&c] (std::initializer_list<const char*> words) {
        for (auto w : words)
            if (c.find (w) != std::string::npos) return true;
        return false;
    };
    std::vector<std::string> t { "drums", "bass" };
    if (has ({ "piano", "keys", "rhodes", "r&b", "rnb", "soul", "jazz", "lofi", "lo-fi", "gospel", "house", "ballad" })) t.push_back ("keyboard");
    if (has ({ "synth", "trap", "drill", "edm", "pop", "electro", "techno", "future", "hyperpop", "phonk", "dance" })) t.push_back ("synth");
    if (has ({ "guitar", "rock", "afro", "country", "acoustic", "indie", "reggae", "latin", "flamenco", "funk" })) t.push_back ("guitar");
    if (has ({ "string", "orchestra", "cinematic", "epic", "violin", "cello", "drill" })) t.push_back ("strings");
    if (has ({ "afro", "latin", "reggaeton", "dembow", "amapiano", "dancehall", "percussion", "conga", "shaker" })) t.push_back ("percussion");
    if (has ({ "horn", "brass", "trumpet", "sax" })) t.push_back ("brass");
    if (t.size() == 2) t.push_back ("keyboard"); // (something melodic besides the sample)
    if (! instrumental)
    {
        t.push_back ("vocals");
        if (has ({ "choir", "harmon", "backing", "ad-lib", "adlib", "gospel" })) t.push_back ("backing_vocals");
    }
    return t;
}

std::string sampleSongJson (const SampleSongRequest& r)
{
    auto tracks = r.tracks.empty() ? tracksFor (r.caption, r.instrumental) : r.tracks;
    std::string track;
    for (const auto& t : tracks)
    {
        if (! track.empty()) track += " | ";
        std::string up = t;
        for (auto& ch : up) ch = (char) std::toupper ((unsigned char) ch);
        track += up;
    }
    std::ostringstream o;
    o << "{\n  \"task_type\": \"complete\"";
    o << ",\n  \"track\": " << quote (track);
    o << ",\n  \"caption\": " << quote (trim (r.caption));
    const auto lyrics = r.instrumental ? std::string ("[Instrumental]") : trim (r.lyrics);
    o << ",\n  \"lyrics\": " << quote (lyrics);
    if (r.bpm > 0.0) o << ",\n  \"bpm\": " << (int) std::lround (std::clamp (r.bpm, 30.0, 300.0));
    o << ",\n  \"duration\": " << number (std::clamp (r.seconds, 10.0, 600.0));
    if (! trim (r.key).empty()) o << ",\n  \"keyscale\": " << quote (trim (r.key));
    o << ",\n  \"timesignature\": \"4\"";
    o << ",\n  \"inference_steps\": " << stemSteps (r.quality);
    o << ",\n  \"seed\": " << r.seed;
    o << ",\n  \"output_format\": \"wav16\"";
    o << ",\n  \"lm_model\": " << quote (lmFile (r.quality));
    o << ",\n  \"synth_model\": " << quote (stemDitFile (r.quality));
    o << "\n}\n";
    return o.str();
}

std::string remixJson (const RemixRequest& r)
{
    std::ostringstream o;
    o << "{\n  \"task_type\": " << quote (r.close ? "cover-nofsq" : "cover");
    o << ",\n  \"caption\": " << quote (trim (r.caption));
    o << ",\n  \"lyrics\": " << quote (r.keepVocals ? "" : "[Instrumental]");
    // cover-nofsq stays close at 0.2..0.5 (acestep.cpp's notes); cover needs more of the source to keep the song
    const auto s = std::clamp (r.strength, 0.0, 1.0);
    const auto strength = r.close ? 0.2 + 0.3 * s : 0.35 + 0.6 * s;
    o << ",\n  \"audio_cover_strength\": " << number (strength);
    o << ",\n  \"seed\": " << r.seed;
    o << ",\n  \"output_format\": \"wav16\"";
    o << ",\n  \"synth_model\": " << quote (ditFile (r.quality));
    o << "\n}\n";
    return o.str();
}

double wholeBars (double seconds, double bpm, int beatsPerBar)
{
    if (! (bpm > 0.0)) return std::clamp (seconds, 10.0, 600.0);
    const auto bar = 60.0 / bpm * std::max (1, beatsPerBar);
    auto bars = std::max (1.0, std::round (std::clamp (seconds, 10.0, 600.0) / bar));
    while (bars * bar < 10.0) bars += 1.0;
    while (bars > 1.0 && bars * bar > 600.0) bars -= 1.0;
    return bars * bar;
}

std::string keyText (int root, bool minor)
{
    static const char* const names[12] { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };
    return std::string (names[((root % 12) + 12) % 12]) + (minor ? " minor" : " major");
}

std::string lmOutput (const std::string& requestPath)
{
    const auto dot = requestPath.rfind (".json");
    const auto base = dot == std::string::npos ? requestPath : requestPath.substr (0, dot);
    return base + "0.json";
}

std::string synthOutput (const std::string& requestPath, bool wav)
{
    const auto dot = requestPath.rfind (".json");
    const auto base = dot == std::string::npos ? requestPath : requestPath.substr (0, dot);
    return base + "0" + (wav ? ".wav" : ".mp3");
}

Progress::Progress (bool withLanguageModel, double expectedSeconds)
    : lm (withLanguageModel), expectedCodes (std::max (10.0, expectedSeconds) * 5.0)
{
}

void Progress::set (double v, const std::string& l)
{
    value = std::clamp (std::max (value, v), 0.0, 1.0); // (never goes back)
    label = l;
}

bool Progress::line (const std::string& raw)
{
    const auto text = trim (raw);
    if (text.empty()) return false;
    const auto before = value;
    const auto beforeLabel = label;
    // the bands of the bar: a song 0-0.45 language model, 0.45-0.85 DiT, 0.85-1 VAE; a remix 0-0.75 DiT, 0.75-1 VAE
    const double ditFrom = lm ? 0.45 : 0.05, ditTo = lm ? 0.85 : 0.78;

    if (text.find ("FATAL") != std::string::npos || (startsWith (text, "[Ace-") && text.find ("ERROR") != std::string::npos)
        || text.find ("] ERROR:") != std::string::npos)
    {
        auto at = text.find ("FATAL");
        if (at == std::string::npos) at = text.find ("ERROR");
        error = trim (text.substr (at));
        if (error.size() > 6 && error[5] == ':') error = trim (error.substr (6));
        else if (error.size() > 6 && error[5] == ' ') error = trim (error.substr (6));
        return true;
    }
    if (startsWith (text, "[LM-Phase1]") && text.find ("Step ") != std::string::npos)
    {
        const auto step = twoInts (text, "Step ").first;
        // lyrics and the song's plan: no total is printed, so it approaches its band's end
        const auto f = 1.0 - std::exp (-(double) std::max (0, step) / 350.0);
        set (0.02 + 0.13 * f, "Writing the lyrics and the plan");
    }
    else if (startsWith (text, "[LM-Phase2]") && text.find ("total codes") != std::string::npos)
    {
        const auto at = text.find (" active, ");
        int codes = 0;
        if (at != std::string::npos) codes = std::atoi (text.c_str() + at + 9);
        set (0.15 + 0.30 * std::min (1.0, codes / expectedCodes), "Composing the song");
    }
    else if (startsWith (text, "[LM-Phase2] Prefill") || startsWith (text, "[LM-Phase2] max_tokens"))
        set (0.15, "Composing the song");
    else if (startsWith (text, "[LM-Phase1] Prefill") || startsWith (text, "[LM-Generate]"))
        set (0.02, "Writing the lyrics and the plan");
    else if (startsWith (text, "[Ace-Synth]") && text.find ("Source audio") != std::string::npos)
        set (0.02, "Listening to your sample");
    else if (startsWith (text, "[Encode") || startsWith (text, "[Init-Noise]"))
        set (ditFrom, lm ? "Making the sound" : "Remixing");
    else if (startsWith (text, "[DiT] Step "))
    {
        const auto [step, steps] = twoInts (text, "Step ");
        if (step > 0 && steps > 0)
            set (ditFrom + (ditTo - ditFrom) * (double) step / (double) steps, lm ? "Making the sound" : "Remixing");
    }
    else if (startsWith (text, "[VAE] Tiled decode:"))
        set (ditTo, "Rendering the audio");
    else if (startsWith (text, "[VAE] Tiled decode done"))
        set (0.98, "Rendering the audio");
    else if (startsWith (text, "[Ace-Synth] All done"))
        set (1.0, "Done");
    return value != before || label != beforeLabel;
}

std::string clipName (const std::string& caption, std::size_t maxChars)
{
    auto s = trim (caption);
    for (auto& c : s)
        if (c == '\n' || c == '\r' || c == '\t') c = ' ';
    if (s.empty()) return "Sk@H song";
    if (s.size() <= maxChars) return s;
    auto cut = s.rfind (' ', maxChars);
    if (cut == std::string::npos || cut < maxChars / 2) cut = maxChars;
    return trim (s.substr (0, cut)) + "...";
}
} // namespace lynx::acegen
