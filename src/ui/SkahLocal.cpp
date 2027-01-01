#include "ui/SkahLocal.h"
#include "ui/SkahGen.h"

#include "core/SessionDrummer.h"
#include "core/MusicKnowledge.h"
#include "core/PluginKnowledge.h"

#include "ui/SkahMusic.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <set>

namespace lynx::skah
{
namespace
{
juce::var obj (std::initializer_list<std::pair<const char*, juce::var>> fields)
{
    auto* o = new juce::DynamicObject();
    for (const auto& [k, v] : fields) o->setProperty (k, v);
    return juce::var (o);
}

int floorDiv (int a, int b) { return (a >= 0) ? a / b : -((-a + b - 1) / b); }

const char* const noteNames[12] = { "C", "Db", "D", "Eb", "E", "F", "Gb", "G", "Ab", "A", "Bb", "B" };
const char* const sharpNames[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
// whether a key is written with sharps (G D A E B F# major, E B F# C# G# minor)
bool sharpKey (int root, bool minorKey)
{
    static const std::set<int> majors { 7, 2, 9, 4, 11, 6 }, minors { 4, 11, 6, 1, 8 };
    return minorKey ? minors.count (root) > 0 : majors.count (root) > 0;
}
const char* pcName (int pc, bool sharps) { return (sharps ? sharpNames : noteNames)[((pc % 12) + 12) % 12]; }

// ---- the style library -----------------------------------------------------------------------------------------------
// Drum lines are two bars of 16ths ('|' between the bars): x hit, X accent, o ghost, r roll (two 32nds), t triplet,
// f four 64ths, - rest (ui/SkahMusic.h drumSteps). Hats come in three densities.

enum class Bass { follow808, offbeat, bounce, longRoot, logDrum };
enum class ChordRhythm { sustain, offbeat8, halfBar, pulse, arp };
enum Scale { minor = 0, major, harmonicMinor, phrygian, dorian };

struct Style
{
    const char* id;
    const char* name;
    int bpmLo, bpmHi, bpm;
    Scale scale;
    float swing;
    const char* backbeat;               // "clap" or "snare"
    std::vector<const char*> kicks, backbeats, hats0, hats1, hats2, openHats, percs;
    Bass bass;
    const char* bassSound;              // "808" or "reese"
    bool slides, heavySlides;
    ChordRhythm chordRhythm;
    const char* chordSound;             // sound ids (soundTable)
    const char* melodySound;            // "" = no melody by default
    std::vector<const char*> melodyRhythms; // one bar of 16ths
    int extension;                      // 3 triads, 4 sevenths, 5 ninths
    float drumLevel;                    // drum velocity scale
    const char* feel;                   // a phrase for the summary
};

const std::vector<Style>& styles()
{
    static const std::vector<Style> list {
        { "trap", "trap", 130, 160, 140, minor, 0.0f, "clap",
          { "x-------x-x-----|x-----x---x--x--", "x-----x-------x-|--x---x---------", "x--x------x-----|x-----x-x-------" },
          { "--------x-------|--------x-------", "--------x-------|--------x-----x-" },
          { "x-x-x-x-x-x-x-x-|x-x-x-x-x-x-x-x-" },
          { "x-x-x-x-x-x-rrx-|x-x-x-x-x-txx-x-", "x-xxx-x-x-x-x-x-|x-x-x-rrx-x-ttx-" },
          { "XxoxXxoxXxrrXxox|XxoxXxoxXttxXfff", "xxrrxxxxtxxxrrxx|xxxxffxxtttxrrrr" },
          { "--------------x-|----------x-----" }, {},
          Bass::follow808, "808", true, false, ChordRhythm::sustain, "piano", "bell",
          { "x--x--x-x---x---", "x-x---x-x-x-----", "x---x-x---x-x---", "x--x--x---x-x-x-" }, 3, 1.0f,
          "hard kick and claps, rolling hats, sliding 808s" },
        { "drill", "drill", 138, 146, 142, minor, 0.0f, "snare",
          { "x------x--x-----|--x----x---x----", "x-----x----x----|---x--x---------" },
          { "--------x-------|------x-----x---" },
          { "x--x--x-x--x--x-|x--x--x-x--x--x-" },
          { "x--x--x-x--x--x-|x--x--x-x-t-x-x-", "x--x--x-x--x-x--|x--x--x-x-rrx-x-" },
          { "x-xx-xx-x-xx-xx-|x-xx-xx-x-ttxxff" },
          {}, {},
          Bass::follow808, "808", true, true, ChordRhythm::sustain, "strings", "piano",
          { "x--x--x-x--x----", "x---x--x--x-x---", "x--x---x-x---x--" }, 3, 1.0f,
          "bouncy drill drums, triplet hats, gliding 808s" },
        { "boombap", "boom bap", 84, 96, 90, minor, 0.35f, "snare",
          { "x-------x-x-----|x-------x-----x-", "x-----x---x-----|x-x-------x-----" },
          { "----x--o----x---|----x-------x--o", "----x-------x---|----x-------x---" },
          { "x-x-x-x-x-x-x-x-|x-x-x-x-x-x-x-x-" },
          { "x-xox-x-x-xox-xo|x-xox-x-x-xox-x-" },
          { "xoxoxoxoxoxoxoxo|xoxoxoxoxoxoxrxo" },
          { "--------------x-|----------------" }, {},
          Bass::follow808, "808", false, false, ChordRhythm::halfBar, "rhodes", "",
          { "x-----x---x-----", "--x---x-x-------" }, 4, 0.95f,
          "dusty swung drums, deep bass on the kick" },
        { "lofi", "lo-fi", 70, 90, 80, major, 0.4f, "snare",
          { "x-------x-------|x-----x---x-----", "x------x--x-----|x-------x-------" },
          { "----x-------x---|----x-------x---" },
          { "x-x-x-x-x-x-x-x-|x-x-x-x-x-x-x-x-" },
          { "x-xox-x-x-xox-x-|x-xox-x-x-xox-xo" },
          { "xoxoxoxoxoxoxoxo|xoxoxoxoxoxoxoxo" },
          {}, {},
          Bass::longRoot, "808", false, false, ChordRhythm::sustain, "rhodes", "pluck",
          { "x-----x---x-----", "--x---x-x-------", "x---x-----x-----" }, 5, 0.75f,
          "lazy swung drums, jazzy chords" },
        { "rnb", "R&B", 62, 80, 72, major, 0.15f, "clap",
          { "x------x-x------|x-----x----x----", "x-----x---x-----|x--x-----x------" },
          { "----x-------x---|----x-------x---" },
          { "x-x-x-x-x-x-x-x-|x-x-x-x-x-x-x-x-" },
          { "x-x-x-xxx-x-x-x-|x-x-x-x-x-x-rrx-" },
          { "xxxxxxxxxxxxxxxx|xxxxxxrrxxxxtttx" },
          {}, {},
          Bass::longRoot, "808", false, false, ChordRhythm::sustain, "rhodes", "pluck",
          { "x---x-x---x-----", "--x-x---x-------", "x-----x-x---x---" }, 5, 0.85f,
          "smooth drums, lush 9th chords, a warm sub" },
        { "toronto", "Toronto R&B (OVO sound)", 130, 145, 136, minor, 0.0f, "clap",
          { "x---------x-----|x-----x---------", "x-------x-------|--x-------x-----" },
          { "--------x-------|--------x-------" },
          { "x---x---x---x---|x---x---x---x---" },
          { "x-x-x-x-x-x-x-x-|x-x-x-x-x-x-x-x-" },
          { "x-x-x-x-x-x-rrx-|x-x-x-x-x-x-x-x-" },
          {}, {},
          Bass::follow808, "808", true, false, ChordRhythm::sustain, "pad", "piano",
          { "x-------x---x---", "--x-----x-------", "x-----x-------x-" }, 5, 0.9f,
          "sparse half-time drums, moody pads, long 808s" },
        { "afrobeats", "afrobeats", 98, 116, 106, major, 0.2f, "clap",
          { "x-----x-x-----x-|x-----x-x-------", "x---x---x---x---|x---x---x---x---" },
          { "----x-------x---|----x-------x--x" },
          { "xoxoxoxoxoxoxoxo|xoxoxoxoxoxoxoxo" },
          { "xoxxxoxoxoxxxoxo|xoxxxoxoxoxxxoxo" },
          { "xxxxxxxxxxxxxxxx|xxxxxxxxxxxxxxxx" },
          {}, { "---x--x----x--x-|---x--x----x-x--" },
          Bass::bounce, "808", false, false, ChordRhythm::pulse, "guitar", "pluck",
          { "x-x---x-x---x---", "--x-x---x-x-x---", "x--x--x---x-----" }, 4, 0.9f,
          "bouncy drums, shakers and rims, a rolling bass" },
        { "amapiano", "amapiano", 110, 116, 113, minor, 0.15f, "clap",
          { "x---x---x---x---|x---x---x---x---" },
          { "----x-------x---|----x-------x---" },
          { "xoxoxoxoxoxoxoxo|xoxoxoxoxoxoxoxo" },
          { "xoxxxoxoxoxxxoxo|xoxxxoxoxoxxxoxo" },
          { "xxxxxxxxxxxxxxxx|xxxxxxxxxxxxxxxx" },
          { "--x---x---x---x-|--x---x---x---x-" }, {},
          Bass::logDrum, "808", false, false, ChordRhythm::halfBar, "rhodes", "pluck",
          { "x-----x---x-----", "--x-----x---x---" }, 4, 0.85f,
          "four-on-the-floor kick, log drum bass, jazzy keys" },
        { "house", "house", 120, 128, 124, minor, 0.0f, "clap",
          { "x---x---x---x---|x---x---x---x---" },
          { "----x-------x---|----x-------x---" },
          { "o-o-o-o-o-o-o-o-|o-o-o-o-o-o-o-o-" },
          { "xoxoxoxoxoxoxoxo|xoxoxoxoxoxoxoxo" },
          { "xxxxxxxxxxxxxxxx|xxxxxxxxxxxxxxxx" },
          { "--x---x---x---x-|--x---x---x---x-" }, {},
          Bass::offbeat, "reese", false, false, ChordRhythm::offbeat8, "piano", "pluck",
          { "x--x--x-x--x--x-", "--x--x--x-x-----" }, 4, 0.95f,
          "four-on-the-floor kick, off-beat hats and bass" },
        { "jersey", "Jersey club", 132, 145, 140, minor, 0.0f, "clap",
          { "x--x--x-x-x--x--|x--x--x-x-x--x--" },
          { "----x-------x---|----x-------x---" },
          { "--x---x---x---x-|--x---x---x---x-" },
          { "x-x-x-x-x-x-x-x-|x-x-x-x-x-x-x-x-" },
          { "x-xxx-xxx-xxx-xx|x-xxx-xxx-xxrrxx" },
          {}, {},
          Bass::follow808, "808", false, false, ChordRhythm::sustain, "pad", "lead",
          { "x-x-x---x-x-----", "x--x--x-x--x--x-" }, 3, 1.0f,
          "Jersey kick bounce, claps, 808s" },
        { "reggaeton", "reggaeton", 88, 100, 94, minor, 0.0f, "snare",
          { "x---x---x---x---|x---x---x---x---" },
          { "---x--x----x--x-|---x--x----x--x-" },
          { "x-x-x-x-x-x-x-x-|x-x-x-x-x-x-x-x-" },
          { "xoxoxoxoxoxoxoxo|xoxoxoxoxoxoxoxo" },
          { "xxxxxxxxxxxxxxxx|xxxxxxxxxxxxxxxx" },
          {}, {},
          Bass::bounce, "808", false, false, ChordRhythm::pulse, "pluck", "lead",
          { "x--x--x-x--x----", "x-x-x---x--x----" }, 3, 0.95f,
          "the dembow groove, a bouncing bass" },
        { "pop", "pop", 100, 124, 112, major, 0.0f, "clap",
          { "x-------x-x-----|x-------x-------" },
          { "----x-------x---|----x-------x---" },
          { "x-x-x-x-x-x-x-x-|x-x-x-x-x-x-x-x-" },
          { "xoxoxoxoxoxoxoxo|xoxoxoxoxoxoxoxo" },
          { "xxxxxxxxxxxxxxxx|xxxxxxxxxxxxxrrx" },
          { "--------------x-|----------------" }, {},
          Bass::bounce, "808", false, false, ChordRhythm::sustain, "piano", "lead",
          { "x-x-x---x-x-----", "x---x-x-x---x---", "--x-x-x-x-------" }, 3, 0.95f,
          "punchy drums, a bouncing bass" },
        // Scattah Studio 0.6: cinematic dark melodic trapwave (Toronto / Nav, M Huncho's dark wave, cloud): sparse half-time
        // drums, ambient dark pads, long gliding 808s, a hazy lead melody
        { "wave", "cinematic dark wavey trap", 136, 150, 142, minor, 0.0f, "clap",
          { "x-------x-------|x-----x---------", "x---------x-----|x-------x---x---", "x-------x--x----|x-----------x---" },
          { "--------x-------|--------x-------" },
          { "x---x---x---x---|x---x---x---x---" },
          { "x-x-x-x-x-x-x-x-|x-x-x-x-x-x-rrx-", "x---x-x-x---x-x-|x-x-x---x-x-ttx-" },
          { "x-x-x-x-x-x-rrx-|x-x-xxx-x-x-ttx-" },
          { "--------------x-|----------------" }, {},
          Bass::follow808, "808", true, true, ChordRhythm::sustain, "pad", "lead",
          { "x-------x---x---", "x---x-----x-----", "--x-----x-x-----", "x-----x---x---x-" }, 4, 0.9f,
          "sparse half-time drums, ambient dark pads, long gliding 808s, a hazy lead" },
        { "rage", "rage", 145, 165, 155, minor, 0.0f, "clap",
          { "x-----x---x-----|x-----x-x-------", "x-------x-x-----|x-----x---x--x--" },
          { "--------x-------|--------x-------" },
          { "x-x-x-x-x-x-x-x-|x-x-x-x-x-x-x-x-" },
          { "x-x-x-x-x-x-rrx-|x-x-x-x-x-txx-x-" },
          { "XxoxXxoxXxrrXxox|XxoxXxoxXttxXfff" },
          { "--------------x-|----------x-----" }, {},
          Bass::follow808, "808", true, true, ChordRhythm::sustain, "pad", "supersaw",
          { "x-x-x-x-x-x-x-x-", "x--x--x-x--x--x-" }, 3, 1.0f,
          "hard drums, big sliding 808s, a supersaw lead" },
        { "phonk", "phonk", 130, 150, 140, phrygian, 0.0f, "clap",
          { "x-----x---x-----|x-x---x---x-----" },
          { "----x-------x---|----x-------x---" },
          { "x-x-x-x-x-x-x-x-|x-x-x-x-x-x-x-x-" },
          { "x-x-x-x-x-x-x-x-|x-x-x-x-x-x-rrx-" },
          { "xxxxxxxxxxxxxxxx|xxxxxxxxxxxxtttx" },
          { "--x---x---x---x-|--x---x---x---x-" }, {},
          Bass::follow808, "808", true, false, ChordRhythm::sustain, "pad", "cowbell",
          { "x--x--x-x--x--x-", "x-x--x--x-x--x--" }, 3, 1.0f,
          "pounding drums, cowbell melody, heavy 808s" },
        // ---- Scattah Studio 0.9
        { "hiphop", "hip hop", 82, 100, 90, minor, 0.18f, "snare",
          { "x------x-x------|x-----x---x-----", "x-----x---x-----|x--x----x-------", "x-x-----x--x----|x-----x-x-------" },
          { "----x-------x---|----x-------x--o" },
          { "x-x-x-x-x-x-x-x-|x-x-x-x-x-x-x-x-" },
          { "x-xxx-x-x-xxx-x-|x-x-x-x-x-xxx-xx", "xoxxxoxoxoxxxoxx|xoxxxoxoxoxxxoxo" },
          { "xxxxxxxxxxrrxxxx|xxxxxxxxxxxxxxrr" },
          { "--------------x-|----------------" }, {},
          Bass::follow808, "808", false, false, ChordRhythm::halfBar, "piano", "brass",
          { "x-----x---x-----", "--x-x---x---x---", "x--x--x-----x---" }, 4, 0.95f,
          "knocking drums with a head-nod swing, a round bass" },
        { "westcoast", "West Coast", 90, 104, 96, dorian, 0.12f, "clap",
          { "x-----x---x-----|x--x--x---x-----", "x--x----x-x-----|x-----x---x---x-" },
          { "----x-------x---|----x-------x---" },
          { "x-x-x-x-x-x-x-x-|x-x-x-x-x-x-x-x-" },
          { "x-x-x-x-x-xxx-x-|x-x-x-x-x-x-x-xx" },
          { "xxxxxxxxxxxxxxxx|xxxxxxxxxxxxrrxx" },
          {}, { "--x---x---x---x-|--x---x---x---x-" },
          Bass::bounce, "808", false, false, ChordRhythm::offbeat8, "clav", "lead",
          { "x-------x---x---", "x---x-------x---", "--x---x-x-------" }, 4, 0.95f,
          "a laid-back bounce, claps, funky keys and a whistling lead" },
        { "melodic", "melodic rap", 134, 158, 146, minor, 0.0f, "clap",
          { "x-------x-x-----|x-----x---x-----", "x-----x-x-------|x---------x--x--", "x---------x-x---|x-----x-x-----x-" },
          { "--------x-------|--------x-------" },
          { "x-x-x-x-x-x-x-x-|x-x-x-x-x-x-x-x-" },
          { "x-x-x-x-x-x-x-xx|x-x-x-xxx-x-rrx-", "x-xxx-x-x-x-x-x-|x-x-x-x-x-xxttx-" },
          { "x-xxx-x-xxrrx-xx|x-x-xxx-ttx-xxff" },
          { "--------------x-|----------------" }, {},
          Bass::follow808, "808", true, false, ChordRhythm::arp, "guitar", "piano",
          { "x---x-x---x-----", "--x-x---x-x-----", "x-x---x---x-x---" }, 4, 0.95f,
          "crisp trap drums, a guitar or piano loop, warm gliding 808s" },
        { "utopia", "psychedelic rap (Utopia-era sound)", 118, 156, 138, phrygian, 0.0f, "snare",
          { "x-----x-----x---|x---------x-x---", "x-------x-----x-|x--x------x-----", "x---x-----x-----|x-----x-x-----x-" },
          { "--------x-------|--------x-------", "--------x-------|--------x-----xx" },
          { "x---x---x---x---|x---x-x-x---x---" },
          { "x---x-x-x---x-xx|x---x-x-x-x-x---", "x-x-x---x-x-ttx-|x-x-x---x---x-x-" },
          { "x-xxx-x-x-rrx-x-|x-x-xxx-x-x-ttxx" },
          { "----------------|--------------x-" }, { "---x------x--x--|---x------x--x--" },
          Bass::follow808, "808", true, true, ChordRhythm::sustain, "organ", "lead",
          { "x-------x---x---", "x--x--x---------", "x-----x-----x---", "--x---x-----x---" }, 3, 1.0f,
          "big distorted drums in a cave, clay percussion, broken 808s, an organ drone and a warped lead" },
        { "spacernb", "spacey melodic R&B trap", 118, 152, 132, minor, 0.06f, "clap",
          { "x-------x---x---|x-----x---------", "x-----x-------x-|x-------x-x-----", "x---------x-x---|x---x-----x-----" },
          { "--------x-------|--------x-------" },
          { "x-x-x-x-x-x-x-x-|x-x-x-x-x-x-x-x-" },
          { "x-x-xxx-x-x-x-xx|x-x-x-x-xxx-x-x-", "x-x-x-x-x-rrx-x-|x-x-xxx-x-x-x-x-" },
          { "x-xxx-xxx-x-rrxx|x-xxx-xxx-x-ttx-" },
          { "--------------x-|----------------" }, { "-----x----x-----|-----x----x---x-" },
          Bass::follow808, "808", true, true, ChordRhythm::halfBar, "rhodes", "lead",
          { "x---x-----x-x---", "--x---x-x-------", "x-----x-x---x---" }, 5, 0.9f,
          "silky drums with bubbling percussion, glowing 808 slides, soulful keys and a smooth gliding lead" },
        { "altrnb", "dark alternative R&B", 60, 84, 70, minor, 0.05f, "snare",
          { "x-------x-x-----|x-------------x-", "x-----x-----x---|x-------x-------", "x---------x-----|x--x------x-----" },
          { "----x-------x---|----x-------x---" },
          { "x---x---x---x---|x---x---x---x---" },
          { "x-x-x-x-x-x-x-x-|x-x-x-x-x-xxrrx-", "x-xxx-x-x-xxx-x-|x-x-x-x-x-x-ttx-" },
          { "xxxxxxrrxxxxxxxx|xxxxxxxxttxxxxrr" },
          { "--------------x-|----------------" }, {},
          Bass::longRoot, "808", true, false, ChordRhythm::sustain, "pad", "guitar",
          { "x-------x-------", "x---x-------x---", "--x-----x---x---" }, 5, 0.85f,
          "slow, heavy drums in a big room, haunted pads, a deep sub, space for a high voice" },
        { "night80s", "80s night synth-pop", 104, 174, 116, minor, 0.0f, "snare",
          { "x---x---x---x---|x---x---x---x---", "x-------x-------|x-----x-x-------" },
          { "----x-------x---|----x-------x---" },
          { "x-x-x-x-x-x-x-x-|x-x-x-x-x-x-x-x-" },
          { "x-x-x-x-x-x-x-x-|x-x-x-x-x-x-x-xx" },
          { "xxxxxxxxxxxxxxxx|xxxxxxxxxxxxxxxx" },
          { "--------------x-|--------------x-" }, {},
          Bass::offbeat, "night", false, false, ChordRhythm::sustain, "pad", "lead",
          { "x-x-x---x---x-x-", "x---x-x-x-x-----", "x--x--x---x-x---" }, 4, 1.0f,
          "a driving machine beat with gated snares, a pulsing synth bass, a shining lead" },
        { "deephouse", "deep house", 118, 126, 122, minor, 0.1f, "clap",
          { "x---x---x---x---|x---x---x---x---" },
          { "----x-------x---|----x-------x---" },
          { "--x---x---x---x-|--x---x---x---x-" },
          { "xoxoxoxoxoxoxoxo|xoxoxoxoxoxoxoxx" },
          { "xxxxxxxxxxxxxxxx|xxxxxxxxxxxxxxxx" },
          { "--x---x---x---x-|--x---x---x---x-" }, { "---x--x----x--x-|---x--x---xx--x-" },
          Bass::bounce, "deepbass", false, false, ChordRhythm::offbeat8, "stab", "rhodes",
          { "x-------x--x----", "--x-----x-----x-", "x-----x---------" }, 5, 0.9f,
          "a round four-on-the-floor, congas, warm chord stabs, a rubbery bass" },
        { "techhouse", "tech house", 124, 130, 127, minor, 0.06f, "clap",
          { "x---x---x---x---|x---x---x---x---" },
          { "----x-------x---|----x-------x---" },
          { "--x---x---x---x-|--x---x---x---x-" },
          { "x-xxx-xxx-xxx-xx|x-xxx-xxx-xxxxxx" },
          { "xxxxxxxxxxxxxxxx|xxxxxxxxxxxxxxrr" },
          { "--x---x---x---x-|--x---x---x---x-" }, { "------x--x----x-|---x--x--x---x--" },
          Bass::offbeat, "techbass", false, false, ChordRhythm::offbeat8, "stab", "organ",
          { "x--x------x-----", "------x--x------" }, 3, 1.0f,
          "a hard club kick, a rolling bass, percussion and vocal-like chops" },
        { "afrohouse", "Afro house", 118, 124, 121, minor, 0.12f, "clap",
          { "x---x---x---x---|x---x---x---x---" },
          { "------------x---|------------x---" },
          { "xoxoxoxoxoxoxoxo|xoxoxoxoxoxoxoxo" },
          { "xoxxxoxoxoxxxoxo|xoxxxoxoxoxxxoxx" },
          { "xxxxxxxxxxxxxxxx|xxxxxxxxxxxxxxxx" },
          { "--x---x---x---x-|--x---x---x---x-" }, { "x--x--x---x--x--|x--x--x---x-xx--" },
          Bass::bounce, "deepbass", false, false, ChordRhythm::sustain, "pad", "kalimba",
          { "x--x--x---x-----", "--x-x---x--x----", "x-x---x-x---x---" }, 4, 0.9f,
          "a deep four-on-the-floor under djembes and shakers, hypnotic melodies" },
    };
    return list;
}

const Style& styleById (const juce::String& id)
{
    for (const auto& s : styles())
        if (id == s.id) return s;
    return styles().front();
}

// ---- sounds ---------------------------------------------------------------------------------------------------------

struct Sound
{
    const char* id;
    const char* channelName;
    std::vector<const char*> instruments; // preferred instruments, first available wins ("Synth" uses the preset)
    const char* preset;                   // the built-in Synth's preset
    int lo, hi;                           // the register for a melody / chords
    bool shortNotes;
};

const std::vector<Sound>& sounds()
{
    static const std::vector<Sound> list {
        { "piano", "Piano", { "FL Keys", "Scattah Soundfont" }, "Pluck", 60, 84, false },
        { "rhodes", "Keys", { "FL Keys" }, "Pad", 60, 84, false },
        { "organ", "Organ", { "FL Keys" }, "Pad", 60, 82, false },
        { "bell", "Bells", { "Synth" }, "Bell", 72, 88, true },
        { "cowbell", "Cowbell", { "Synth" }, "Bell", 70, 86, true },
        { "pad", "Pad", { "Synth" }, "Pad", 55, 79, false },
        { "strings", "Strings", { "Synth" }, "Pad", 55, 79, false },
        { "lead", "Lead", { "Synth" }, "Lead", 67, 86, false },
        { "supersaw", "Supersaw", { "Synth" }, "Supersaw", 62, 81, false },
        { "pluck", "Pluck", { "Synth" }, "Pluck", 64, 84, true },
        { "guitar", "Guitar", { "Plucked!", "Synth" }, "Pluck", 57, 79, true },
        { "flute", "Flute", { "Synth" }, "Lead", 69, 88, false },
        // Scattah Studio 0.9: any of these is a real instrument from the palette (ui/SkahPalette.inc)
        { "musicbox", "Music Box", { "Synth" }, "Bell", 72, 91, true },
        { "choir", "Choir", { "Synth" }, "Pad", 55, 79, false },
        { "brass", "Brass", { "Synth" }, "Lead", 53, 77, false },
        { "marimba", "Marimba", { "Synth" }, "Pluck", 60, 84, true },
        { "kalimba", "Kalimba", { "Synth" }, "Pluck", 64, 86, true },
        { "vibes", "Vibraphone", { "Synth" }, "Bell", 60, 84, false },
        { "harp", "Harp", { "Synth" }, "Pluck", 57, 86, false },
        { "steeldrum", "Steel Drum", { "Synth" }, "Pluck", 60, 84, true },
        { "sitar", "Sitar", { "Synth" }, "Pluck", 57, 79, false },
        { "clav", "Clavinet", { "Synth" }, "Pluck", 52, 76, true },
        { "santoor", "Santoor", { "Scattah World" }, "", 62, 86, false },
        { "setar", "Setar", { "Scattah World" }, "", 57, 79, false },
        { "tar", "Tar", { "Scattah World" }, "", 55, 77, false },
        { "oud", "Oud", { "Scattah World" }, "", 48, 72, false },
        { "rubab", "Rubab", { "Scattah World" }, "", 50, 74, false },
        { "saz", "Saz", { "Scattah World" }, "", 55, 79, false },
        { "tumbi", "Tumbi", { "Scattah World" }, "", 67, 86, true },
        { "kora", "Kora", { "Scattah World" }, "", 55, 81, false },
        { "koto", "Koto", { "Scattah World" }, "", 57, 81, false },
        { "kamancheh", "Kamancheh", { "Scattah World" }, "", 62, 84, false },
        { "sarangi", "Sarangi", { "Scattah World" }, "", 55, 79, false },
        { "ney", "Ney", { "Scattah World" }, "", 62, 84, false },
        { "duduk", "Duduk", { "Scattah World" }, "", 55, 74, false },
        { "harmonium", "Harmonium", { "Scattah World" }, "", 55, 77, false },
        { "erhu", "Erhu", { "Scattah World" }, "", 62, 84, false },
        { "808", "808", { "Synth" }, "808 Bass", 40, 51, false },
        { "reese", "Bass", { "Synth" }, "Reese Bass", 52, 63, false },
        { "stab", "Stabs", { "Synth" }, "Pluck", 57, 79, true },
        { "deepbass", "Bass", { "Synth" }, "Reese Bass", 45, 56, false },
        { "techbass", "Bass", { "Synth" }, "Reese Bass", 45, 56, true },
        { "night", "Synth Bass", { "Synth" }, "Reese Bass", 45, 56, true },
    };
    return list;
}

const Sound& soundById (const juce::String& id)
{
    for (const auto& s : sounds())
        if (id == s.id) return s;
    return sounds().front();
}

// ---- music theory ---------------------------------------------------------------------------------------------------

std::array<int, 7> intervalsOf (int scale)
{
    switch (scale)
    {
        case major: return { 0, 2, 4, 5, 7, 9, 11 };
        case harmonicMinor: return { 0, 2, 3, 5, 7, 8, 11 };
        case phrygian: return { 0, 1, 3, 5, 7, 8, 10 };
        case dorian: return { 0, 2, 3, 5, 7, 9, 10 };
        default: return { 0, 2, 3, 5, 7, 8, 10 };
    }
}

const char* scaleName (int scale)
{
    switch (scale)
    {
        case major: return "major";
        case harmonicMinor: return "harmonic minor";
        case phrygian: return "phrygian";
        case dorian: return "dorian";
        default: return "minor";
    }
}

bool isMinorScale (int scale) { return scale != major; }

// the pitch (MIDI) of scale step `step` (step 0 = the root at MIDI root pc, octave 0)
int stepPitch (int root, const std::array<int, 7>& iv, int step)
{
    const auto octave = floorDiv (step, 7);
    return root + iv[(std::size_t) (step - octave * 7)] + 12 * octave;
}

// A chord: degree 0..6 of the scale (100 + 4 = the dominant V of harmonic minor in a minor key)
struct Chord
{
    int rootPc = 0;
    std::vector<int> pcs; // pitch classes, root first
};

Chord chordOf (int root, int scale, int degree, int extension)
{
    auto iv = intervalsOf (scale);
    if (degree >= 100)
    {
        degree -= 100;
        if (isMinorScale (scale)) iv = intervalsOf (harmonicMinor);
    }
    Chord c;
    std::vector<int> steps { degree, degree + 2, degree + 4 };
    if (extension >= 4) steps.push_back (degree + 6);
    if (extension >= 5)
    {
        steps.erase (steps.begin() + 2); // (a 9th chord without its 5th: root, 3rd, 7th, 9th)
        steps.push_back (degree + 8);
    }
    for (auto s : steps)
        c.pcs.push_back (((stepPitch (root, iv, s) % 12) + 12) % 12);
    c.rootPc = c.pcs.front();
    return c;
}

juce::String chordName (const Chord& c, bool sharps)
{
    std::set<int> rel;
    for (auto pc : c.pcs) rel.insert (((pc - c.rootPc) % 12 + 12) % 12);
    const bool m3 = rel.count (3) > 0, M3 = rel.count (4) > 0, b5 = rel.count (6) > 0, s5 = rel.count (8) > 0;
    const bool b7 = rel.count (10) > 0, M7 = rel.count (11) > 0, n9 = rel.count (2) > 0;
    juce::String name = pcName (c.rootPc, sharps);
    if (m3 && b5 && b7) return name + "m7b5";
    if (m3 && b5) return name + "dim";
    if (M3 && s5 && ! b7) return name + "aug";
    if (m3) name << "m";
    if (M7) name << (n9 ? "maj9" : "maj7");
    else if (b7) name << (n9 ? "9" : "7");
    else if (n9) name << "add9";
    return name;
}

// The chord's notes between lo and hi, voiced close to `previous` (smooth voice leading)
std::vector<int> voice (const std::vector<int>& pcs, const std::vector<int>& previous, int lo, int hi)
{
    std::vector<int> best;
    double bestCost = 1e9;
    const auto centre = (lo + hi) / 2.0;
    for (std::size_t r = 0; r < pcs.size(); ++r)
        for (int base = lo; base < lo + 12; ++base)
        {
            if (((base % 12) + 12) % 12 != pcs[r]) continue;
            std::vector<int> v { base };
            for (std::size_t k = 1; k < pcs.size(); ++k)
            {
                auto pitch = v.back() + 1;
                while (((pitch % 12) + 12) % 12 != pcs[(r + k) % pcs.size()]) ++pitch;
                v.push_back (pitch);
            }
            if (v.back() > hi) continue;
            double cost = 0.0;
            if (previous.empty())
            {
                double mean = 0.0;
                for (auto p : v) mean += p;
                cost = std::abs (mean / (double) v.size() - centre);
            }
            else
            {
                for (auto p : v)
                {
                    int d = 99;
                    for (auto q : previous) d = std::min (d, std::abs (p - q));
                    cost += d;
                }
                for (auto q : previous)
                {
                    int d = 99;
                    for (auto p : v) d = std::min (d, std::abs (p - q));
                    cost += d;
                }
            }
            if (cost < bestCost)
            {
                bestCost = cost;
                best = v;
            }
        }
    if (best.empty())
        for (auto pc : pcs) best.push_back (lo + ((pc - lo) % 12 + 12) % 12);
    return best;
}

int pitchInRange (int pc, int lo, int hi)
{
    for (int p = lo; p <= hi; ++p)
        if (((p % 12) + 12) % 12 == pc) return p;
    return lo;
}

// Progressions (scale degrees, a chord a bar; 104 = harmonic V)
std::vector<std::vector<int>> progressionsFor (int scale, int extension, bool sad)
{
    if (scale == phrygian) return { { 0, 1, 0, 6 }, { 0, 1, 0, 1 }, { 0, 5, 1, 0 }, { 0, 6, 5, 1 } };
    if (isMinorScale (scale))
    {
        if (extension >= 5) return { { 0, 3, 6, 2 }, { 3, 6, 0, 0 }, { 0, 5, 3, 6 }, { 0, 3, 0, 5 } };
        if (sad) return { { 5, 6, 0, 0 }, { 0, 5, 2, 6 }, { 3, 5, 0, 6 }, { 0, 6, 3, 5 } };
        return { { 0, 5, 2, 6 }, { 0, 3, 5, 104 }, { 0, 6, 5, 6 }, { 0, 0, 5, 5 }, { 0, 3, 0, 5 }, { 0, 5, 3, 104 }, { 0, 2, 6, 3 } };
    }
    if (extension >= 4) return { { 1, 4, 0, 5 }, { 3, 2, 1, 0 }, { 3, 4, 2, 5 }, { 0, 5, 1, 4 } };
    return { { 0, 4, 5, 3 }, { 5, 3, 0, 4 }, { 0, 3, 5, 4 }, { 0, 5, 3, 4 }, { 3, 4, 0, 5 } };
}

// ---- the request ----------------------------------------------------------------------------------------------------

struct Spec
{
    juce::String style = "trap";
    double bpm = 0.0;        // 0 = the style's
    int root = -1;           // pitch class, -1 = pick
    int scale = -1;          // -1 = the style's / mood's
    juce::StringArray moods;
    juce::String chordSound, melodySound; // sound ids, empty = the style's
    bool noMelody = false, wantMelody = false;
    bool noChords = false; // (a beat around a sample: the sample is the harmony)
    bool voice = false;    // 1.4.1: `around` is a voice alone: it is never chopped, pitched or stretched; the beat follows it
    int around = -1;       // the Playlist audio clip the beat is built around (looped under the arrangement), -1 none
    int hatDensity = 1;
    float swing = -1.0f;
    int seed = 1, drumSeed = 1, chordSeed = 1, melodySeed = 1;
    juce::String artist; // as written, for the summary
    juce::String detail; // 0.9: how the artist or the song named sounds
};

struct Section
{
    juce::String name;
    int pattern = -1;
    bool drums = true, bass = true, chords = true, melody = true, openHat = true;
    int hatShift = 0;
    float melodyLevel = 1.0f;
    bool variation = false; // the second half of a section: other hats, a fill at its end, the melody's answer
    bool lift = false;      // it leads into a hook: a riser in its last bar
    bool lands = false;     // a hook: an impact and a crash on its first beat
};

// 0.9: the Session Drummer's kit that carries a style (-1: the plain drums), and whether its own 808 plays the bass
struct KitChoice
{
    int kit = -1;
    bool bass = false;
};
// 1.4: what plays the chords and the melody when nobody said: the pairs a genre is really made of, another one each beat. (Each
// genre had one pair, so every trap beat was a piano and a bell.)
struct Duo { const char* chords; const char* melody; };
Duo duoFor (const juce::String& style, bool dark, int seed)
{
    static const std::map<juce::String, std::vector<Duo>> duos {
        { "trap", { { "pad", "supersaw" }, { "strings", "lead" }, { "pad", "pluck" }, { "choir", "lead" }, { "piano", "supersaw" }, { "strings", "flute" }, { "pad", "brass" }, { "guitar", "lead" }, { "choir", "pluck" }, { "organ", "lead" }, { "pad", "piano" }, { "strings", "bell" } } },
        { "trap dark", { { "choir", "lead" }, { "strings", "pluck" }, { "pad", "piano" }, { "choir", "brass" }, { "strings", "lead" }, { "pad", "flute" }, { "organ", "lead" }, { "choir", "strings" }, { "pad", "supersaw" }, { "strings", "bell" } } },
        { "drill", { { "strings", "piano" }, { "choir", "strings" }, { "pad", "pluck" }, { "strings", "flute" }, { "piano", "lead" }, { "choir", "piano" }, { "strings", "lead" } } },
        { "melodic", { { "guitar", "piano" }, { "guitar", "lead" }, { "pad", "guitar" }, { "piano", "supersaw" }, { "pad", "pluck" }, { "rhodes", "guitar" }, { "strings", "lead" } } },
        { "rage", { { "pad", "supersaw" }, { "supersaw", "lead" }, { "choir", "supersaw" }, { "strings", "supersaw" }, { "pad", "lead" } } },
        { "wave", { { "pad", "lead" }, { "pad", "pluck" }, { "choir", "supersaw" }, { "supersaw", "pluck" }, { "pad", "flute" } } },
        { "toronto", { { "pad", "piano" }, { "rhodes", "lead" }, { "choir", "pluck" }, { "pad", "guitar" }, { "pad", "flute" } } },
        { "utopia", { { "organ", "lead" }, { "choir", "brass" }, { "strings", "supersaw" }, { "pad", "lead" }, { "guitar", "lead" } } },
        { "phonk", { { "pad", "cowbell" }, { "choir", "cowbell" }, { "strings", "lead" } } },
        { "hiphop", { { "piano", "brass" }, { "strings", "brass" }, { "piano", "flute" }, { "guitar", "strings" }, { "rhodes", "brass" } } },
        { "rnb", { { "rhodes", "pluck" }, { "rhodes", "guitar" }, { "pad", "rhodes" }, { "guitar", "lead" }, { "rhodes", "flute" } } },
        { "spacernb", { { "rhodes", "lead" }, { "pad", "pluck" }, { "pad", "guitar" }, { "choir", "lead" } } },
        { "altrnb", { { "pad", "guitar" }, { "pad", "lead" }, { "choir", "pluck" }, { "rhodes", "supersaw" } } },
        { "lofi", { { "rhodes", "pluck" }, { "rhodes", "guitar" }, { "piano", "vibes" }, { "rhodes", "flute" }, { "guitar", "piano" } } },
        { "jersey", { { "pad", "lead" }, { "stab", "pluck" }, { "rhodes", "supersaw" }, { "piano", "lead" } } },
        { "pop", { { "piano", "lead" }, { "guitar", "supersaw" }, { "pad", "pluck" }, { "rhodes", "lead" } } },
        { "house", { { "piano", "pluck" }, { "stab", "lead" }, { "organ", "pluck" }, { "pad", "supersaw" } } },
        { "afrobeats", { { "guitar", "pluck" }, { "rhodes", "guitar" }, { "pad", "flute" }, { "guitar", "marimba" } } },
        { "reggaeton", { { "pluck", "lead" }, { "guitar", "pluck" }, { "pad", "flute" }, { "piano", "lead" } } },
    };
    auto it = duos.find (dark ? style + " dark" : style);
    if (it == duos.end()) it = duos.find (style);
    if (it == duos.end()) return { nullptr, nullptr };
    return it->second[(std::size_t) juce::Random ((juce::int64) seed * 7919 + 13).nextInt ((int) it->second.size())];
}
KitChoice kitFor (const juce::String& style, int seed)
{
    // Phonk 0, Plugg 1, Rage 2, UK Garage 3, Amapiano 4, Reggaeton 5, Drum & Bass 6, Hyperpop 7, Toronto Dark 10
    if (style == "trap") return { seed % 3 == 1 ? 10 : seed % 3 == 2 ? 14 : 2, true };
    // 0.9: Boom Bap 12, West Coast 13, Melodic Trap 14, Mad World 15, Space R&B 16, Midnight 80s 17, Deep House 18, Tech House 19, Afro House 20, Drill 21
    if (style == "drill") return { 21, true };
    if (style == "boombap") return { 12, true };
    if (style == "hiphop") return { seed % 2 == 0 ? 12 : 14, true };
    if (style == "westcoast") return { 13, true };
    if (style == "melodic") return { 14, true };
    if (style == "utopia") return { 15, true };
    if (style == "spacernb" || style == "altrnb") return { 16, true };
    if (style == "night80s") return { 17, false };
    if (style == "deephouse") return { 18, false };
    if (style == "techhouse") return { 19, false };
    if (style == "afrohouse") return { 20, seed % 2 == 0 };
    if (style == "lofi" || style == "rnb") return { 1, true };
    if (style == "toronto" || style == "wave") return { 10, true };
    if (style == "afrobeats" || style == "amapiano") return { 4, true };
    if (style == "house") return { seed % 2 == 0 ? 18 : 19, false };
    if (style == "jersey") return { 3, true };
    if (style == "reggaeton") return { 5, true };
    if (style == "pop") return { 7, true };
    if (style == "rage") return { 2, true };
    if (style == "phonk") return { 0, true };
    return {};
}
int padKeyFor (const juce::String& role)
{
    return role == "kick" ? 36 : role == "snare" ? 38 : role == "clap" ? 39 : role == "hats" ? 42 : role == "openhat" ? 46 : role == "perc" ? 37 : -1;
}
// the chain a role goes through ("" none), for its style
juce::String chainFor (const juce::String& role, const juce::String& style, const juce::String& sound)
{
    const bool hard = style == "trap" || style == "drill" || style == "rage" || style == "phonk" || style == "wave" || style == "jersey" || style == "melodic" || style == "utopia" || style == "spacernb";
    const bool dusty = style == "lofi" || style == "boombap" || (style == "hiphop" && sound != "brass");
    const bool club = style == "house" || style == "pop" || style == "deephouse" || style == "techhouse" || style == "afrohouse" || style == "night80s";
    if (role == "bass") return hard ? "808 Grit" : "";
    if (role == "kick" || role == "clap" || role == "snare") return hard || dusty ? "Drum Punch" : "";
    if (role == "chords") return dusty ? "Lo-Fi Tape" : club ? "Club Pump" : sound == "pad" || sound == "strings" ? "Dream Pad" : "Big Hall";
    if (role == "melody") return dusty ? "Lo-Fi Tape" : "Dub Echo";
    return {};
}
} // namespace

struct LocalBrain::Memory
{
    Spec spec;
    int keyMade = -1; // 0.11: the root this chat gave the project's key, -1 none
    bool built = false;
    std::map<juce::String, int> channels;        // role → channel
    std::map<juce::String, juce::String> roleSound;
    std::vector<Section> sections;
    std::vector<int> progression;
    std::map<juce::String, juce::String> catalog; // instrument name (lower case) → id
    bool catalogLoaded = false, mixed = false, limiter = false;
    int arrangeStartBar = 0, arrangeTrack = 0;
    bool pending = false;
    Spec pendingSpec;
    int flipChannel = -1, bedChannel = -1; // 0.9: a beat around a sample: its chops and its dark version
    bool flipped = false, flipRunning = false;
    FlipResult flip;
    juce::String context = "beat"; // what the edits apply to: "beat" or "flip"
    // Scattah Studio 0.5
    juce::String aroundName;      // the sample a beat was built around (Spec::around)
    int focusClip = -1;           // the audio clip "it" means (a dropped sample, a remix, a song)
    juce::String lastSongPrompt, lastRemixStyle;
    bool songChoice = false;  // 1.7.2: asked "lyrics and vocals, or instrumental?", waiting for the answer
    juce::String pendingSong; // ... and the song request it is about
    juce::String lastIdeaMood, lastIdeaSound;
    int lastIdeaPattern = -1;
    juce::var lastIdeaChannels;
    bool lastRemixLoose = false;
    // Scattah Studio 0.6
    std::vector<std::pair<juce::String, int>> plan; // the song's sections and their bars (empty: the usual 48 bars)
    juce::var lastMix;                              // the last analyze_mix result ("fix the mix" applies it)
    juce::String lastKnowledgeGenre;                // a genre just explained ("make one" builds it)
    int errors = 0;
    juce::String lastError;
};

namespace
{
// ---- reading the message ----------------------------------------------------------------------------------------------

juce::String normalise (const juce::String& text)
{
    auto t = text.toLowerCase().replace ("r&b", "rnb").replace ("r & b", "rnb").replace ("hi-hat", "hihat").replace ("hi hat", "hihat")
                 .replace ("lo-fi", "lofi").replace ("lo fi", "lofi").replace ("boom bap", "boombap").replace ("boom-bap", "boombap")
                 .replace ("e-piano", "rhodes").replace ("electric piano", "rhodes").replace ("type beat", "typebeat")
                 .replace ("’", "'");
    juce::String out;
    for (auto c : t)
        out << (juce::CharacterFunctions::isLetterOrDigit (c) || c == '#' || c == '\'' ? juce::String::charToString (c) : juce::String (" "));
    out = out.replace ("'", "").trim();
    while (out.contains ("  ")) out = out.replace ("  ", " ");
    return " " + out + " ";
}

bool has (const juce::String& n, const juce::String& phrase) { return n.contains (" " + phrase + " "); }

// 1.7.4: the asking around a request ("can you", "please", "hey sk@h") is dropped, so the request itself is read
juce::String stripAsk (juce::String n)
{
    static const char* leads[] = { "hey skah", "hey sk h", "yo skah", "skah", "sk h", "hey", "yo", "ok", "okay", "please", "pls", "plz", "can you", "could you", "would you",
                                   "can u", "will you", "i want you to", "i need you to", "i want to", "i wanna", "i need to", "lets", "let s", "go ahead and", "now", "just", "quickly", "and" };
    for (bool again = true; again;)
    {
        again = false;
        for (auto l : leads)
            if (n.startsWith (" " + juce::String (l) + " ") && n.length() > (int) std::strlen (l) + 3)
            {
                n = n.substring ((int) std::strlen (l) + 1);
                again = true;
            }
    }
    for (auto tail : { " please ", " pls ", " for me ", " thanks ", " thank you " })
        if (n.endsWith (tail) && n.length() > (int) std::strlen (tail) + 2) n = n.dropLastCharacters ((int) std::strlen (tail) - 1);
    return n;
}

// 1.7.4: several requests in one message ("mute the hats, then open the mixer and add reverb to the keys"): split where a
// new request starts (after "then", ";", ", then", or "and" followed by a command word); one clause: nothing to split
juce::StringArray splitRequests (const juce::String& message)
{
    static const char* starts[] = { "open", "close", "show", "hide", "mute", "unmute", "solo", "unsolo", "add", "put", "remove", "delete", "turn", "set", "make", "save",
                                    "export", "render", "bounce", "play", "stop", "pause", "undo", "redo", "master", "mix", "load", "zoom", "rename", "record", "arm",
                                    "transpose", "change", "swap", "raise", "lower", "bring", "pan", "duplicate", "copy", "clear", "toggle", "enable", "disable", "switch",
                                    "go", "start", "loop", "quantize", "quantise", "humanize", "humanise", "double", "halve", "speed", "slow", "give", "write" };
    auto t = " " + message.trim() + " ";
    for (auto sep : { " and then ", ", then ", "; ", " then ", " after that ", " afterwards " })
        t = t.replace (sep, " \x1f ", true);
    // "and" / "," begin a new request only before a plain DAW command (not "make", "give", "write"...: "make a beat and make
    // it dark" is one request)
    static const char* andStarts[] = { "open", "close", "show", "hide", "mute", "unmute", "solo", "unsolo", "add", "put", "remove", "turn", "set", "save", "export",
                                       "play", "stop", "undo", "redo", "master", "load", "zoom", "rename", "record", "pan", "raise", "lower", "bring", "transpose",
                                       "quantize", "quantise", "toggle", "enable", "disable" };
    for (auto joint : { " and ", ", " })
        for (auto w : andStarts)
            t = t.replace (juce::String (joint) + w + " ", juce::String (" \x1f ") + w + " ", true);
    juce::StringArray out;
    out.addTokens (t, "\x1f", "");
    out.trim();
    out.removeEmptyStrings();
    return out;
}

bool hasAny (const juce::String& n, std::initializer_list<const char*> phrases)
{
    for (auto p : phrases)
        if (has (n, p)) return true;
    return false;
}

struct Alias
{
    const char* style;
    std::vector<const char*> words;
};

const std::vector<Alias>& styleAliases()
{
    static const std::vector<Alias> list {
        { "drill", { "drill", "uk drill", "ny drill", "bronx drill", "central cee", "pop smoke", "headie one", "digga d", "fivio", "fivio foreign", "sheff g", "kay flock", "unknown t", "dthang", "sha ek" } },
        { "toronto", { "drake", "ovo", "toronto", "partynextdoor", "pnd", "majid jordan", "noah 40", "40 shebib", "6ix", "the 6" } },
        { "wave", { "trapwave", "trap wave", "wave", "wavey", "wavy", "dark wave", "dark wavey", "wavey trap", "nav", "m huncho", "huncho", "nafe smallz",
                    "cloud", "cloud rap", "ambient trap", "dark melodic", "melodic trap", "melodic dark trap", "cinematic trap", "cinematic dark", "dark cinematic", "atmospheric trap",
                    "pvlace", "wheezy wave", "lil tecca" } },
        { "utopia", { "travis scott", "travis", "la flame", "utopia", "astroworld", "rodeo", "cactus jack", "jackboys", "psychedelic", "psychedelic rap", "psychedelic trap", "mike dean", "sheck wes" } },
        { "spacernb", { "don toliver", "toliver", "hardstone psycho", "life of a don", "love sick", "space rnb", "spacey rnb", "psychedelic rnb", "trap rnb", "partynextdoor type" } },
        { "altrnb", { "xo", "xo sound", "the weeknd", "weeknd", "abel", "house of balloons", "trilogy", "dark rnb", "dark r&b", "alt rnb", "alternative rnb", "zayn", "zayn malik", "mind of mine", "6lack", "pbrnb" } },
        { "night80s", { "after hours", "dawn fm", "synthwave", "synth wave", "80s", "synth pop", "synthpop", "retrowave", "80s pop" } },
        { "melodic", { "melodic rap", "lil baby", "gunna", "lil durk", "durk", "rod wave", "polo g", "juice wrld", "nba youngboy", "youngboy", "roddy ricch", "a boogie", "lil tjay", "emo rap", "guitar trap", "guitar rap", "pain rap" } },
        { "westcoast", { "west coast", "westcoast", "g funk", "gfunk", "kendrick", "kendrick lamar", "dr dre", "snoop", "snoop dogg", "yg", "mustard", "dj mustard", "bay area", "hyphy", "tyga" } },
        { "hiphop", { "hip hop", "hiphop", "rap", "rap beat", "freestyle", "j cole", "kanye", "kanye west", "jay z", "eminem", "logic", "big sean", "jack harlow", "trap hip hop" } },
        { "deephouse", { "deep house", "soulful house", "organic house", "melodic house", "disclosure", "kaytranada", "lane 8" } },
        { "techhouse", { "tech house", "fisher", "chris lake", "john summit", "dom dolla", "bass house", "minimal house" } },
        { "afrohouse", { "afro house", "afrohouse", "afro tech", "black coffee", "keinemusik", "rampa", "3 step" } },
        { "rage", { "rage", "carti", "playboi carti", "uzi", "lil uzi", "lil uzi vert", "ken carson", "destroy lonely", "yeat", "trippie redd" } },
        { "phonk", { "phonk", "drift phonk", "memphis", "kordhell", "dvrst", "ghostface playa" } },
        { "jersey", { "jersey", "jersey club", "club bounce", "bandmanrill", "cookiee kawaii", "sexyy red" } },
        { "amapiano", { "amapiano", "log drum", "kabza", "kabza de small", "maphorisa", "uncle waffles", "tyla" } },
        { "afrobeats", { "afro", "afrobeats", "afrobeat", "afropop", "afroswing", "afro swing", "burna", "burna boy", "wizkid", "davido", "rema", "tems", "ayra starr", "asake", "ckay", "fireboy" } },
        { "reggaeton", { "reggaeton", "dembow", "latin", "perreo", "bad bunny", "daddy yankee", "karol g", "j balvin", "feid", "ozuna" } },
        { "house", { "house", "house music", "piano house", "edm", "dance", "disco", "french house", "fred again", "calvin harris", "daft punk", "david guetta" } },
        { "boombap", { "boombap", "90s", "old school", "oldschool", "golden era", "nas", "wu tang", "mf doom", "doom", "pete rock", "dj premier", "premo", "griselda", "westside gunn", "conway", "joey badass" } },
        { "lofi", { "lofi", "chillhop", "study", "study beat", "nujabes", "j dilla", "dilla", "jinsang" } },
        { "rnb", { "rnb", "soul", "neo soul", "slow jam", "sza", "frank ocean", "brent faiyaz", "daniel caesar", "bryson tiller", "summer walker", "giveon", "usher", "her", "jhene aiko" } },
        { "pop", { "pop", "taylor swift", "dua lipa", "ariana", "ariana grande", "justin bieber", "bieber", "the kid laroi", "olivia rodrigo", "sabrina carpenter" } },
        { "trap", { "trap", "atl", "metro", "metro boomin", "future", "21 savage", "young thug", "thug", "southside", "wheezy", "migos", "offset", "quavo", "kodak", "lil wayne", "808 mafia", "zaytoven", "pierre bourne", "tay keith", "trap soul" } },
    };
    return list;
}

// a 2026 genre or an artist from Sk@H's music notes (core/MusicKnowledge.h) the style table doesn't name
const knowledge::Genre* knownGenre (const juce::String& n)
{
    const auto text = n.toStdString();
    const auto* g = knowledge::findGenre (text);
    if (g == nullptr)
        if (const auto m = knowledge::mentions (text); ! m.artists.empty()) g = knowledge::genreById (m.artists.front()->genre);
    return g;
}

// The first style named (and the words that named it)
juce::String findStyle (const juce::String& n, juce::String* matched = nullptr)
{
    // longest phrase first, so "jersey club" beats "club" and "trap soul" beats "trap"
    juce::String best, bestWord;
    for (const auto& a : styleAliases())
        for (auto w : a.words)
            if (has (n, w) && juce::String (w).length() > bestWord.length())
            {
                best = a.style;
                bestWord = w;
            }
    // nothing in the table: Sk@H's 2026 notes (sexy drill, Afro house, speed garage, jerk, pluggnb, corridos...)
    if (best.isEmpty())
        if (const auto* g = knownGenre (n))
        {
            best = g->nearestStyle;
            bestWord = g->name;
        }
    if (matched != nullptr) *matched = bestWord;
    return best;
}

const char* const artistWords[] = { "nav", "m huncho", "nafe smallz", "don toliver", "lil tecca", "pvlace", "murda beatz", "metro boomin", "metro", "future", "21 savage", "travis scott", "young thug", "lil baby", "gunna", "drake", "central cee",
                                    "pop smoke", "carti", "playboi carti", "lil uzi", "uzi", "burna boy", "wizkid", "rema", "tems", "bad bunny", "sza",
                                    "frank ocean", "the weeknd", "weeknd", "j dilla", "nujabes", "nas", "kendrick", "j cole", "fred again", "kaytranada",
                                    "partynextdoor", "brent faiyaz", "daniel caesar", "southside", "wheezy", "pierre bourne", "headie one", "digga d",
                                    "ken carson", "yeat", "dua lipa", "taylor swift", "ariana grande", "lil durk", "nba youngboy", "rod wave", "tyla" };

juce::String findArtist (const juce::String& n)
{
    // 0.9: from Sk@H's notes (190+ artists), as they write their name
    if (const auto m = knowledge::mentions (n.toStdString()); ! m.artists.empty()) return juce::String::fromUTF8 (m.artists.front()->name);
    juce::String best;
    for (auto a : artistWords)
        if (has (n, a) && juce::String (a).length() > best.length()) best = a;
    if (best.isEmpty()) return {};
    // capitalised for the summary
    juce::StringArray words;
    words.addTokens (best, " ", "");
    for (auto& w : words) w = w.substring (0, 1).toUpperCase() + w.substring (1);
    return words.joinIntoString (" ");
}

// Moods: what they set
void readMoods (const juce::String& n, Spec& spec)
{
    auto add = [&] (const char* m) { spec.moods.addIfNotAlreadyThere (m); };
    if (hasAny (n, { "dark", "evil", "sinister", "menacing", "grimy", "gritty", "aggressive", "hard", "angry", "villain", "gangsta", "street" })) add ("dark");
    if (hasAny (n, { "eerie", "spooky", "scary", "creepy", "horror", "haunting", "haunted", "ominous", "mysterious" })) add ("eerie");
    if (hasAny (n, { "sad", "emotional", "pain", "melancholy", "depressing", "heartbreak", "heartbroken", "lonely", "crying", "deep", "sentimental" })) add ("sad");
    if (hasAny (n, { "happy", "upbeat", "bright", "summer", "uplifting", "joyful", "fun", "feel good", "feelgood", "sunny", "party", "positive" })) add ("happy");
    if (hasAny (n, { "chill", "smooth", "dreamy", "relaxed", "relaxing", "mellow", "calm", "vibey", "ambient", "soft", "laid back", "laidback", "wavy" })) add ("chill");
    if (hasAny (n, { "romantic", "love", "sensual", "sexy", "intimate", "late night" })) add ("love");
    if (hasAny (n, { "energetic", "hype", "crazy", "turnt", "turn up", "lit", "rage", "intense", "banger", "hard hitting" })) add ("hype");
    if (hasAny (n, { "epic", "cinematic", "orchestral", "movie" })) add ("epic");
    if (hasAny (n, { "bouncy", "bounce", "groovy", "swing", "swingy" })) add ("bouncy");
}

// Sounds named: chords sounds and melody sounds
void readSounds (const juce::String& n, Spec& spec)
{
    struct Word
    {
        const char* word;
        const char* sound;
        bool chords;
    };
    static const Word words[] {
        { "piano", "piano", true }, { "pianos", "piano", true }, { "keys", "rhodes", true }, { "rhodes", "rhodes", true }, { "organ", "organ", true },
        { "pad", "pad", true }, { "pads", "pad", true }, { "strings", "strings", true }, { "string", "strings", true }, { "violin", "strings", true },
        { "violins", "strings", true }, { "orchestra", "strings", true }, { "choir", "choir", true }, { "guitar", "guitar", true }, { "guitars", "guitar", true },
        { "bell", "bell", false }, { "bells", "bell", false }, { "glockenspiel", "bell", false }, { "music box", "musicbox", false }, { "lead", "lead", false },
        { "synth", "lead", false }, { "synths", "lead", false }, { "supersaw", "supersaw", false }, { "pluck", "pluck", false }, { "plucks", "pluck", false },
        { "flute", "flute", false }, { "flutes", "flute", false }, { "cowbell", "cowbell", false }, { "arp", "pluck", false },
        // Scattah Studio 0.9
        { "brass", "brass", false }, { "horns", "brass", false }, { "horn", "brass", false }, { "trumpet", "brass", false }, { "trumpets", "brass", false }, { "marimba", "marimba", false },
        { "kalimba", "kalimba", false }, { "vibraphone", "vibes", true }, { "vibes synth", "vibes", true }, { "harp", "harp", false }, { "steel drum", "steeldrum", false }, { "steelpan", "steeldrum", false },
        { "steel drums", "steeldrum", false }, { "sitar", "sitar", false }, { "stab", "stab", true }, { "stabs", "stab", true }, { "chord stabs", "stab", true }, { "clavinet", "clav", true }, { "clav", "clav", true }, { "santoor", "santoor", false }, { "santur", "santoor", false },
        { "setar", "setar", false }, { "tar", "tar", false }, { "oud", "oud", false }, { "rubab", "rubab", false }, { "saz", "saz", false }, { "tumbi", "tumbi", false }, { "kora", "kora", false },
        { "koto", "koto", false }, { "kamancheh", "kamancheh", false }, { "sarangi", "sarangi", false }, { "ney", "ney", false }, { "duduk", "duduk", false }, { "bansuri", "flute", false },
        { "harmonium", "harmonium", true }, { "erhu", "erhu", false }, { "electric piano", "rhodes", true }, { "choirs", "choir", true }, { "voices", "choir", true }, { "saxophone", "brass", false }, { "sax", "brass", false },
    };
    // in the order written: the first chords sound plays the chords, a second one the melody
    std::vector<std::pair<int, const Word*>> found;
    for (const auto& w : words)
    {
        const auto at = n.indexOf (" " + juce::String (w.word) + " ");
        if (at >= 0) found.push_back ({ at, &w });
    }
    std::sort (found.begin(), found.end(), [] (auto& a, auto& b) { return a.first < b.first; });
    for (const auto& [at, w] : found)
    {
        juce::ignoreUnused (at);
        if (w->chords && spec.chordSound.isEmpty()) spec.chordSound = w->sound;
        else if (spec.melodySound.isEmpty() && juce::String (w->sound) != spec.chordSound) spec.melodySound = w->sound;
    }
    if (hasAny (n, { "no melody", "without melody", "without a melody", "just drums", "only drums" })) spec.noMelody = true;
    if (hasAny (n, { "melody", "melodic", "melodies" }) && ! spec.noMelody) spec.wantMelody = true;
}

std::optional<double> readTempo (const juce::String& n)
{
    juce::StringArray tokens;
    tokens.addTokens (n, " ", "");
    tokens.removeEmptyStrings();
    for (int i = 0; i < tokens.size(); ++i)
    {
        auto t = tokens[i];
        if (t.endsWith ("bpm")) t = t.dropLastCharacters (3);
        if (! t.containsOnly ("0123456789") || t.isEmpty()) continue;
        const auto v = t.getIntValue();
        const auto next = tokens[i + 1];
        if (next == "bars" || next == "bar" || next == "minutes" || next == "seconds" || next == "steps") continue;
        if (v >= 50 && v <= 220) return (double) v;
    }
    return std::nullopt;
}

int notePc (const juce::String& token)
{
    if (token.isEmpty()) return -1;
    static const int letters[7] = { 9, 11, 0, 2, 4, 5, 7 }; // a b c d e f g
    const auto c = token[0];
    if (c < 'a' || c > 'g') return -1;
    auto pc = letters[c - 'a'];
    const auto rest = token.substring (1);
    if (rest == "#" || rest == "sharp") pc += 1;
    else if (rest == "b" || rest == "flat") pc -= 1;
    else if (rest.isNotEmpty()) return -1;
    return (pc + 12) % 12;
}

// "in A minor", "F# minor", "Eb major", "key of D", "in Bbm", "C#m": the root and whether minor (-1 = not said)
bool readKey (const juce::String& n, int& root, int& minorFlag)
{
    juce::StringArray t;
    t.addTokens (n, " ", "");
    t.removeEmptyStrings();
    for (int i = 0; i < t.size(); ++i)
    {
        auto note = t[i];
        auto next = t[i + 1];
        // "c sharp minor"
        if ((next == "sharp" || next == "flat") && notePc (note) >= 0)
        {
            note = note + (next == "sharp" ? "#" : "b");
            next = t[i + 2];
        }
        const auto pc = notePc (note);
        if (pc >= 0 && (next == "minor" || next == "min" || next == "major" || next == "maj"))
        {
            root = pc;
            minorFlag = next.startsWith ("mi") ? 1 : 0;
            return true;
        }
        if (pc >= 0 && (t[i - 1] == "key" || (t[i - 1] == "of" && t[i - 2] == "key")))
        {
            root = pc;
            minorFlag = -1;
            return true;
        }
        // "F#m", "Ebm", "Am" (only after "in" / "key" when it has no sharp or flat: "am" is a word)
        for (auto suffix : { "min", "m", "maj" })
            if (t[i].endsWith (suffix) && t[i].length() > juce::String (suffix).length())
            {
                const auto stem = t[i].dropLastCharacters (juce::String (suffix).length());
                const auto p = notePc (stem);
                if (p >= 0 && (stem.length() > 1 || t[i - 1] == "in" || t[i - 1] == "key"))
                {
                    root = p;
                    minorFlag = juce::String (suffix) == "maj" ? 0 : 1;
                    return true;
                }
            }
    }
    return false;
}

bool readKey (const juce::String& n, int& root, int& minorFlag);

// The style a song named is in (its notes say how it sounds; else its artist's)
juce::String styleOfTrack (const knowledge::Track& t)
{
    const auto sound = normalise (juce::String::fromUTF8 (t.sound));
    static const std::pair<const char*, const char*> says[] { { "80s", "night80s" }, { "synth wave", "night80s" }, { "synth pop", "night80s" }, { "drill", "drill" }, { "afro house", "afrohouse" }, { "tech house", "techhouse" },
        { "deep house", "deephouse" }, { "house", "house" }, { "amapiano", "amapiano" }, { "dembow", "reggaeton" }, { "g funk", "westcoast" }, { "west coast", "westcoast" }, { "boombap", "boombap" }, { "rage", "rage" },
        { "phonk", "phonk" }, { "jersey", "jersey" }, { "afrobeats", "afrobeats" }, { "psychedelic", "utopia" }, { "trapwave", "wave" }, { "wavey", "wave" }, { "melodic rap", "melodic" } };
    for (const auto& [word, style] : says)
        if (has (sound, word)) return style;
    return findStyle (normalise (juce::String::fromUTF8 (t.artist)));
}

// Everything a message says about the beat it wants
Spec specFromMessage (const juce::String& n, const juce::String& style)
{
    Spec s;
    if (style.isNotEmpty()) s.style = style;
    // (a song says more than its artist: "Blinding Lights" is not "The Hills". A style the person named stays)
    if (const auto m = knowledge::mentions (n.toStdString()); ! m.tracks.empty())
    {
        auto rest = n.replace (normalise (juce::String::fromUTF8 (m.tracks.front()->title)), " ").replace (normalise (juce::String::fromUTF8 (m.tracks.front()->artist)), " ");
        for (const auto* a : m.artists) rest = rest.replace (normalise (juce::String::fromUTF8 (a->name)), " ");
        if (const auto own = styleOfTrack (*m.tracks.front()); own.isNotEmpty() && (style.isEmpty() || findStyle (rest).isEmpty())) s.style = own;
    }
    s.artist = findArtist (n);
    readMoods (n, s);
    readSounds (n, s);
    // 0.9: an artist or a song named brings its detail: the instruments and the mood the person didn't say, a song's tempo
    const auto named = knowledge::mentions (n.toStdString());
    s.detail = juce::String::fromUTF8 (knowledge::soundOf (named).c_str());
    if (s.detail.isNotEmpty())
    {
        const auto words = normalise (s.detail);
        Spec from;
        readMoods (words, from);
        readSounds (words, from);
        if (s.moods.isEmpty()) s.moods = from.moods;
        if (s.chordSound.isEmpty()) s.chordSound = from.chordSound;
        if (s.melodySound.isEmpty() && ! s.noMelody) s.melodySound = from.melodySound;
    }
    if (const auto bpm = readTempo (n)) s.bpm = *bpm;
    else if (! named.tracks.empty() && named.tracks.front()->bpm > 0)
    {
        // (the song's tempo, in the time the style counts in: 77 is 154 to a trap beat)
        const auto& st = styleById (s.style);
        double t = named.tracks.front()->bpm;
        while (t * 2.0 <= st.bpmHi * 1.12) t *= 2.0;
        while (t * 0.5 >= st.bpmLo * 0.9) t *= 0.5;
        s.bpm = t;
    }
    // a 2026 genre from the notes plays at its own tempo (speed garage 135, Afro house 122...), not its nearest style's
    else if (const auto* g = knownGenre (n); g != nullptr && juce::String (g->nearestStyle) == s.style && juce::String (g->id) != s.style)
        s.bpm = (g->bpmLo + g->bpmHi) / 2;
    int root = -1, minorFlag = -1;
    if (readKey (n, root, minorFlag))
    {
        s.root = root;
        if (minorFlag >= 0) s.scale = minorFlag ? minor : major;
    }
    if (hasAny (n, { "busy hats", "crazy hats", "hard hats", "rolls", "hat rolls" })) s.hatDensity = 2;
    s.seed = juce::Random().nextInt (100000);
    s.drumSeed = s.seed % 7;
    s.chordSeed = s.seed % 11;
    s.melodySeed = s.seed % 13;
    return s;
}

bool isYes (const juce::String& n)
{
    return hasAny (n, { "yes", "yeah", "yea", "yep", "yup", "ya", "go", "go ahead", "do it", "sure", "ok", "okay", "bet", "sounds good", "perfect", "lets go",
                        "run it", "your pick", "you pick", "you choose", "whatever", "surprise me", "surprise", "just go", "cook", "send it", "fine", "cool" });
}

bool wantsBuild (const juce::String& n)
{
    return hasAny (n, { "make", "create", "build", "cook", "cook up", "produce", "generate", "give me", "i want", "i need", "can you make", "beat", "beats",
                        "instrumental", "song", "track", "loop", "typebeat", "riddim", "new beat", "another beat", "start" });
}

// A song plan in the message: "intro 8, hook 16, verse 16 ..." or "8 bar intro, 16 bar hook" (two sections or more)
std::vector<std::pair<juce::String, int>> parseStructure (const juce::String& n)
{
    static const std::vector<std::pair<const char*, const char*>> words { { "intro", "Intro" }, { "hook", "Hook" }, { "chorus", "Hook" }, { "drop", "Hook" },
                                                                            { "verse", "Verse" }, { "bridge", "Bridge" }, { "breakdown", "Breakdown" },
                                                                            { "break", "Breakdown" }, { "outro", "Outro" } };
    juce::StringArray t;
    t.addTokens (n, " ", "");
    t.removeEmptyStrings();
    std::vector<std::pair<juce::String, int>> out;
    auto number = [&t] (int i) { return i >= 0 && i < t.size() && t[i].containsOnly ("0123456789") ? t[i].getIntValue() : 0; };
    for (int i = 0; i < t.size(); ++i)
    {
        auto word = t[i].trimCharactersAtEnd ("0123456789s");
        for (const auto& [w, name] : words)
            if (word == w)
            {
                int bars = number (i + 1);
                if (bars == 0 && (t[i - 1] == "bar" || t[i - 1] == "bars")) bars = number (i - 2);
                if (bars == 0) bars = number (i - 1);
                if (bars > 0) out.push_back ({ name, juce::jlimit (1, 64, bars) });
                break;
            }
    }
    if (out.size() < 2) out.clear();
    return out;
}

std::vector<std::pair<juce::String, int>> defaultPlan()
{
    return { { "Intro", 8 }, { "Hook", 16 }, { "Verse", 16 }, { "Hook", 16 }, { "Bridge", 8 }, { "Hook", 16 }, { "Outro", 8 } };
}

juce::String planText (const std::vector<std::pair<juce::String, int>>& plan)
{
    juce::StringArray parts;
    int total = 0;
    for (const auto& [name, bars] : plan)
    {
        parts.add (name + " " + juce::String (bars));
        total += bars;
    }
    return parts.joinIntoString (", ") + " (" + juce::String (total) + " bars)";
}

// ---- answers -----------------------------------------------------------------------------------------------------------

struct HowTo
{
    std::vector<const char*> keys;
    const char* answer;
};

const std::vector<HowTo>& howTos()
{
    static const std::vector<HowTo> list {
        { { "autotune", "auto tune", "autopitch", "pitch correction", "tune my vocal", "tune vocals", "tuned vocal" },
          "AutoPitch: right-click your vocal's mixer track > Scattah presets > AutoPitch and pick a style (Classic, Hard, Robot, Big Harmony, Duet, Natural). Or just tell me \"autotune track 3\" and I'll set it to your beat's key. To set the key yourself, open the Scattah Tune in that track and choose Key and Scale." },
        { { "master", "mastering", "master my beat", "make it louder", "loudness" },
          "Master it: right-click the Master mixer track > Master it and pick Loud, Balanced or Warm (a glue compressor and a limiter into -0.3 dB). Or tell me \"master it\"." },
        { { "vocal chain", "vocal preset", "mix vocals", "vocal mix" },
          "Vocal chains: right-click the vocal's mixer track > Scattah presets > Voice: Rap Vocal, Trap Vocal, R&B Vocal, Lo-fi Vocal and more. Or tell me \"rap vocal on track 3\"." },
        { { "piano roll", "draw notes", "write notes", "edit notes", "melody by hand" },
          "The Piano Roll is where you write notes. Select a channel in the Channel Rack and press F7 (or right-click the channel > Piano roll). Draw notes with the pencil (click), drag their ends to make them longer, right-click to delete, and Cmd+Z undoes. The keyboard on the left is the pitch, left to right is time." },
        { { "channel rack", "step sequencer", "steps", "program drums", "drum pattern" },
          "The Channel Rack (F6) holds your instruments, one row each. The little buttons on each row are 16th-note steps: click them to program drums (a kick on 1, 5, 9, 13 is four-on-the-floor). Each pattern has its own steps; pick patterns in the pattern box on the toolbar." },
        { { "playlist", "arrange", "arrangement", "song mode", "place patterns" },
          "The Playlist (F5) is your song's timeline. Pick a pattern, click on a track to place it, drag to move, drag its end to make it longer. Switch the toolbar from PAT to SONG so Play runs the whole arrangement instead of looping one pattern." },
        { { "mixer", "mix", "effects", "insert", "levels", "eq" },
          "The Mixer (F9) has a track per sound. Each Channel Rack channel sends to a mixer track (the number at the right of its row). Click a mixer track and use its effect slots to add EQ, compression, reverb and more; track 0 is the master. Tip: keep the kick and 808 loudest, hats and melody lower." },
        { { "add instrument", "add a synth", "new instrument", "plugin", "vst", "add sound" },
          "To add an instrument: Add menu (or the + at the bottom of the Channel Rack, or F8 for the plugin picker) and pick one. It becomes a new channel. Installed VST/AU plugins show there too after a scan in Options > Plugin settings." },
        { { "sample", "samples", "browser", "drag", "drum kit", "drumkit", "load a sound", "import" },
          "Open the Browser (the panel on the left; View > Browser) and go to your folders. Click a sample to hear it, then drag it onto the Channel Rack (it becomes a sampler channel you can program) or straight onto the Playlist (an audio clip). Or say \"flip a sample\" and I'll remake it for you." },
        { { "record", "recording", "vocals", "mic", "microphone", "record my voice" },
          "To record vocals: pick your microphone in Options > Audio settings, then click the record button on the toolbar and choose to record audio. A new audio clip lands on the Playlist. Add Scattah Tune on that mixer track for pitch correction." },
        { { "autotune", "auto tune", "pitch correction", "tune my vocals" },
          "Use Scattah Tune: open the Mixer (F9), click the vocal's mixer track and add Scattah Tune in an empty effect slot. Set the key and scale of your beat (I tell you the key when I make one), then raise the speed for that hard auto-tune sound." },
        { { "midi keyboard", "midi controller", "controller", "keyboard", "pads", "synido", "akai", "launchkey" },
          "Plug the MIDI keyboard or pads in, then go to Options > MIDI settings and enable the device. Select a channel in the Channel Rack and play: it plays that instrument. Press record on the toolbar to record what you play into the pattern." },
        { { "export", "mp3", "wav", "render", "bounce", "save the song", "download the beat" },
          "To export: File > Export and pick WAV or MP3 for the whole song (switch to SONG mode first so it exports the arrangement), or export stems to get each mixer track as its own file. You can also export an FL Studio project or Ableton Live set." },
        { { "save", "open project", "save project", "open a project", "load project" },
          "File > Save (Cmd+S) saves your project; File > Open (Cmd+O) opens one. Scattah Studio also opens FL Studio (.flp), Ableton Live (.als) and FL Studio Mobile projects." },
        { { "tempo", "bpm", "speed" },
          "The tempo is the number on the toolbar next to the time display: drag it up or down or double-click to type it. Or tell me, e.g. \"tempo 145\" or \"faster\"." },
        { { "stems", "split", "separate", "extract stems", "acapella", "instrumental from" },
          "Right-click an audio clip on the Playlist > Extract stems from sample. It splits it into drums, bass, instruments and vocals with the HT-Demucs AI model (downloaded once, then offline). Or just say \"flip a sample\" and I'll split it and remake it with Scattah's instruments." },
        { { "convert to midi", "audio to midi", "midi from audio", "transcribe" },
          "Right-click an audio clip on the Playlist > Convert to MIDI (melody, harmony or drums). Scattah Studio turns what it plays into a pattern of notes on a new channel, right under the clip." },
        { { "quantize", "quantise", "on grid", "timing" },
          "In the Piano Roll, select the notes (Cmd+A) and use the quantize command in the Piano Roll's menu (or press Q in many layouts) to snap them to the grid. Pick the grid size in the snap box on the toolbar first." },
        { { "automation", "automate", "filter sweep", "fade" },
          "Right-click any knob or slider > Create automation clip. An automation lane appears on the Playlist: draw points on it to move that control over time (filter sweeps, volume fades, and so on)." },
        { { "metronome", "click track" },
          "The metronome button is on the toolbar (the little pyramid). Turn it on and it clicks while you play or record." },
        { { "sidechain", "side chain", "pump" },
          "For sidechain pumping, open the Mixer, add a compressor on the track you want to duck (pads, 808), and set the kick's mixer track as its sidechain input, or use Pocket Autoduck on that track for an easy pump." },
        { { "undo", "go back", "mistake" },
          "Cmd+Z undoes, Cmd+Shift+Z redoes (Edit menu too). Everything I do can be undone the same way, or tell me \"undo\"." },
        { { "shortcut", "shortcuts", "hotkeys", "keys to" },
          "Handy keys: Space play/stop, F5 Playlist, F6 Channel Rack, F7 Piano Roll, F9 Mixer, F8 plugin picker, Cmd+S save, Cmd+Z undo. On a Mac laptop hold fn for the F keys." },
    };
    return list;
}

juce::String capabilities()
{
    return "Here's what I can do, all free and offline inside Scattah Studio:\n"
           "- Make a beat from a description: \"dark trap 140 with eerie piano like Metro\", \"afrobeats in F major\", \"lo-fi study beat\", \"drill with sliding 808s\". "
           "Styles: trap, melodic rap, trapwave, psychedelic rap, hip hop, boom bap, West Coast, drill, rage, phonk, R&B, dark R&B, spacey R&B trap, Toronto, lo-fi, 80s synth-pop, pop, house, deep house, tech house, Afro house, afrobeats, amapiano, Jersey club and reggaeton. "
           "Or name an artist or a song (\"Nav and M Huncho type beat\", \"something like Blinding Lights\"): I know how they sound and make you something new with it.\n"
           "- Any sound on any channel: \"change the piano to a santoor\", \"another sound for the melody\", \"show me choir sounds\". Effects: \"put reverb on the bells\", \"RC-20 on the keys\", \"bells dry\". Mix: \"808 down 3 dB\", \"pan the hats left\".\n"
           "- Plugins by name: \"use Omnisphere for the melody\", \"what is Zenology\". If you have it I load it; if not, I use what does that job here.\n"
           "- Tweak it: \"hats busier\", \"new chords\", \"new melody\", \"new drums\", \"808 louder\", \"darker\", \"in G minor\", \"tempo 150\", \"more swing\", \"mute the melody\", \"another one\".\n"
           "- Flip a sample: say \"flip a sample\", pick an audio file, and I'll find its tempo and key, split it into stems, turn them into MIDI and remake it with Scattah's instruments. Then remix it: \"make it drill\", \"up 2 semitones\".\n"
           "- Tune and mix vocals: \"autotune my vocal on track 3\", \"hard autotune\", \"robot voice\", \"harmony on my vocal\", \"make my vocal like Nav\", \"like The Weeknd\", \"like Zayn\", \"gospel stack\", \"rap vocal chain on track 2\", \"R&B vocal\". "
           "AutoPitch reads your beat's key, or say it: \"autotune in F# minor\".\n"
           "- Master it: \"master it\", \"master it warm\", \"master it balanced\". And \"what key is my beat in?\"\n"
           "- Make whole songs, Suno-style, on this Mac with the Sk@H music engine: \"make a song about summer nights, afrobeats, female vocals\", \"instrumental lo-fi song, 2 minutes\", or give your own lyrics after \"lyrics:\".\n"
           "- Remix a sample with AI: drop it on this window, then \"remix it as UK drill\" (\"wilder\" for a free take). Or \"build a beat around it\" to keep it and add drums and an 808 in its key.\n"
           "- Ableton-style tools: \"warp it\" (lock to the tempo), \"chop it\" / \"slice it per bar\" (pads in a Drum Rack), \"convert the melody to MIDI\", \"split stems\", "
           "\"session view\" (your sections as scenes to launch live), \"launch scene 2\", \"back to arrangement\".\n"
           "- Idea Lab: \"hum a melody\" or \"beatbox\" (sing into your mic, live and recorded into notes), \"inspire me\" (\"inspire me sad on keys\": chords, melody and bass in one click), \"chord pads\" (one key plays a full chord).\n"
           "- Answer how-to questions: \"how do I export\", \"how do I record vocals\", \"how does the piano roll work\".";
}
} // namespace

juce::String howToAnswer (const juce::String& question)
{
    const auto n = normalise (question);
    const HowTo* best = nullptr;
    int bestScore = 0;
    for (const auto& h : howTos())
    {
        int score = 0;
        for (auto k : h.keys)
            if (has (n, k)) score += 1 + juce::String (k).containsChar (' ');
        if (score > bestScore)
        {
            bestScore = score;
            best = &h;
        }
    }
    return best != nullptr ? juce::String (best->answer) : juce::String();
}

// ---- the brain ----------------------------------------------------------------------------------------------------------

LocalBrain::LocalBrain (ToolRunner runner, Callbacks cb) : run (std::move (runner)), callbacks (std::move (cb)), mem (std::make_unique<Memory>()) {}

LocalBrain::~LocalBrain()
{
    *alive = false;
    stopTimer();
}

void LocalBrain::say (const juce::String& text)
{
    if (callbacks.text) callbacks.text (text);
}

juce::var LocalBrain::tool (const juce::String& name, const juce::var& input)
{
    const auto r = run ? run (name, input) : juce::var();
    if (r.hasProperty ("error"))
    {
        ++mem->errors;
        mem->lastError = name + ": " + r["error"].toString();
        DBG ("Sk@H local: " + mem->lastError);
    }
    return r;
}

void LocalBrain::queue (const juce::String& activity, std::function<void()> action) { steps.push_back ({ activity, std::move (action) }); }

void LocalBrain::startSteps()
{
    if (runImmediately)
    {
        while (! steps.empty())
        {
            auto s = std::move (steps.front());
            steps.pop_front();
            if (s.activity.isNotEmpty() && callbacks.activity) callbacks.activity (s.activity);
            if (s.action) s.action();
        }
        finishTurn();
        return;
    }
    if (steps.empty())
    {
        finishTurn();
        return;
    }
    startTimer (45);
}

void LocalBrain::timerCallback()
{
    if (stopRequested)
    {
        steps.clear();
        stopTimer();
        say ("Stopped. What's there so far stays (Cmd+Z undoes it).");
        finishTurn();
        return;
    }
    if (steps.empty())
    {
        stopTimer();
        finishTurn();
        return;
    }
    auto s = std::move (steps.front());
    steps.pop_front();
    if (s.activity.isNotEmpty() && callbacks.activity) callbacks.activity (s.activity);
    if (s.action) s.action();
    if (steps.empty())
    {
        stopTimer();
        finishTurn();
    }
}

void LocalBrain::finishTurn()
{
    if (waitingAsync) return; // (the long job ends the turn when it reports)
    stopRequested = false;
    if (callbacks.finished) callbacks.finished();
}

void LocalBrain::stop() { stopRequested = true; }

void LocalBrain::newChat()
{
    stopTimer();
    steps.clear();
    mem = std::make_unique<Memory>();
}

void LocalBrain::send (const juce::String& message)
{
    if (busy() || message.trim().isEmpty()) return;
    stopRequested = false;
    handling = true;
    handle (message.trim());
    handling = false;
    startSteps();
}

bool LocalBrain::sendIfSure (const juce::String& message)
{
    if (busy() || message.trim().isEmpty()) return false;
    const auto n = normalise (message);
    juce::StringArray t;
    t.addTokens (n, " ", "");
    t.removeEmptyStrings();
    if (t.size() > 16 || t.isEmpty()) return false;
    // (a question, a wish with reasons, several things at once: that is for the brain)
    if (hasAny (n, { "why", "should", "would", "could you explain", "explain", "idea", "ideas", "think", "opinion", "because", "but", "then", "also", "compare", "difference", "help me", "teach", "story", "lyrics", "write", "plan" })) return false;
    if (message.containsChar ('?') && plugins::find (message.toStdString()) == nullptr) return false;
    static const juce::StringArray first { "make", "cook", "create", "build", "produce", "give", "change", "put", "pan", "mute", "unmute", "turn", "undo", "play", "stop", "master", "flip", "chop", "another", "new", "add", "show", "use",
                                           "remove", "take", "check", "listen", "fix", "tempo", "faster", "slower", "louder", "quieter", "swap", "switch", "transpose", "up", "down", "bring", "open", "what", "do", "autotune", "load", "set", "drop", "more", "less", "hi", "hey", "yo", "thanks", "thank" };
    const auto named = findStyle (n).isNotEmpty() || knowledge::mentions (message.toStdString()).any();
    if (! first.contains (t[0]) && ! (named && hasAny (n, { "beat", "typebeat", "instrumental" })) && t.size() > 6) return false;
    stopRequested = false;
    trying = true, notSure = false;
    handling = true;
    handle (message.trim());
    handling = false;
    trying = false;
    if (notSure) { steps.clear(); return false; }
    startSteps();
    return true;
}

juce::String LocalBrain::instrumentIdFor (const juce::StringArray& names)
{
    const auto learn = [this] (const juce::String& query) {
        const auto r = tool ("find_instruments", obj ({ { "query", query } }));
        if (const auto* list = r["instruments"].getArray())
            for (const auto& e : *list) mem->catalog[e["name"].toString().toLowerCase()] = e["instrument_id"].toString();
    };
    for (const auto& name : names)
    {
        const auto key = name.toLowerCase();
        // (0.10: asked for by name when it isn't known yet: before the first beat, or on a Mac with more plugins than one list shows)
        if (mem->catalog.find (key) == mem->catalog.end()) learn (name);
        const auto it = mem->catalog.find (key);
        if (it != mem->catalog.end()) return it->second;
    }
    return {};
}

int LocalBrain::channelFor (const juce::String& role)
{
    const auto it = mem->channels.find (role);
    return it == mem->channels.end() ? -1 : it->second;
}

// ---- composing ----------------------------------------------------------------------------------------------------------

namespace
{
struct Composer
{
    const Style& style;
    const Spec& spec;
    int root, scale;
    std::vector<Chord> chords; // one per bar of a 4-bar pattern

