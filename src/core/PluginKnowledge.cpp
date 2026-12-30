#include "core/PluginKnowledge.h"

#include <algorithm>
#include <cctype>

namespace lynx::plugins
{
const std::vector<Known>& all()
{
    static const std::vector<Known> list {
#include "core/PluginKnowledge.inc"
    };
    return list;
}

namespace
{
std::string clean (const std::string& text)
{
    std::string out = " ";
    for (auto c : text)
    {
        const auto u = (unsigned char) c;
        const char next = std::isalnum (u) != 0 ? (char) std::tolower (u) : c == '\'' ? '\0' : ' ';
        if (next == '\0' || (next == ' ' && out.back() == ' ')) continue;
        out += next;
    }
    return out.back() == ' ' ? out : out + " ";
}
bool contains (const std::string& text, const std::string& words) { return text.find (" " + words + " ") != std::string::npos; }
} // namespace

const Known* find (const std::string& text)
{
    const auto t = clean (text);
    const Known* best = nullptr;
    std::size_t length = 0;
    for (const auto& k : all())
        for (const std::string a : k.aliases)
        {
            if (a.size() <= length || ! contains (t, a)) continue;
            if (k.ordinary && a.find (' ') == std::string::npos)
            {
                bool meant = contains (t, "plugin") || contains (t, "vst") || contains (t, "synth plugin");
                for (const auto* verb : { "use", "load", "open", "put", "add", "need", "have", "like", "is", "with", "got", "about", "through", "my" })
                    for (const auto* between : { " ", " the ", " a ", " an ", " some " }) meant = meant || t.find (" " + std::string (verb) + between + a + " ") != std::string::npos;
                if (! meant) continue;
            }
            best = &k;
            length = a.size();
        }
    return best;
}

std::string lookup (const std::string& text)
{
    const auto* k = find (text);
    if (k == nullptr) return {};
    std::string out = std::string (k->name) + " (" + k->maker + "): " + k->is + ".";
    if (k->instrument)
    {
        out += " In Scattah Studio, sounds for the same job: ";
        for (std::size_t i = 0; i < k->sounds.size(); ++i) out += (i > 0 ? ", " : "") + std::string (k->sounds[i]);
        out += " (set_sound).";
    }
    else
    {
        out += " In Scattah Studio: ";
        if (*k->chain != 0) out += "the \"" + std::string (k->chain) + "\" chain (vocal_preset)";
        if (*k->effect != 0) out += std::string (*k->chain != 0 ? ", or " : "") + k->effect + " (add_effect)";
        out += ".";
    }
    return out + " If the person has the plugin itself installed, load that (find_instruments / find_effects).";
}
} // namespace lynx::plugins
