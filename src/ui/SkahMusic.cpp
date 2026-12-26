#include "ui/SkahMusic.h"

#include <algorithm>
#include <cmath>
#include <map>

namespace lynx::skah::music
{
namespace
{
// semitone of a letter name, C = 0
int letterSemitone (juce::juce_wchar c)
{
    switch (juce::CharacterFunctions::toUpperCase (c))
    {
        case 'C': return 0; case 'D': return 2; case 'E': return 4; case 'F': return 5;
        case 'G': return 7; case 'A': return 9; case 'B': return 11;
        default: return -1;
    }
}

// Reads a root ("C", "F#", "Bb") at the start of `text`; returns its pitch class and how many characters it took.
std::optional<std::pair<int, int>> readRoot (const juce::String& text)
{
    if (text.isEmpty()) return std::nullopt;
    auto pc = letterSemitone (text[0]);
    if (pc < 0) return std::nullopt;
    int used = 1;
    while (used < text.length())
    {
        const auto c = text[used];
        if (c == '#' || c == 0x266F) { ++pc; ++used; }
        else if (c == 'b' || c == 0x266D) { --pc; ++used; }
        else break;
    }
    return std::make_pair (((pc % 12) + 12) % 12, used);
}
} // namespace

std::optional<int> parseNote (const juce::String& textIn)
{
    const auto text = textIn.trim();
    if (text.isEmpty()) return std::nullopt;
    if (text.containsOnly ("0123456789"))
    {
        const auto n = text.getIntValue();
        return n >= 0 && n <= 127 ? std::optional<int> (n) : std::nullopt;
    }
    const auto root = readRoot (text);
    if (! root) return std::nullopt;
    const auto rest = text.substring (root->second);
    if (rest.isEmpty() || ! rest.containsOnly ("-0123456789") || rest.lastIndexOfChar ('-') > 0) return std::nullopt;
    const auto octave = rest.getIntValue();
    // (a root spelled below C, "Cb4", belongs to the octave below: B3)
    auto pc = letterSemitone (text[0]);
    for (int i = 1; i < root->second; ++i) pc += text[i] == 'b' || text[i] == 0x266D ? -1 : 1;
    const auto midi = (octave + 1) * 12 + pc;
    return midi >= 0 && midi <= 127 ? std::optional<int> (midi) : std::nullopt;
}

juce::String noteName (int midi)
{
    static const char* names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    return juce::String (names[((midi % 12) + 12) % 12]) + juce::String (midi / 12 - 1);
}

std::optional<std::vector<int>> chordNotes (const juce::String& symbolIn, int octave)
{
    auto symbol = symbolIn.trim().removeCharacters (" ");
    if (symbol.isEmpty()) return std::nullopt;
    std::optional<int> bass;
    if (const auto slash = symbol.indexOfChar ('/'); slash > 0)
    {
        const auto b = readRoot (symbol.substring (slash + 1));
        if (! b || b->second != symbol.length() - slash - 1) return std::nullopt;
        bass = b->first;
        symbol = symbol.substring (0, slash);
    }
    const auto root = readRoot (symbol);
    if (! root) return std::nullopt;
    const auto quality = symbol.substring (root->second);
    // the quality's intervals above the root (the longest spellings first)
    static const std::vector<std::pair<juce::String, std::vector<int>>> qualities {
        { "maj9", { 0, 4, 7, 11, 14 } }, { "maj7", { 0, 4, 7, 11 } }, { "M7", { 0, 4, 7, 11 } },
        { "m7b5", { 0, 3, 6, 10 } }, { "min7", { 0, 3, 7, 10 } }, { "min9", { 0, 3, 7, 10, 14 } },
        { "mmaj7", { 0, 3, 7, 11 } }, { "m11", { 0, 3, 7, 10, 14, 17 } }, { "m9", { 0, 3, 7, 10, 14 } },
        { "m7", { 0, 3, 7, 10 } }, { "m6", { 0, 3, 7, 9 } }, { "madd9", { 0, 3, 7, 14 } },
        { "dim7", { 0, 3, 6, 9 } }, { "dim", { 0, 3, 6 } }, { "aug", { 0, 4, 8 } }, { "+", { 0, 4, 8 } },
        { "sus2", { 0, 2, 7 } }, { "sus4", { 0, 5, 7 } }, { "sus", { 0, 5, 7 } }, { "add9", { 0, 4, 7, 14 } },
        { "13", { 0, 4, 7, 10, 14, 21 } }, { "11", { 0, 4, 7, 10, 14, 17 } }, { "9", { 0, 4, 7, 10, 14 } },
        { "7", { 0, 4, 7, 10 } }, { "6", { 0, 4, 7, 9 } }, { "5", { 0, 7 } },
        { "min", { 0, 3, 7 } }, { "maj", { 0, 4, 7 } }, { "m", { 0, 3, 7 } }, { "", { 0, 4, 7 } },
    };
    const std::vector<int>* intervals = nullptr;
    for (const auto& [name, steps] : qualities)
        if (quality == name) { intervals = &steps; break; }
    if (intervals == nullptr) return std::nullopt;
    const auto base = (octave + 1) * 12 + root->first;
    std::vector<int> notes;
    if (bass)
    {
        auto b = (octave + 1) * 12 + *bass;
        while (b >= base) b -= 12;
        if (b < base - 12) b += 12;
        notes.push_back (b);
    }
    for (const auto step : *intervals)
        notes.push_back (base + step);
    std::sort (notes.begin(), notes.end());
    notes.erase (std::unique (notes.begin(), notes.end()), notes.end());
    for (const auto n : notes)
        if (n < 0 || n > 127) return std::nullopt;
    return notes;
}

std::optional<std::vector<int>> scaleNotes (int root, const juce::String& scaleIn)
{
    const auto scale = scaleIn.trim().toLowerCase().replace ("_", " ").replace ("-", " ");
    static const std::map<juce::String, std::vector<int>> scales {
        { "major", { 0, 2, 4, 5, 7, 9, 11 } }, { "ionian", { 0, 2, 4, 5, 7, 9, 11 } },
        { "minor", { 0, 2, 3, 5, 7, 8, 10 } }, { "natural minor", { 0, 2, 3, 5, 7, 8, 10 } }, { "aeolian", { 0, 2, 3, 5, 7, 8, 10 } },
        { "harmonic minor", { 0, 2, 3, 5, 7, 8, 11 } }, { "melodic minor", { 0, 2, 3, 5, 7, 9, 11 } },
        { "dorian", { 0, 2, 3, 5, 7, 9, 10 } }, { "phrygian", { 0, 1, 3, 5, 7, 8, 10 } }, { "lydian", { 0, 2, 4, 6, 7, 9, 11 } },
        { "mixolydian", { 0, 2, 4, 5, 7, 9, 10 } }, { "locrian", { 0, 1, 3, 5, 6, 8, 10 } },
        { "minor pentatonic", { 0, 3, 5, 7, 10 } }, { "major pentatonic", { 0, 2, 4, 7, 9 } }, { "blues", { 0, 3, 5, 6, 7, 10 } },
    };
    const auto found = scales.find (scale);
    if (found == scales.end() || root < 0 || root > 115) return std::nullopt;
    std::vector<int> notes;
    for (const auto step : found->second) notes.push_back (root + step);
    notes.push_back (root + 12);
    return notes;
}

int stepCount (const juce::String& steps)
{
    int n = 0;
    for (const auto c : steps)
        if (c != '|' && c != ' ' && c != '\n' && c != '\t') ++n;
    return n;
}

std::vector<Hit> drumSteps (const juce::String& steps, int totalSteps, bool humanize)
{
    juce::String clean;
    for (const auto c : steps)
        if (c != '|' && c != ' ' && c != '\n' && c != '\t') clean += c;
    std::vector<Hit> hits;
    const auto own = clean.length();
    if (own == 0) return hits;
    const auto total = totalSteps > 0 ? totalSteps : own;
    // a fixed variation per position: the same pattern always sounds the same
    auto vary = [humanize] (int index) {
        if (! humanize) return 0.0f;
        const auto h = (std::uint32_t) (index * 2654435761u) >> 24; // 0..255
        return ((float) h / 255.0f - 0.5f) * 0.10f;                 // +/-0.05
    };
    for (int step = 0; step < total; ++step)
    {
        const auto c = clean[step % own];
        const std::int64_t at = (std::int64_t) step * ticksPerStep;
        auto add = [&] (std::int64_t start, std::int64_t length, float velocity, int index) {
            hits.push_back ({ start, length, juce::jlimit (0.05f, 1.0f, velocity + vary (index)) });
        };
        switch (c)
        {
            case 'x': add (at, ticksPerStep, 0.80f, step); break;
            case 'X': add (at, ticksPerStep, 1.00f, step); break;
            case 'o': case 'O': add (at, ticksPerStep, 0.45f, step); break;
            case 'r': for (int i = 0; i < 2; ++i) add (at + i * ticksPerStep / 2, ticksPerStep / 2, i == 0 ? 0.80f : 0.60f, step * 8 + i); break;
            case 't': for (int i = 0; i < 3; ++i) add (at + i * ticksPerStep / 3, ticksPerStep / 3, 0.75f - 0.08f * (float) i, step * 8 + i); break;
            case 'f': for (int i = 0; i < 4; ++i) add (at + i * ticksPerStep / 4, ticksPerStep / 4, 0.55f + 0.08f * (float) i, step * 8 + i); break;
            default: break; // '-', '.', anything else: a rest
        }
    }
    return hits;
}
} // namespace lynx::skah::music
