#pragma once

// Scattah Studio 0.7.5: Sk@H's hands on the plugins. Every built-in effect's knobs by name, read and set in real units
// ("-4.5 dB", "320 Hz", "2.4 kHz", "4:1", "35 %", "Bell", "On"), for the get_effects / set_effect tools and the mix
// engineer. A value in words is turned into the 0..1 the model keeps by searching the effect's own display
// (formatEffectParam), so it works the same for all ~190 effects without a table per effect. Message thread.

#include "core/Song.h"

#include <juce_core/juce_core.h>

namespace lynx::skah::knobs
{
// the effect's shown name ("Facet EQ"; a plugin: its own name)
juce::String effectName (const EffectSlot&);
// the parameter a name means: exact (any case), then the one that starts with or contains it ("freq" on a
// compressor → "SC1 freq."); a number: that index. −1 = none
int findParam (EffectKind, const juce::String& name);
// a parameter's value in its real unit
juce::String text (const EffectSlot&, int param, double bpm);
// sets a parameter from words or a number (a bare number in 0..1 with no unit is taken as the raw value). Returns
// the value it got in words, or "" with `error` set
juce::String set (EffectSlot&, int param, const juce::String& value, double bpm, juce::String& error, bool rawAllowed = true);
// the slot's every named parameter: [{ index, name, value, raw }] (at most `limit`, the ones away from their default
// first when `changedFirst`)
juce::var describe (const EffectSlot&, double bpm, int limit = 400, bool changedFirst = false);
} // namespace lynx::skah::knobs