    juce::var note (int key, double start, double length, double velocity, bool slide = false) const
    {
        auto n = obj ({ { "note", key }, { "start", start }, { "length", std::max (0.05, length) }, { "velocity", juce::jlimit (0.05, 1.0, velocity) } });
        if (slide) n.getDynamicObject()->setProperty ("slide", true);
        return n;
    }

    const char* pick (const std::vector<const char*>& list, int seed) const
    {
        if (list.empty()) return "";
        return list[(std::size_t) (std::abs (seed) % (int) list.size())];
    }

    juce::String kickSteps() const { return pick (style.kicks, spec.drumSeed); }
    juce::String backbeatSteps() const { return pick (style.backbeats, spec.drumSeed / 2 + spec.drumSeed); }
    juce::String hatSteps (int density) const
    {
        density = juce::jlimit (0, 2, density);
        const auto& list = density == 0 ? style.hats0 : density == 1 ? style.hats1 : style.hats2;
        return pick (list, spec.drumSeed * 3 + 1);
    }

    // the 808 / bass line over the 4 bars
    juce::Array<juce::var> bass() const
    {
        juce::Array<juce::var> out;
        const auto& sound = soundById (style.bassSound);
        const auto kit808 = kitFor (style.id, spec.drumSeed).bass; // (the kit's 808 is in tune from C5 up: C1 on the speakers)
        const int lo = kit808 ? 60 : sound.lo, hi = kit808 ? 71 : sound.hi;
        juce::Random r (spec.seed * 131 + spec.drumSeed * 7 + spec.chordSeed);
        auto rootAt = [&] (double beat) { return pitchInRange (chords[(std::size_t) juce::jlimit (0, 3, (int) (beat / 4.0))].rootPc, lo, hi); };
        switch (style.bass)
        {
            case Bass::follow808:
            {
                // on the kick: each hit holds until the next
                const auto hits = music::drumSteps (kickSteps(), 64, false);
                std::vector<double> starts;
                for (const auto& h : hits)
                    starts.push_back ((double) h.start / (double) music::ticksPerBeat);
                if (starts.empty()) starts = { 0.0, 4.0, 8.0, 12.0 };
                for (std::size_t i = 0; i < starts.size(); ++i)
                {
                    const auto start = starts[i];
                    const auto end = i + 1 < starts.size() ? starts[i + 1] : 16.0;
                    auto length = std::min (juce::String (style.id) == "toronto" ? 4.0 : 3.0, end - start) - 0.03;
                    auto key = rootAt (start);
                    bool slide = false;
                    if (style.heavySlides && i > 0 && (int) (start / 4.0) == (int) (starts[i - 1] / 4.0) && r.nextFloat() < 0.45f)
                    {
                        // drill / rage: glide to a chord tone
                        const auto& c = chords[(std::size_t) juce::jlimit (0, 3, (int) (start / 4.0))];
                        const int choices[] = { 12, 7, c.pcs.size() > 3 ? ((c.pcs[3] - c.rootPc + 12) % 12) : 7 };
                        key = juce::jlimit (lo - 2, hi + 12, key + choices[r.nextInt (3)]);
                        slide = true;
                    }
                    // 1.7.5: into a new chord, the 808 often glides there from the last note (when that note rings up to
                    // it), the move trap-family 808s are known for
                    if (! slide && style.slides && i > 0 && (int) (start / 4.0) != (int) (starts[i - 1] / 4.0)
                        && rootAt (start) != rootAt (starts[i - 1]) && start - starts[i - 1] <= 3.0 && r.nextFloat() < 0.5f)
                        slide = true;
                    // the downbeats a little stronger, so the line breathes
                    const auto velocity = std::fmod (start, 4.0) < 0.01 ? 0.95 : std::fmod (start, 1.0) < 0.01 ? 0.9 : 0.86;
                    out.add (note (key, start, length, velocity, slide));
                }
                if (style.slides && ! style.heavySlides)
                    for (int bar : { 1, 3 })
                    {
                        // a slide up an octave into the next bar, where the kick leaves room
                        const auto at = bar * 4 + 3.5;
                        bool clear = true;
                        for (auto s : starts)
                            if (s > at - 0.6 && s < at + 0.5) clear = false;
                        if (clear) out.add (note (rootAt (bar * 4.0) + 12, at, 0.45, 0.85, true));
                    }
                break;
            }
            case Bass::offbeat:
                for (int beat = 0; beat < 16; ++beat)
                    out.add (note (rootAt (beat) + (beat % 4 == 3 && r.nextFloat() < 0.4f ? 12 : 0), beat + 0.5, 0.4, beat % 2 == 0 ? 0.85 : 0.75));
                break;
            case Bass::bounce:
                for (int bar = 0; bar < 4; ++bar)
                {
                    const auto rootKey = rootAt (bar * 4.0);
                    const auto fifth = rootKey + 7 > hi + 5 ? rootKey - 5 : rootKey + 7;
                    const double starts[] = { 0.0, 0.75, 1.5, 2.0, 3.0, 3.5 };
                    const int keys[] = { rootKey, rootKey, fifth, rootKey, rootKey, bar % 2 == 1 ? rootKey + 12 : fifth };
                    const double lengths[] = { 0.6, 0.6, 0.45, 0.9, 0.45, 0.45 };
                    for (int k = 0; k < 6; ++k)
                        if (k != 4 || bar % 2 == 0) out.add (note (keys[k], bar * 4 + starts[k], lengths[k], k == 0 ? 0.95 : 0.8));
                }
                break;
            case Bass::longRoot:
                for (int bar = 0; bar < 4; ++bar)
                {
                    const auto rootKey = rootAt (bar * 4.0);
                    out.add (note (rootKey, bar * 4.0, 2.9, 0.9));
                    // an approach note into the next chord
                    const auto next = rootAt (((bar + 1) % 4) * 4.0);
                    out.add (note (next + (next > rootKey ? -1 : 1), bar * 4 + 3.0, 0.9, 0.75));
                }
                break;
            case Bass::logDrum:
                for (int bar = 0; bar < 4; ++bar)
                {
                    const auto rootKey = rootAt (bar * 4.0);
                    const double starts[] = { 0.5, 1.25, 2.25, 2.75, 3.5 };
                    const int keys[] = { rootKey, rootKey, rootKey + 7 > hi + 5 ? rootKey - 5 : rootKey + 7, rootKey, rootKey + 12 };
                    for (int k = 0; k < 5; ++k)
                        out.add (note (keys[k], bar * 4 + starts[k], 0.35, 0.88));
                }
                break;
        }
        return out;
    }

