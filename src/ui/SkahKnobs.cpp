#include "ui/SkahKnobs.h"

#include "core/Effects.h"

#include <cmath>
#include <optional>

namespace lynx::skah::knobs
{
namespace
{
juce::var obj (std::initializer_list<std::pair<const char*, juce::var>> fields)
{
    auto* o = new juce::DynamicObject();
    for (const auto& [k, v] : fields) o->setProperty (k, v);
    return juce::var (o);
}

// a value in words: its number in a base unit (Hz, ms, dB, %, ratio) and the unit, or its words when it isn't a number
struct Read
{
    std::optional<double> number;
    juce::String unit;  // "hz", "ms", "db", "%", "ratio", "" (none)
    juce::String words; // lower case
};

Read read (juce::String t)
{
    Read r;
    t = t.replace (juce::String::fromUTF8 ("\xe2\x88\x92"), "-").replace (juce::String::fromUTF8 ("\xc2\xa0"), " ").trim().toLowerCase();
    r.words = t;
    if (t.contains (juce::String::fromUTF8 ("\xe2\x88\x9e")) || t == "inf" || t.startsWith ("inf:") || t == "infinite") { r.number = 1.0e9; r.unit = "ratio"; return r; }
    if (t == "-inf" || t.startsWith ("-inf ")) { r.number = -1.0e9; r.unit = "db"; return r; }
    // the first number in it
    int i = 0;
    while (i < t.length() && ! (juce::CharacterFunctions::isDigit (t[i]) || ((t[i] == '-' || t[i] == '+' || t[i] == '.') && i + 1 < t.length() && (juce::CharacterFunctions::isDigit (t[i + 1]) || t[i + 1] == '.'))))
        ++i;
    if (i >= t.length()) return r;
    int j = i + 1;
    while (j < t.length() && (juce::CharacterFunctions::isDigit (t[j]) || t[j] == '.')) ++j;
    double v = t.substring (i, j).getDoubleValue();
    auto rest = t.substring (j).trim();
    // the unit after it
    if (rest.startsWith ("khz") || (rest.startsWith ("k") && ! rest.startsWith ("knee"))) { v *= 1000.0; r.unit = "hz"; }
    else if (rest.startsWith ("hz")) r.unit = "hz";
    else if (rest.startsWith ("ms")) r.unit = "ms";
    else if (rest.startsWith ("s") && ! rest.startsWith ("st") && ! rest.startsWith ("semi")) { v *= 1000.0; r.unit = "ms"; }
    else if (rest.startsWith ("db") || rest.startsWith ("lu")) r.unit = "db";
    else if (rest.startsWith ("%")) r.unit = "%";
    else if (rest.startsWith (":")) r.unit = "ratio";
    else if (rest.startsWith ("st") || rest.startsWith ("semi")) r.unit = "st";
    else if (rest.startsWith ("ct") || rest.startsWith ("cent")) r.unit = "ct";
    r.number = v;
    return r;
}

double distance (const Read& want, const Read& got)
{
    if (! want.number || ! got.number) return 1e18;
    if (want.unit.isNotEmpty() && got.unit.isNotEmpty() && want.unit != got.unit) return 1e18;
    const double a = *want.number, b = *got.number;
    if ((want.unit == "hz" || got.unit == "hz" || want.unit == "ms" || got.unit == "ratio") && a > 0 && b > 0)
        return std::abs (std::log (a) - std::log (b)); // frequencies, times and ratios: by octave, not by Hz
    return std::abs (a - b);
}
} // namespace

juce::String effectName (const EffectSlot& s)
{
    if (s.kind == EffectKind::plugin) return juce::String (s.plugin.name.empty() ? std::string ("Plugin") : s.plugin.name);
    return juce::String (effectInfo (s.kind).name);
}

int findParam (EffectKind kind, const juce::String& rawName)
{
    const auto& info = effectInfo (kind);
    const auto name = rawName.trim().toLowerCase();
    if (name.isEmpty()) return -1;
    if (name.containsOnly ("0123456789")) { const int i = name.getIntValue(); return i >= 0 && i < (int) info.params.size() ? i : -1; }
    for (int i = 0; i < (int) info.params.size(); ++i)
        if (juce::String (info.params[(std::size_t) i].name).toLowerCase() == name) return i;
    for (int i = 0; i < (int) info.params.size(); ++i)
        if (juce::String (info.params[(std::size_t) i].name).toLowerCase().startsWith (name)) return i;
    for (int i = 0; i < (int) info.params.size(); ++i)
        if (juce::String (info.params[(std::size_t) i].name).toLowerCase().contains (name)) return i;
    return -1;
}

juce::String text (const EffectSlot& s, int p, double bpm)
{
    if (p < 0 || p >= (int) s.params.size()) return {};
    return juce::String::fromUTF8 (formatEffectParam (s.kind, p, s.params[(std::size_t) p], bpm, s.params).c_str());
}

juce::String set (EffectSlot& s, int p, const juce::String& value, double bpm, juce::String& error, bool rawAllowed)
{
    const auto& info = effectInfo (s.kind);
    if (p < 0 || p >= (int) info.params.size() || p >= (int) s.params.size()) { error = "no such parameter"; return {}; }
    const auto want = read (value);
    // a bare number in 0..1: the raw value
    if (rawAllowed && want.number && want.unit.isEmpty() && *want.number >= 0.0 && *want.number <= 1.0 && value.trim().containsOnly ("0123456789."))
    {
        s.params[(std::size_t) p] = (float) *want.number;
        return text (s, p, bpm);
    }
    // on / off switches and option names: the display's words
    auto shown = [&] (float v) { auto c = s; c.params[(std::size_t) p] = v; return read (juce::String::fromUTF8 (formatEffectParam (s.kind, p, v, bpm, c.params).c_str())); };
    float best = s.params[(std::size_t) p];
    double bestD = 1e18;
    const int steps = 2000;
    if (! want.number || want.words == "on" || want.words == "off")
    {
        for (int k = 0; k <= steps; ++k)
        {
            const float v = (float) k / steps;
            const auto g = shown (v);
            const double d = g.words == want.words ? 0.0 : g.words.startsWith (want.words) ? 1.0 : g.words.contains (want.words) ? 2.0 : 1e18;
            if (d < bestD) { bestD = d; best = v; if (d == 0.0) break; }
        }
        if (bestD >= 1e17 && (want.words == "on" || want.words == "off")) { best = want.words == "on" ? 1.0f : 0.0f; bestD = 0.0; }
    }
    else
    {
        for (int k = 0; k <= steps; ++k)
        {
            const float v = (float) k / steps;
            const double d = distance (want, shown (v));
            if (d < bestD) { bestD = d; best = v; }
        }
        // finer, around the best step
        const float lo = std::max (0.0f, best - 1.0f / steps), hi = std::min (1.0f, best + 1.0f / steps);
        for (int k = 0; k <= 100; ++k)
        {
            const float v = lo + (hi - lo) * (float) k / 100.0f;
            const double d = distance (want, shown (v));
            if (d < bestD) { bestD = d; best = v; }
        }
    }
    if (bestD >= 1e17) { error = "\"" + value + "\" isn't a value " + juce::String (info.params[(std::size_t) p].name) + " can take (it shows values like \"" + text (s, p, bpm) + "\")"; return {}; }
    s.params[(std::size_t) p] = best;
    return text (s, p, bpm);
}

juce::var describe (const EffectSlot& s, double bpm, int limit, bool changedFirst)
{
    juce::Array<juce::var> out, rest;
    const auto& info = effectInfo (s.kind);
    for (int i = 0; i < (int) info.params.size() && i < (int) s.params.size(); ++i)
    {
        const auto v = s.params[(std::size_t) i];
        auto e = obj ({ { "index", i }, { "name", juce::String (info.params[(std::size_t) i].name) }, { "value", text (s, i, bpm) }, { "raw", std::round (v * 1000.0) / 1000.0 } });
        (changedFirst && std::abs (v - info.params[(std::size_t) i].defaultValue) < 1.0e-4f ? rest : out).add (e);
    }
    for (const auto& e : rest) out.add (e);
    while (out.size() > limit) out.removeLast();
    return out;
}
} // namespace lynx::skah::knobs
