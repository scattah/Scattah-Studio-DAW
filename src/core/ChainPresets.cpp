#include "core/ChainPresets.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "core/Effects.h"
#include "core/GoalKnobs.h"

#ifndef TR_NOOP
 #define TR_NOOP(text) text // marks a literal for translation (tools/i18n_keys.py scans core too)
#endif

namespace lynx::chains
{
namespace
{
Step knob (int goal, float amount)
{
    Step s;
    s.goal = goal;
    s.amount = amount;
    return s;
}

Step plain (EffectKind kind, float mix, std::vector<std::pair<const char*, float>> params = {})
{
    Step s;
    s.kind = kind;
    s.mix = mix;
    s.params = std::move (params);
    return s;
}

bool sameSlot (const EffectSlot& a, const EffectSlot& b) noexcept
{
    if (a.kind != b.kind || a.enabled != b.enabled || a.goal != b.goal || std::abs (a.mix - b.mix) > 1.0e-4f)
        return false;
    if (a.goal != 0 && std::abs (a.goalAmount - b.goalAmount) > 1.0e-4f)
        return false;
    const auto used = std::min (a.params.size(), effectInfo (a.kind).params.size());
    for (std::size_t i = 0; i < used; ++i)
        if (std::abs (a.params[i] - b.params[i]) > 1.0e-4f)
            return false;
    return true;
}
} // namespace

const std::vector<Preset>& factory()
{
    using namespace goals;
    using K = EffectKind;
    // clang-format off
    static const std::vector<Preset> list {
        { "Clear Voice", "Voice", TR_NOOP ("Even, bright and a little room"), 1.0f,
          { knob (level, 0.40f), knob (brighter, 0.30f), knob (room, 0.18f) } }, // (190dg: Level 0.45 → 0.40, Brighter 0.35 → 0.30: peaks)
        { "Radio Booth", "Voice", TR_NOOP ("Close, warm and steady"), 1.0f,
          { knob (level, 0.60f), plain (K::hushDeEsser, 1.0f), knob (warm, 0.30f) } },
        { "Big Chorus", "Voice", TR_NOOP ("Doubled and wide, with space"), 1.0f,
          { knob (level, 0.40f), plain (K::geminiDoubler, 0.35f), knob (room, 0.45f), knob (echo, 0.20f) } },
        { "Whisper Air", "Voice", TR_NOOP ("Airy and soft"), 0.85f,
          { knob (brighter, 0.60f), knob (level, 0.30f), knob (room, 0.30f) } },

        { "Clean Shimmer", "Guitar", TR_NOOP ("Clean, glassy and moving"), 1.0f,
          { knob (level, 0.30f), knob (brighter, 0.30f), plain (K::orbit, 0.30f), knob (room, 0.25f) } },
        { "Crunch Stack", "Guitar", TR_NOOP ("Bite with body"), 1.0f,
          { knob (dirty, 0.45f), knob (bass, 0.25f), knob (room, 0.15f) } },
        { "Wall of Fuzz", "Guitar", TR_NOOP ("Thick, long and loud"), 1.0f,
          { knob (dirty, 0.85f), knob (level, 0.40f), knob (echo, 0.20f) } },

        { "Round Low", "Bass", TR_NOOP ("Full and even"), 1.0f,
          { knob (bass, 0.50f), knob (level, 0.45f) } },
        { "Growl", "Bass", TR_NOOP ("Grit on top, clean lows underneath"), 0.70f,
          { knob (dirty, 0.40f), knob (level, 0.50f) } },
        { "Sub Glue", "Bass", TR_NOOP ("Deep and warm"), 1.0f,
          { knob (warm, 0.40f), knob (bass, 0.60f) } },

        { "Tight Kit", "Drums", TR_NOOP ("Snappy and controlled"), 1.0f,
          { knob (punch, 0.50f), knob (level, 0.30f) } },
        { "Smash Room", "Drums", TR_NOOP ("Crushed room under the dry kit"), 0.60f,
          { knob (punch, 0.40f), knob (dirty, 0.30f), knob (room, 0.35f) } },
        { "Dusty Break", "Drums", TR_NOOP ("Old, soft and gritty"), 1.0f,
          { knob (warm, 0.60f), plain (K::lofi, 0.45f, { { "Rate", 0.35f }, { "Bits", 0.30f } }), knob (level, 0.40f) } },

        { "Soft Felt", "Keys", TR_NOOP ("Warm and close"), 1.0f,
          { knob (warm, 0.45f), knob (room, 0.30f) } },
        { "Glass Keys", "Keys", TR_NOOP ("Bright with a light echo"), 1.0f,
          { knob (brighter, 0.50f), knob (echo, 0.25f), knob (room, 0.20f) } },
        { "Wide Stage", "Keys", TR_NOOP ("Wide and far"), 1.0f,
          { plain (K::orbit, 0.35f), knob (room, 0.50f) } },

        { "Old Tape", "Lo-fi", TR_NOOP ("Saturated, dull and a little wobbly"), 1.0f,
          { knob (warm, 0.80f), plain (K::lofi, 0.30f, { { "Rate", 0.25f }, { "Bits", 0.20f } }), knob (echo, 0.15f) } },
        { "Pocket Radio", "Lo-fi", TR_NOOP ("Small, crunchy speaker"), 1.0f,
          { knob (dirty, 0.30f), plain (K::lofi, 0.70f, { { "Rate", 0.55f }, { "Bits", 0.45f } }), knob (level, 0.50f) } },
        { "Worn Cassette", "Lo-fi", TR_NOOP ("Soft highs and a short room"), 0.90f,
          { knob (warm, 0.65f), knob (level, 0.35f), knob (room, 0.20f) } },

        // Sk@H AutoPitch: Scattah Tune in the styles people ask for, on the Chromatic scale (the nearest note, so it fits any
        // key; set Key / Scale on the Tune, or let Sk@H set them from the song). Retune is 400·v² ms.
        { "AutoPitch Classic", "AutoPitch", TR_NOOP ("The classic tuned vocal: smooth and in tune"), 1.0f,
          { plain (K::lynxTune, 1.0f, { { "Scale", 0.0f }, { "Retune", 0.25f }, { "Humanize", 0.15f } }), knob (level, 0.40f), knob (room, 0.15f) } },
        { "AutoPitch Hard", "AutoPitch", TR_NOOP ("Instant snap, the modern rap sound"), 1.0f,
          { plain (K::lynxTune, 1.0f, { { "Scale", 0.0f }, { "Retune", 0.0f }, { "Humanize", 0.0f } }), plain (K::hushDeEsser, 1.0f),
            knob (level, 0.50f), knob (echo, 0.15f) } },
        { "AutoPitch Robot", "AutoPitch", TR_NOOP ("Snapped and robotic"), 1.0f,
          { plain (K::lynxTune, 1.0f, { { "Scale", 0.0f }, { "Retune", 0.0f } }), plain (K::voiceShift, 1.0f, { { "Mode", 1.0f }, { "Mix", 0.35f } }),
            knob (level, 0.55f) } },
        { "AutoPitch Big Harmony", "AutoPitch", TR_NOOP ("Tuned, with an octave and a fifth singing along"), 1.0f,
          { plain (K::lynxTune, 1.0f, { { "Scale", 0.0f }, { "Retune", 0.2f } }), plain (K::geminiDoubler, 0.35f, { { "V1 octave", 1.0f } }),
            plain (K::voiceShift, 1.0f, { { "Pitch", 19.0f / 24.0f }, { "Mix", 0.28f } }), knob (room, 0.30f) } },
        { "AutoPitch Duet", "AutoPitch", TR_NOOP ("Tuned and doubled, wide"), 1.0f,
          { plain (K::lynxTune, 1.0f, { { "Scale", 0.0f }, { "Retune", 0.22f } }), plain (K::geminiDoubler, 0.50f), knob (room, 0.20f) } },
        { "AutoPitch Natural", "AutoPitch", TR_NOOP ("Gentle: keeps your slides and vibrato"), 1.0f,
          { plain (K::lynxTune, 1.0f, { { "Scale", 0.0f }, { "Retune", 0.45f }, { "Humanize", 0.60f }, { "Flex-Tune", 0.40f } }),
            knob (level, 0.35f) } },

        { "Rap Vocal", "Voice", TR_NOOP ("Clean, upfront and punchy"), 1.0f,
          { plain (K::quellDenoiser, 1.0f), knob (level, 0.55f), plain (K::hushDeEsser, 1.0f), knob (brighter, 0.25f), knob (echo, 0.12f) } },
        { "Trap Vocal", "Voice", TR_NOOP ("Tuned hard, bright, with echo"), 1.0f,
          { plain (K::lynxTune, 1.0f, { { "Scale", 0.0f }, { "Retune", 0.0f } }), knob (level, 0.55f), knob (brighter, 0.35f), knob (echo, 0.25f),
            knob (room, 0.20f) } },
        { "R&B Vocal", "Voice", TR_NOOP ("Smooth, warm and roomy"), 1.0f,
          { plain (K::lynxTune, 1.0f, { { "Scale", 0.0f }, { "Retune", 0.40f }, { "Humanize", 0.50f } }), knob (level, 0.40f), knob (warm, 0.20f),
            knob (room, 0.35f), knob (echo, 0.20f) } },
        { "Lo-fi Vocal", "Voice", TR_NOOP ("Dusty, warm and far"), 1.0f,
          { knob (warm, 0.60f), plain (K::lofi, 0.35f, { { "Rate", 0.30f }, { "Bits", 0.25f } }), knob (room, 0.25f) } },
        // Scattah Studio 0.7.3, Sk@H Vocal Studio: the modern melodic sounds, asked for in words ("make my vocal wavey")
        { "Wavey Melodic", "Voice", TR_NOOP ("Snapped tune, wide doubles, long echoes: the wavey melodic sound"), 1.0f,
          { plain (K::lynxTune, 1.0f, { { "Scale", 0.0f }, { "Retune", 0.05f }, { "Humanize", 0.10f } }), plain (K::hushDeEsser, 1.0f),
            knob (level, 0.50f), knob (brighter, 0.30f), plain (K::geminiDoubler, 0.30f), knob (echo, 0.35f), knob (room, 0.35f) } },
        { "Dark Toronto", "Voice", TR_NOOP ("Dark, warm and moody, in a big dim room"), 1.0f,
          { plain (K::lynxTune, 1.0f, { { "Scale", 0.0f }, { "Retune", 0.10f }, { "Humanize", 0.20f } }), knob (warm, 0.35f),
            knob (level, 0.50f), knob (echo, 0.30f), knob (room, 0.50f) } },
        { "Cloud Vocal", "Voice", TR_NOOP ("Floating far back in reverb, soft and doubled"), 1.0f,
          { plain (K::lynxTune, 1.0f, { { "Scale", 0.0f }, { "Retune", 0.15f } }), knob (warm, 0.20f), plain (K::geminiDoubler, 0.40f),
            knob (echo, 0.45f), knob (room, 0.75f) } },
        { "Airy Falsetto", "Voice", TR_NOOP ("Bright and breathy on top, gently tuned"), 1.0f,
          { plain (K::lynxTune, 1.0f, { { "Scale", 0.0f }, { "Retune", 0.30f }, { "Humanize", 0.40f } }), plain (K::hushDeEsser, 1.0f),
            knob (brighter, 0.45f), plain (K::geminiDoubler, 0.25f), knob (room, 0.40f) } },
        { "Hook Double", "Voice", TR_NOOP ("A big doubled hook, tuned and upfront"), 1.0f,
          { plain (K::lynxTune, 1.0f, { { "Scale", 0.0f }, { "Retune", 0.10f } }), plain (K::geminiDoubler, 0.60f), knob (level, 0.50f),
            knob (brighter, 0.25f), knob (room, 0.25f) } },
        { "Adlib Echo", "Voice", TR_NOOP ("Thin, bright adlibs throwing long echoes"), 1.0f,
          { plain (K::lynxTune, 1.0f, { { "Scale", 0.0f }, { "Retune", 0.0f } }), knob (brighter, 0.40f), knob (echo, 0.60f), knob (room, 0.30f) } },

        // Scattah Studio 0.9: Tune's harmonies and doubles inside, one for each kind of modern vocal
        { "Icy Melodic", "Voice", TR_NOOP ("Snapped, bright and cold, two doubles wide, ping of echo"), 1.0f,
          { plain (K::lynxTune, 1.0f, { { "Scale", 0.0f }, { "Retune", 0.0f }, { "Humanize", 0.10f }, { "Formant shift", 0.54f }, { "Harmony", 1.0f }, { "Harmony level", 0.35f }, { "Harmony width", 1.0f } }), plain (K::hushDeEsser, 1.0f),
            knob (level, 0.50f), knob (brighter, 0.35f), knob (echo, 0.30f), knob (room, 0.25f) } },
        { "Low Haze Vocal", "Voice", TR_NOOP ("Low, tuned and hazy, an octave shadow underneath"), 1.0f,
          { plain (K::lynxTune, 1.0f, { { "Scale", 0.0f }, { "Retune", 0.12f }, { "Humanize", 0.15f }, { "Formant shift", 0.43f }, { "Harmony", 5.0f / 9.0f }, { "Harmony level", 0.22f }, { "Harmony width", 0.4f } }),
            knob (warm, 0.40f), knob (level, 0.50f), knob (echo, 0.30f), knob (room, 0.45f) } },
        { "Night Falsetto", "Voice", TR_NOOP ("High and breathy in a long hall, a third above it far back"), 1.0f,
          { plain (K::lynxTune, 1.0f, { { "Scale", 0.0f }, { "Retune", 0.25f }, { "Humanize", 0.40f }, { "Breathiness", 0.22f }, { "Harmony", 1.0f / 9.0f }, { "Harmony level", 0.28f }, { "Harmony width", 0.8f } }), plain (K::hushDeEsser, 1.0f),
            knob (brighter, 0.35f), knob (level, 0.40f), knob (echo, 0.25f), knob (room, 0.60f) } },
        { "Silk Runs", "Voice", TR_NOOP ("Soulful: runs stay natural, thirds around them, warm plate"), 1.0f,
          { plain (K::lynxTune, 1.0f, { { "Scale", 0.0f }, { "Retune", 0.30f }, { "Humanize", 0.55f }, { "Flex-Tune", 0.25f }, { "Harmony", 3.0f / 9.0f }, { "Harmony level", 0.25f }, { "Harmony width", 0.9f } }), plain (K::hushDeEsser, 1.0f),
            knob (level, 0.42f), knob (warm, 0.15f), knob (brighter, 0.20f), knob (room, 0.40f), knob (echo, 0.15f) } },
        { "Psychedelic Rap", "Voice", TR_NOOP ("Hard tune, octaves either side, drive and swirling echo"), 1.0f,
          { plain (K::lynxTune, 1.0f, { { "Scale", 0.0f }, { "Retune", 0.0f }, { "Humanize", 0.0f }, { "Harmony", 6.0f / 9.0f }, { "Harmony level", 0.30f }, { "Harmony width", 1.0f } }), knob (dirty, 0.18f), knob (level, 0.55f),
            plain (K::orbit, 0.20f), knob (echo, 0.45f), knob (room, 0.40f) } },
        { "Space Croon", "Voice", TR_NOOP ("Smooth croon with a slow shake, a fifth floating above"), 1.0f,
          { plain (K::lynxTune, 1.0f, { { "Scale", 0.0f }, { "Retune", 0.17f }, { "Humanize", 0.25f }, { "Vibrato shape", 0.34f }, { "Vibrato depth", 0.20f }, { "Harmony", 4.0f / 9.0f }, { "Harmony level", 0.22f }, { "Harmony width", 0.8f } }),
            plain (K::hushDeEsser, 1.0f), knob (level, 0.45f), knob (warm, 0.20f), plain (K::orbit, 0.18f), knob (echo, 0.30f), knob (room, 0.45f) } },
        { "Melodic Rap", "Voice", TR_NOOP ("Tuned tight, upfront, light doubles and a short echo"), 1.0f,
          { plain (K::lynxTune, 1.0f, { { "Scale", 0.0f }, { "Retune", 0.06f }, { "Humanize", 0.10f }, { "Harmony", 1.0f }, { "Harmony level", 0.22f }, { "Harmony width", 1.0f } }), plain (K::hushDeEsser, 1.0f), knob (level, 0.58f),
            knob (brighter, 0.30f), knob (echo, 0.22f), knob (room, 0.18f) } },
        { "Baby Voice", "Voice", TR_NOOP ("Small, high and tuned hard"), 1.0f,
          { plain (K::lynxTune, 1.0f, { { "Scale", 0.0f }, { "Retune", 0.0f }, { "Formant shift", 0.75f } }), plain (K::hushDeEsser, 1.0f), knob (level, 0.55f), knob (brighter, 0.25f), knob (echo, 0.20f) } },
        { "Gospel Stack", "Voice", TR_NOOP ("You, and two more of you in the key: a third and a fifth up"), 1.0f,
          { plain (K::lynxTune, 1.0f, { { "Scale", 0.0f }, { "Retune", 0.22f }, { "Humanize", 0.30f }, { "Harmony", 7.0f / 9.0f }, { "Harmony level", 0.70f }, { "Harmony width", 1.0f } }), knob (level, 0.40f), knob (warm, 0.15f), knob (room, 0.45f) } },
        { "80s Night Vocal", "Voice", TR_NOOP ("Doubled and wide with a bright plate and an eighth-note echo"), 1.0f,
          { plain (K::lynxTune, 1.0f, { { "Scale", 0.0f }, { "Retune", 0.22f }, { "Humanize", 0.30f }, { "Harmony", 1.0f }, { "Harmony level", 0.45f }, { "Harmony width", 1.0f } }), plain (K::hushDeEsser, 1.0f), knob (level, 0.45f),
            knob (brighter, 0.40f), knob (echo, 0.35f), knob (room, 0.50f) } },
        { "Slowed Vocal", "Voice", TR_NOOP ("Down four semitones, body and all, washed in reverb"), 1.0f,
          { plain (K::lynxTune, 1.0f, { { "Scale", 0.0f }, { "Retune", 0.25f }, { "Transpose", 8.0f / 24.0f }, { "Formant preserve", 0.0f } }), knob (warm, 0.45f), knob (level, 0.40f), knob (room, 0.65f) } },

        // Master it: for the master track. Compressor -10 dB at 2:1 (glue), then the Apex Limiter into a -0.3 dB ceiling.
        { "Master Loud", "Master", TR_NOOP ("Loud and punchy, ready to post"), 1.0f,
          { plain (K::compressor, 1.0f, { { "Threshold", 0.75f }, { "Ratio", 1.0f / 19.0f } }),
            plain (K::apexLimiter, 1.0f, { { "Gain", 8.0f / 30.0f }, { "Ceiling", 1.0f - 0.3f / 30.0f } }) } },
        { "Master Balanced", "Master", TR_NOOP ("Even and clear, a little louder"), 1.0f,
          { knob (brighter, 0.12f), plain (K::compressor, 1.0f, { { "Threshold", 0.80f }, { "Ratio", 0.5f / 19.0f } }),
            plain (K::apexLimiter, 1.0f, { { "Gain", 4.0f / 30.0f }, { "Ceiling", 1.0f - 0.3f / 30.0f } }) } },
        { "Master Warm", "Master", TR_NOOP ("Warm, full and loud"), 1.0f,
          { knob (warm, 0.30f), plain (K::compressor, 1.0f, { { "Threshold", 0.75f }, { "Ratio", 1.0f / 19.0f } }),
            plain (K::apexLimiter, 1.0f, { { "Gain", 6.0f / 30.0f }, { "Ceiling", 1.0f - 0.3f / 30.0f } }) } },

        // Scattah Studio 0.8: the one-press chains from SPS, Scattah's portable studio
        { "Lo-Fi Tape", "One press", TR_NOOP ("Old sampler, worn tape, soft top"), 1.0f,
          { plain (K::lofi, 0.45f, { { "Rate", 0.35f }, { "Bits", 0.30f } }), knob (warm, 0.65f), plain (K::pocketWowFlutter, 0.60f) } },
        { "808 Grit", "One press", TR_NOOP ("More sub, more teeth, still controlled"), 1.0f,
          { knob (bass, 0.45f), knob (dirty, 0.40f), plain (K::apexLimiter, 1.0f, { { "Gain", 2.0f / 30.0f }, { "Ceiling", 1.0f - 0.5f / 30.0f } }) } },
        { "Drum Punch", "One press", TR_NOOP ("Harder hits, tight ends"), 1.0f,
          { knob (punch, 0.60f), knob (brighter, 0.15f), plain (K::apexLimiter, 1.0f, { { "Gain", 2.0f / 30.0f }, { "Ceiling", 1.0f - 0.5f / 30.0f } }) } },
        { "Big Hall", "One press", TR_NOOP ("A huge, soft hall behind the sound"), 1.0f,
          { knob (room, 0.85f), plain (K::diptych, 0.30f) } },
        { "Dub Echo", "One press", TR_NOOP ("Dark echoes that melt into a room"), 1.0f,
          { knob (echo, 0.70f), knob (warm, 0.30f), knob (room, 0.30f) } },
        { "Dream Pad", "One press", TR_NOOP ("Wide, slow and far away"), 1.0f,
          { plain (K::diptych, 0.80f, { { "Mode", 1.0f } }), knob (room, 0.65f) } },
        { "Club Pump", "One press", TR_NOOP ("Breathes on every beat"), 1.0f,
          { plain (K::pocketAutoduck, 0.88f), knob (bass, 0.25f), knob (brighter, 0.15f) } },
        { "Trance Chop", "One press", TR_NOOP ("Chopped into sixteenths, with an echo"), 1.0f,
          { plain (K::beatRepeat, 1.0f, { { "Mode", 0.0f }, { "Interval", 0.0f }, { "Offset", 0.0f }, { "Grid", 3.0f / 7.0f }, { "Length", 2.0f / 6.0f }, { "Gate", 0.45f } }),
            knob (echo, 0.30f) } },
        { "Phonk", "One press", TR_NOOP ("Blown out and crushed, the drift sound"), 1.0f,
          { knob (dirty, 0.75f), plain (K::lofi, 0.40f, { { "Rate", 0.35f }, { "Bits", 0.40f } }), plain (K::apexLimiter, 1.0f, { { "Gain", 3.0f / 30.0f }, { "Ceiling", 1.0f - 0.5f / 30.0f } }) } },
        { "Phone Call", "One press", TR_NOOP ("Small and far, down a phone line"), 1.0f,
          { plain (K::eq, 1.0f, { { "Low", 0.0f }, { "High", 0.0f }, { "Mid", 0.75f } }), knob (dirty, 0.45f), knob (level, 0.50f) } },
        { "Underwater", "One press", TR_NOOP ("Muffled and moving, below the surface"), 1.0f,
          { plain (K::filter, 1.0f, { { "Cutoff", 0.45f } }), plain (K::orbit, 0.50f), knob (room, 0.50f) } },
        { "Robot", "One press", TR_NOOP ("A metal voice on one note"), 1.0f,
          { plain (K::voiceShift, 1.0f, { { "Mode", 1.0f }, { "Mix", 0.75f } }), plain (K::harmonia, 0.25f), knob (level, 0.45f), plain (K::apexLimiter, 1.0f, { { "Gain", 2.0f / 30.0f }, { "Ceiling", 1.0f - 0.5f / 30.0f } }) } },
        { "Spinning Organ", "One press", TR_NOOP ("A rotating speaker with tube growl"), 1.0f,
          { plain (K::rotary, 1.0f, { { "Speed", 1.0f }, { "Drive", 0.35f }, { "Vibrato", 1.0f } }), knob (room, 0.20f), plain (K::apexLimiter, 1.0f, { { "Gain", 0.0f }, { "Ceiling", 1.0f - 3.0f / 30.0f } }) } },
        { "Ghost", "One press", TR_NOOP ("Backwards slices dissolving in reverb"), 1.0f,
          { plain (K::beatRepeat, 1.0f, { { "Interval", 0.0f }, { "Offset", 0.0f }, { "Grid", 1.0f / 7.0f }, { "Length", 2.0f / 6.0f }, { "Reverse", 1.0f }, { "Output", 0.5f } }),
            knob (room, 0.75f) } },
        { "Glitch Drops", "One press", TR_NOOP ("Rolls and dives at the end of the bar"), 1.0f,
          { plain (K::beatRepeat, 1.0f, { { "Offset", 12.0f / 15.0f }, { "Grid", 5.0f / 7.0f }, { "Pitch", 1.0f / 12.0f }, { "Variation", 0.4f } }) } },
        { "Bright Vocal", "One press", TR_NOOP ("Clean, close and shining"), 1.0f,
          { plain (K::sentryGate, 1.0f), knob (level, 0.50f), plain (K::hushDeEsser, 1.0f), knob (brighter, 0.45f) } },

        { "Canyon", "Space", TR_NOOP ("Long echoes in a big room"), 1.0f,
          { knob (echo, 0.60f), knob (room, 0.60f) } },
        { "Night Hall", "Space", TR_NOOP ("A large, bright hall"), 1.0f,
          { knob (room, 0.80f), knob (brighter, 0.20f) } },
        { "Slap Back", "Space", TR_NOOP ("One short echo, close"), 1.0f,
          { knob (echo, 0.30f), knob (room, 0.12f) } },
    };
    // clang-format on
    return list;
}

const std::vector<const char*>& categories()
{
    static const std::vector<const char*> list { TR_NOOP ("Voice"), TR_NOOP ("AutoPitch"), TR_NOOP ("Master"), TR_NOOP ("Guitar"), "Bass", TR_NOOP ("Drums"), "Keys",
                                                 TR_NOOP ("Lo-fi"), "Space", TR_NOOP ("One press") };
    return list;
}

const Preset* find (const std::string& name)
{
    for (const auto& p : factory())
        if (name == p.name)
            return &p;
    return nullptr;
}

const Preset* stepped (const std::string& current, int direction)
{
    std::vector<const Preset*> order;
    for (const auto* category : categories())
        for (const auto& p : factory())
            if (std::string (p.category) == category)
                order.push_back (&p);
    if (order.empty())
        return nullptr;
    const auto n = (int) order.size();
    for (int i = 0; i < n; ++i)
        if (current == order[(std::size_t) i]->name)
            return order[(std::size_t) (((i + (direction < 0 ? -1 : 1)) % n + n) % n)];
    return direction < 0 ? order.back() : order.front();
}

std::vector<EffectSlot> slots (const Preset& preset)
{
    std::vector<EffectSlot> out;
    for (const auto& step : preset.steps)
    {
        if ((int) out.size() >= maxEffectSlots)
            break;
        EffectSlot slot;
        if (step.goal != 0)
            slot = goals::make (step.goal, step.amount);
        else
        {
            slot = makeEffectSlot (step.kind);
            const auto& info = effectInfo (step.kind).params;
            for (const auto& [name, value] : step.params)
                for (std::size_t i = 0; i < info.size() && i < slot.params.size(); ++i)
                    if (std::strcmp (info[i].name, name) == 0)
                        slot.params[i] = std::clamp (value, 0.0f, 1.0f);
            slot.mix = std::clamp (step.mix, 0.0f, 1.0f);
        }
        slot.row = (int) out.size();
        out.push_back (std::move (slot));
    }
    return out;
}

bool applyChain (Song& song, int track, std::vector<EffectSlot> chain, float blend, const std::string& name)
{
    if (track < 0 || track >= (int) song.mixer.size())
        return false;
    if ((int) chain.size() > maxEffectSlots)
        chain.resize ((std::size_t) maxEffectSlots);
    // rows: kept when they rise and fit the insert's places (maxEffectSlots), else packed from the top
    int last = -1;
    bool valid = true;
    for (const auto& s : chain)
    {
        valid = valid && s.row > last && s.row < maxEffectSlots;
        last = s.row;
    }
    if (! valid)
        for (std::size_t i = 0; i < chain.size(); ++i)
            chain[i].row = (int) i;
    auto& t = song.mixer[(std::size_t) track];
    t.effects = std::move (chain);
    t.chainBlend = std::isfinite (blend) ? std::clamp (blend, 0.0f, 1.0f) : 1.0f;
    t.chainPreset = name;
    return true;
}

bool apply (Song& song, int track, const Preset& preset) { return applyChain (song, track, slots (preset), preset.blend, preset.name); }

bool unchanged (const Song& song, int track)
{
    if (track < 0 || track >= (int) song.mixer.size())
        return false;
    const auto& t = song.mixer[(std::size_t) track];
    if (t.chainPreset.empty())
        return false;
    const auto* preset = find (t.chainPreset);
    if (preset == nullptr)
        return true;
    const auto want = slots (*preset);
    if (want.size() != t.effects.size() || std::abs (preset->blend - t.chainBlend) > 1.0e-4f)
        return false;
    for (std::size_t i = 0; i < want.size(); ++i)
        if (! sameSlot (want[i], t.effects[i]))
            return false;
    return true;
}

MixerTrack stateOf (const MixerTrack& track, const std::string& name)
{
    MixerTrack state;
    state.name = name;
    state.effects = track.effects;
    state.chainBlend = track.chainBlend;
    state.chainPreset = name;
    return state;
}
} // namespace lynx::chains
