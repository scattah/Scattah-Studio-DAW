#include "core/AceGen.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <sstream>

namespace lynx::acegen
{
const std::vector<ModelFile>& models()
{
    // (sizes and SHA-256 from the Hugging Face tree of the pinned revision, 28 December 2026)
    static const std::vector<ModelFile> list {
        { "acestep-5Hz-lm-0.6B-Q8_0.gguf", 709846656, "bdaf9e292d4470f31c19cafeaca1b74936a114667e3a85e5d33b65247e9908ec",
          "the songwriter (lyrics, tempo, key, structure)" },
        { "acestep-v15-turbo-Q4_K_M.gguf", 1445710272, "55b4d8514850f3d0f82536f37e99673aaf48df802b5ae5b153eea32a2e2daa5e",
          "the music generator (turbo, 8 steps)" },
        { "Qwen3-Embedding-0.6B-Q8_0.gguf", 784144960, "972f23255e46adfe744a0eb9a0039f3c63988f65753b0968d776e8b27168c321",
          "the text reader" },
        { "vae-BF16.gguf", 337420928, "0599862ac5d15cd308e1d2e368373aea6c02e25ebd1737ad4a4562a0901b0ef8",
          "the audio decoder" },
    };
    return list;
}

std::string modelUrl (const ModelFile& m)
{
    return std::string ("https://huggingface.co/") + modelRepo + "/resolve/" + modelRevision + "/" + m.file;
}

std::int64_t totalBytes()
{
    std::int64_t t = 0;
    for (const auto& m : models()) t += m.bytes;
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
    o << ",\n  \"lm_model\": \"acestep-5Hz-lm-0.6B-Q8_0.gguf\"";
    o << ",\n  \"synth_model\": \"acestep-v15-turbo-Q4_K_M.gguf\"";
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
    o << ",\n  \"synth_model\": \"acestep-v15-turbo-Q4_K_M.gguf\"";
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