    // the chords over the 4 bars, voice-led
    juce::Array<juce::var> chordNotes (const Sound& sound) const
    {
        juce::Array<juce::var> out;
        std::vector<int> previous;
        const int lo = juce::jmax (48, sound.lo - 8), hi = juce::jmin (79, sound.hi - 4);
        juce::Random r (spec.chordSeed * 17 + spec.seed);
        for (int bar = 0; bar < 4; ++bar)
        {
            const auto v = voice (chords[(std::size_t) bar].pcs, previous, lo, hi);
            previous = v;
            const double t = bar * 4.0;
            auto hit = [&] (double at, double length, double velocity) {
                for (auto p : v) out.add (note (p, t + at, length, velocity + (r.nextFloat() - 0.5f) * 0.06));
            };
            switch (style.chordRhythm)
            {
                case ChordRhythm::sustain: hit (0.0, 3.92, 0.62); break;
                case ChordRhythm::offbeat8: for (double a : { 0.5, 1.5, 2.5, 3.5 }) hit (a, 0.32, 0.6); break;
                case ChordRhythm::halfBar:
                    hit (0.0, 1.4, 0.64);
                    hit (1.5, 0.9, 0.55);
                    hit (2.5, 1.4, 0.6);
                    break;
                case ChordRhythm::pulse:
                    for (double a : { 0.0, 0.75, 1.5, 2.5, 3.25 }) hit (a, 0.4, a == 0.0 ? 0.62 : 0.52);
                    break;
                case ChordRhythm::arp:
                {
                    auto arp = v;
                    arp.push_back (v.front() + 12);
                    for (int s = 0; s < 16; ++s)
                        out.add (note (arp[(std::size_t) (s % (int) arp.size())], t + s * 0.25, 0.23, s % 4 == 0 ? 0.62 : 0.5));
                    break;
                }
            }
        }
        return out;
    }

    // a 4-bar melody: a motif, its answer, the motif again over the third chord, and a cadence
    juce::Array<juce::var> melody (const Sound& sound, float level) const
    {
        juce::Array<juce::var> out;
        const auto iv = intervalsOf (scale);
        juce::Random r (spec.melodySeed * 977 + spec.seed * 31 + spec.chordSeed);
        const int lo = sound.lo, hi = sound.hi;
        // the steps inside the register
        int minStep = -100, maxStep = 100;
        while (stepPitch (root, iv, minStep) < lo) ++minStep;
        while (stepPitch (root, iv, maxStep) > hi) --maxStep;
        if (maxStep <= minStep) return out;
        auto isChordTone = [&] (int step, int bar) {
            const auto pc = ((stepPitch (root, iv, step) % 12) + 12) % 12;
            const auto& c = chords[(std::size_t) bar];
            return std::find (c.pcs.begin(), c.pcs.end(), pc) != c.pcs.end();
        };
        auto snap = [&] (int step, int bar) {
            for (int d = 0; d < 4; ++d)
            {
                if (step + d <= maxStep && isChordTone (step + d, bar)) return step + d;
                if (step - d >= minStep && isChordTone (step - d, bar)) return step - d;
            }
            return juce::jlimit (minStep, maxStep, step);
        };
        const juce::String rhythmA = pick (style.melodyRhythms, spec.melodySeed);
        const juce::String rhythmB = pick (style.melodyRhythms, spec.melodySeed + 1);
        auto onsets = [] (const juce::String& rhythm) {
            std::vector<int> o;
            for (int i = 0; i < juce::jmin (16, rhythm.length()); ++i)
                if (rhythm[i] == 'x') o.push_back (i);
            if (o.empty()) o = { 0, 6, 10 };
            return o;
        };
        auto motifOn = onsets (rhythmA);
        // 1.7.5: the phrase has a shape: each bar's height against the first (arch, rise, fall or wave)
        static constexpr int shapes[4][4] { { 0, 2, 3, 0 }, { 0, 1, 2, 3 }, { 3, 2, 1, 0 }, { 0, 2, 0, 2 } };
        const auto* off = shapes[(std::size_t) ((spec.melodySeed % 5 + 5) % 5 == 4 ? 0 : (spec.melodySeed % 5 + 5) % 5)];
        const int span = maxStep - minStep;
        const int base = juce::jlimit (minStep, maxStep, minStep + span / 3 - (off[0] > 0 ? 2 : 0));
        // a line that moves mostly by step: a leap is filled by steps back the other way, never three of one note
        auto walk = [&] (int from, const std::vector<int>& on, int bar, int target, bool hasTarget) {
            std::vector<int> st;
            int c = from, last = 0, same = 0;
            for (std::size_t i = 0; i < on.size(); ++i)
            {
                if (i > 0)
                {
                    const int moves[] = { -2, -1, -1, 1, 1, 2, 0, 3, -3, 1 };
                    int m = moves[r.nextInt (10)];
                    if (std::abs (last) >= 3) m = (last > 0 ? -1 : 1) * (r.nextInt (3) == 0 ? 2 : 1);
                    const auto left = (int) (on.size() - i);
                    if (hasTarget && left <= 2) m = juce::jlimit (-2, 2, target - c);
                    c += m;
                    last = m;
                    if (c < minStep) c = minStep + (minStep - c);
                    if (c > maxStep) c = maxStep - (c - maxStep);
                }
                if (on[i] % 4 == 0) c = snap (c, bar);
                c = juce::jlimit (minStep, maxStep, c);
                if (! st.empty() && st.back() == c) { if (++same >= 2) { c += c < maxStep ? 1 : -1; same = 0; } }
                else same = 0;
                st.push_back (c);
            }
            return st;
        };
        // the motif's steps (bar 0)
        int cur = snap (base + off[0], 0);
        std::vector<int> motif = walk (cur, motifOn, 0, 0, false);
        if (! motif.empty()) cur = motif.back();
        auto emit = [&] (int bar, const std::vector<int>& on, const std::vector<int>& st, bool cadence) {
            for (std::size_t i = 0; i < on.size(); ++i)
            {
                const auto next = i + 1 < on.size() ? on[i + 1] : 16;
                auto gapBeats = (next - on[i]) * 0.25;
                double length = sound.shortNotes ? std::min (gapBeats, 0.5) * 0.9 : gapBeats * 0.95;
                if (i + 1 == on.size()) length = cadence ? std::min (2.0, (16 - on[i]) * 0.25) : std::min (length, 1.0);
                const auto velocity = (on[i] % 4 == 0 ? 0.9 : 0.75) * level + (r.nextFloat() - 0.5f) * 0.06;
                out.add (note (stepPitch (root, iv, st[i]), bar * 4 + on[i] * 0.25, length, velocity));
            }
        };
        // bar 1: the motif
        emit (0, motifOn, motif, false);
        // bar 2: its first half, then an answer
        {
            // 1.7.5: the motif's first half, moved to this bar's height, then an answer heading for the next bar's height
            std::vector<int> st, later;
            std::vector<int> firstOn, secondOn;
            const int lift = off[1] - off[0];
            for (std::size_t i = 0; i < motifOn.size(); ++i)
                (motifOn[i] < 8 ? firstOn : secondOn).push_back (motifOn[i]);
            for (std::size_t i = 0; i < firstOn.size(); ++i)
            {
                const auto d = juce::jlimit (minStep, maxStep, motif[i] + lift);
                st.push_back (firstOn[i] % 4 == 0 ? snap (d, 1) : d);
            }
            if (! secondOn.empty())
            {
                later = walk (st.empty() ? cur : st.back(), secondOn, 1, snap (base + off[2], 2), true);
                if (! st.empty() && ! later.empty()) later.front() = st.back() + (later.front() >= st.back() ? 1 : -1); // (it carries on)
                for (auto& v : later) v = juce::jlimit (minStep, maxStep, v);
                st.insert (st.end(), later.begin(), later.end());
            }
            emit (1, motifOn, st, false);
        }
        // bar 3: the motif over the third chord
        {
            std::vector<int> st;
            const int lift = off[2] - off[0]; // 1.7.5: the motif comes back at the phrase's height for this bar
            for (std::size_t i = 0; i < motifOn.size(); ++i)
            {
                const auto d = juce::jlimit (minStep, maxStep, motif[i] + lift);
                st.push_back (motifOn[i] % 4 == 0 ? snap (d, 2) : d);
            }
            emit (2, motifOn, st, false);
        }
        // bar 4: the second rhythm's first half, ending long on a chord tone
        {
            auto on = onsets (rhythmB);
            std::vector<int> keep;
            for (auto o : on)
                if (o < 10) keep.push_back (o);
            if (keep.empty()) keep = { 0 };
            // 1.7.5: it walks to a root and stays there: the key's root when the last chord holds it, else the chord's
            const auto& lastChord = chords[3];
            const bool holdsKeyRoot = std::find (lastChord.pcs.begin(), lastChord.pcs.end(), ((root % 12) + 12) % 12) != lastChord.pcs.end();
            const int chordRootPc = lastChord.pcs.empty() ? ((root % 12) + 12) % 12 : lastChord.pcs.front();
            const int from = juce::jlimit (minStep, maxStep, (motif.empty() ? cur : motif.front()) + off[3] - off[0]);
            int home = from, best = 1000;
            for (int step = minStep; step <= maxStep; ++step)
            {
                const auto pc = ((stepPitch (root, iv, step) % 12) + 12) % 12;
                if (pc == (holdsKeyRoot ? ((root % 12) + 12) % 12 : chordRootPc) && std::abs (step - from) < best) { best = std::abs (step - from); home = step; }
            }
            auto st = walk (from, keep, 3, home, true);
            if (! st.empty()) st.back() = home;
            emit (3, keep, st, true);
        }
        return out;
    }
};

juce::String describeProgression (const std::vector<Chord>& chords, bool sharps)
{
    juce::StringArray names;
    for (const auto& c : chords) names.add (chordName (c, sharps));
    return names.joinIntoString (" - ");
}

juce::String keyName (int root, int scale) { return juce::String (pcName (root, sharpKey (root, isMinorScale (scale)))) + " " + scaleName (scale); }
} // namespace

// ---- turns --------------------------------------------------------------------------------------------------------------

bool wantsDrumGroup (const juce::String& n); // (1.3, below)

static int tokensOf (const juce::String& n) { juce::StringArray t; t.addTokens (n, " ", ""); t.removeEmptyStrings(); return t.size(); }

void LocalBrain::handle (const juce::String& message)
{
    auto& m = *mem;
    // 1.7.4: several requests in one message: each on its own, in order (not inside a clause already split, nor while a
    // question is waiting for its answer)
    static int splitDepth = 0;
    if (splitDepth == 0 && ! m.pending && ! m.songChoice)
        if (const auto parts = splitRequests (message); parts.size() >= 2 && parts.size() <= 8)
        {
            ++splitDepth;
            for (const auto& part : parts) handle (part);
            --splitDepth;
            return;
        }
    const auto n = stripAsk (normalise (message));
    planThisTurn = false;
    wildThisTurn = hasAny (n, { "wild", "wilder", "wild mode", "experimental", "weird", "crazy", "go crazy", "unpredictable" });
    midiOnlyThisTurn = hasAny (n, { "midi beat", "midi", "quick beat", "instant", "instantly", "with your instruments", "with the instruments", "no ai", "editable beat",
                                    "in the piano roll", "program a beat", "program it" });
    // 0.10: a beat is built at once on Scattah's own instruments, every part editable. The music engine (minutes, or hours
    // with the big models on a processor alone) only takes a beat when its audio is asked for.
    aiAudioThisTurn = ! midiOnlyThisTurn && hasAny (n, { "ai version", "ai audio", "ai beat", "ai instrumental", "real audio", "music engine", "like suno", "suno beat", "suno version", "suno style",
                                                         "studio version", "render it with ai" });

    // 1.7.2: the answer to "lyrics and vocals, or instrumental?" (asked when a song was asked for without saying which)
    if (m.songChoice)
    {
        m.songChoice = false;
        const auto asked = m.pendingSong;
        const bool vocals = hasAny (n, { "vocals", "vocal", "lyrics", "voice", "sing", "singing", "sung", "with words", "a singer", "rap", "first", "1", "one", "option 1" });
        const bool beatOnly = hasAny (n, { "instrumental", "beat only", "just the beat", "no vocals", "no lyrics", "no voice", "second", "2", "two", "option 2", "beat" });
        if (vocals != beatOnly)
        {
            if (vocals) { handle (asked + ", with vocals and lyrics"); return; }
            // the instrumental is made here in the DAW: Scattah's own instruments, a whole song's sections, mixed and mastered,
            // every part editable (not the music engine's audio)
            handle (asked + ", instrumental beat with your instruments, new song, plan a song");
            if (mem->built) tool ("master_it", obj ({ { "style", "balanced" } }));
            return;
        }
        // (anything else: a new request; the question is dropped)
    }

    // 0.9: a name is always answered: the artist, the song, and what their sound is made of
    const bool nameSaid = ! trying || hasAny (n, { "beat", "typebeat", "instrumental" });
    if (nameSaid && hasAny (n, { "beat", "beats", "song", "track", "like", "type", "style", "vibe", "vibes", "make", "cook", "remix", "sound", "sounds", "instrumental" }) && ! m.flipRunning)
        if (const auto named = knowledge::mentions (message.toStdString()); named.any())
            say (juce::String (named.artists.empty() && named.tracks.empty() ? "" : "Got it. ") + juce::String::fromUTF8 (knowledge::acknowledge (named).c_str()));

    // a flip still running
    if (m.flipRunning && hasAny (n, { "cancel", "stop" }))
    {
        m.flipRunning = false;
        say ("OK, I stopped waiting for the flip. If a window is still open, cancel it there.");
        return;
    }

    // greetings and thanks
    juce::StringArray tokens;
    tokens.addTokens (n, " ", "");
    // 1.2: a plugin whose name has "beat" in it (Gross Beat, Beat Machine, Beat Repeat's cousins) is the plugin, not a beat
    if (const auto* early = plugins::find (message.toStdString()); early != nullptr && (longRunning == nullptr || ! longRunning()))
    {
        bool beatInName = false;
        for (const auto* a : early->aliases) beatInName = beatInName || (juce::String (a).contains ("beat") && has (n, a));
        const bool ownEffect = ! early->instrument && juce::String (early->maker) == "Scattah"; // (1.2: Howl, Atrium, Beat Repeat...)
        if ((beatInName || ownEffect) && handlePlugin (*early, n)) return;
    }
    // 1.2: "sidechain the 808 to the kick", "duck the pad under the kick": the pump goes on the part that ducks
    if (hasAny (n, { "sidechain", "side chain", "duck" }) && (n.contains (" to the ") || n.contains (" under the ")) && ! hasAny (n, { "put", "add" }))
    {
        auto part = n.fromFirstOccurrenceOf (hasAny (n, { "sidechain", "side chain" }) ? (has (n, "side chain") ? "side chain " : "sidechain ") : "duck ", false, false)
                        .upToFirstOccurrenceOf (n.contains (" to the ") ? " to the " : " under the ", false, false).trim();
        if (part.startsWith ("the ")) part = part.substring (4);
        if (part.isNotEmpty()) { handle ("put sidechain on the " + part); return; }
    }
    // 1.2: "what bpm is it", and the whole song louder or quieter when no part is named
    if (hasAny (n, { "what bpm", "what tempo", "which tempo", "how fast is it", "whats the bpm", "whats the tempo", "what is the bpm", "what is the tempo" }))
    {
        const auto bpm = (double) tool ("get_session", obj ({}))["bpm"];
        say ("It's at " + juce::String (bpm, bpm == std::round (bpm) ? 0 : 1) + " BPM. Say \"tempo 150\", \"faster\" or \"slower\" to change it.");
        return;
    }
    if (tokens.size() <= 5 && hasAny (n, { "louder", "quieter", "turn it up", "turn it down", "more volume", "less volume" }) && ! wantsDrumGroup (n))
    {
        juce::String called;
        if (channelNamed (n, tool ("get_session", obj ({})), called) < 0)
        {
            const bool up = hasAny (n, { "louder", "turn it up", "more volume" });
            auto r = tool ("master_gain", obj ({ { "db", up ? 2.0 : -2.0 } }));
            if (r.hasProperty ("error")) // (no limiter on the master yet: master it, then)
            {
                tool ("master_it", obj ({}));
                r = tool ("master_gain", obj ({ { "db", up ? 2.0 : -2.0 } }));
            }
            if (r.hasProperty ("error")) say ("I couldn't change the master: " + r["error"].toString() + ".");
            else say (juce::String (up ? "Louder" : "Quieter") + ": the whole song, 2 dB on the master's limiter (it never clips). Name a part to change only that one: \"808 louder\".");
            return;
        }
    }

    tokens.removeEmptyStrings();
    const bool shortMessage = tokens.size() <= 3;
    if (shortMessage && hasAny (n, { "hi", "hey", "yo", "hello", "sup", "wassup", "whats up", "wsg", "hola" }) && ! m.pending)
    {
        say ("Yo! What are we making today? Tell me the style, artists it should feel like, the mood, tempo and sounds, and I'll cook it up. Or say \"flip a sample\".");
        return;
    }
    if (hasAny (n, { "thanks", "thank you", "thx", "appreciate it", "ty" }) && tokens.size() <= 6)
    {
        say ("Anytime. Say the word when you want to change something or start the next one.");
        return;
    }
    if (hasAny (n, { "what can you do", "help", "commands", "what do you do", "how do you work", "what can i say" }) && tokens.size() <= 8)
    {
        say (capabilities());
        return;
    }

    // Sk@H's music notes: "what's hot in 2026", "what is sexy drill", "tell me about afro house", "how do i make a jerk beat"
    {
        const bool trends = hasAny (n, { "whats hot", "what is hot", "whats trending", "what is trending", "trending genres", "hot genres", "music trends", "trends",
                                         "what's popular", "whats popular", "whats new in music", "what are people making", "sound of 2026", "sound of the year" });
        const bool askGenre = hasAny (n, { "what is", "whats", "tell me about", "explain", "how do i make", "how to make", "how do you make", "describe", "teach me" })
                              && ! hasAny (n, { "make me", "and make", "then make", "build me" });
        if (trends)
        {
            say (juce::String (knowledge::trends2026()) + "\n\nWant me to cook one of them? Say \"make an Afro house beat\" or \"sexy drill beat\".");
            return;
        }
        if (askGenre)
            if (const auto* g = knowledge::findGenre (n.toStdString()); g != nullptr && ! (juce::String (g->id) == "trap" && hasAny (n, { "trap door" })))
            {
                say (juce::String (knowledge::lookup (n.toStdString())) + "\nSay \"make one\" and I'll build a " + juce::String (g->name) + " beat.");
                mem->lastKnowledgeGenre = g->name;
                return;
            }
    }
    if (mem->lastKnowledgeGenre.isNotEmpty() && hasAny (n, { "make one", "build one", "make it", "cook one", "lets make one", "try it" }) && tokens.size() <= 5)
    {
        const auto genreName = mem->lastKnowledgeGenre;
        mem->lastKnowledgeGenre = {};
        handle ("make a " + genreName + " beat");
        return;
    }

    if (handleProducerTools (message, n)) return;
    if (handleDesk (message, n)) return;

    // ---- Scattah Studio 0.5: the Sk@H Music Engine, remixes, and Live-style audio tools --------------------------------
    {
        const bool running = longRunning != nullptr && longRunning();
        if (running && hasAny (n, { "cancel", "stop", "stop it", "nevermind", "never mind", "abort" }) && tokens.size() <= 6)
        {
            if (cancelLong != nullptr) cancelLong();
            return;
        }
        const bool howQ = hasAny (n, { "how do i", "how to", "how can i", "where is", "where do i", "what is", "whats" });

        // which audio clip "it" is: the one Sk@H last worked on, else the last on the Playlist
        auto clipFor = [this] () -> int {
            const auto list = tool ("list_audio_clips", obj ({}))["audio_clips"];
            const auto* a = list.getArray();
            if (a == nullptr || a->isEmpty()) return -1;
            for (const auto& c : *a)
                if ((int) c["clip"] == mem->focusClip) return mem->focusClip;
            return (int) a->getLast()["clip"];
        };
        auto clipArg = [] (int clip) { return clip >= 0 ? obj ({ { "clip", clip } }) : obj ({}); };
        auto withClip = [this, clipFor] (std::function<void (int)> go, const juce::String& askPick) {
            const auto clip = clipFor();
            if (clip >= 0) { go (clip); return; }
            if (chooseSample == nullptr) { say ("Put an audio clip on the Playlist first (drag a sample in from the Browser)."); return; }
            say (askPick);
            chooseSample ([this, go] (int picked) {
                if (picked < 0) { say ("No file picked. Drop a sample on this window whenever you're ready."); return; }
                mem->focusClip = picked;
                go (picked);
                if (! handling) startSteps(); // (the pick came after the turn ended)
            });
        };

        // Idea Lab: hum / beatbox into the mic, one-click ideas, mood chord pads
        if (! howQ && hasAny (n, { "hum", "humming", "hum a melody", "sing a melody", "sing it", "whistle", "beatbox", "beat box", "voice to midi", "sing into",
                                   "vocalise", "vocalize", "dubler" }))
        {
            tool ("open_idea_lab", obj ({ { "tab", "hum" } }));
            say (hasAny (n, { "beatbox", "beat box" })
                     ? "Idea Lab is open on Hum: switch to Beatbox, hit Live to hear a kit as you go (\"b\" kick, \"k\" / \"psh\" snare, \"ts\" hat), or Record 4 bars and I'll turn it into a drum pattern."
                     : "Idea Lab is open on Hum: pick the channel it plays on, hit Live to hear it as you sing, or Record 4 bars: one bar of count-in, then I turn your melody into notes in a new pattern.");
            return;
        }
        if (! howQ && hasAny (n, { "chord pads", "chord pad", "pads with chords", "play chords with one finger", "one finger chords", "chordz", "chord keys" }))
        {
            tool ("open_idea_lab", obj ({ { "tab", "pads" } }));
            say ("Chord pads are open: pick a mood and key, then click the pads or press 1-8 to play full chords. Turn on recording to record what you play, "
                 "or tap a progression and click Write to Piano Roll.");
            return;
        }
        if (! howQ && hasAny (n, { "inspire me", "inspire", "give me an idea", "an idea", "melody idea", "chord idea", "idea for", "ideas", "wonder keys",
                                   "another idea", "new idea", "give me chords", "give me a melody", "chord progression idea" })
            && ! hasAny (n, { "beat", "song" }))
        {
            juce::String moodId = "dark";
            if (hasAny (n, { "sad", "emotional", "pain", "heartbreak", "melancholy" })) moodId = "sad";
            else if (hasAny (n, { "dreamy", "dream", "ambient", "floaty", "airy" })) moodId = "dreamy";
            else if (hasAny (n, { "happy", "upbeat", "bright", "summer", "fun", "uplifting" })) moodId = "happy";
            else if (hasAny (n, { "hype", "hard", "aggressive", "energetic", "rage", "turnt" })) moodId = "hype";
            else if (hasAny (n, { "love", "romantic", "rnb", "sexy", "smooth", "soul" })) moodId = "love";
            else if (hasAny (n, { "epic", "cinematic", "movie", "big" })) moodId = "epic";
            else if (hasAny (n, { "chill", "lofi", "relaxed", "calm", "jazzy", "study" })) moodId = "chill";
            else if (hasAny (n, { "another", "new" }) && mem->lastIdeaMood.isNotEmpty()) moodId = mem->lastIdeaMood;
            Spec probe;
            readSounds (n, probe);
            const auto snd = probe.chordSound.isNotEmpty() ? probe.chordSound : probe.melodySound.isNotEmpty() ? probe.melodySound : mem->lastIdeaSound;
            juce::var in = obj ({ { "mood", moodId } });
            if (snd.isNotEmpty()) in.getDynamicObject()->setProperty ("sound", snd == "rhodes" ? juce::String ("keys") : snd);
            int root = -1, minorFlag = -1;
            if (readKey (n, root, minorFlag) && root >= 0)
            {
                static const char* const names[12] { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };
                in.getDynamicObject()->setProperty ("key", juce::String (names[root]) + (minorFlag == 0 ? " major" : " minor"));
            }
            if (hasAny (n, { "another", "again", "different one" }) && mem->lastIdeaPattern >= 0)
            {
                in.getDynamicObject()->setProperty ("pattern", mem->lastIdeaPattern);
                in.getDynamicObject()->setProperty ("channels", mem->lastIdeaChannels);
            }
            const auto r = tool ("inspire_idea", in);
            if (r.hasProperty ("error")) { say ("I couldn't make an idea: " + r["error"].toString()); return; }
            mem->lastIdeaMood = moodId;
            mem->lastIdeaSound = snd;
            mem->lastIdeaPattern = (int) r["pattern"];
            mem->lastIdeaChannels = r["channels"];
            say ("Here's an idea: " + r["mood"].toString() + " in " + r["key"].toString() + ", " + r["progression"].toString()
                 + ", with a melody and a bass line, looping in pattern " + juce::String ((int) r["pattern"] + 1)
                 + ". Say \"another idea\" for a new take, name a mood (\"sad\", \"dreamy\", \"R&B\") or a sound (\"on keys\", \"bells\"), or open the Idea Lab to keep going.");
            return;
        }

        // 1.4.1: "use pro": there is one Sk@H, and it is free
        if (! howQ && tokensOf (n) <= 7 && hasAny (n, { "use pro", "pro mode", "pro on", "turn on pro", "go pro", "skah pro", "sk h pro", "switch to pro", "pro off", "turn off pro", "basic mode", "use basic", "switch to basic" }))
        {
            say ("There's no Pro to buy or turn on: everything I do is free and made right here on your Mac. For the richest full songs, say \"best quality\"; for a beat, just tell me the style.");
            return;
        }

        // the music engine's quality
        if (! howQ && hasAny (n, { "best quality", "max quality", "highest quality", "high quality", "better quality", "fast quality", "fast mode", "quality mode",
                                   "music quality", "song quality", "xl model", "bigger model", "stronger model" }))
        {
            const juce::String q = hasAny (n, { "fast", "quick", "faster" }) ? "fast"
                                 : hasAny (n, { "best", "max", "highest", "xl", "strongest" }) ? "best" : "high";
            const auto r = tool ("set_music_quality", obj ({ { "quality", q } }));
            if (r.hasProperty ("error")) { say (r["error"].toString()); return; }
            say ("Music engine set to " + r["about"].toString() + "."
                 + ((bool) r["ready"] ? juce::String (" Its models are already here.") : juce::String (" I'll download its models (once) the next time you make a song or a remix."))
                 + (q == "best" ? " Best wants 16 GB of memory; if your Mac has 8 GB, say \"high quality\"." : juce::String()));
            return;
        }

        // the song's caption from the message: style, moods, sounds, the voice, what it's about
        auto songCaption = [&] (bool& instrumentalOut) {
            juce::String caption;
            const auto style = findStyle (n);
            if (style.isNotEmpty()) caption << styleById (style).name;
            Spec probe;
            readMoods (n, probe);
            readSounds (n, probe);
            if (! probe.moods.isEmpty()) caption << (caption.isEmpty() ? "" : ", ") << probe.moods.joinIntoString (", ");
            if (const auto named = knowledge::soundOf (knowledge::mentions (n.toStdString())); ! named.empty()) // (0.9: how the artist or song named sounds)
                caption << (caption.isEmpty() ? "" : ", ") << juce::String::fromUTF8 (named.c_str());
            for (const auto& snd : { probe.chordSound, probe.melodySound })
                if (snd.isNotEmpty()) caption << (caption.isEmpty() ? "" : ", ") << snd;
            // the voice
            const bool instrumental = hasAny (n, { "instrumental", "no vocals", "without vocals", "no singing", "beat only", "no voice", "no lyrics", "without lyrics" });
            juce::String voice;
            if (! instrumental)
            {
                const bool female = hasAny (n, { "female", "woman", "girl", "her voice", "female vocal", "female vocals", "she" });
                const bool rap = hasAny (n, { "rap", "rapper", "rapping", "bars", "verse" }) || (style.isNotEmpty() && juce::StringArray { "trap", "drill", "rage", "boombap", "phonk" }.contains (style));
                voice = juce::String (female ? "female" : "male") + (rap && ! hasAny (n, { "sing", "singing", "sung" }) ? " rap vocal" : " sung vocals");
                caption << (caption.isEmpty() ? "" : ", ") << voice;
            }
            // what it's about (the songwriter writes the lyrics)
            const auto lower = message.toLowerCase();
            auto aboutAt = lower.indexOf (" about ");
            if (aboutAt >= 0)
            {
                auto topic = message.substring (aboutAt + 7);
                for (auto stop : { ",", ".", ";", " with ", " like ", "\n" })
                    if (auto at = topic.toLowerCase().indexOf (stop); at > 0) topic = topic.substring (0, at);
                // (0.7.4: "no lyrics, only instrumental" says how, not what it's about)
                for (auto how : { "no lyrics", "without lyrics", "only instrumental", "instrumental only", "instrumental", "no vocals", "without vocals",
                                  "no singing", "beat only", "no voice" })
                    topic = topic.replace (how, "", true);
                topic = topic.trim().trimCharactersAtStart (",.;- ").trimCharactersAtEnd (",.;- ").trim();
                if (topic.length() > 1) caption << (caption.isEmpty() ? "" : ", ") << "a song about " << topic;
            }
            instrumentalOut = instrumental;
            if (caption.trim().isEmpty()) // (0.7.4: nothing said about the style: a polished modern default, not an empty prompt)
                caption = instrumental ? "modern cinematic melodic instrumental, dark and wavey, hard drums, polished mix" : "modern melodic hip hop song, catchy hook, polished mix";
            return caption;
        };

        // 1.4: a beat for a voice alone ("make a beat for this acapella", "produce my vocals"). With Pro: a new record under it;
        // else the instant beat in its tempo and key, every part editable
        const bool voiceAlone = hasAny (n, { "acapella", "acappella", "a capella", "a cappella", "acapela" })
                                || (hasAny (n, { "this vocal", "these vocals", "my vocal", "my vocals", "the vocal", "the vocals", "vocal stem", "vocal sample", "my voice", "my verse" })
                                    && hasAny (n, { "beat for", "beat under", "beat around", "beat to", "beat out of", "beat from", "instrumental for", "instrumental under", "produce", "into a beat" }));
        if (! howQ && voiceAlone && hasAny (n, { "beat", "instrumental", "produce", "make", "flip", "remix", "turn", "build", "cook" }))
        {
            juce::String styleText;
            const auto st = findStyle (n);
            if (st.isNotEmpty()) styleText = styleById (st).name;
            Spec probe;
            readMoods (n, probe);
            if (! probe.moods.isEmpty()) styleText << (styleText.isEmpty() ? "" : ", ") << probe.moods.joinIntoString (", ");
            if (const auto a = findArtist (n); a.isNotEmpty()) styleText << (styleText.isEmpty() ? "" : ", ") << "like " << a;
            if (const auto bpm = readTempo (n)) tool ("set_tempo", obj ({ { "bpm", *bpm } }));
            const bool online = pro != nullptr && pro() && makeAiBeat != nullptr && ! midiOnlyThisTurn;
            const auto asked = readTempo (n);
            withClip ([this, styleText, st, online, asked] (int clip) {
                if (! online) { beatAround (clip, st, true, true, asked.value_or (0.0)); return; }
                makeAiBeat (obj ({ { "caption", (styleText.isEmpty() ? juce::String ("hard modern hip hop") : styleText) + ", instrumental beat, full production, punchy drums, deep 808, room for a lead vocal, no vocals" },
                                   { "seconds", 0.0 }, { "clip", clip }, { "how", "sample" }, { "acapella", true }, { "wild", wildThisTurn } }));
            }, "Pick the acapella (WAV, MP3, AIFF, FLAC).");
            return;
        }

        // Scattah Studio 0.6: a whole song built around a sample, then split into stems (Suno's "add instrumental / vocals")
        const bool sampleSongWords = hasAny (n, { "song from this sample", "song from my sample", "song from the sample", "song out of this", "song out of my", "song out of the",
                                                  "into a song", "into a full song", "into a whole song", "song around", "sample to song", "full song with this", "full song from",
                                                  "whole song from", "add vocals to", "put vocals on", "vocals on this", "vocals on my", "finish this sample", "complete this sample",
                                                  "complete my sample", "finish my sample", "song with this sample", "song with my sample", "song with the sample", "song from it",
                                                  "song out of it", "make it a song", "make it a full song", "turn it into a song" });
        if (! howQ && sampleSongWords)
        {
            bool instrumental = false;
            auto caption = songCaption (instrumental);
            if (caption.isEmpty()) caption = "modern hip hop, punchy drums, deep bass, melodic, male sung vocals";
            const bool stems = ! hasAny (n, { "no stems", "without stems", "dont split", "don't split" });
            double seconds = pro != nullptr && pro() ? 150.0 : MusicGen::hasGpu() ? 90.0 : 45.0;
            {
                juce::StringArray t;
                t.addTokens (n, " ", "");
                t.removeEmptyStrings();
                for (int i = 0; i + 1 < t.size(); ++i)
                    if (t[i].containsOnly ("0123456789.") && t[i].isNotEmpty())
                    {
                        if (t[i + 1].startsWith ("min")) seconds = t[i].getDoubleValue() * 60.0;
                        else if (t[i + 1].startsWith ("sec")) seconds = t[i].getDoubleValue();
                    }
            }
            const auto lowerMsg = message.toLowerCase();
            juce::String lyrics;
            if (auto at = lowerMsg.indexOf ("lyrics:"); at >= 0 && ! instrumental) lyrics = message.substring (at + 7).trim();
            withClip ([this, caption, instrumental, stems, seconds, lyrics] (int clip) {
                auto in = obj ({ { "clip", clip }, { "prompt", caption }, { "instrumental", instrumental }, { "stems", stems }, { "seconds", seconds } });
                if (lyrics.isNotEmpty()) in.getDynamicObject()->setProperty ("lyrics", lyrics);
                const auto r = tool ("sample_to_song", in);
                if (r.hasProperty ("error")) say ("I couldn't start it: " + r["error"].toString());
            }, "Pick the sample to build the song around (WAV, MP3, AIFF, FLAC).");
            return;
        }

        // a whole song from a prompt (Suno-style)
        const bool songWords = hasAny (n, { "make a song", "make me a song", "write a song", "write me a song", "generate a song", "create a song", "full song",
                                            "song about", "song with vocals", "with vocals", "sing", "singing", "suno", "ai song", "make a track with vocals",
                                            "song for", "a song that", "make another song", "another song", "new song", "cook up a song" });
        const bool songNoun = has (n, "song") && hasAny (n, { "make", "create", "generate", "write", "give me", "cook", "cook up", "instrumental", "produce", "i need", "i want" })
                              && ! hasAny (n, { "export", "save", "play the song", "mix the song", "master the song", "master my song", "arrange the song", "my song" });
        const bool plannedBeat = planThisTurn && ! hasAny (n, { "vocals", "vocal", "sing", "singing", "sung", "lyrics", "voice", "suno" });
        if (! howQ && (songWords || songNoun) && ! plannedBeat && ! hasAny (n, { "autotune", "auto tune", "vocal chain", "tune my", "record" }))
        {
            bool instrumental = false;
            auto caption = songCaption (instrumental);
            // 1.7.2: a song asked for without saying how: ask first. Lyrics and vocals come from the music engine (sung in
            // English unless a language is named); an instrumental is built here in the DAW on real instruments
            const bool voiceSaid = instrumental || hasAny (n, { "vocals", "vocal", "lyrics", "lyrics:", "voice", "sing", "singing", "sung", "singer", "rap", "rapper",
                                                                "rapping", "verse", "hook about", "song about", "with words", "acapella" });
            if (! voiceSaid && ! hasAny (n, { "another", "again" }))
            {
                mem->songChoice = true;
                mem->pendingSong = message;
                say ("Do you want this one with lyrics and vocals, or instrumental only?\n"
                     "1. Lyrics and vocals: a sung song from the Sk@H music engine, in English unless you name another language.\n"
                     "2. Instrumental only: I build it here in the DAW on real instruments, a whole song's sections, mixed and mastered, every part editable.\n"
                     "Say \"vocals\" or \"instrumental\".");
                return;
            }
            // an instrumental song is made in the DAW, not as engine audio (unless the engine's audio is asked for)
            if (instrumental && ! aiAudioThisTurn && ! hasAny (n, { "music engine", "ai audio", "real audio" }))
            {
                handle (message + ", instrumental beat with your instruments, new song, plan a song");
                if (mem->built) tool ("master_it", obj ({ { "style", "balanced" } }));
                return;
            }
            const auto lower = message.toLowerCase();
            if (caption.isEmpty()) caption = mem->lastSongPrompt.isNotEmpty() && hasAny (n, { "another", "again" }) ? mem->lastSongPrompt : juce::String ("catchy modern hip hop, punchy drums, melodic, male rap vocal");
            juce::var in = obj ({ { "prompt", caption }, { "instrumental", instrumental } });
            if (wildThisTurn) in.getDynamicObject()->setProperty ("wild", true);
            if (pro != nullptr && pro()) in.getDynamicObject()->setProperty ("seconds", 150.0); // (a whole song, not a minute of one)
            // lyrics written after "lyrics:"
            if (auto at = lower.indexOf ("lyrics:"); at >= 0 && ! instrumental)
                in.getDynamicObject()->setProperty ("lyrics", message.substring (at + 7).trim());
            // a length ("2 minutes", "90 seconds", "30 sec")
            {
                juce::StringArray t;
                t.addTokens (n, " ", "");
                t.removeEmptyStrings();
                for (int i = 0; i + 1 < t.size(); ++i)
                    if (t[i].containsOnly ("0123456789.") && t[i].isNotEmpty())
                    {
                        const auto v = t[i].getDoubleValue();
                        if (t[i + 1].startsWith ("min")) in.getDynamicObject()->setProperty ("seconds", v * 60.0);
                        else if (t[i + 1].startsWith ("sec")) in.getDynamicObject()->setProperty ("seconds", v);
                    }
            }
            int root = -1, minorFlag = -1;
            if (readKey (n, root, minorFlag) && root >= 0)
            {
                static const char* const names[12] { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };
                in.getDynamicObject()->setProperty ("key", juce::String (names[root]) + (minorFlag == 0 ? " major" : " minor"));
            }
            if (const auto bpm = readTempo (n)) tool ("set_tempo", obj ({ { "bpm", *bpm } }));
            mem->lastSongPrompt = caption;
            const auto r = tool ("generate_song", in);
            if (r.hasProperty ("error")) { say ("I couldn't start the song: " + r["error"].toString()); return; }
            if ((bool) r["started"])
                say ("Cooking your song on the Sk@H music engine: \"" + caption + "\"" + (instrumental ? " (instrumental)" : "")
                     + (pro != nullptr && pro() ? ". Sk@H Pro makes it online, usually in a minute or two; I'll drop" : ". It runs right here on your Mac, so it takes a few minutes; I'll drop") + " it on the Playlist when it's done. Keep working meanwhile, or say \"cancel\".");
            return;
        }

        if (! howQ && mem->built && mem->spec.around >= 0 && mem->spec.noChords && hasAny (n, { "add chords", "chords too", "with chords", "some chords", "keys too", "add keys" }))
        {
            mem->spec.noChords = false;
            build (false);
            return;
        }

        // build a beat around a sample
        const bool aroundWords = hasAny (n, { "beat around", "build around", "around this sample", "around the sample", "around my sample", "around it",
                                              "beat over", "beat under", "beat on this sample", "beat with this sample", "beat with the sample", "beat with my sample",
                                              "use this sample", "use the sample", "use my sample", "drums under", "drums over", "put drums on", "add drums to" });
        // 0.7: a new beat from a sample ("make a beat from this sample", "new beat out of it"): the music engine
        const bool fromSampleWords = hasAny (n, { "beat from this sample", "beat from my sample", "beat from the sample", "beat out of this", "beat out of my",
                                                  "beat out of it", "beat from it", "new beat from", "make a beat with this sample", "make a beat with my sample",
                                                  "beat with this sample", "beat with my sample", "beat with the sample", "use this sample", "use my sample",
                                                  "use the sample", "flip it into a beat", "sample a beat", "cook with this sample", "cook with my sample" })
                                     // 1.4: with Pro, a flip is a new record (the stems-to-notes flip when stems, notes or MIDI are asked for)
                                     || (pro != nullptr && pro() && ! midiOnlyThisTurn && ! hasAny (n, { "stems", "notes", "piano roll" })
                                         && (hasAny (n, { "flip a sample", "flip this", "flip my", "flip the sample", "flip it", "flip that", "sample flip", "sample into a", "sample to beat", "sample into beat" })
                                             || (hasAny (n, { "turn", "convert", "transform", "make" }) && has (n, "sample") && has (n, "beat"))));
        const bool proTurn = pro != nullptr && pro() && fromSampleWords;
        // 0.10: the beat that's here as real AI audio, and an AI beat as stems and notes
        if (! howQ && m.built && hasAny (n, { "ai version", "ai audio version", "studio version", "suno version", "render it with ai" }) && aiBeats != nullptr && aiBeats() && makeAiBeat != nullptr)
        {
            if (m.spec.around >= 0) aiBeatFromSample (m.spec.around, styleById (m.spec.style).name);
            else aiBeatFromSpec();
            return;
        }
        if (! howQ && midiCopy != nullptr && hasAny (n, { "midi copy", "editable copy", "stems and midi", "midi and stems", "stems with midi", "send to daw", "send it to the daw", "send to the daw" }))
        {
            if (longRunning != nullptr && longRunning()) { say ("The music engine is still on that one; ask again when it has landed."); return; }
            m.flipRunning = true;
            midiCopy();
            return;
        }
        if (! howQ && (((fromSampleWords || aroundWords) && aiAudioThisTurn) || proTurn) && aiBeats != nullptr && aiBeats() && makeAiBeat != nullptr
            && ! hasAny (n, { "loop it", "keep the sample", "under the sample", "drums under", "put drums on", "add drums to" }))
        {
            juce::String styleText;
            if (const auto st = findStyle (n); st.isNotEmpty()) styleText = styleById (st).name;
            Spec probe;
            readMoods (n, probe);
            readSounds (n, probe);
            if (! probe.moods.isEmpty()) styleText << (styleText.isEmpty() ? "" : ", ") << probe.moods.joinIntoString (", ");
            for (const auto& snd : { probe.chordSound, probe.melodySound })
                if (snd.isNotEmpty()) styleText << ", " << snd;
            if (const auto a = findArtist (n); a.isNotEmpty()) styleText << (styleText.isEmpty() ? "" : ", ") << "like " << a;
            withClip ([this, styleText] (int clip) { aiBeatFromSample (clip, styleText); }, "Pick the sample to make the beat from (WAV, MP3, AIFF, FLAC).");
            return;
        }
        if (! howQ && (aroundWords || fromSampleWords))
        {
            const auto style = findStyle (n);
            const bool chords = hasAny (n, { "chords", "with chords", "add chords", "keys too", "piano too" });
            withClip ([this, style, chords] (int clip) { beatAround (clip, style, chords); },
                      "Pick the sample to build the beat around (WAV, MP3, AIFF, FLAC).");
            return;
        }

        // an AI remix of a sample
        const bool remixWords = hasAny (n, { "remix", "remix it", "remix this", "remix the sample", "remix my sample", "remix a sample", "rework", "reimagine",
                                             "re imagine", "cover it", "make a cover", "turn it into", "turn this into", "remix again", "another remix",
                                             "remake", "remake it", "remake this", "recreate it", "redo it", "re make" });
        if (! howQ && remixWords && ! (mem->flipped && mem->context == "flip" && ! hasAny (n, { "remix", "remix it", "remix this" })))
        {
            juce::String styleText;
            if (const auto st = findStyle (n); st.isNotEmpty()) styleText = styleById (st).name;
            Spec probe;
            readMoods (n, probe);
            readSounds (n, probe);
            if (! probe.moods.isEmpty()) styleText << (styleText.isEmpty() ? "" : ", ") << probe.moods.joinIntoString (", ");
            for (const auto& snd : { probe.chordSound, probe.melodySound })
                if (snd.isNotEmpty()) styleText << ", " << snd;
            // free words after "as" / "into" ("remix it as a jazz piano ballad")
            for (auto marker : { " as ", " into ", " in the style of ", " like " })
                if (auto at = message.toLowerCase().indexOf (marker); at >= 0)
                {
                    auto rest = message.substring (at + juce::String (marker).length()).trim();
                    if (auto cut = rest.indexOfAnyOf (".,;\n"); cut > 0) rest = rest.substring (0, cut);
                    if (rest.isNotEmpty() && ! styleText.containsIgnoreCase (rest)) styleText << (styleText.isEmpty() ? "" : ", ") << rest;
                    break;
                }
            if (styleText.isEmpty() && hasAny (n, { "again", "another" })) styleText = mem->lastRemixStyle;
            if (styleText.isEmpty())
            {
                say ("What style should the remix be? Say it like \"remix it as UK drill\", \"remix it into a lo-fi jazz version\" or \"remix it as an afrobeats banger\".");
                return;
            }
            bool loose = hasAny (n, { "again", "another" }) && mem->lastRemixLoose;
            if (hasAny (n, { "wild", "wilder", "loose", "looser", "crazy", "totally different", "completely different", "reimagine", "free" })) loose = true;
            if (hasAny (n, { "close", "closer", "subtle", "faithful", "keep it close", "similar", "remake", "recreate" })) loose = false;
            mem->lastRemixStyle = styleText;
            mem->lastRemixLoose = loose;
            withClip ([this, styleText, loose, clipArg] (int clip) {
                auto in = clipArg (clip);
                in.getDynamicObject()->setProperty ("style", styleText);
                in.getDynamicObject()->setProperty ("loose", loose);
                const auto r = tool ("remix_sample", in);
                if (r.hasProperty ("error")) say ("I couldn't start the remix: " + r["error"].toString());
                else if ((bool) r["started"])
                    say ("Remixing it as " + styleText + (loose ? " (a free take)" : " (staying close to the original)")
                         + " on the Sk@H music engine. A few minutes on your Mac; it lands on a new track lined up with the original. Say \"cancel\" to stop.");
            }, "Pick the sample to remix (WAV, MP3, AIFF, FLAC).");
            return;
        }

        // Live-style audio tools on the sample
        if (! howQ && hasAny (n, { "warp", "warp it", "lock it to the tempo", "fit it to the tempo", "fit to tempo", "match the tempo", "sync it", "to the grid", "lock it to the grid" }))
        {
            withClip ([this, clipArg] (int clip) {
                const auto r = tool ("warp_clip", clipArg (clip));
                if (r.hasProperty ("error")) say (r["error"].toString() + ".");
                else say ("Warped: " + r["warp_markers"].toString() + " warp markers lock it to " + juce::String ((double) r["tempo"], 0)
                          + " BPM, so it follows tempo changes without changing pitch. Double-click the clip to see them in the audio editor.");
            }, "Pick the sample to warp.");
            return;
        }
        if (! howQ && hasAny (n, { "slice", "slice it", "slice the sample", "chop", "chop it", "chop it up", "chop the sample", "into pads", "to pads", "drum rack" })
            && ! hasAny (n, { "chopped and screwed" }))
        {
            const juce::String per = hasAny (n, { "bar", "bars", "per bar", "every bar" }) ? "bar" : hasAny (n, { "16th", "16ths", "sixteenth" }) ? "16th"
                                   : hasAny (n, { "8th", "8ths", "eighth" }) ? "8th" : hasAny (n, { "beat", "beats", "every beat", "quarter" }) ? "beat" : "transient";
            withClip ([this, per, clipArg] (int clip) {
                auto in = clipArg (clip);
                in.getDynamicObject()->setProperty ("per", per);
                const auto r = tool ("slice_clip", in);
                if (r.hasProperty ("error")) say (r["error"].toString() + ".");
                else say ("Chopped into " + r["slices"].toString() + " slices (" + (per == "transient" ? juce::String ("at each hit") : "one per " + per)
                          + "): a new Drum Rack with one pad per slice from C1, and a pattern under the clip that replays them. Rearrange the notes in the Piano Roll to flip the chops, "
                            "or say \"slice it per bar\" / \"per beat\" for other chops.");
            }, "Pick the sample to chop.");
            return;
        }
        if (! howQ && hasAny (n, { "to midi", "into midi", "convert to midi", "audio to midi", "get the notes", "extract the melody", "extract the chords", "extract the drums",
                                   "melody to midi", "chords to midi", "drums to midi", "transcribe" }))
        {
            const juce::String what = hasAny (n, { "drum", "drums" }) ? "drums" : hasAny (n, { "chord", "chords", "harmony" }) ? "harmony" : hasAny (n, { "bass", "808" }) ? "bass" : "melody";
            withClip ([this, what, clipArg] (int clip) {
                auto in = clipArg (clip);
                in.getDynamicObject()->setProperty ("what", what);
                const auto r = tool ("audio_to_midi", in);
                if (r.hasProperty ("error")) say (r["error"].toString() + ".");
                else say ("Converting the " + what + " to MIDI (progress window). The notes land in a new pattern on a new track under the clip; put any instrument on its channel.");
            }, "Pick the audio to convert to MIDI.");
            return;
        }
        if (! howQ && hasAny (n, { "stems", "split it", "split the sample", "separate", "isolate", "acapella", "a cappella", "accapella", "vocals only", "remove vocals", "instrumental version" }))
        {
            withClip ([this, clipArg] (int clip) {
                const auto r = tool ("split_stems", clipArg (clip));
                if (r.hasProperty ("error")) say (r["error"].toString() + ".");
                else say ("The stem window is open: pick the stems and click Extract. Drums, bass, instruments and vocals land on new tracks under the clip (the model downloads once the first time).");
            }, "Pick the audio to split into stems.");
            return;
        }

        // Ableton-style Session view
        if (! howQ && hasAny (n, { "session view", "session mode", "clip grid", "clip launcher", "perform it", "perform live", "live mode", "ableton view", "scenes", "show the scenes" })
            && ! hasAny (n, { "launch scene", "play scene", "scene 1", "scene 2", "scene 3", "scene 4", "scene 5", "scene 6", "scene 7", "scene 8" }))
        {
            const auto r = tool ("session_grid", obj ({}));
            if (r.hasProperty ("error")) say (r["error"].toString() + ".");
            else say ("Here's your Session view: " + r["scenes"].toString() + " scenes (one per section), " + r["clips"].toString()
                      + " clips. Click a scene's play button, or say \"launch scene 2\", to play sections live in time; \"stop clips\" stops them and \"back to arrangement\" gives the Playlist back."
                      + ((bool) r["grid_shown"] ? juce::String() : juce::String ("\n(Switch the layout to Clip-launch in the toolbar to see the grid.)")));
            return;
        }
        if (! howQ && hasAny (n, { "launch scene", "play scene", "scene" }))
        {
            juce::StringArray t;
            t.addTokens (n, " ", "");
            t.removeEmptyStrings();
            int scene = -1;
            for (int i = 0; i + 1 < t.size(); ++i)
                if (t[i] == "scene" && t[i + 1].containsOnly ("0123456789") && t[i + 1].isNotEmpty()) scene = t[i + 1].getIntValue() - 1;
            if (scene >= 0)
            {
                const auto r = tool ("launch_scene", obj ({ { "scene", scene } }));
                if (r.hasProperty ("error")) say (r["error"].toString() + ".");
                else say ("Scene " + juce::String (scene + 1) + " launches on the next bar.");
                return;
            }
        }
        if (! howQ && hasAny (n, { "stop clips", "stop the clips", "stop all clips", "stop scenes" }))
        {
            tool ("stop_clips", obj ({}));
            say ("Stopping the clips on the next bar.");
            return;
        }
        if (! howQ && hasAny (n, { "back to arrangement", "back to the arrangement", "back to playlist", "back to the playlist" }))
        {
            tool ("back_to_arrangement", obj ({}));
            say ("The Playlist plays again.");
            return;
        }
    }

    // flip a sample
    if (hasAny (n, { "flip", "remake", "recreate", "re create", "upload", "sample flip" })
        && ! (m.flipped && hasAny (n, { "make it", "as" }) && findStyle (n).isNotEmpty()))
    {
        if (startFlip == nullptr)
        {
            say ("Flipping samples isn't available here.");
            return;
        }
        const bool onPlaylist = hasAny (n, { "this", "playlist", "the sample", "my sample", "that sample", "the clip", "this clip" });
        const bool quick = hasAny (n, { "quick", "quick flip", "without stems", "no stems", "fast flip", "skip stems", "skip the stems" });
        m.flipRunning = true;
        say ((onPlaylist ? juce::String ("Let's flip it. I'll take the last audio clip on your Playlist.") : juce::String ("Let's flip a sample. Pick an audio file (WAV, MP3, AIFF, FLAC)."))
             + (quick ? " Quick mode: I'll convert the whole mix without splitting it into stems." : " I'll find its tempo, split it into stems, then turn each stem into MIDI."));
        startFlip (! onPlaylist, ! quick);
        return;
    }

    // Sk@H Studio (0.9): "extend my song by a minute", "redo the chorus of my song", "make the second verse again"
    if (! hasAny (n, { "how do i", "how to", "how can i", "where is", "where do i", "what is" }))
    {
        const bool songWord = hasAny (n, { "song", "track", "it" });
        const bool longer = hasAny (n, { "extend my song", "extend the song", "extend it", "extend this song", "make the song longer", "make my song longer", "continue the song", "continue my song" });
        const bool again = hasAny (n, { "redo", "replace", "remake", "again", "new take of" }) && hasAny (n, { "chorus", "verse", "bridge", "intro", "outro", "hook" }) && songWord
                           && ! hasAny (n, { "pattern", "beat", "drums", "melody" });
        if (longer || again)
        {
            juce::var in = obj ({});
            if (longer)
            {
                for (int i = 0; i + 1 < tokens.size(); ++i)
                    if (tokens[i].containsOnly ("0123456789") && tokens[i].isNotEmpty())
                        in.getDynamicObject()->setProperty ("seconds", tokens[i].getDoubleValue() * (tokens[i + 1].startsWith ("min") ? 60.0 : 1.0));
                if (hasAny (n, { "a minute", "one minute" })) in.getDynamicObject()->setProperty ("seconds", 60.0);
            }
            else
                for (auto part : { "chorus", "verse", "bridge", "intro", "outro", "hook" })
                    if (has (n, part))
                    {
                        const auto number = hasAny (n, { "second verse", "verse 2", "second chorus", "chorus 2", "verse two" }) ? " 2" : hasAny (n, { "third verse", "verse 3" }) ? " 3" : "";
                        in.getDynamicObject()->setProperty ("part", juce::String (part) + number);
                        break;
                    }
            if (auto at = message.toLowerCase().indexOf ("lyrics:"); at >= 0) in.getDynamicObject()->setProperty ("lyrics", message.substring (at + 7).trim());
            const auto r = tool (longer ? "extend_song" : "replace_part", in);
            if (r.hasProperty ("error")) say ("I couldn't do that: " + r["error"].toString());
            else say (r["note"].toString() + ". It takes a few minutes; keep working, or say \"cancel\".");
            return;
        }
    }

    // the Session Drummer and the World instruments (0.8): "add a drummer", "phonk drummer, busier", "add a santoor"
    if (! hasAny (n, { "how do i", "how to", "how can i", "where is", "where do i", "what is" }))
    {
        if (hasAny (n, { "drummer", "another take", "new take" }))
        {
            juce::var args = obj ({});
            auto* a = args.getDynamicObject();
            static const std::pair<const char*, const char*> kits[] { { "boombap", "Boom Bap" }, { "hip hop", "Boom Bap" }, { "west coast", "West Coast" }, { "melodic", "Melodic Trap" }, { "utopia", "Mad World" }, { "travis", "Mad World" },
                { "psychedelic", "Mad World" }, { "rnb", "Space R&B" }, { "toliver", "Space R&B" }, { "80s", "Midnight 80s" }, { "weeknd", "Midnight 80s" }, { "deep house", "Deep House" }, { "tech house", "Tech House" },
                { "afro house", "Afro House" }, { "house", "Deep House" }, { "drill", "Drill" }, { "nav", "Toronto Dark" }, { "huncho", "Toronto Dark" }, { "phonk", "Phonk" }, { "drift", "Phonk" }, { "plugg", "Plugg" }, { "rage", "Rage" }, { "garage", "UK Garage" }, { "amapiano", "Amapiano" },
                { "afro", "Amapiano" }, { "reggaeton", "Reggaeton" }, { "dembow", "Reggaeton" }, { "drum and bass", "Drum & Bass" }, { "dnb", "Drum & Bass" }, { "jungle", "Drum & Bass" }, { "hyperpop", "Hyperpop" },
                { "dhol", "Dhol & Tabla" }, { "tabla", "Dhol & Tabla" }, { "bhangra", "Dhol & Tabla" }, { "daf", "Daf & Tombak" }, { "tombak", "Daf & Tombak" }, { "persian", "Daf & Tombak" }, { "toronto", "Toronto Dark" },
                { "dark", "Toronto Dark" }, { "trap", "Melodic Trap" } };
            for (const auto& [word, kit] : kits)
                if (hasAny (n, { word }) && ! a->hasProperty ("kit"))
                    a->setProperty ("kit", kit);
            if (hasAny (n, { "busy", "busier", "complex", "crazy", "more hits" })) a->setProperty ("complexity", 0.85);
            if (hasAny (n, { "simple", "simpler", "minimal", "less" })) a->setProperty ("complexity", 0.2);
            if (hasAny (n, { "hard", "harder", "loud", "heavy" })) a->setProperty ("intensity", 0.95);
            if (hasAny (n, { "soft", "softer", "gentle", "quiet" })) a->setProperty ("intensity", 0.35);
            if (hasAny (n, { "swing", "swung", "bounce" })) a->setProperty ("swing", 0.5);
            if (hasAny (n, { "fills", "more fills", "with fills" })) a->setProperty ("fills", 0.9);
            if (hasAny (n, { "no fills", "without fills" })) a->setProperty ("fills", 0.0);
            if (hasAny (n, { "take", "again", "different" })) a->setProperty ("new_take", true);
            const auto r = tool ("session_drummer", args);
            if (r.hasProperty ("error")) say ("I couldn't get the drummer in: " + r["error"].toString());
            else say ("The Session Drummer is on channel " + r["channel"].toString() + ": " + r["kit"].toString() + ", " + r["bars"].toString() + " bars. "
                      "Say \"busier drummer\", \"softer drummer\" or \"another take\", or open the channel to pick a kit.");
            return;
        }
        static const std::pair<const char*, const char*> worlds[] { { "santoor", "Santoor" }, { "santur", "Santoor" }, { "setar", "Setar" }, { "oud", "Oud" }, { "rubab", "Rubab" }, { "rabab", "Rubab" }, { "saz", "Saz" },
            { "baglama", "Saz" }, { "tumbi", "Tumbi" }, { "kora", "Kora" }, { "koto", "Koto" }, { "kamancheh", "Kamancheh" }, { "ney", "Ney" }, { "duduk", "Duduk" }, { "bansuri", "Bansuri" }, { "harmonium", "Harmonium" },
            { "tanpura", "Tanpura" }, { "tambura", "Tanpura" }, { "throat singing", "Throat Drone" }, { "erhu", "Erhu" } };
        if (hasAny (n, { "add", "give me", "put", "bring", "load", "use", "want" }) && ! hasAny (n, { "beat", "song" }))
            for (const auto& [word, instrument] : worlds)
                if (hasAny (n, { word }))
                {
                    const auto r = tool ("world_instrument", obj ({ { "instrument", instrument } }));
                    if (r.hasProperty ("error")) say ("I couldn't add it: " + r["error"].toString());
                    else say (juce::String ("Your ") + instrument + " is on channel " + r["channel"].toString() + ". It sounds best around " + r["good_note"].toString() + ". Play it from your keyboard, or open the Piano Roll (F7).");
                    return;
                }
    }

    // vocals, mastering and the key (Sk@H AutoPitch, vocal chains, Master it)
    {
        const bool howQ = hasAny (n, { "how do i", "how to", "how can i", "where is", "where do i" });
        const bool wantsTune = hasAny (n, { "autotune", "auto tune", "autopitch", "auto pitch", "tune my", "tune the vocal", "tune vocals", "tune my vocal",
                                            "pitch correct", "pitch correction", "robot voice", "robotic", "t pain", "harmony on", "harmonies", "harmonise",
                                            "harmonize", "double my vocal", "duet" });
        // 0.7.3, Sk@H Vocal Studio: say how the vocal should sound, in your own words ("make my vocal wavey like Nav")
        const bool vocalWord = hasAny (n, { "vocal", "vocals", "voice", "vox", "my hook", "the hook", "adlib", "adlibs" })
                               && ! hasAny (n, { "beat", "song", "plan", "instrumental", "track with", "intro", "outro" });
        const bool wantsStyle = vocalWord && hasAny (n, { "wavey", "wavy", "melodic", "dark", "moody", "cloud", "cloudy", "airy", "falsetto", "breathy",
                                                          "double", "doubled", "stack", "adlib", "adlibs", "echo", "nav", "don toliver", "toliver",
                                                          "weeknd", "the weeknd", "xo", "huncho", "travis", "toronto", "spacey", "spacy", "ethereal", "zayn", "future", "carti", "drake", "gospel", "choir", "slowed", "80s",
                                                          "soulful", "silky", "silk", "psychedelic", "utopia", "melodic rap", "harmony stack", "harmonies", "gunna", "lil baby", "tuned" });
        const bool wantsChain = wantsStyle
                                || hasAny (n, { "vocal chain", "vocal preset", "vocal mix", "mix my vocal", "mix the vocal", "mix vocals", "rap vocal",
                                                "trap vocal", "rnb vocal", "r and b vocal", "lofi vocal", "lo fi vocal", "clean vocal", "clear vocal" });
        const bool wantsMaster = hasAny (n, { "master it", "master the beat", "master the song", "master my", "mastering", "master this",
                                              "make it louder", "make it loud", "louder overall", "loudness" });
        const bool wantsKey = hasAny (n, { "what key", "which key", "detect the key", "detect key", "find the key", "key is my", "key of my", "key of the" });
        if (! howQ && wantsKey && ! wantsTune && ! wantsChain)
        {
            const auto r = tool ("detect_key", obj ({}));
            if (r["key"].toString() == "unknown") say ("There are no melodic notes yet, so there's no key to read. Make a beat or write a melody first.");
            else say ("Your beat sounds like " + r["key"].toString() + ". AutoPitch will tune to it.");
            return;
        }
        if (! howQ && wantsMaster && ! wantsTune && ! wantsChain)
        {
            const auto style = hasAny (n, { "warm", "warmer", "full" }) ? "warm" : hasAny (n, { "balanced", "clean", "even", "subtle", "light" }) ? "balanced" : "loud";
            const auto r = tool ("master_it", obj ({ { "style", style } }));
            if (r.hasProperty ("error")) say ("I couldn't master it: " + r["error"].toString());
            else say (juce::String ("Mastered (") + style + "): a glue compressor and a limiter into -0.3 dB on the master. "
                      "Say \"master it warm\" or \"master it balanced\" for another flavour, or undo to take it off.");
            return;
        }
        if (! howQ && (wantsTune || wantsChain))
        {
            // which mixer track: "track 3" / "insert 3" / "mixer 3", else the channel named like a vocal
            int track = -1;
            for (int i = 0; i + 1 < tokens.size(); ++i)
                if ((tokens[i] == "track" || tokens[i] == "insert" || tokens[i] == "mixer" || tokens[i] == "channel") && tokens[i + 1].containsOnly ("0123456789")
                    && tokens[i + 1].isNotEmpty())
                {
                    const auto num = tokens[i + 1].getIntValue();
                    if (tokens[i] == "channel")
                    {
                        const auto chans = tool ("get_session", obj ({}))["channels"];
                        if (const auto* a = chans.getArray(); a != nullptr && num >= 1 && num <= a->size()) track = (int) (*a)[num - 1]["mixer_track"];
                    }
                    else
                        track = num;
                }
            if (track < 0)
                if (const auto session = tool ("get_session", obj ({})); const auto* a = session["channels"].getArray()) // (0.7.3: kept alive while read)
                    for (const auto& c : *a)
                    {
                        const auto nm = c["name"].toString().toLowerCase();
                        if (nm.contains ("vocal") || nm.contains ("vox") || nm.contains ("voice") || nm.contains ("verse") || nm.contains ("hook")
                            || nm.contains ("rec") || nm.contains ("adlib") || nm.contains ("mic"))
                        {
                            track = (int) c["mixer_track"];
                            break;
                        }
                    }
            if (track <= 0)
            {
                say ("Which mixer track is your vocal on? Say it like \"autotune track 3\" (the insert number at the top of its mixer strip), "
                     "or name the vocal's channel \"Vocal\" and I'll find it.");
                return;
            }
            int root = -1, minorFlag = -1;
            juce::var args = obj ({ { "mixer_track", track } });
            if (readKey (n, root, minorFlag) && root >= 0)
            {
                static const char* const names[12] { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
                args.getDynamicObject()->setProperty ("key", names[root]);
                args.getDynamicObject()->setProperty ("scale", minorFlag == 1 ? "minor" : "major");
            }
            juce::var r;
            juce::String what;
            if (wantsChain && ! hasAny (n, { "autotune", "auto tune", "autopitch", "pitch correct", "robot", "harmon" }))
            {
                const auto preset = hasAny (n, { "adlib", "adlibs" }) ? "Adlib Echo"
                                    : hasAny (n, { "double", "doubled", "stack", "hook" }) && ! hasAny (n, { "wavey", "wavy", "dark", "cloud", "airy" }) ? "Hook Double"
                                    : hasAny (n, { "cloud", "cloudy", "spacey", "spacy", "ethereal" }) ? "Cloud Vocal"
                                    // 0.9: an artist's kind of vocal
                                    : hasAny (n, { "80s" }) ? "80s Night Vocal"
                                    : hasAny (n, { "weeknd", "the weeknd", "xo", "falsetto" }) ? "Night Falsetto"
                                    : hasAny (n, { "zayn", "silk", "silky", "soulful" }) ? "Silk Runs"
                                    : hasAny (n, { "nav" }) ? "Icy Melodic"
                                    : hasAny (n, { "huncho" }) ? "Low Haze Vocal"
                                    : hasAny (n, { "travis", "utopia", "psychedelic" }) ? "Psychedelic Rap"
                                    : hasAny (n, { "don toliver", "toliver" }) ? "Space Croon"
                                    : hasAny (n, { "future", "gunna", "lil baby", "melodic rap" }) ? "Melodic Rap"
                                    : hasAny (n, { "carti" }) ? "Baby Voice"
                                    : hasAny (n, { "gospel", "choir", "harmony stack", "harmonies" }) ? "Gospel Stack"
                                    : hasAny (n, { "slowed" }) ? "Slowed Vocal"
                                    : hasAny (n, { "airy", "breathy" }) ? "Airy Falsetto"
                                    : hasAny (n, { "dark", "moody", "toronto", "drake" }) ? "Dark Toronto"
                                    : hasAny (n, { "wavey", "wavy", "melodic" }) ? "Wavey Melodic"
                                    : hasAny (n, { "trap" }) ? "Trap Vocal" : hasAny (n, { "rnb", "r and b", "smooth" }) ? "R&B Vocal"
                                    : hasAny (n, { "lofi", "lo fi" }) ? "Lo-fi Vocal" : hasAny (n, { "clean", "clear" }) ? "Clear Voice" : "Rap Vocal";
                args.getDynamicObject()->setProperty ("preset", preset);
                r = tool ("vocal_preset", args);
                what = preset;
            }
            else
            {
                const auto style = hasAny (n, { "robot", "robotic" }) ? "robot" : hasAny (n, { "harmony", "harmonies", "harmonise", "harmonize" }) ? "harmony"
                                   : hasAny (n, { "duet", "double", "doubled" }) ? "duet"
                                   : hasAny (n, { "hard", "heavy", "snap", "rap", "trap", "t pain", "strong" }) ? "hard"
                                   : hasAny (n, { "natural", "soft", "subtle", "gentle", "light" }) ? "natural" : "classic";
                args.getDynamicObject()->setProperty ("style", style);
                r = tool ("autopitch", args);
                what = juce::String ("AutoPitch ") + style;
            }
            if (r.hasProperty ("error"))
                say ("I couldn't do that: " + r["error"].toString());
            else
                say ("Loaded " + what + " on mixer track " + juce::String (track)
                     + (r.hasProperty ("tuned_to") ? ", tuned to " + r["tuned_to"].toString() : juce::String())
                     + ". Try \"hard autotune\", \"robot voice\", \"harmony\" or \"R&B vocal\" for other sounds.");
            return;
        }
    }

    // how-to questions
    const bool question = message.containsChar ('?') || hasAny (n, { "how", "how do i", "how to", "where", "where is", "what is", "whats", "explain", "show me how", "teach me" });
    const auto answer = howToAnswer (message);
    const auto namedStyle = findStyle (n);
    if (question && answer.isNotEmpty() && ! (wantsBuild (n) && namedStyle.isNotEmpty()))
    {
        say (answer);
        return;
    }

    // remix a flipped sample
    if (m.flipped && (m.context == "flip" || hasAny (n, { "sample", "flip", "remake", "original" })))
    {
        auto& f = m.flip;
        bool did = false;
        if (hasAny (n, { "unmute the sample", "hear the original", "unmute the original", "unmute original", "original back", "play the original" }))
        {
            for (auto c : f.audioChannels)
                queue ("Unmuting the sample", [this, c] { tool ("mix", obj ({ { "channel", c }, { "muted", false } })); });
            say ("The original sample and its stems are back on. Say \"mute the original\" to hear only the remake.");
            did = true;
        }
        else if (hasAny (n, { "mute the sample", "mute the original", "mute original", "only the remake", "just the remake" }))
        {
            for (auto c : f.audioChannels)
                queue ("Muting the sample", [this, c] { tool ("mix", obj ({ { "channel", c }, { "muted", true } })); });
            say ("Muted the original. You're hearing only the remake.");
            did = true;
        }
        // transpose: "up 2", "down 3 semitones", "in F minor"
        int shift = 0;
        {
            for (int i = 0; i < tokens.size(); ++i)
                if ((tokens[i] == "up" || tokens[i] == "down") && tokens[i + 1].containsOnly ("0123456789") && tokens[i + 1].isNotEmpty())
                    shift = tokens[i + 1].getIntValue() * (tokens[i] == "up" ? 1 : -1);
            if (shift == 0 && hasAny (n, { "octave up", "up an octave" })) shift = 12;
            if (shift == 0 && hasAny (n, { "octave down", "down an octave" })) shift = -12;
            int newRoot = -1, minorFlag = -1;
            if (shift == 0 && f.keyRoot >= 0 && readKey (n, newRoot, minorFlag))
            {
                shift = ((newRoot - f.keyRoot) % 12 + 12) % 12;
                if (shift > 6) shift -= 12;
            }
        }
        if (shift != 0)
        {
            const auto amount = shift;
            for (const auto& [part, channel] : f.parts)
            {
                if (part.startsWith ("drums")) continue;
                for (auto pattern : f.patterns)
                    queue ("Transposing the " + part, [this, pattern, channel = channel, amount] {
                        const auto notes = tool ("get_notes", obj ({ { "pattern", pattern }, { "channel", channel } }))["notes"];
                        if (! notes.isArray() || notes.size() == 0) return;
                        juce::Array<juce::var> moved;
                        for (const auto& nn : *notes.getArray())
                        {
                            const auto key = music::parseNote (nn["note"].toString());
                            if (! key) continue;
                            moved.add (obj ({ { "note", juce::jlimit (0, 127, *key + amount) }, { "start", nn["start"] }, { "length", nn["length"] },
                                              { "velocity", nn["velocity"] }, { "slide", nn["slide"] } }));
                        }
                        tool ("write_notes", obj ({ { "pattern", pattern }, { "channel", channel }, { "notes", moved }, { "mode", "replace" } }));
                    });
            }
            if (f.keyRoot >= 0)
            {
                f.keyRoot = ((f.keyRoot + amount) % 12 + 12) % 12;
                f.key = juce::String (pcName (f.keyRoot, sharpKey (f.keyRoot, f.keyMinor))) + (f.keyMinor ? " minor" : " major");
            }
            for (auto c : f.audioChannels)
                queue ({}, [this, c] { tool ("mix", obj ({ { "channel", c }, { "muted", true } })); });
            say (juce::String ("Moved the remake ") + (amount > 0 ? "up " : "down ") + juce::String (std::abs (amount)) + " semitone" + (std::abs (amount) == 1 ? "" : "s")
                 + (f.key.isNotEmpty() ? ", now in " + f.key : juce::String()) + ". The original audio is muted since it can't follow.");
            did = true;
        }
        const auto remixStyle = namedStyle;
        if (remixStyle.isNotEmpty() || hasAny (n, { "new drums", "different drums", "redo the drums", "my drums", "your drums" }))
        {
            // new drums in a style, over the flip; the flip's own drums go quiet
            const auto& st = styleById (remixStyle.isNotEmpty() ? remixStyle : m.spec.style);
            m.spec.style = st.id;
            ++m.spec.drumSeed;
            const auto bars = juce::jlimit (4, 64, (int) std::ceil (f.bars / 4.0) * 4);
            const auto styleId = juce::String (st.id);
            queue ("Loading drums", [this] {
                if (! mem->catalogLoaded)
                {
                    const auto all = tool ("find_instruments", obj ({ { "query", "" } }))["instruments"];
                    if (const auto* list = all.getArray())
                        for (const auto& e : *list) mem->catalog[e["name"].toString().toLowerCase()] = e["instrument_id"].toString();
                    mem->catalogLoaded = true;
                }
            });
            const juce::StringArray drumRoles { "kick", st.backbeat, "hats" };
            for (const auto& role : drumRoles)
                queue ("Adding " + role, [this, role] {
                    if (channelFor ("remix " + role) >= 0) return;
                    const auto id = instrumentIdFor ({ role == "hats" ? "Hat" : role.substring (0, 1).toUpperCase() + role.substring (1) });
                    if (id.isEmpty()) return;
                    const auto r = tool ("add_instrument", obj ({ { "instrument_id", id }, { "name", "Sk@H " + role } }));
                    if (r.hasProperty ("channel")) mem->channels["remix " + role] = (int) r["channel"];
                });
            queue ("Programming " + juce::String (st.name) + " drums", [this, bars, styleId] {
                const auto& s = styleById (styleId);
                Composer c { s, mem->spec, 0, s.scale, {} };
                const auto pattern = (int) tool ("new_pattern", obj ({ { "name", juce::String ("Sk@H ") + s.name + " drums" }, { "bars", bars } }))["pattern"];
                auto drums = [&] (const juce::String& role, const juce::String& stepsText, double velocity) {
                    const auto ch = channelFor ("remix " + role);
                    if (ch < 0 || stepsText.isEmpty()) return;
                    tool ("write_drums", obj ({ { "pattern", pattern }, { "channel", ch }, { "steps", stepsText }, { "bars", bars }, { "velocity", velocity }, { "mode", "replace" } }));
                };
                drums ("kick", c.kickSteps(), s.drumLevel);
                drums (s.backbeat, c.backbeatSteps(), 0.9 * s.drumLevel);
                drums ("hats", c.hatSteps (mem->spec.hatDensity), 0.65 * s.drumLevel);
                for (const auto& [part, channel] : mem->flip.parts)
                    if (part.startsWith ("drums")) tool ("mix", obj ({ { "channel", channel }, { "muted", true } }));
                tool ("arrange", obj ({ { "clips", juce::Array<juce::var> { obj ({ { "pattern", pattern }, { "start_bar", 0 }, { "bars", bars }, { "track", 30 } }) } } }));
                tool ("play", obj ({ { "what", "song" } }));
            });
            say ("Swapped in " + juce::String (st.name) + " drums under your flip (the flip's own drums are muted, unmute them in the Channel Rack anytime). "
                 + (std::abs (f.bpm - st.bpm) > 12 && f.bpm > 0 ? "Tip: " + juce::String (st.name) + " usually sits around " + juce::String (st.bpm) + " BPM; say \"tempo " + juce::String (st.bpm) + "\" to try it." : juce::String()));
            did = true;
        }
        if (const auto bpm = readTempo (n); bpm && ! did)
        {
            queue ("Setting the tempo", [this, v = *bpm] { tool ("set_tempo", obj ({ { "bpm", v } })); });
            for (auto c : f.audioChannels)
                queue ({}, [this, c] { tool ("mix", obj ({ { "channel", c }, { "muted", true } })); });
            say ("Tempo set to " + juce::String ((int) *bpm) + " BPM. The remade parts follow it; the original audio is muted since it doesn't stretch.");
            did = true;
        }
        if (did) return;
    }

    // answers to my questions
    if (m.pending)
    {
        Spec s = m.pendingSpec;
        const auto style = findStyle (n);
        bool gaveDetails = false;
        if (style.isNotEmpty()) { s.style = style; gaveDetails = true; }
        if (const auto artist = findArtist (n); artist.isNotEmpty()) s.artist = artist;
        const auto moodsBefore = s.moods.size();
        readMoods (n, s);
        if (s.moods.size() != moodsBefore) gaveDetails = true;
        Spec sounds;
        readSounds (n, sounds);
        if (sounds.chordSound.isNotEmpty()) { s.chordSound = sounds.chordSound; gaveDetails = true; }
        if (sounds.melodySound.isNotEmpty()) { s.melodySound = sounds.melodySound; gaveDetails = true; }
        if (sounds.noMelody) s.noMelody = true;
        if (const auto bpm = readTempo (n)) { s.bpm = *bpm; gaveDetails = true; }
        int root = -1, minorFlag = -1;
        if (readKey (n, root, minorFlag)) { s.root = root; if (minorFlag >= 0) s.scale = minorFlag ? minor : major; gaveDetails = true; }
        if (gaveDetails || isYes (n))
        {
            if (hasAny (n, { "surprise", "surprise me", "random", "anything" }))
            {
                juce::Random r;
                s.style = styles()[(std::size_t) r.nextInt ((int) styles().size())].id;
                s.chordSound = s.melodySound = {};
                s.moods.clear();
                s.bpm = 0.0;
                s.seed = r.nextInt (10000);
            }
            m.pending = false;
            m.spec = s;
            build (true);
            return;
        }
    }

    // a clearly new beat ("make me a drill beat at 145") is a new beat, even with one built already (not an edit of it)
    if (m.built && hasAny (n, { "make a", "make me a", "give me a", "cook up a", "cook me a", "build me a", "build a", "create a", "produce a", "new beat",
                                "another beat", "make another", "make one more", "i want a", "i need a", "lets make a", "can you make a" })
        && hasAny (n, { "beat", "beats", "track", "instrumental", "typebeat", "riddim", "loop", "banger" })
        && ! hasAny (n, { "from my sample", "from this sample", "from the sample", "around", "out of this", "out of my", "out of it", "with this sample", "with my sample" }))
    {
        const auto st = findStyle (n);
        const auto before = m.spec;
        m.spec = specFromMessage (n, st.isNotEmpty() ? st : juce::String (before.style));
        if (st.isEmpty() && m.spec.moods.isEmpty()) m.spec.moods = before.moods;
        build (true);
        return;
    }

    // 1.7: the hats and the 808 of a beat Sk@H didn't make (a project that was opened, a demo, an .flp)
    if (! m.built && ! hasAny (n, { "make a", "make me", "beat with" }))
    {
        const auto rolls = hasAny (n, { "hat rolls", "hihat rolls", "hi hat rolls", "roll the hats", "add rolls", "more rolls" });
        const auto glide = ! rolls && hasAny (n, { "slide", "slides", "glide", "glides" }) && hasAny (n, { "808", "808s", "bass", "sub" });
        if (rolls || glide)
        {
            const auto done = tool (rolls ? "roll_hats" : "slide_bass", obj ({}));
            if (done.hasProperty ("changed"))
                say (rolls ? "Done: rolls on the hats at the end of every second bar. Undo takes them back." : "Done: the 808 glides up at the end of every second bar. Undo takes it back.");
            else
                say (done["error"].toString().isNotEmpty() ? done["error"].toString() + "." : juce::String (rolls ? "I don't find hats to roll in this project." : "I don't find an 808 to glide in this project."));
            return;
        }
    }

    // edits of the beat
    if (m.built)
    {
        auto& s = m.spec;
        juce::StringArray roles;
        juce::StringArray said;
        bool did = false;
        auto roleOf = [&] () -> juce::StringArray {
            juce::StringArray r;
            if (hasAny (n, { "kick", "kicks" })) r.add ("kick");
            if (hasAny (n, { "snare", "snares", "clap", "claps" })) r.add (styleById (s.style).backbeat);
            if (hasAny (n, { "hat", "hats", "hihat", "hihats" })) r.add ("hats");
            if (hasAny (n, { "open hat", "open hats" })) r.add ("openhat");
            if (hasAny (n, { "perc", "percs", "percussion", "rim", "rims", "shaker" })) { r.add ("perc"); r.add ("hats"); }
            if (hasAny (n, { "808", "808s", "bass", "sub" })) r.add ("bass");
            if (hasAny (n, { "chords", "chord", "piano", "keys", "pad", "pads", "strings", "rhodes", "organ", "guitar" })) r.add ("chords");
            if (hasAny (n, { "melody", "lead", "bell", "bells", "flute", "synth", "pluck", "cowbell", "supersaw", "top line", "topline" })) r.add ("melody");
            if (hasAny (n, { "drums", "drum" })) { r.add ("kick"); r.add (styleById (s.style).backbeat); r.add ("hats"); }
            r.removeDuplicates (false);
            return r;
        };
        const auto named = roleOf();

        if (hasAny (n, { "another one", "another", "new beat", "different beat", "start over", "again", "next one", "try again", "redo it", "one more" })
            && ! hasAny (n, { "chords", "melody", "drums", "808", "bass", "hats" }))
        {
            const auto style = findStyle (n);
            if (style.isNotEmpty() && style != s.style)
            {
                const auto before = m.spec;
                m.spec = specFromMessage (n, style);
                if (before.around >= 0) // (a beat around a sample stays around it: its tempo and key)
                {
                    m.spec.around = before.around;
                    m.spec.bpm = before.bpm;
                    m.spec.root = before.root;
                    m.spec.scale = before.scale;
                    m.spec.noChords = before.noChords && ! hasAny (n, { "chords" });
                    m.spec.noMelody = true;
                }
                build (true);
                return;
            }
            s.seed += 7;
            s.drumSeed += 1;
            s.chordSeed += 1;
            s.melodySeed += 1;
            if (s.around < 0) s.root = -1; // (around a sample: its key stays)
            build (false);
            return;
        }
        // a different style named: a fresh beat in it
        if (const auto style = findStyle (n); style.isNotEmpty() && style != s.style && (wantsBuild (n) || hasAny (n, { "make it", "switch to", "turn it into", "change it to" })))
        {
            // a new beat in that style (what the message says, nothing carried over but the key when it isn't named)
            auto fresh = specFromMessage (n, style);
            if (fresh.root < 0 && hasAny (n, { "make it", "switch to", "turn it into", "change it to" }))
            {
                fresh.root = s.root; // (the key note; the scale follows the new style and mood)
            }
            if (s.around >= 0) // (a beat around a sample stays around it: its tempo and key)
            {
                fresh.around = s.around;
                fresh.bpm = s.bpm;
                fresh.root = s.root;
                fresh.scale = s.scale;
                fresh.noChords = s.noChords && ! hasAny (n, { "chords" });
                fresh.noMelody = true;
            }
            m.spec = fresh;
            build (true);
            return;
        }
        if (const auto bpm = readTempo (n))
        {
            s.bpm = *bpm;
            queue ("Setting the tempo", [this, v = *bpm] { tool ("set_tempo", obj ({ { "bpm", v } })); });
            said.add ("tempo is " + juce::String ((int) *bpm) + " BPM");
            did = true;
        }
        else if (hasAny (n, { "faster", "speed it up", "speed up", "more energy", "quicker" }) && ! hasAny (n, { "hats", "hat", "hihat", "hihats", "hi hat", "hi hats", "rolls" })) // (1.2: "the hats faster" is the hats)
        {
            s.bpm = juce::jlimit (50.0, 220.0, (s.bpm > 0 ? s.bpm : styleById (s.style).bpm) + 8.0);
            queue ("Speeding up", [this, v = s.bpm] { tool ("set_tempo", obj ({ { "bpm", v } })); });
            said.add ("sped it up to " + juce::String ((int) s.bpm) + " BPM");
            did = true;
        }
        else if (hasAny (n, { "slower", "slow it down", "slow down", "less fast" }))
        {
            s.bpm = juce::jlimit (50.0, 220.0, (s.bpm > 0 ? s.bpm : styleById (s.style).bpm) - 8.0);
            queue ("Slowing down", [this, v = s.bpm] { tool ("set_tempo", obj ({ { "bpm", v } })); });
            said.add ("slowed it to " + juce::String ((int) s.bpm) + " BPM");
            did = true;
        }
        int root = -1, minorFlag = -1;
        if (readKey (n, root, minorFlag))
        {
            s.root = root;
            if (minorFlag >= 0) s.scale = minorFlag ? minor : major;
            roles.addArray ({ "bass", "chords", "melody" });
            said.add ("moved it to " + keyName (root, s.scale >= 0 ? s.scale : styleById (s.style).scale));
            did = true;
        }
        // 1.2: "transpose up 2", "up 3 semitones", "pitch it down 1": the beat's key moves, its parts are written again
        if (root < 0)
        {
            int semis = 0;
            for (int i = 0; i + 1 < tokens.size(); ++i)
                if ((tokens[i] == "up" || tokens[i] == "down") && tokens[i + 1].isNotEmpty() && tokens[i + 1].containsOnly ("0123456789")
                    && hasAny (n, { "transpose", "semitone", "semitones", "key", "pitch", "step", "steps" }))
                    semis = tokens[i + 1].getIntValue() * (tokens[i] == "up" ? 1 : -1);
            if (semis != 0)
            {
                s.root = (((s.root >= 0 ? s.root : 0) + semis) % 12 + 12) % 12;
                roles.addArray ({ "bass", "chords", "melody" });
                said.add ("moved it " + juce::String (semis > 0 ? "up " : "down ") + juce::String (std::abs (semis)) + " to " + keyName (s.root, s.scale >= 0 ? s.scale : styleById (s.style).scale));
                did = true;
            }
        }
        if (hasAny (n, { "darker", "more evil", "scarier", "more sinister", "sadder", "more emotional", "more minor" }))
        {
            s.scale = hasAny (n, { "scarier", "more evil", "more sinister" }) ? harmonicMinor : minor;
            s.moods.removeString ("happy");
            s.moods.addIfNotAlreadyThere (hasAny (n, { "sadder", "more emotional" }) ? "sad" : "dark");
            ++s.chordSeed;
            roles.addArray ({ "bass", "chords", "melody" });
            said.add ("took it darker in " + keyName (s.root >= 0 ? s.root : 9, s.scale));
            did = true;
        }
        else if (hasAny (n, { "happier", "brighter", "more uplifting", "more positive", "major" }))
        {
            s.scale = major;
            s.moods.removeString ("dark");
            s.moods.removeString ("sad");
            s.moods.addIfNotAlreadyThere ("happy");
            ++s.chordSeed;
            roles.addArray ({ "bass", "chords", "melody" });
            said.add ("brightened it up in a major key");
            did = true;
        }
        if (hasAny (n, { "new chords", "different chords", "change the chords", "change chords", "other chords", "new progression", "different progression" }))
        {
            ++s.chordSeed;
            roles.addArray ({ "bass", "chords", "melody" });
            said.add ("wrote new chords (the 808 and melody follow them)");
            did = true;
        }
        if (hasAny (n, { "new melody", "different melody", "change the melody", "change melody", "another melody", "new lead", "redo the melody" }))
        {
            ++s.melodySeed;
            roles.add ("melody");
            said.add ("wrote a new melody");
            did = true;
        }
        // 1.2: "change the piano to a santoor", "swap the bells for a flute", "a harp instead of the melody": the part keeps its
        // notes and plays the new sound
        if (hasAny (n, { "change", "swap", "switch", "replace", "instead of", "turn the", "make the" }) && ! did)
        {
            juce::String newPart = n;
            for (auto w : { " to a ", " to an ", " to the ", " to ", " into a ", " into ", " for a ", " for an ", " with a ", " with " })
                if (n.contains (w)) { newPart = n.fromFirstOccurrenceOf (w, false, false); break; }
            if (n.contains (" instead of ")) newPart = n.upToFirstOccurrenceOf (" instead of ", false, false);
            Spec probe;
            readSounds (" chords " + newPart + " ", probe);
            const auto sound = probe.chordSound.isNotEmpty() ? probe.chordSound : probe.melodySound;
            const auto target = newPart == n ? n : n.replace (newPart, " ");
            const bool melodyPart = hasAny (target, { "melody", "lead", "topline", "top line", "bells", "bell", "pluck" });
            const bool chordPart = hasAny (target, { "chords", "piano", "keys", "pad", "pads", "strings", "rhodes", "guitar" });
            if (sound.isNotEmpty() && (melodyPart || chordPart))
            {
                const auto role = melodyPart && ! chordPart ? juce::String ("melody") : juce::String ("chords");
                (role == "melody" ? s.melodySound : s.chordSound) = sound;
                if (role == "melody") { s.noMelody = false; s.wantMelody = true; }
                roles.add (role);
                said.add ("the " + juce::String (role == "melody" ? "melody plays" : "chords play") + " on " + juce::String (soundById (sound).channelName).toLowerCase() + " now, same notes");
                did = true;
            }
        }
        if (hasAny (n, { "add a melody", "add melody", "add a lead", "put a melody" }))
        {
            s.noMelody = false;
            s.wantMelody = true;
            Spec sounds;
            readSounds (n, sounds);
            if (sounds.melodySound.isNotEmpty()) s.melodySound = sounds.melodySound;
            roles.add ("melody");
            said.add ("added a melody");
            did = true;
        }
        if (hasAny (n, { "new drums", "different drums", "change the drums", "change drums", "new drum pattern", "redo the drums", "new kick pattern" }))
        {
            ++s.drumSeed;
            roles.addArray ({ "kick", styleById (s.style).backbeat, "hats", "openhat", "perc", "bass" });
            said.add ("reprogrammed the drums (the 808 follows the new kick)");
            did = true;
        }
        if (hasAny (n, { "busier", "more hats", "more rolls", "more bounce on the hats", "faster hats", "crazier hats", "hats harder", "more hat rolls",
                         "hats faster", "hat rolls", "hi hat rolls", "hihat rolls", "roll the hats", "add rolls" })) // (1.2: and the ways people say it)
        {
            s.hatDensity = juce::jmin (2, s.hatDensity + 1);
            roles.add ("hats");
            said.add (s.hatDensity == 2 ? "made the hats go crazy with rolls" : "made the hats busier");
            did = true;
        }
        else if (hasAny (n, { "simpler", "less busy", "fewer hats", "calmer hats", "less hats", "simpler hats", "chill the hats" }))
        {
            s.hatDensity = juce::jmax (0, s.hatDensity - 1);
            roles.add ("hats");
            said.add ("simplified the hats");
            did = true;
        }
        if (hasAny (n, { "more slides", "slide", "slides", "glide", "glides", "sliding" }) && named.contains ("bass"))
        {
            ++s.seed;
            roles.add ("bass");
            said.add ("reworked the 808 with more movement");
            did = true;
        }
        if (hasAny (n, { "more swing", "swing", "more bounce", "bouncier", "groovier" }) && ! hasAny (n, { "less swing", "no swing", "straight" }))
        {
            s.swing = juce::jmin (0.6f, (s.swing >= 0 ? s.swing : styleById (s.style).swing) + 0.15f);
            queue ("Adding swing", [this, v = s.swing] { tool ("set_swing", obj ({ { "amount", v } })); });
            said.add ("added swing (" + juce::String (juce::roundToInt (s.swing * 100)) + "%)");
            did = true;
        }
        else if (hasAny (n, { "less swing", "no swing", "straight", "straighter" }))
        {
            s.swing = 0.0f;
            queue ("Straightening the groove", [this] { tool ("set_swing", obj ({ { "amount", 0.0 } })); });
            said.add ("made the groove straight");
            did = true;
        }
        // levels
        const bool up = hasAny (n, { "louder", "turn up", "boost", "more", "hit harder", "harder", "up" });
        const bool down = hasAny (n, { "quieter", "softer", "turn down", "lower", "less", "down", "too loud" });
        const bool muteIt = hasAny (n, { "mute", "remove", "take out", "drop the", "no", "without", "get rid of", "delete" });
        const bool unmute = hasAny (n, { "unmute", "bring back", "put back" });
        if (! named.isEmpty() && (unmute || muteIt || up || down) && roles.isEmpty())
        {
            for (const auto& role : named)
            {
                const auto ch = channelFor (role);
                if (ch < 0) continue;
                if (unmute) queue ("Bringing back the " + role, [this, ch] { tool ("mix", obj ({ { "channel", ch }, { "muted", false } })); });
                else if (muteIt) queue ("Muting the " + role, [this, ch] { tool ("mix", obj ({ { "channel", ch }, { "muted", true } })); });
                else
                {
                    const auto delta = up ? 0.1 : -0.12;
                    queue ("Adjusting the " + role, [this, ch, delta] {
                        const auto session = tool ("get_session", obj ({}));
                        double volume = 0.78;
                        if (const auto* list = session["channels"].getArray())
                            for (const auto& c : *list)
                                if ((int) c["channel"] == ch) volume = (double) c["volume"];
                        tool ("mix", obj ({ { "channel", ch }, { "volume", juce::jlimit (0.05, 1.0, volume + delta) } }));
                    });
                }
            }
            juce::StringArray shown;
            for (const auto& role : named)
                shown.add (role == "bass" ? juce::String (styleById (s.style).bassSound) == "808" ? "808" : "bass" : role == "openhat" ? "open hat" : role);
            said.add (juce::String (unmute ? "brought back" : muteIt ? "muted" : up ? "turned up" : "turned down") + " the " + shown.joinIntoString (" and "));
            did = true;
        }
        if (hasAny (n, { "play", "play it", "let me hear", "lets hear" }) && ! did)
        {
            queue ("Playing", [this] { tool ("play", obj ({ { "what", "song" } })); });
            say ("Playing it from the top.");
            return;
        }
        if (hasAny (n, { "stop", "pause", "shut up" }) && ! did && tokens.size() <= 3)
        {
            queue ("Stopping", [this] { tool ("stop", obj ({})); });
            say ("Stopped.");
            return;
        }
        if (hasAny (n, { "undo", "go back", "revert" }) && ! did)
        {
            queue ("Undoing", [this] { tool ("undo", obj ({ { "steps", 1 } })); });
            say ("Undid the last change. Say \"undo\" again to go further back.");
            return;
        }
        if (did)
        {
            roles.removeDuplicates (false);
            if (! roles.isEmpty())
            {
                renderParts (roles);
                queue ({}, [this] { tool ("play", obj ({ { "what", "song" } })); });
            }
            const auto changes = said.joinIntoString (", ");
            say ("Done: " + changes + ". " + juce::String (juce::Random().nextBool() ? "What next?" : "How's that feel?"));
            return;
        }
    }

    // 0.9: a change to something that isn't there is never a reason to make a new beat
    {
        static const juce::StringArray orders { "put", "change", "swap", "switch", "mute", "unmute", "pan", "turn", "remove", "take", "replace", "add", "set", "lower", "raise", "boost" };
        const auto levels = tokens.size() <= 6 && hasAny (n, { "dry", "louder", "quieter", "db" }); // ("bells dry", "flute down 3 db")
        if ((orders.contains (tokens[0]) || levels) && ! hasAny (n, { "beat", "beats", "song", "track", "instrumental", "typebeat" }))
        {
            if (trying) { notSure = true; return; }
            juce::StringArray names;
            const auto session = tool ("get_session", obj ({}));
            if (const auto* list = session["channels"].getArray())
                for (const auto& c : *list)
                    if (names.size() < 14) names.add (c["name"].toString());
            say (names.isEmpty() ? "There's nothing in the project yet. Tell me a style and I'll start a beat."
                                 : "I don't see that in this project. Your channels are: " + names.joinIntoString (", ") + ". Say it with one of those names.");
            return;
        }
    }

    // a new beat
    const auto style = findStyle (n);
    auto s = specFromMessage (n, style);
    const bool details = style.isNotEmpty() || ! s.moods.isEmpty() || s.chordSound.isNotEmpty() || s.melodySound.isNotEmpty() || s.bpm > 0 || s.root >= 0;
    const bool surprise = hasAny (n, { "surprise me", "surprise", "anything", "random", "you pick", "your choice", "dealers choice" });

    if (surprise)
    {
        juce::Random r;
        s.style = styles()[(std::size_t) r.nextInt ((int) styles().size())].id;
        m.spec = s;
        build (true);
        return;
    }
    if (details)
    {
        // a mood but no style: the closest style
        if (style.isEmpty())
        {
            if (s.moods.contains ("love") || (s.moods.contains ("chill") && s.moods.contains ("sad"))) s.style = "rnb";
            else if (s.moods.contains ("chill")) s.style = "lofi";
            else if (s.moods.contains ("happy")) s.style = s.bpm > 0 && s.bpm < 100 ? "reggaeton" : "afrobeats";
            else if (s.moods.contains ("eerie")) s.style = "drill";
            else s.style = s.bpm >= 118 && s.bpm <= 128 ? "house" : "trap";
        }
        m.spec = s;
        build (true);
        return;
    }
    if (wantsBuild (n))
    {
        if (trying) { notSure = true; return; }
        m.pending = true;
        m.pendingSpec = s;
        m.pendingSpec.style = "trap";
        m.pendingSpec.moods = { "dark" };
        say ("Let's cook. A few quick questions so it comes out right, or just say \"go\" and I'll use my picks:\n"
             "1. Style, or artists it should feel like? (my pick: dark trap, like Metro Boomin)\n"
             "2. Mood and tempo? (my pick: dark, 140 BPM)\n"
             "3. Sounds? (my pick: piano chords, a bell melody, sliding 808s)\n"
             "Tell me what it's for too (rapping, singing, a video) if you want. The more detail, the better it comes out.");
        return;
    }

    if (runAppAction (n)) return;
    if (trying) { notSure = true; return; }
    say ("I didn't catch that one. " + capabilities());
}

// ---- Scattah Studio 0.6: song plans, listening to the mix, teach mode, the app's actions ------------------------------

juce::String LocalBrain::lesson() const
{
    const auto& sty = styleById (mem->spec.style);
    juce::String t;
    t << "Do it yourself (teach mode):\n"
      << "1. F6 opens the Channel Rack: the + at its bottom (or F8) adds an instrument; that's how the Kick, 808 and keys channels got there.\n"
      << "2. Drums: click a channel's step buttons (each is a 16th note). Melodies, chords and the 808: select the channel and press F7 for the Piano Roll, draw with the pencil, right-click deletes.\n"
      << "3. Each section is its own pattern: Patterns menu > New pattern (or the + by the pattern box on the toolbar).\n"
      << "4. F5 Playlist: pick a pattern and click on a track to lay the song out; switch the toolbar from PAT to SONG to hear the whole thing.\n"
      << "5. F9 Mixer: the faders set the balance (kick and 808 loudest, hats under them); the limiter on the Master keeps the peaks safe.\n"
      << "Why it works: " << sty.name << " lives on " << sty.feel << "; the 808 plays the chords' roots, so the low end and the harmony agree.\n"
      << "Try this: mute the hats (the green light on their channel) and bring them back after 4 bars. That drop-out is the oldest trick in the book.";
    return t;
}

bool LocalBrain::runAppAction (const juce::String& n)
{
    static const char* verbs[] = { "open", "show", "hide", "close the", "toggle", "turn on", "turn off", "enable", "disable", "switch to", "go to", "bring up", "start the", "stop the",
                                   "pull up", "take me to", "view", "display", "focus", "maximize", "maximise", "minimize", "minimise", "detach", "dock", "jump to" };
    // 1.7.4: commands that are their own words ("save", "export as mp3", "undo", "zoom in", "metronome on") go in whole
    static const char* whole[] = { "save", "export", "render", "bounce", "undo", "redo", "zoom", "record", "metronome", "tap tempo", "snap", "loop", "import", "duplicate",
                                   "rename", "select all", "deselect", "full screen", "fullscreen", "new pattern", "clone", "quantize", "quantise", "split", "glue", "reverse",
                                   "normalize", "normalise", "fade", "freeze", "consolidate", "arm", "count in", "count-in", "cut", "copy", "paste", "nudge", "center", "centre",
                                   "fit", "reset", "check for updates", "keyboard shortcuts", "shortcuts", "about", "help", "tutorial", "preferences", "settings", "audio settings",
                                   "midi settings", "theme", "night mode", "dark mode", "light mode", "performance mode", "cpu", "tempo", "time signature", "piano roll", "mixer",
                                   "playlist", "channel rack", "browser", "step sequencer", "plugin picker", "command palette" };
    juce::String rest;
    for (auto v : verbs)
        if (n.startsWith (" " + juce::String (v) + " "))
        {
            rest = n.substring ((int) juce::String (v).length() + 2).trim();
            break;
        }
    if (rest.isEmpty() && n.trim().length() <= 48)
        for (auto w : whole)
            if (n.startsWith (" " + juce::String (w) + " ")) { rest = n.trim(); break; }
    for (auto lead : { "the ", "my ", "a " })
        if (rest.startsWith (lead)) rest = rest.substring ((int) std::strlen (lead));
    if (rest.isEmpty() || rest.length() > 48) return false;
    const auto found = tool ("find_action", obj ({ { "query", rest } }));
    const auto* list = found["actions"].getArray();
    if (list == nullptr || list->isEmpty()) return false;
    juce::var pick;
    for (const auto& a : *list)
        if (! a.hasProperty ("available_now")) { pick = a; break; }
    if (pick.isVoid()) pick = (*list)[0];
    {
        // 1.7.4: only a match that shares a real word with the request (so "zoom the kick" doesn't run something unrelated)
        static const char* filler[] = { "the", "a", "an", "my", "to", "on", "off", "in", "out", "of", "for", "it", "this", "that", "all", "and", "as", "up", "down", "with", "window", "panel", "view" };
        const auto label = " " + normalise (pick["name"].toString() + " " + pick["where"].toString() + " " + pick["keys"].toString()).trim() + " ";
        juce::StringArray words; words.addTokens (rest, " ", ""); words.removeEmptyStrings();
        auto shared = 0, meaningful = 0;
        for (const auto& w : words)
        {
            if (std::any_of (std::begin (filler), std::end (filler), [&] (const char* f) { return w == f; })) continue;
            ++meaningful;
            if (label.contains (" " + w + " ") || (w.length() >= 4 && label.contains (" " + w.substring (0, w.length() - 1)))) ++shared;
        }
        if (meaningful > 0 && shared == 0) return false;
    }
    const auto r = tool ("run_action", obj ({ { "id", pick["id"] } }));
    const auto where = pick["where"].toString(), keys = pick["keys"].toString();
    if (r.hasProperty ("error"))
    {
        --mem->errors;
        say ("\"" + pick["name"].toString() + "\" is in " + where + (keys.isNotEmpty() ? " (" + keys + ")" : juce::String()) + ". "
             + (r["error"].toString().contains ("discard") ? "It can throw away work, so I'll leave that one to you." : r["error"].toString() + "."));
        return true;
    }
    say ("Done: " + pick["name"].toString() + (where.isNotEmpty() ? " (" + where + (keys.isNotEmpty() ? ", " + keys : juce::String()) + ")" : juce::String()) + ".");
    return true;
}

bool LocalBrain::handleProducerTools (const juce::String& message, const juce::String& n)
{
    auto& m = *mem;
    juce::ignoreUnused (message);
    const bool howQ = hasAny (n, { "how do i", "how to", "how can i", "where is", "where do i" });

    // teach mode
    if (hasAny (n, { "teach mode", "teaching mode", "teach me as you go", "teach me while you", "explain as you go", "explain what you do", "show me how you do it",
                     "teach me how you", "explain each step" }))
    {
        teach = ! hasAny (n, { "off", "stop", "disable", "no more", "without" });
        if (teachChanged) teachChanged (teach);
        say (teach ? "Teach mode on. After each thing I build I'll show you how to do it by hand, and why it sounds good. Say \"teach mode off\" to stop."
                   : "Teach mode off. Ask \"how do I...\" any time and I'll explain.");
        return true;
    }

    // 0.7.5: A/B and undo against Sk@H's last mix
    if (compareMix != nullptr && hasAny (n, { "a/b", "a b it", "ab it", "compare the mix", "compare mixes", "before and after", "play my mix", "play the old mix", "play my old mix",
                                              "play your mix", "play sk@h's mix", "play skah's mix", "hear the difference", "undo the mix", "undo your mix", "go back to my mix", "switch the mix" }))
    {
        const bool undo = hasAny (n, { "undo", "go back", "my mix", "my old mix", "old mix" }) && ! hasAny (n, { "your mix", "skah", "sk@h" });
        const bool yours = hasAny (n, { "your mix", "skah", "sk@h" });
        const auto r = compareMix (undo ? "before" : yours ? "after" : "toggle");
        if (r.hasProperty ("error")) say ("There's nothing to compare yet: say \"mix it like UK drill\" (or any style) and I'll mix it first.");
        else say ("Now playing " + r["playing"].toString() + ". Say \"A/B\" again to switch" + (undo ? ", or \"play your mix\" for mine." : "."));
        return true;
    }

    // 0.7.5: the mix engineer: "mix it like UK drill", "mix and master it", "fix the mix", "mix it like central cee"
    const bool mixAsk = hasAny (n, { "mix it like", "mix this like", "mix my beat like", "mix the beat like", "mix like", "mix and master", "mix it", "mix this", "mix my beat",
                                     "mix the beat", "mix my song", "mix the song", "mix my track", "mix the track", "fix the mix", "fix my mix", "fix the levels", "engineer it",
                                     "make it sound like a proper", "mix it properly", "clean up the mix", "clean the mix", "professional mix", "pro mix" })
                        && ! hasAny (n, { "check", "feedback", "how does", "rate my", "critique", "review", "remix", "mix it up", "louder", "quieter", "volume", "turn ", "pan " });
    if (mixAsk && ! howQ && mixLike != nullptr)
    {
        if (callbacks.activity) callbacks.activity ("Mixing it");
        waitingAsync = true;
        std::weak_ptr<bool> weak = alive;
        mixLike (message, [this, weak] (juce::var result, juce::String text) {
            if (weak.expired() || ! *weak.lock()) return;
            mem->lastMix = juce::var();
            if (teach && ! result.hasProperty ("error"))
                text << "\n\nHow to do it yourself: open the Mixer (F9). Each part has its own insert now; click a slot named Sk@H to see its knobs. "
                        "High pass everything that isn't kick or 808, cut where two parts fight (the graph shows where), compress the vocal 3-4:1, "
                        "sidechain the 808 to the kick, then a limiter on the master.";
            say (text);
            waitingAsync = false;
            finishTurn();
        });
        return true;
    }

    // listening to the mix
    const bool listen = hasAny (n, { "check my mix", "check the mix", "check my beat", "listen to my mix", "listen to the mix", "listen to it", "listen to my beat",
                                     "listen to this", "how does it sound", "how does my mix sound", "how does the mix sound", "how does my beat sound", "hows my mix",
                                     "how is my mix", "hows the mix", "mix feedback", "feedback on my", "rate my mix", "rate my beat", "analyze my mix", "analyse my mix",
                                     "analyze the mix", "analyse the mix", "analyze mix", "is it too loud", "is my mix", "critique", "review my mix", "check again",
                                     "listen again", "is it mixed", "does it slap" });
    if (listen && ! howQ)
    {
        if (listenMix == nullptr) { say ("I can't listen from here: open Sk@H's window and ask again."); return true; }
        if (callbacks.activity) callbacks.activity ("Listening to the mix");
        waitingAsync = true;
        std::weak_ptr<bool> weak = alive;
        listenMix ([this, weak] (juce::var result, juce::String text) {
            if (weak.expired() || ! *weak.lock()) return;
            mem->lastMix = result;
            if (teach && ! result.hasProperty ("error"))
                text << "\n\nHow to check it yourself: the Mixer (F9) shows each track's level; the Master's limiter (Apex Limiter) has a loudness meter in LUFS. "
                        "Rap and trap releases sit around -9 to -12 LUFS; keep the true peak under -1 dB. Solo the kick and the 808 together (the S buttons) to hear whether they fight.";
            say (text);
            waitingAsync = false;
            finishTurn();
        });
        return true;
    }

    // fixing what the listen found
    if (hasAny (n, { "fix the mix", "fix my mix", "fix it all", "fix those", "fix these", "fix them", "apply the fixes", "do the fixes", "fix that", "fix it for me", "fix the levels" }))
    {
        const auto* findings = m.lastMix["findings"].getArray();
        if (findings == nullptr)
        {
            say ("Let me listen first: say \"check my mix\" and I'll tell you what I hear, then \"fix the mix\".");
            return true;
        }
        auto fixes = std::make_shared<juce::StringArray>();
        auto byHand = std::make_shared<juce::StringArray>();
        bool master = false;
        for (const auto& f : *findings)
        {
            const auto action = f["auto_fix"].toString(), channel = f["channel"].toString();
            if (action == "master") master = true;
            else if ((action.startsWith ("down") || action.startsWith ("up")) && channel.isNotEmpty())
            {
                const auto db = action.fromFirstOccurrenceOf (" ", false, false).getDoubleValue() * (action.startsWith ("down") ? -1.0 : 1.0);
                queue ("Turning " + channel + (db < 0 ? " down" : " up"), [this, channel, db, fixes] {
                    const auto session = tool ("get_session", obj ({}));
                    if (const auto* list = session["channels"].getArray())
                        for (const auto& c : *list)
                            if (c["name"].toString() == channel)
                            {
                                juce::Array<juce::var> parts;
                                parts.add (obj ({ { "channel", c["channel"] }, { "db", db } }));
                                if (! tool ("level_parts", obj ({ { "parts", parts } })).hasProperty ("error"))
                                    fixes->add (channel + (db < 0 ? " down " : " up ") + juce::String (std::abs (db), 0) + " dB");
                                return;
                            }
                });
            }
            else if (f["priority"].toString() != "3") byHand->add (f["fix"].toString());
        }
        if (master)
            queue ("Mastering", [this, fixes] {
                if (! tool ("master_it", obj ({ { "style", "loud" } })).hasProperty ("error")) fixes->add ("mastered it (loud, true peak under -1 dB)");
            });
        queue ({}, [this, fixes, byHand] {
            juce::String t = fixes->isEmpty() ? juce::String ("Nothing there I can fix with the faders.") : "Fixed: " + fixes->joinIntoString (", ") + ".";
            if (! byHand->isEmpty())
            {
                t << "\nBy hand (or ask me for each):";
                for (int i = 0; i < juce::jmin (3, byHand->size()); ++i) t << "\n- " << (*byHand)[i];
            }
            t << "\nSay \"check again\" and I'll listen to the new version. Cmd+Z undoes it.";
            mem->lastMix = juce::var();
            say (t);
        });
        return true;
    }

    // a song plan: sections and bars ("intro 8, hook 16, verse 16 ..."), or "plan a song" (my usual plan)
    auto plan = parseStructure (n);
    const bool planWords = hasAny (n, { "plan a song", "plan me a song", "plan the song", "plan a beat", "plan out", "song plan", "song structure", "full structure",
                                        "structure it", "arrange it like a song", "full arrangement", "with a bridge", "add a bridge", "longer song", "make it longer" });
    if (plan.empty() && planWords && ! howQ) plan = defaultPlan();
    if (! plan.empty() && ! howQ)
    {
        m.plan = plan;
        planThisTurn = true;
        const bool onlyArrange = m.built && findStyle (n).isEmpty() && ! hasAny (n, { "new beat", "another beat", "new song", "start over", "fresh" });
        if (! onlyArrange)
        {
            say ("The plan: " + planText (plan) + ". Each section gets its own pattern (the intro stripped back, the hook with everything"
                 + juce::String (std::any_of (plan.begin(), plan.end(), [] (const auto& x) { return x.first == "Bridge"; }) ? ", the bridge with the drums out" : "")
                 + ", the verse lighter so a vocal fits).");
            return false; // (the build goes on with the plan in memory: a new beat, or my questions first)
        }
        // re-arrange the beat that's there with the new plan
        const bool melody = m.spec.melodySound.isNotEmpty();
        for (const auto& [name, bars] : plan)
        {
            const bool there = std::any_of (m.sections.begin(), m.sections.end(), [&name = name] (const Section& x) { return x.name == name; });
            if (there || (name != "Bridge" && name != "Breakdown")) continue;
            m.sections.push_back (name == "Bridge" ? Section { "Bridge", -1, false, true, true, melody, false, 0, 0.85f }
                                                   : Section { "Breakdown", -1, false, false, true, false, false, 0, 0.7f });
            const auto i = m.sections.size() - 1;
            queue ("Making the " + name + " pattern", [this, i] {
                auto& sec = mem->sections[i];
                const auto r = tool ("new_pattern", obj ({ { "name", juce::String ("Sk@H ") + sec.name }, { "bars", 4 } }));
                if (r.hasProperty ("pattern")) sec.pattern = (int) r["pattern"];
            });
        }
        juce::StringArray roles;
        for (const auto& [role, ch] : m.channels) roles.add (role);
        renderParts (roles);
        queue ("Arranging the song", [this] {
            auto& mm = *mem;
            const bool clear = mm.arrangeStartBar == 0; // (the Playlist was empty before I built: it's all mine to re-arrange)
            if (! clear)
            {
                int total = 0;
                for (const auto& [name, bars] : mm.plan) total += bars;
                mm.arrangeStartBar += 56;
                juce::ignoreUnused (total);
            }
            juce::Array<juce::var> clips;
            int bar = mm.arrangeStartBar;
            for (const auto& [name, bars] : mm.plan)
            {
                int k = 0;
                for (std::size_t i = 0; i < mm.sections.size(); ++i)
                    if (mm.sections[i].name == name) k = (int) i;
                for (int done = 0; done < bars; done += 4)
                {
                    if (mm.sections[(std::size_t) k].pattern >= 0)
                        clips.add (obj ({ { "pattern", mm.sections[(std::size_t) k].pattern }, { "start_bar", bar }, { "bars", juce::jmin (4, bars - done) },
                                          { "track", mm.arrangeTrack + k } }));
                    bar += juce::jmin (4, bars - done);
                }
            }
            tool ("arrange", obj ({ { "clips", clips }, { "clear_existing", clear } }));
            if (mm.spec.around >= 0 && ! mm.spec.voice) tool ("loop_clip", obj ({ { "clip", mm.spec.around }, { "until_bar", bar } }));
            tool ("play", obj ({ { "what", "song" } }));
        });
        queue ({}, [this, clear = m.arrangeStartBar == 0] {
            say ("Re-arranged: " + planText (mem->plan) + (clear ? juce::String() : juce::String (", after the old arrangement on the Playlist"))
                 + ". Playing it. Want another section, a longer hook, or \"check my mix\"?");
        });
        return true;
    }
    return false;
}

bool LocalBrain::aiBeatFromSample (int clip, const juce::String& styleText)
{
    auto caption = styleText.isNotEmpty() ? styleText : juce::String ("hard modern hip hop");
    caption << ", instrumental beat built from the sample, full production, punchy drums, deep 808";
    const bool online = pro != nullptr && pro();
    makeAiBeat (obj ({ { "caption", caption }, { "seconds", online ? 120.0 : MusicGen::hasGpu() ? 90.0 : 45.0 }, { "clip", clip }, { "how", "sample" }, { "wild", wildThisTurn } }));
    if (online) return true; // (the engine says what it does with it)
    say ("Cooking a brand new beat from your sample on the Sk@H Music Engine (real AI audio, like Suno): \"" + caption.upToFirstOccurrenceOf (", instrumental", false, false)
         + "\". The sample stays in it, at its tempo and key. The line below shows how long it has left; keep working meanwhile, or say \"cancel\".");
    return true;
}

bool LocalBrain::aiBeatFromSpec()
{
    auto& m = *mem;
    auto& s = m.spec;
    const auto& st = styleById (s.style);
    // the caption: the style, the moods, the sounds, the artist's sound (core/MusicKnowledge turns names into sounds)
    juce::String caption = st.name;
    if (! s.moods.isEmpty()) caption << ", " << s.moods.joinIntoString (", ");
    caption << ", instrumental beat, " << st.feel;
    for (const auto& snd : { s.chordSound, s.melodySound })
        if (snd.isNotEmpty()) caption << ", " << juce::String (soundById (snd).channelName).toLowerCase();
    if (s.artist.isNotEmpty()) caption << ", like " << s.artist;
    const double bpm = s.bpm > 0 ? s.bpm : st.bpm;
    tool ("set_tempo", obj ({ { "bpm", bpm } }));
    // the length: the plan's bars, or about a minute
    double seconds = pro != nullptr && pro() ? 120.0 : MusicGen::hasGpu() ? 60.0 : 45.0;
    if (! m.plan.empty())
    {
        int bars = 0;
        for (const auto& [name, b] : m.plan) bars += b;
        seconds = juce::jlimit (30.0, 240.0, bars * 4.0 * 60.0 / bpm);
    }
    auto request = obj ({ { "caption", caption }, { "seconds", seconds }, { "clip", -1 }, { "how", "beat" }, { "wild", wildThisTurn } });
    if (s.root >= 0)
    {
        static const char* const names[12] { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };
        request.getDynamicObject()->setProperty ("key", juce::String (names[s.root]) + (isMinorScale (s.scale) ? " minor" : " major"));
    }
    makeAiBeat (request);
    say ("Cooking it on the Sk@H Music Engine (real AI audio, like Suno): " + caption.replace (", instrumental beat", "") + ", at " + juce::String (juce::roundToInt (bpm))
         + " BPM. The line below shows how long it has left; keep working meanwhile, or say \"cancel\".");
    return true;
}

void LocalBrain::build (bool fresh)
{
    auto& m = *mem;
    auto& s = m.spec;
    // (0.10: at once on the instruments; as AI audio only when that was asked for)
    if (fresh && aiAudioThisTurn && s.around < 0 && aiBeats != nullptr && aiBeats() && makeAiBeat != nullptr)
    {
        aiBeatFromSpec();
        return;
    }
    const auto& st = styleById (s.style);

    // fill in the gaps from the style and the mood
    if (s.bpm <= 0) s.bpm = st.bpm + (juce::Random (s.seed).nextInt (5) - 2);
    if (s.scale < 0)
    {
        if (s.moods.contains ("eerie")) s.scale = juce::String (st.id) == "drill" ? phrygian : harmonicMinor;
        else if (s.moods.contains ("happy")) s.scale = major;
        else if (s.moods.contains ("dark") || s.moods.contains ("sad")) s.scale = st.scale == phrygian ? phrygian : minor;
        else if (s.moods.contains ("love") || s.moods.contains ("chill")) s.scale = st.scale;
        else s.scale = st.scale;
    }
    if (s.root < 0)
    {
        // keys producers reach for
        static const int minorRoots[] = { 9, 4, 7, 2, 11, 0, 5, 1, 6 }; // A E G D B C F C# F#
        static const int majorRoots[] = { 0, 7, 5, 2, 9, 10, 3, 4 };    // C G F D A Bb Eb E
        juce::Random r (s.seed + 3);
        s.root = isMinorScale (s.scale) ? minorRoots[r.nextInt (9)] : majorRoots[r.nextInt (8)];
    }
    if (s.moods.contains ("hype")) s.hatDensity = 2;
    if (s.moods.contains ("chill") && s.hatDensity > 0 && ! s.moods.contains ("hype")) s.hatDensity = juce::jmin (s.hatDensity, 1);
    if (s.swing < 0) s.swing = st.swing + (s.moods.contains ("bouncy") ? 0.12f : 0.0f);
    const auto duo = duoFor (s.style, s.moods.contains ("dark") || s.moods.contains ("eerie") || s.moods.contains ("epic"), s.seed);
    if (s.chordSound.isEmpty())
    {
        s.chordSound = duo.chords != nullptr ? duo.chords : st.chordSound;
        if (duo.chords != nullptr && s.chordSound == s.melodySound) s.chordSound = s.melodySound == "pad" ? "strings" : "pad"; // (asked for as the melody)
    }
    if (s.melodySound.isEmpty() && ! s.noMelody)
    {
        if (duo.melody != nullptr) s.melodySound = duo.melody;
        else s.melodySound = (juce::String (st.melodySound).isEmpty() && ! s.wantMelody) ? juce::String() : juce::String (juce::String (st.melodySound).isEmpty() ? "pluck" : st.melodySound);
    }
    if (s.melodySound == s.chordSound) s.melodySound = s.chordSound == "piano" ? "lead" : "piano";

    const bool newSet = fresh || ! m.built;
    if (newSet && ! planThisTurn) m.plan.clear(); // (a new beat without a plan: the usual 48 bars)
    if (newSet)
    {
        m.channels.clear();
        m.roleSound.clear();
        m.sections.clear();
        m.mixed = false;
    }
    m.context = "beat";

    // the session: where the arrangement goes, the instruments that can load
    if (newSet)
        queue ("Looking at your session", [this] {
            const auto session = tool ("get_session", obj ({}));
            int endBar = 0, maxTrack = -1;
            if (const auto* clips = session["playlist_pattern_clips"].getArray())
                for (const auto& c : *clips)
                {
                    endBar = juce::jmax (endBar, (int) std::ceil ((double) c["start_bar"] + (double) c["bars"]));
                    maxTrack = juce::jmax (maxTrack, (int) c["track"]);
                }
            mem->arrangeStartBar = endBar > 0 ? endBar + 1 : 0;
            mem->arrangeTrack = maxTrack + 1;
            if (! mem->catalogLoaded)
            {
                const auto all = tool ("find_instruments", obj ({ { "query", "" } }))["instruments"];
                if (const auto* list = all.getArray())
                    for (const auto& e : *list) mem->catalog[e["name"].toString().toLowerCase()] = e["instrument_id"].toString();
                mem->catalogLoaded = true;
            }
        });
    queue ("Setting the tempo to " + juce::String ((int) s.bpm) + " BPM", [this, bpm = s.bpm, swing = s.swing] {
        tool ("set_tempo", obj ({ { "bpm", bpm } }));
        tool ("set_swing", obj ({ { "amount", swing } }));
        if (mem->spec.around < 0) // (a sample keeps its own)
        {
            juce::Array<juce::var> list;
            for (const auto i : intervalsOf (mem->spec.scale)) list.add (i);
            auto in = obj ({ { "root", mem->spec.root }, { "steps", list } });
            if (mem->keyMade >= 0) in.getDynamicObject()->setProperty ("last_root", mem->keyMade);
            if (const auto r = tool ("beat_key", in); r.hasProperty ("root")) mem->keyMade = (int) r["root"];
        }
    });

    // the progression
    {
        const auto pool = progressionsFor (s.scale, st.extension, s.moods.contains ("sad"));
        m.progression = pool[(std::size_t) juce::Random ((juce::int64) s.seed * 1000 + s.chordSeed).nextInt ((int) pool.size())];
    }

    // the instruments
    juce::StringArray roles { "kick", st.backbeat, "hats" };
    if (! st.openHats.empty()) roles.add ("openhat");
    if (! st.percs.empty()) roles.add ("perc");
    roles.add ("bass");
    if (! s.noChords) roles.add ("chords");
    if (s.melodySound.isNotEmpty()) roles.add ("melody");
    const auto kit = kitFor (st.id, s.drumSeed);
    roles.add ("fx");
    for (const auto& role : roles)
    {
        // 0.9: the drums, the 808 and the transitions are the Session Drummer's, one channel a part so each has its own mix
        const auto wantKit = role == "fx" ? 11 : role == "bass" ? (kit.bass ? kit.kit : -1) : padKeyFor (role) >= 0 ? kit.kit : -1;
        if (wantKit >= 0)
        {
            const auto label = role == "bass" ? juce::String ("808") : role == "openhat" ? juce::String ("open hat") : role == "fx" ? juce::String ("transitions") : role;
            queue ("Adding the " + label, [this, role, wantKit] {
                const auto id = instrumentIdFor ({ "Session Drummer" });
                auto ch = channelFor (role);
                const auto sound = "kit" + juce::String (wantKit);
                if (ch < 0 || ! mem->roleSound[role].startsWith ("kit"))
                {
                    if (id.isEmpty()) return;
                    static const std::map<juce::String, const char*> names { { "kick", "Kick" }, { "snare", "Snare" }, { "clap", "Clap" }, { "hats", "Hats" }, { "openhat", "Open Hat" },
                                                                             { "perc", "Perc" }, { "bass", "808" }, { "fx", "Transitions" } };
                    const auto r = tool ("add_instrument", obj ({ { "instrument_id", id }, { "name", names.at (role) } }));
                    if (! r.hasProperty ("channel")) return;
                    ch = (int) r["channel"];
                    mem->channels[role] = ch;
                }
                if (mem->roleSound[role] != sound)
                {
                    const auto name = tool ("get_session", obj ({}))["channels"][ch]["name"];
                    tool ("session_drummer", obj ({ { "channel", ch }, { "kit", juce::String (drummer::kitName (wantKit)) }, { "only_kit", true } }));
                    tool ("set_instrument", obj ({ { "channel", ch }, { "name", name } }));
                    mem->roleSound[role] = sound;
                }
            });
            continue;
        }
        juce::String soundId = role == "bass" ? juce::String (st.bassSound) : role == "chords" ? s.chordSound : role == "melody" ? s.melodySound : juce::String();
        if (channelFor (role) >= 0 && m.roleSound[role] == soundId) continue;
        const auto label = role == "bass" ? (soundId == "808" ? juce::String ("808") : juce::String ("bass")) : role == "chords" ? soundById (soundId).channelName
                         : role == "melody" ? soundById (soundId).channelName : role == "openhat" ? juce::String ("open hat") : role;
        queue ("Adding the " + label.toLowerCase(), [this, role, soundId] {
            juce::String name, instrument, preset;
            if (soundId.isNotEmpty())
            {
                const auto& snd = soundById (soundId);
                name = snd.channelName;
                for (auto inst : snd.instruments)
                {
                    const auto id = instrumentIdFor ({ inst });
                    if (id.isNotEmpty())
                    {
                        instrument = id;
                        if (juce::String (inst) == "Synth") preset = snd.preset;
                        break;
                    }
                }
                if (instrument.isEmpty())
                {
                    instrument = instrumentIdFor ({ "Synth" });
                    preset = snd.preset;
                }
            }
            else
            {
                static const std::map<juce::String, std::pair<const char*, const char*>> drums {
                    { "kick", { "Kick", "Kick" } }, { "snare", { "Snare", "Snare" } }, { "clap", { "Clap", "Clap" } },
                    { "hats", { "Hat", "Hats" } }, { "openhat", { "Hat", "Open Hat" } }, { "perc", { "Snare", "Perc" } } };
                const auto it = drums.find (role);
                if (it == drums.end()) return;
                instrument = instrumentIdFor ({ it->second.first });
                name = it->second.second;
            }
            if (instrument.isEmpty()) return;
            auto in = obj ({ { "instrument_id", instrument }, { "name", name } });
            if (preset.isNotEmpty()) in.getDynamicObject()->setProperty ("preset", preset);
            const auto r = tool ("add_instrument", in);
            if (r.hasProperty ("channel"))
            {
                mem->channels[role] = (int) r["channel"];
                mem->roleSound[role] = soundId;
                // 0.9: the sound itself from the palette, another one each time (cowbell and 808 stay the Synth's)
                const auto flavour = [this] () -> juce::String {
                    const auto& sp = mem->spec;
                    const auto who = sp.artist.toLowerCase();
                    if (who.contains ("nav")) return " nav";
                    if (who.contains ("huncho")) return " huncho";
                    if (sp.style == "utopia") return " utopia travis";
                    if (sp.style == "spacernb") return " toliver";
                    if (sp.style == "altrnb") return " weeknd";
                    if (sp.style == "night80s") return " 80s";
                    if (sp.style == "wave") return " trapwave";
                    if (sp.style == "rage") return " rage";
                    if (sp.style == "westcoast") return " westcoast";
                    if (sp.style == "house" || sp.style == "deephouse" || sp.style == "techhouse") return " house";
                    if (sp.style == "trap" && sp.moods.contains ("dark")) return " eerie";
                    return {};
                }();
                if (soundId.isNotEmpty() && soundId != "cowbell" && soundId != "808")
                    tool ("set_sound", obj ({ { "channel", (int) r["channel"] }, { "sound", soundId + (mem->spec.seed % 4 != 0 ? flavour : juce::String()) }, { "take", mem->spec.seed + (role == "melody" ? mem->spec.melodySeed : mem->spec.chordSeed) },
                                              { "level", role == "chords" ? 0.92 : role == "melody" ? 0.95 : 0.8 }, { "keep_name", true } }));
            }
        });
    }

    // the sections
    if (newSet)
    {
        const bool melody = s.melodySound.isNotEmpty();
        m.sections = {
            { "Intro", -1, false, false, true, melody, false, 0, 0.75f, false, true, false },
            { "Hook", -1, true, true, true, melody, true, 0, 1.0f, false, false, true },
            { "Verse", -1, true, true, true, false, false, -1, 0.8f },
            { "Outro", -1, false, false, true, melody, false, 0, 0.6f },
            // the second four bars of a hook and a verse: not the same four again
            { "Hook 2", -1, true, true, true, melody, true, 1, 1.0f, true, false, false },
            { "Verse 2", -1, true, true, true, melody, false, 0, 0.55f, true, true, false },
        };
        // a planned song's extra sections: a bridge (drums out, the harmony and the melody carry it) and a breakdown
        // (chords alone)
        for (const auto& [name, bars] : m.plan)
        {
            const bool there = std::any_of (m.sections.begin(), m.sections.end(), [&name] (const Section& x) { return x.name == name; });
            if (there) continue;
            if (name == "Bridge") m.sections.push_back ({ "Bridge", -1, false, true, true, melody, false, 0, 0.85f });
            else if (name == "Breakdown") m.sections.push_back ({ "Breakdown", -1, false, false, true, false, false, 0, 0.7f });
        }
        for (std::size_t i = 0; i < m.sections.size(); ++i)
            queue ("Making the " + m.sections[i].name + " pattern", [this, i] {
                auto& sec = mem->sections[i];
                const auto r = tool ("new_pattern", obj ({ { "name", juce::String ("Sk@H ") + sec.name }, { "bars", 4 } }));
                if (r.hasProperty ("pattern")) sec.pattern = (int) r["pattern"];
            });
    }
    else
    {
        // (the sections' melody follows the request)
        for (auto& sec : m.sections)
            if (sec.name != "Verse") sec.melody = s.melodySound.isNotEmpty();
    }

    renderParts (roles);

    // the mix
    if (! m.mixed)
    {
        queue ("Mixing", [this] {
            static const std::map<juce::String, std::pair<double, double>> levels {
                { "kick", { 0.78, 0.0 } }, { "clap", { 0.86, 0.0 } }, { "snare", { 0.86, 0.0 } }, { "hats", { 1.0, 0.14 } },
                { "openhat", { 0.95, -0.18 } }, { "perc", { 0.72, -0.28 } }, { "bass", { 0.52, 0.0 } }, { "chords", { 0.6, 0.0 } },
                { "melody", { 0.66, 0.0 } }, { "fx", { 0.55, 0.0 } } };
            for (const auto& [role, channel] : mem->channels)
            {
                const auto it = levels.find (role);
                if (it != levels.end() && (role == "chords" || role == "melody" || role == "bass") && ! mem->roleSound[role].startsWith ("kit") && mem->roleSound[role] != "808" && mem->roleSound[role] != "cowbell")
                    continue; // (its level came with its sound)
                if (it != levels.end()) tool ("mix", obj ({ { "channel", channel }, { "volume", it->second.first }, { "pan", it->second.second } }));
            }
            mem->mixed = true;
            // 0.9: each part through a chain that suits it, and the whole through a real master
            {
                const auto session = tool ("get_session", obj ({}));
                std::set<int> used;
                for (const auto& [role, channel] : mem->channels)
                {
                    const auto sound = role == "chords" ? mem->spec.chordSound : role == "melody" ? mem->spec.melodySound : juce::String();
                    const auto chain = chainFor (role, mem->spec.style, sound);
                    const auto track = (int) session["channels"][channel]["mixer_track"];
                    if (chain.isNotEmpty() && track > 0 && used.insert (track).second) tool ("vocal_preset", obj ({ { "mixer_track", track }, { "preset", chain } }));
                }
                const auto soft = mem->spec.style == "lofi" || mem->spec.style == "boombap" || mem->spec.style == "rnb" || mem->spec.style == "altrnb";
                if (! mem->limiter && ! tool ("master_it", obj ({ { "style", soft ? "warm" : "loud" } })).hasProperty ("error")) mem->limiter = true;
            }
            if (! mem->limiter)
            {
                const auto fx = tool ("find_effects", obj ({ { "query", "limiter" } }))["effects"];
                juce::String id;
                if (const auto* list = fx.getArray())
                {
                    for (auto preferred : { "Apex Limiter", "Limiter", "Fruity Limiter", "Pocket Limiter" })
                        for (const auto& e : *list)
                            if (id.isEmpty() && e["name"].toString() == preferred) id = e["effect_id"].toString();
                    if (id.isEmpty() && ! list->isEmpty()) id = (*list)[0]["effect_id"].toString();
                }
                if (id.isNotEmpty() && ! tool ("add_effect", obj ({ { "mixer_track", 0 }, { "effect_id", id } })).hasProperty ("error")) mem->limiter = true;
            }
        });
    }

    // the arrangement
    if (newSet)
        queue ("Arranging the song", [this] {
            // the plan's sections (or the usual Intro, Hook x2, Verse x2, Hook x2, Verse x2, Hook x2, Outro), 4 bars a clip
            std::vector<std::pair<juce::String, int>> plan = mem->plan;
            if (plan.empty()) plan = { { "Intro", 4 }, { "Hook", 8 }, { "Verse", 8 }, { "Hook", 8 }, { "Verse", 8 }, { "Hook", 8 }, { "Outro", 4 } };
            juce::Array<juce::var> clips;
            int bar = mem->arrangeStartBar;
            for (const auto& [name, bars] : plan)
            {
                int k = 0;
                for (std::size_t i = 0; i < mem->sections.size(); ++i)
                    if (mem->sections[i].name == name) k = (int) i;
                int second = k;
                for (std::size_t i = 0; i < mem->sections.size(); ++i)
                    if (mem->sections[i].name == name + " 2") second = (int) i;
                for (int done = 0; done < bars; done += 4)
                {
                    const auto use = (done / 4) % 2 == 1 ? second : k; // (four bars and their answer)
                    const auto& sec = mem->sections[(std::size_t) use];
                    if (sec.pattern >= 0)
                        clips.add (obj ({ { "pattern", sec.pattern }, { "start_bar", bar }, { "bars", juce::jmin (4, bars - done) }, { "track", mem->arrangeTrack + k } }));
                    bar += juce::jmin (4, bars - done);
                }
            }
            tool ("arrange", obj ({ { "clips", clips } }));
            // a beat around a sample: its chops in the hooks, its dark bed in the verses
            if (mem->spec.around >= 0 && mem->flipChannel >= 0)
            {
                int at = mem->arrangeStartBar;
                const auto row = mem->arrangeTrack + (int) mem->sections.size();
                for (const auto& [name, bars] : plan)
                {
                    const bool hook = name.startsWith ("Hook") || name == "Intro";
                    tool ("place_audio", obj ({ { "channel", hook ? mem->flipChannel : mem->bedChannel }, { "start_bar", at }, { "bars", bars }, { "track", row + (hook ? 0 : 1) } }));
                    at += bars;
                }
            }
            else if (mem->spec.around >= 0 && ! mem->spec.voice)
                tool ("loop_clip", obj ({ { "clip", mem->spec.around }, { "until_bar", bar } }));
        });
    queue ("Playing it", [this] { tool ("play", obj ({ { "what", "song" } })); });

    // what I made
    queue ({}, [this, fresh] {
        auto& mm = *mem;
        auto& sp = mm.spec;
        const auto& sty = styleById (sp.style);
        std::vector<Chord> chords;
        for (auto d : mm.progression) chords.push_back (chordOf (sp.root, sp.scale, d, sty.extension));
        juce::String text;
        const auto mood = sp.moods.isEmpty() ? juce::String() : sp.moods.joinIntoString (", ") + " ";
        text << (fresh ? "Here it is: " : "New version: ") << mood << sty.name << " at " << (int) sp.bpm << " BPM in " << keyName (sp.root, sp.scale);
        if (sp.artist.isNotEmpty()) text << ", with a " << sp.artist << " feel";
        text << ".\n- Drums: " << sty.feel << ".";
        if (! sp.noChords) text << "\n- Chords on " << juce::String (soundById (sp.chordSound).channelName).toLowerCase() << ": " << describeProgression (chords, sharpKey (sp.root, isMinorScale (sp.scale))) << ".";
        else text << "\n- 808 / bass following " << describeProgression (chords, sharpKey (sp.root, isMinorScale (sp.scale))) << " in the sample's key.";
        if (sp.melodySound.isNotEmpty()) text << "\n- Melody on " << juce::String (soundById (sp.melodySound).channelName).toLowerCase() << ".";
        if (sp.around >= 0)
            text << "\n- Built around \"" << mm.aroundName << "\": " << (sp.voice ? "your voice, untouched, with the beat under it" : mm.flipChannel >= 0 ? "I flipped it: chops in the hooks, a dark version under the verses" : "it's warped to the grid and loops under the whole song")
                 << (sp.voice ? "." : sp.noChords ? ", and it carries the harmony (say \"add chords\" for keys too)." : ".");
        text << "\n- Arranged: " << (mm.plan.empty() ? juce::String ("Intro, Hook, Verse, Hook, Verse, Hook, Outro (48 bars)") : planText (mm.plan)) << ". Playing now.";
        if (mm.errors > 0) text << "\n(Some steps didn't go through: " << mm.lastError << ")";
        text << "\n\nWant the hats busier, the 808 louder, new chords, a new melody, or a different key? Say \"check my mix\" and I'll listen to it. Cmd+Z undoes anything.";
        text << aiOffer();
        if (teach) text << "\n\n" << lesson();
        mm.errors = 0;
        mm.built = true;
        say (text);
        if (fresh) balance();
    });
}

juce::String LocalBrain::aiOffer() const
{
    return aiBeats != nullptr && aiBeats() && makeAiBeat != nullptr ? juce::String (" Say \"AI version\" to have the music engine play it as real audio too (slower, in the background).") : juce::String();
}

// 0.9: Sk@H hears what it made (rendered in the background) and brings every part to its place in the mix. The beat plays on
// meanwhile, and an edit made in between stays: the levels move by what was measured.
void LocalBrain::balance()
{
    if (hearBeat == nullptr) return;
    std::weak_ptr<bool> weak = alive;
    const auto made = mem->channels;
    const auto flip = mem->flipChannel, bed = mem->bedChannel;
    const auto style = mem->spec.style;
    // the channels' names now: when they changed, the beat was replaced while it listened
    const auto namesOf = [this] {
        std::map<int, juce::String> names;
        const auto session = tool ("get_session", obj ({}));
        if (const auto* list = session["channels"].getArray())
            for (const auto& c : *list) names[(int) c["channel"]] = c["name"].toString();
        return names;
    };
    const auto before = namesOf();
    auto told = std::make_shared<juce::StringArray>();
    auto round = std::make_shared<int> (0);
    auto hear = std::make_shared<std::function<void (juce::var, juce::String)>>();
    std::weak_ptr<std::function<void (juce::var, juce::String)>> again = hear;
    *hear = [this, weak, made, flip, bed, style, before, namesOf, told, round, again] (juce::var heard, juce::String) {
        if (weak.expired() || ! *weak.lock() || heard.hasProperty ("error") || namesOf() != before) return;
        const bool dusty = style == "lofi" || style == "boombap" || style == "rnb" || style == "hiphop" || style == "altrnb";
        const bool club = style == "house" || style == "amapiano" || style == "pop" || style == "jersey" || style == "deephouse" || style == "techhouse" || style == "afrohouse" || style == "night80s";
        // where each part sits before the master (LUFS)
        std::map<int, std::pair<juce::String, double>> want;
        for (const auto& [role, channel] : made)
        {
            const double at = role == "kick" ? (dusty ? -17.0 : -15.0) : role == "clap" || role == "snare" ? (dusty ? -18.0 : -16.5)
                              : role == "hats" ? (dusty ? -27.0 : -26.0) : role == "openhat" ? -28.0 : role == "perc" ? -25.0
                              : role == "bass" ? (dusty ? -17.5 : club ? -16.5 : -15.0) : role == "chords" ? (dusty ? -16.0 : club ? -16.5 : -17.0)
                              : role == "melody" ? (dusty ? -17.0 : -15.0) : role == "fx" ? -23.0 : 0.0;
            if (at < 0.0) want[channel] = { role == "bass" ? "808 / bass" : role == "openhat" ? juce::String ("open hat") : role == "fx" ? juce::String ("transitions") : role, at };
        }
        if (flip >= 0) want[flip] = { "flip", -13.5 };
        if (bed >= 0) want[bed] = { "verse sample", -16.0 };
        juce::Array<juce::var> parts;
        juce::StringArray moved;
        if (const auto* list = heard["channels"].getArray())
            for (const auto& [channel, place] : want)
                for (const auto& c : *list)
                    if (before.count (channel) > 0 && c["name"].toString() == before.at (channel))
                    {
                        const auto is = (double) c["lufs"];
                        if (is < -55.0) break; // (silent: nothing to balance)
                        const auto db = juce::jlimit (-14.0, 14.0, place.second - is);
                        if (std::abs (db) < 1.0) break;
                        parts.add (obj ({ { "channel", channel }, { "db", db } }));
                        if (std::abs (db) >= 2.0 && *round == 0) moved.add (place.first + (db > 0 ? " up " : " down ") + juce::String (juce::roundToInt (std::abs (db))) + " dB");
                        break;
                    }
        if (! parts.isEmpty() && tool ("level_parts", obj ({ { "parts", parts } })).hasProperty ("error")) return;
        told->addArray (moved);
        if (++*round == 1)
        {
            // heard once more with the parts in place: now the whole of it to the loudness of a release
            if (const auto self = again.lock()) hearBeat ([self] (juce::var v, juce::String t) { (*self) (v, t); });
            return;
        }
        const auto lufs = (double) heard["mix"]["lufs"];
        // 1.7.5: how loud a release of this style is mastered: the hard styles louder, the soft ones with more room
        const bool hard = style == "drill" || style == "rage" || style == "phonk" || style == "jersey" || style == "trap" || style == "dark"
                          || style == "villain" || style == "mandelao" || style == "club";
        const bool soft = style == "lofi" || style == "altrnb" || style == "spacernb" || style == "neosoul" || style == "liquid";
        const auto goal = soft ? -12.0 : dusty ? -11.0 : hard ? -8.5 : club ? -9.0 : -9.5;
        if (lufs < -3.0 && lufs > -40.0 && std::abs (goal - lufs) > 0.7)
        {
            const auto r = tool ("master_gain", obj ({ { "db", juce::jlimit (-6.0, 9.0, (goal - lufs) * 1.2) } }));
            if (! r.hasProperty ("error")) told->add (goal > lufs ? "the master louder" : "the master eased off");
        }
        if (! told->isEmpty()) say ("I listened back and balanced it: " + told->joinIntoString (", ") + ".");
    };
    hearBeat ([hear] (juce::var v, juce::String t) { (*hear) (v, t); });
}

// The channel a message names: as it is called, as its part in the beat, or by its number ("channel 3"); -1 = none
// 1.3: does a request mean the drums together ("the drums", "all the drums", "the drum bus")? Not a drummer, a new drum pattern
// or a beat
bool wantsDrumGroup (const juce::String& n)
{
    return hasAny (n, { "the drums", "all the drums", "drums", "drum bus", "the drum bus", "my drums", "drum group" })
        && ! hasAny (n, { "drummer", "new drums", "different drums", "change the drums", "change drums", "redo the drums", "drum pattern", "beat", "drum kit" });
}

int LocalBrain::channelNamed (const juce::String& n, const juce::var& session, juce::String& called)
{
    auto& m = *mem;
    const auto* list = session["channels"].getArray();
    if (list == nullptr) return -1;
    juce::StringArray t;
    t.addTokens (n, " ", "");
    t.removeEmptyStrings();
    int channel = -1, best = 0;
    const auto take = [&] (int c, const juce::String& word) {
        if (word.length() > best && has (n, word)) channel = c, best = word.length(), called = word;
    };
    for (const auto& c : *list)
    {
        const auto name = normalise (c["name"].toString()).trim();
        take ((int) c["channel"], name);
    }
    for (const auto& c : *list) // (as it is called first, then one or many of it)
    {
        const auto name = normalise (c["name"].toString()).trim();
        take ((int) c["channel"], name + "s");
        if (name.endsWithChar ('s')) take ((int) c["channel"], name.dropLastCharacters (1));
    }
    if (channel < 0) // (0.10: the low end has two names)
        for (const auto& c : *list)
        {
            const auto name = normalise (c["name"].toString()).trim();
            if (name == "bass") { take ((int) c["channel"], "808"); take ((int) c["channel"], "808s"); }
            if (name == "808") take ((int) c["channel"], "bass");
        }
    if (m.built)
        for (const auto& [role, c] : m.channels)
        {
            static const std::map<juce::String, std::vector<const char*>> words {
                { "kick", { "kick", "kicks" } }, { "clap", { "clap", "claps", "snare", "snares" } }, { "snare", { "snare", "snares", "clap", "claps" } }, { "hats", { "hats", "hat", "hihat", "hihats" } },
                { "openhat", { "open hat", "open hats" } }, { "perc", { "perc", "percs", "percussion" } }, { "bass", { "bass", "808", "808s", "sub" } }, { "chords", { "chords", "keys", "piano", "pads", "pad" } },
                { "melody", { "melody", "lead", "topline", "top line" } }, { "fx", { "transitions", "riser", "impact" } } };
            if (const auto w = words.find (role); w != words.end())
                for (const auto* x : w->second) take (c, x);
        }
    for (int i = 0; i + 1 < t.size(); ++i)
        if (t[i] == "channel" && t[i + 1].containsOnly ("0123456789"))
        {
            const auto number = t[i + 1].getIntValue();
            if (number >= 1 && number <= list->size()) channel = (int) (*list)[number - 1]["channel"], called = "channel " + t[i + 1];
        }
    return channel;
}

// "put RC-20 on the piano", "use Omnisphere for the melody", "do you have Serum", "what is OTT"
bool LocalBrain::handlePlugin (const plugins::Known& p, const juce::String& n)
{
    const auto title = juce::String::fromUTF8 (p.name);
    const bool asks = hasAny (n, { "what is", "whats", "tell me about", "do you have", "do you know", "got", "is there", "explain", "what does" });
    const bool does = hasAny (n, { "use", "put", "add", "load", "open", "give", "throw", "make", "run", "need", "want", "with", "like", "through", "on" }) && ! asks;
    if (! asks && ! does) return false;
    // is it on this computer?
    juce::String id, found;
    {
        const auto r = tool (p.instrument ? "find_instruments" : "find_effects", obj ({ { "query", title.upToFirstOccurrenceOf (" /", false, false).upToFirstOccurrenceOf (":", false, false) } }));
        const auto plain = [] (const juce::String& x) { return x.toLowerCase().retainCharacters ("abcdefghijklmnopqrstuvwxyz0123456789"); };
        if (const auto* list = r[p.instrument ? "instruments" : "effects"].getArray())
            for (const auto& e : *list)
                for (const auto* a : p.aliases)
                    if (id.isEmpty() && juce::String (a).length() > 2 && plain (e["name"].toString()).startsWith (plain (a))) // (1.2: starts with)
                        id = e[p.instrument ? "instrument_id" : "effect_id"].toString(), found = e["name"].toString();
    }
    juce::StringArray here;
    for (const auto* s : p.sounds) here.add (juce::String (s).upToFirstOccurrenceOf (" ", false, false));
    here.removeDuplicates (true);
    const auto own = p.instrument ? here.joinIntoString (", ") + " sounds made for that job" : juce::String (*p.chain != 0 ? "the \"" + juce::String (p.chain) + "\" chain" : juce::String (p.effect));
    if (asks)
    {
        say (title + " (" + juce::String::fromUTF8 (p.maker) + ") is " + juce::String::fromUTF8 (p.is) + ".\n" + (id.isNotEmpty() ? "You have it: say \"use " + title + "\" and I'll load it."
             : "It isn't installed here. Scattah Studio has its own way: " + own + ". Say \"" + (p.instrument ? "use " + title + " for the melody" : "put " + title + " on the piano") + "\" and I'll set that up."));
        return true;
    }
    const auto session = tool ("get_session", obj ({}));
    juce::String called;
    auto channel = channelNamed (n, session, called);
    const auto nameOf = [&session] (int c) { return session["channels"][c]["name"].toString(); };
    if (p.instrument)
    {
        if (id.isNotEmpty())
        {
            const auto r = channel >= 0 ? tool ("set_instrument", obj ({ { "channel", channel }, { "instrument_id", id } })) : tool ("add_instrument", obj ({ { "instrument_id", id }, { "name", found } }));
            if (r.hasProperty ("error")) say ("I couldn't load " + found + ": " + r["error"].toString() + ".");
            else say (channel >= 0 ? nameOf (channel) + " plays through your " + found + " now, same notes. Open it to pick a preset." : "Your " + found + " is on a new channel. Open it to pick a preset, and play it from your keyboard.");
            return true;
        }
        if (here.contains ("kit"))
        {
            say (title + " isn't installed here. The Session Drummer does that job: 22 kits and a player that writes the part. Say \"add a drummer\" with a style (boom bap, melodic trap, deep house, drill...).");
            return true;
        }
        auto first = juce::String (p.sounds.empty() ? "pad" : p.sounds.front());
        const auto job = first.upToFirstOccurrenceOf (" ", false, false);
        const auto forNova = juce::StringArray { "supersaw", "lead", "pad", "bell", "pluck", "brass", "reese", "strings", "choir" }.contains (job);
        if (channel < 0)
        {
            const auto synth = instrumentIdFor ({ "Synth" });
            const auto r = tool ("add_instrument", obj ({ { "instrument_id", synth }, { "name", soundById (job).channelName } }));
            if (! r.hasProperty ("channel")) { say (title + " isn't installed here, and I couldn't add a sound for it."); return true; }
            channel = (int) r["channel"];
        }
        const auto r = tool ("set_sound", obj ({ { "channel", channel }, { "sound", forNova ? first + " nova" : first } }));
        if (r.hasProperty ("error")) say (r["error"].toString() + ".");
        else say (title + " isn't installed on this Mac, so I used one of Scattah's own for that sound: \"" + r["sound"].toString() + "\" on channel " + juce::String (channel + 1)
                  + (here.size() > 1 ? ". Also good for it: " + here.joinIntoString (", ") + "." : juce::String (".")) + " Install " + title + " and I'll load the real one.");
        return true;
    }
    // an effect needs a place
    if (channel < 0 && hasAny (n, { "master", "whole mix", "the mix", "everything" })) channel = -2;
    int busTrack = -1; // (1.3: "put OTT on the drums")
    auto withoutName = n; // ("Beat Repeat on the drums": the plugin's own words aren't "a beat")
    for (const auto* a : p.aliases) withoutName = withoutName.replace (a, " ");
    if (channel == -1 && ! p.instrument && wantsDrumGroup (withoutName))
    {
        const auto bus = tool ("drum_bus", obj ({}));
        if (bus.hasProperty ("error")) { say (bus["error"].toString() + "."); return true; }
        busTrack = (int) bus["mixer_track"];
        channel = -3;
    }
    if (channel == -1)
    {
        say (title + " is " + juce::String::fromUTF8 (p.is) + ". Where should it go? Say \"put " + title + " on the melody\" (or on the master).");
        return true;
    }
    const auto track = channel == -3 ? busTrack : channel == -2 ? 0 : (int) session["channels"][channel]["mixer_track"];
    const auto where = channel == -3 ? juce::String ("the drums (the Drums Bus)") : channel == -2 ? juce::String ("the master") : nameOf (channel);
    if (channel >= 0 && track <= 0) { say (where + " has no mixer track of its own yet. Give it one in the Channel Rack (the number beside its name) and ask again."); return true; }
    if (id.isNotEmpty())
    {
        const auto r = tool ("add_effect", obj ({ { "mixer_track", track }, { "effect_id", id } }));
        if (r.hasProperty ("error")) say ("I couldn't load " + found + ": " + r["error"].toString() + ".");
        else say ("Your " + found + " is on " + where + " (mixer track " + juce::String (track) + ").");
        return true;
    }
    juce::var r;
    juce::String used;
    if (*p.chain != 0 && track > 0)
    {
        r = tool ("vocal_preset", obj ({ { "mixer_track", track }, { "preset", p.chain } }));
        used = "the \"" + juce::String (p.chain) + "\" chain";
    }
    else
    {
        juce::String effect;
        const auto want = juce::String (*p.effect != 0 ? p.effect : "Apex Limiter");
        const auto fx = tool ("find_effects", obj ({ { "query", want } }))["effects"];
        if (const auto* list = fx.getArray())
            for (const auto& e : *list)
                if (effect.isEmpty() && e["name"].toString().equalsIgnoreCase (want)) effect = e["effect_id"].toString();
        if (effect.isEmpty()) { say (title + " isn't installed here, and I couldn't find " + want + "."); return true; }
        r = tool ("add_effect", obj ({ { "mixer_track", track }, { "effect_id", effect } }));
        used = want;
    }
    if (r.hasProperty ("error")) say ("I couldn't do that: " + r["error"].toString() + ".");
    else say (title + " isn't installed on this Mac, so I put " + used + " on " + where + ": the same job, built in. Install " + title + " and I'll load the real one.");
    return true;
}

// ---- 0.9: the desk ------------------------------------------------------------------------------------------------------
// Any channel of the project by its name, its part in the beat or its number: another sound, an effect, a level in dB, its
// place left to right, mute; and what sounds there are. True when the message was one of these.
bool LocalBrain::handleDesk (const juce::String& message, const juce::String& n)
{
    if (hasAny (n, { "how do i", "how to", "how can i", "where is", "where do i", "what is", "whats" }) && ! has (n, "sounds") && plugins::find (message.toStdString()) == nullptr) return false;
    auto& m = *mem;
    juce::StringArray t;
    t.addTokens (n, " ", "");
    t.removeEmptyStrings();

    // ---- the transport and undo, whatever is open
    if (t.size() <= 4 && ! hasAny (n, { "beat", "song about", "sample", "clips", "scene" }))
    {
        if (hasAny (n, { "undo", "undo that", "revert", "go back" }))
        {
            const auto r = tool ("undo", obj ({ { "steps", 1 } }));
            say (r.hasProperty ("error") ? "There's nothing to undo." : "Undid the last change. Say \"undo\" again to go further back.");
            return true;
        }
        if (t[0] == "play") { tool ("play", obj ({ { "what", hasAny (n, { "pattern", "loop" }) ? "pattern" : "song" } })); say ("Playing."); return true; }
        if ((t[0] == "stop" || t[0] == "pause") && (longRunning == nullptr || ! longRunning())) { tool ("stop", obj ({})); say ("Stopped."); return true; }
    }

    // ---- which sounds are there
    if (hasAny (n, { "sounds", "sound", "instruments", "presets" })
        && hasAny (n, { "what", "show me", "list", "find", "find me", "search", "got any", "do you have", "which" }) && ! hasAny (n, { "beat", "song", "like", "mix" }))
    {
        juce::StringArray words;
        for (const auto& w : t)
            if (! juce::StringArray { "what", "whats", "show", "me", "list", "find", "search", "for", "got", "any", "do", "you", "have", "which", "sounds", "sound", "instruments", "instrument", "presets", "preset",
                                      "a", "an", "the", "some", "all", "your", "are", "there", "in", "here", "of", "can", "i", "use", "please", "is", "to", "with", "kind", "kinds" }.contains (w)) words.add (w);
        if (words.isEmpty())
        {
            say ("Over 700 built in: pianos, Rhodes, organs, clavs, bells, music boxes, pads, choirs, strings, brass, flutes, guitars, harps, kalimba, marimba, steel drums, leads, plucks, basses, 808s, "
                 "santoor, setar, oud, saz, koto, kora, ney, duduk, bansuri, sarangi, harmonium, and twelve drum kits.\nSay \"show me choir sounds\", or put one on: \"change the melody to a music box\".");
            return true;
        }
        const auto r = tool ("find_sounds", obj ({ { "sound", words.joinIntoString (" ") } }));
        juce::StringArray names;
        if (const auto* list = r["sounds"].getArray())
            for (const auto& s : *list)
                if (names.size() < 14) names.add (s.toString());
        if (names.isEmpty()) say ("I have nothing called \"" + words.joinIntoString (" ") + "\". Try piano, bell, pad, choir, strings, brass, guitar, harp, santoor, oud, ney...");
        else say ((int) r["matches"] > names.size() ? r["matches"].toString() + " like that. The closest: " + names.joinIntoString (", ") + ".\nSay \"change the melody to " + names[0].toLowerCase() + "\" to hear one."
                                                    : names.joinIntoString (", ") + ".\nSay \"change the melody to " + names[0].toLowerCase() + "\" to hear one.");
        return true;
    }

    // ---- a plugin by its name: the real one when it is installed, else what does its job here
    const auto* plugin = plugins::find (message.toStdString());
    auto withoutPlugin = n; // (1.2: "Gross Beat", "Beat Machine": the name's own words don't ask for a beat)
    if (plugin != nullptr)
        for (const auto* a : plugin->aliases) withoutPlugin = withoutPlugin.replace (a, " ");
    if (plugin != nullptr && ! hasAny (withoutPlugin, { "beat", "song" }) && (longRunning == nullptr || ! longRunning()))
        if (handlePlugin (*plugin, n)) return true;

    // ---- another flip of the sample
    if (m.built && m.spec.around >= 0 && m.flipChannel >= 0 && hasAny (n, { "flip it again", "another flip", "different flip", "flip it different", "flip it differently", "new flip", "flip again", "chop it different", "chop it differently" }))
    {
        const auto clip = m.spec.around;
        const auto style = juce::String (styleById (m.spec.style).name);
        for (const auto c : { m.flipChannel, m.bedChannel })
            if (c >= 0) tool ("mix", obj ({ { "channel", c }, { "muted", true } }));
        beatAround (clip, style, ! m.spec.noChords);
        return true;
    }

    // ---- the channel meant
    const auto session = tool ("get_session", obj ({}));
    const auto* list = session["channels"].getArray();
    if (list == nullptr || list->isEmpty()) return false;
    juce::String called;
    const auto channel = channelNamed (n, session, called);
    const bool byNumber = called.startsWith ("channel ");
    // 1.3: "the drums" when no channel has that name: every drum part through one bus (the Drums Bus insert)
    const bool drumGroup = channel < 0 && wantsDrumGroup (n);
    if (channel < 0 && ! drumGroup) return false;
    juce::var it;
    if (drumGroup)
    {
        const auto bus = tool ("drum_bus", obj ({}));
        if (bus.hasProperty ("error")) { say (bus["error"].toString() + "."); return true; }
        it = obj ({ { "name", "The Drums Bus" }, { "mixer_track", bus["mixer_track"] }, { "channel", -1 }, { "parts", bus["channels"] } });
        called = has (n, "drum bus") ? "drum bus" : "drums";
    }
    for (const auto& c : *list)
        if (! drumGroup && (int) c["channel"] == channel) it = c;
    const auto name = it["name"].toString();
    const auto track = (int) it["mixer_track"];
    const auto after = (" " + n + " ").fromFirstOccurrenceOf (" " + called + " ", false, false).trim(); // what is said after its name
    const auto failed = [this] (const juce::var& r) {
        if (! r.hasProperty ("error")) return false;
        say (r["error"].toString() + ".");
        return true;
    };

    // ---- effects off
    if (hasAny (n, { "no effects", "remove the effects", "remove effects", "take the effects off", "take off the effects", "clear the effects", "dry", "without effects", "make it dry" }))
    {
        if (track <= 0) { say (name + " plays straight into the master: it has no effects of its own."); return true; }
        const auto r = tool ("clear_effects", obj ({ { "mixer_track", track } }));
        if (! failed (r)) say ((int) r["removed"] > 0 ? name + " is dry now." : name + " had no effects on it.");
        return true;
    }

    // ---- an effect on it
    {
        struct Fx { std::initializer_list<const char*> words; const char* chain; const char* is; };
        static const Fx fx[] {
            { { "underwater", "muffled", "muffle", "submerged" }, "Underwater", "muffled and moving, underwater" },
            { { "phone", "telephone", "phone call", "radio" }, "Phone Call", "down a phone line" },
            { { "robot", "robotic" }, "Robot", "a robot now" },
            { { "ghost", "ghostly", "reverse reverb", "haunted" }, "Ghost", "dissolving in reversed reverb" },
            { { "glitch", "glitchy", "stutter", "stutters" }, "Glitch Drops", "rolling and diving at the ends of the bars" },
            { { "gate", "gated", "trance gate" }, "Trance Chop", "chopped in sixteenths" },
            { { "rotary", "leslie", "spinning" }, "Spinning Organ", "through a rotating speaker" },
            { { "wide", "wider", "widen", "spread" }, "Dream Pad", "wide and far" },
            { { "echo", "echoes", "delay", "dub" }, "Dub Echo", "with dark echoes" },
            { { "reverb", "verb", "hall", "spacious", "more space", "wet", "wetter" }, "Big Hall", "in a big hall" },
            { { "tape", "vinyl", "dusty", "wobble", "wobbly", "lofi", "warped", "vhs", "bitcrush", "bitcrusher", "bit crusher", "bit crush", "crunchy" }, "Lo-Fi Tape", "through worn tape" },
            { { "pump", "pumping", "sidechain", "side chain", "duck", "ducking" }, "Club Pump", "breathing on every beat" },
            { { "distort", "distorted", "distortion", "crush", "crushed", "blown out", "grit", "gritty", "saturate", "saturation", "dirty", "dirtier" }, "Phonk", "blown out" },
            { { "punch", "punchy", "punchier", "knock", "compress", "compression", "compressor" }, "Drum Punch", "hitting harder" } };
        const bool asks = hasAny (n, { "put", "add", "give", "make", "more", "throw", "with", "on", "through", "run", "apply", "need", "needs", "want", "get" });
        if (asks && ! hasAny (n, { "beat", "song", "less", "drummer" }))
            for (const auto& f : fx)
                if (hasAny (n, f.words))
                {
                    if (track <= 0) { say (name + " has no mixer track of its own yet. Give it one in the Channel Rack (the number beside its name) and ask again."); return true; }
                    const auto low = name.containsIgnoreCase ("808") || name.containsIgnoreCase ("bass");
                    const auto chain = juce::String (f.chain) == "Phonk" && low ? juce::String ("808 Grit") : juce::String (f.chain);
                    const auto r = tool ("vocal_preset", obj ({ { "mixer_track", track }, { "preset", chain } }));
                    if (! failed (r)) say (name + " is " + f.is + " (" + chain + ", on mixer track " + juce::String (track) + "). Say \"" + name.toLowerCase() + " dry\" to take it off.");
                    return true;
                }
    }

    if (drumGroup)
    {
        const auto track = (int) it["mixer_track"];
        if (hasAny (n, { "louder", "quieter", "up", "down", "mute", "unmute", "solo" }))
        {
            const bool off = hasAny (n, { "mute" }) && ! has (n, "unmute");
            const auto r = hasAny (n, { "mute", "unmute" }) ? tool ("mix", obj ({ { "mixer_track", track }, { "muted", off } }))
                                                        : [&] {
                                                              juce::Array<juce::var> parts;
                                                              if (const auto* ch = it["parts"].getArray())
                                                                  for (const auto& c : *ch) parts.add (obj ({ { "channel", c }, { "db", hasAny (n, { "louder", "up" }) ? 3.0 : -3.0 } }));
                                                              return tool ("level_parts", obj ({ { "parts", parts } }));
                                                          }();
            if (! r.hasProperty ("error")) say (hasAny (n, { "mute", "unmute" }) ? juce::String (off ? "The drums are muted." : "The drums are back.")
                                                                                 : juce::String ("The drums are ") + (hasAny (n, { "louder", "up" }) ? "up" : "down") + " 3 dB, all together (Drums Bus, mixer track " + juce::String (track) + ").");
            else say (r["error"].toString() + ".");
            return true;
        }
        say ("All the drums play through one bus now: the Drums Bus, mixer track " + juce::String (track) + ". Say \"put reverb on the drums\", \"punch on the drums\" or \"drums dry\".");
        return true;
    }

    // ---- left and right
    if (hasAny (n, { "pan", "to the left", "to the right", "center", "centre", "in the middle" }))
    {
        double amount = 0.35;
        for (const auto& w : t)
            if (w.containsOnly ("0123456789") && w != "808" && w.isNotEmpty() && ! byNumber) amount = juce::jlimit (0.0, 1.0, w.getDoubleValue() / 100.0);
        if (hasAny (n, { "hard left", "hard right", "all the way" })) amount = 1.0;
        const auto pan = hasAny (n, { "left" }) ? -amount : hasAny (n, { "right" }) ? amount : 0.0;
        if (! failed (tool ("mix", obj ({ { "channel", channel }, { "pan", pan } })))) say (name + (pan == 0.0 ? juce::String (" sits in the middle.") : " sits " + juce::String (juce::roundToInt (std::abs (pan) * 100.0)) + "% " + (pan < 0 ? "left." : "right.")));
        return true;
    }

    // ---- so many dB, or up and down on a project that isn't a beat of mine
    {
        const bool down = hasAny (n, { "down", "quieter", "softer", "lower", "less", "too loud" }), up = hasAny (n, { "up", "louder", "boost", "raise", "higher", "too quiet" });
        double db = 0.0;
        for (int i = 0; i < t.size(); ++i)
        {
            if (t[i].endsWith ("db") && t[i].length() > 2 && t[i].dropLastCharacters (2).containsOnly ("0123456789")) db = t[i].dropLastCharacters (2).getDoubleValue();
            if (i > 0 && (t[i] == "db" || t[i].startsWith ("decibel")) && t[i - 1].containsOnly ("0123456789")) db = t[i - 1].getDoubleValue();
        }
        if ((up || down) && (db > 0.0 || ! m.built) && ! hasAny (n, { "semitone", "semitones", "octave", "octaves", "pitch" }))
        {
            if (db <= 0.0) db = hasAny (n, { "a lot", "way", "much" }) ? 6.0 : hasAny (n, { "a bit", "a little", "slightly" }) ? 1.5 : 3.0;
            juce::Array<juce::var> parts;
            parts.add (obj ({ { "channel", channel }, { "db", down ? -db : db } }));
            const auto r = tool ("level_parts", obj ({ { "parts", parts } }));
            if (! failed (r)) say (name + (down ? " down " : " up ") + juce::String (db, db == std::floor (db) ? 0 : 1) + " dB.");
            return true;
        }
        if (! m.built && hasAny (n, { "mute", "unmute" }))
        {
            const auto off = has (n, "mute");
            if (! failed (tool ("mix", obj ({ { "channel", channel }, { "muted", off } })))) say (name + (off ? " is muted." : " is back."));
            return true;
        }
    }

    // ---- another sound on it
    const auto drumPart = m.built && [&] { for (auto r : { "kick", "clap", "snare", "hats", "openhat", "perc", "fx" }) if (const auto c = m.channels.find (r); c != m.channels.end() && c->second == channel) return true; return false; }();
    if (! drumPart && ! hasAny (n, { "beat", "song" }))
    {
        juce::String want;
        const auto other = hasAny (n, { "another sound", "different sound", "other sound", "new sound", "change the sound", "switch the sound", "swap the sound" });
        if (hasAny (n, { "change", "make", "turn", "swap", "switch", "replace", "set", "put" }) || other)
            for (auto word : { "sound like", "to", "into", "for", "with", "be", "a", "an", "on" })
                if (after.startsWith (juce::String (word) + " "))
                {
                    want = after.substring (juce::String (word).length()).trim();
                    break;
                }
        if (want.isEmpty() && has (n, "instead of")) // "a santoor instead of the piano"
            want = n.upToFirstOccurrenceOf (" instead of ", false, false).trim();
        if (want.isEmpty() && has (n, "use") && hasAny (n, { "for the", "for", "on the" })) // "use a harp for the melody"
            want = n.fromFirstOccurrenceOf (" use ", false, false).upToFirstOccurrenceOf (has (n, "for the") ? " for the " : has (n, "on the") ? " on the " : " for ", false, false).trim();
        juce::StringArray w;
        w.addTokens (want, " ", "");
        for (const auto* skip : { "a", "an", "the", "some", "please", "use", "put", "sound", "like", "sounding", "instead", "to", "into", "be", "more", "me", "i", "want", "give", "bro", "now", "different", "another", "new", "something" }) w.removeString (skip);
        w.removeEmptyStrings();
        want = w.joinIntoString (" ");
        // (a level, a mood, a key or a number is not a sound)
        for (const auto& x : w)
            if (x.containsAnyOf ("0123456789") || juce::StringArray { "louder", "quieter", "softer", "bit", "lot", "little", "brighter", "darker", "faster", "slower", "higher", "lower", "busier", "simpler", "shorter",
                                                                     "longer", "half", "double", "minor", "major", "key", "hook", "verse", "intro", "outro", "less", "up", "down", "off", "out", "it" }.contains (x)) want = {};
        // (a sound the beat builder knows: it changes the beat's plan with it)
        if (m.built && want.isNotEmpty() && (m.channels.count ("melody") > 0 || m.channels.count ("chords") > 0))
        {
            const auto isMelody = m.channels.count ("melody") > 0 && m.channels[juce::String ("melody")] == channel;
            Spec probe;
            readSounds (" " + juce::String (isMelody ? "melody " : "chords ") + want + " ", probe);
            if (probe.chordSound.isNotEmpty() || probe.melodySound.isNotEmpty()) return false;
        }
        if (want.isNotEmpty() || other)
        {
            static std::map<int, std::pair<juce::String, int>> last; // (the sound asked for on a channel, and how often: "another sound" gives the next one like it)
            if (want.isEmpty()) want = last.count (channel) > 0 ? last[channel].first : name;
            const auto found = tool ("find_sounds", obj ({ { "sound", want } }));
            if ((int) found["matches"] > 0)
            {
                auto& l = last[channel];
                l = { want, l.first == want ? l.second + 1 : 0 };
                const auto r = tool ("set_sound", obj ({ { "channel", channel }, { "sound", want }, { "take", l.second } }));
                if (! failed (r))
                    say (name + " plays " + r["sound"].toString() + " now, same notes." + ((int) r["others_like_it"] > 0 ? " Say \"another sound for " + (byNumber ? called : "the " + called) + "\" for one of " + r["others_like_it"].toString() + " more like it." : ""));
                return true;
            }
        }
    }
    return false;
}

void LocalBrain::renderParts (const juce::StringArray& roles)
{
    for (std::size_t i = 0; i < mem->sections.size(); ++i)
        for (const auto& role : roles)
            queue (i == 0 ? juce::String ("Writing the ") + (role == "hats" ? "hats" : role == "bass" ? "808" : role) : juce::String(), [this, i, role] {
                auto& m = *mem;
                const auto& sec = m.sections[i];
                const auto ch = channelFor (role);
                if (sec.pattern < 0 || ch < 0) return;
                const auto& sty = styleById (m.spec.style);
                Composer c { sty, m.spec, m.spec.root, m.spec.scale, {} };
                for (auto d : m.progression) c.chords.push_back (chordOf (m.spec.root, m.spec.scale, d, sty.extension));
                while (c.chords.size() < 4) c.chords.push_back (c.chords.empty() ? chordOf (m.spec.root, m.spec.scale, 0, 3) : c.chords.back());
                auto clear = [&] { tool ("clear_notes", obj ({ { "pattern", sec.pattern }, { "channel", ch } })); };
                const bool kitSound = m.roleSound[role].startsWith ("kit");
                auto drums = [&] (const juce::String& stepsText, double velocity) {
                    if (stepsText.isEmpty()) { clear(); return; }
                    auto steps = stepsText.removeCharacters ("| ");
                    if (steps.isEmpty()) { clear(); return; }
                    while (steps.length() < 64) steps << steps;
                    steps = steps.substring (0, 64);
                    if (sec.variation)
                    {
                        // the last bar turns the section round: the kick makes room, the backbeat rolls, the hats stop short
                        const auto end = role == "kick" ? juce::String ("x---------------") : role == "clap" || role == "snare" ? juce::String (steps.substring (48, 60) + (sty.bpm < 100 ? "x-xx" : "xxrr"))
                                         : role == "hats" ? steps.substring (48, 58) + "------" : juce::String ("----------------");
                        steps = steps.substring (0, 48) + (role == "kick" ? steps.substring (48, 56) + "--------" : end);
                    }
                    // 1.7.5: the drop-out before a hook: the kick, hats and percussion stop for the last two beats while the
                    // riser climbs, so the hook lands on its first beat (the backbeat stays, to carry the count)
                    if (sec.lift && (role == "kick" || role == "hats" || role == "openhat" || role == "perc"))
                        steps = steps.substring (0, 56) + "--------";
                    auto in = obj ({ { "pattern", sec.pattern }, { "channel", ch }, { "steps", steps }, { "bars", 4 },
                                     { "velocity", juce::jlimit (0.05, 1.0, velocity) }, { "mode", "replace" } });
                    if (kitSound && padKeyFor (role) >= 0) in.getDynamicObject()->setProperty ("note", music::noteName (padKeyFor (role)));
                    tool ("write_drums", in);
                };
                auto notes = [&] (const juce::Array<juce::var>& list) {
                    if (list.isEmpty()) { clear(); return; }
                    tool ("write_notes", obj ({ { "pattern", sec.pattern }, { "channel", ch }, { "notes", list }, { "mode", "replace" } }));
                };
                const auto level = sty.drumLevel;
                if (role == "fx")
                {
                    // the FX kit: an impact and a crash where a hook lands, a riser through the bar before one
                    juce::Array<juce::var> list;
                    if (sec.lands) list.add (c.note (36, 0.0, 2.0, 0.85));
                    if (sec.lift) list.add (c.note (41, 12.0, 4.0, 0.6));
                    if (sec.lift) list.add (c.note (49, 14.0, 2.0, 0.6));
                    notes (list);
                    return;
                }
                if (role == "kick") sec.drums ? drums (c.kickSteps(), level) : clear();
                else if (role == "clap" || role == "snare") sec.drums ? drums (c.backbeatSteps(), 0.9 * level) : clear();
                else if (role == "hats") sec.drums ? drums (c.hatSteps (m.spec.hatDensity + sec.hatShift), 0.68 * level) : clear();
                else if (role == "openhat") sec.drums && sec.openHat ? drums (c.pick (sty.openHats, m.spec.drumSeed), 0.5 * level) : clear();
                else if (role == "perc") sec.drums ? drums (c.pick (sty.percs, m.spec.drumSeed), 0.45 * level) : clear();
                else if (role == "bass")
                {
                    if (! sec.bass) { clear(); return; }
                    auto list = c.bass();
                    if (sec.lift) // (1.7.5: the 808 drops out with the drums, two beats before the hook)
                    {
                        juce::Array<juce::var> kept;
                        for (const auto& nv : list)
                        {
                            const auto start = (double) nv["start"];
                            if (start >= 14.0) continue;
                            if (start + (double) nv["length"] > 14.0) nv.getDynamicObject()->setProperty ("length", juce::jmax (0.05, 14.0 - start - 0.02));
                            kept.add (nv);
                        }
                        list = kept;
                    }
                    notes (list);
                }
                else if (role == "chords") sec.chords ? notes (c.chordNotes (soundById (m.spec.chordSound))) : clear();
                else if (role == "melody")
                    sec.melody && m.spec.melodySound.isNotEmpty() ? notes (c.melody (soundById (m.spec.melodySound), sec.melodyLevel)) : clear();
            });
}

void LocalBrain::beatAround (int clip, const juce::String& style, bool chords, bool voice, double askedBpm)
{
    auto& m = *mem;
    const auto info = tool ("analyse_clip", clip >= 0 ? obj ({ { "clip", clip } }) : obj ({}));
    if (info.hasProperty ("error"))
    {
        say ("I can't build around that: " + info["error"].toString() + ".");
        if (! handling) startSteps();
        return;
    }
    clip = (int) info["clip"];
    m.focusClip = clip;
    m.aroundName = info["name"].toString();
    auto spec = Spec();
    const auto named = style.isNotEmpty() ? findStyle (normalise (style)) : juce::String();
    spec.style = named.isNotEmpty() ? named : (m.built ? m.spec.style : juce::String ("trap"));
    // 0.9: the beat keeps its style's own tempo and the sample is flipped to it (chops for the hooks, a dark bed for the
    // verses); a sample with no steady beat keeps the old way: it loops as it is and the beat follows it
    m.flipChannel = m.bedChannel = -1;
    if (info.hasProperty ("root"))
    {
        spec.root = (int) info["root"];
        spec.scale = (bool) info["minor"] ? minor : major;
    }
    spec.voice = voice;
    if (voice)
    {
        // the beat goes to the voice: at the tempo asked for, or the voice's own (doubled or halved into the style's range)
        const auto& st = styleById (spec.style);
        auto bpm = askedBpm > 0.0 ? askedBpm : info.hasProperty ("bpm") ? (double) info["bpm"] : 0.0;
        if (askedBpm <= 0.0 && bpm > 0.0)
        {
            while (bpm < st.bpmLo * 0.8) bpm *= 2.0;
            while (bpm > st.bpmHi * 1.25) bpm *= 0.5;
        }
        spec.bpm = bpm > 0.0 ? bpm : st.bpm;
        // a song as long as the voice, and four bars out
        const auto bars = (int) std::ceil ((double) info["seconds"] * spec.bpm / 240.0 / 4.0 - 0.05) * 4;
        std::vector<std::pair<juce::String, int>> plan;
        const std::pair<const char*, int> shape[] { { "Verse", 8 }, { "Hook", 8 }, { "Verse", 16 }, { "Hook", 8 } };
        int covered = 0;
        for (int k = 0; covered < juce::jlimit (8, 200, bars); ++k)
        {
            const auto& [name, length] = shape[k % 4];
            const auto now = juce::jmin (length, juce::jlimit (8, 200, bars) - covered);
            plan.emplace_back (name, now);
            covered += now;
        }
        plan.emplace_back ("Outro", 4);
        m.plan = plan;
        planThisTurn = true;
    }
    else if (info.hasProperty ("bpm"))
    {
        const auto& st = styleById (spec.style);
        const auto own = (double) info["bpm"];
        // the tempo inside the style's range that needs the least pitching
        double best = st.bpm, least = 1.0e9;
        for (int t = st.bpmLo; t <= st.bpmHi; ++t)
        {
            const auto shift = 12.0 * std::log2 (t / own);
            const auto folded = std::abs (shift - 12.0 * std::round (shift / 12.0));
            const auto cost = std::abs (folded - std::round (folded)) + 0.22 * folded + 0.01 * std::abs (t - st.bpm);
            if (cost < least) least = cost, best = t;
        }
        spec.bpm = best;
        static const char* const ways[] { "chops", "chops", "stutter", "reverse", "halftime" };
        const auto f = tool ("flip_sample", obj ({ { "clip", clip }, { "bpm", spec.bpm }, { "seed", flipSeed + 1 }, { "style", juce::String (ways[flipSeed % 5]) } }));
        ++flipSeed;
        if (f.hasProperty ("flip_channel"))
        {
            m.flipChannel = (int) f["flip_channel"];
            m.bedChannel = (int) f["bed_channel"];
            if (f.hasProperty ("root")) spec.root = (int) f["root"];
        }
        else tool ("warp_clip", obj ({ { "clip", clip } }));
    }
    spec.noChords = ! chords;
    spec.noMelody = true; // (the sample is the melody)
    spec.around = clip;
    spec.seed = juce::Random().nextInt (100000);
    spec.drumSeed = spec.seed % 7;
    spec.chordSeed = spec.seed % 11;
    spec.melodySeed = spec.seed % 13;
    m.spec = spec;
    juce::String intro = "Building a " + juce::String (styleById (spec.style).name) + " beat around \"" + m.aroundName + "\"";
    if (info.hasProperty ("bpm")) intro << " (" << juce::String ((double) info["bpm"], 0) << " BPM";
    if (info.hasProperty ("key")) intro << (info.hasProperty ("bpm") ? ", " : " (") << info["key"].toString();
    if (info.hasProperty ("bpm") || info.hasProperty ("key")) intro << ")";
    if (voice)
        say (intro + ": your voice stays exactly as you recorded it. The beat runs at " + juce::String (spec.bpm, 0) + " BPM in its key, as long as the voice is. If it drifts from the voice, tell me the tempo: \"make a beat for this acapella at 140\".");
    else
    say (intro + (m.flipChannel >= 0 ? ": I'm chopping it for the hooks and darkening it for the verses, with drums and an 808 in its new key at " + juce::String (spec.bpm, 0) + " BPM." : juce::String (": drums and an 808 in its key, arranged under it.")));
    build (true);
    if (! handling) startSteps();
}

void LocalBrain::setFocusClip (int clip) { mem->focusClip = clip; }

void LocalBrain::sampleAdded (int clip)
{
    mem->focusClip = clip;
    const auto info = tool ("analyse_clip", obj ({ { "clip", clip } }));
    juce::String text = "Got \"" + info["name"].toString() + "\" on the Playlist";
    if (info.hasProperty ("bpm") || info.hasProperty ("key"))
    {
        text << " (";
        if (info.hasProperty ("bpm")) text << juce::String ((double) info["bpm"], 0) << " BPM";
        if (info.hasProperty ("key")) text << (info.hasProperty ("bpm") ? ", " : "") << info["key"].toString();
        text << ")";
    }
    text << ". What should we do with it?\n"
            "- \"build a beat around it\" (add a style: \"drill beat around it\")\n"
            "- \"remix it as lo-fi jazz\" (AI remix on the Sk@H music engine)\n"
            "- \"flip it\" (stems to MIDI, remade with Scattah's instruments)\n"
            "- \"chop it\" to pads, \"warp it\" to the grid, \"convert the melody to MIDI\", \"split stems\"";
    say (text);
}

void LocalBrain::flipDone (bool ok, const FlipResult& result)
{
    mem->flipRunning = false;
    if (! ok) return;
    mem->flipped = true;
    mem->flip = result;
    mem->context = "flip";
    juce::String text = "Flipped \"" + result.name + "\".";
    if (result.bpm > 0) text << " Tempo: " << juce::String (result.bpm, 1) << " BPM (the project follows it).";
    if (result.key.isNotEmpty()) text << " Key: " << result.key << ".";
    juce::StringArray parts;
    for (const auto& [part, ch] : result.parts)
        if (! part.startsWith ("drums")) parts.add (part);
    text << "\nI split it into stems, turned them into MIDI and remade them with Scattah's instruments";
    if (! parts.isEmpty()) text << " (" << parts.joinIntoString (", ") << " and the drums)";
    if (result.keptAudio)
        text = "Your editable MIDI copy is ready: I split the beat into stems, turned them into notes and rebuilt them on Scattah's instruments"
               + (parts.isEmpty() ? juce::String() : " (" + parts.joinIntoString (", ") + " and the drums)")
               + ". The AI audio keeps playing; the MIDI copy is muted on its own channels. Unmute them (or say \"unmute the MIDI\") to layer, "
                 "swap sounds, or change notes in the Piano Roll. Say \"make it drill\", \"new drums\" or \"in F minor\" to remake the copy.";
    else
        text << ". The original audio is muted so you hear the remake; say \"unmute the original\" to compare.\n\n"
                "Now remix it: \"make it drill\", \"new drums\", \"up 2 semitones\", \"in F minor\", \"tempo 150\". Everything is editable in the Piano Roll.";
    say (text);
}
} // namespace lynx::skah
