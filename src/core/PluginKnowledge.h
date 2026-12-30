#pragma once

// What Sk@H knows about the plugins producers ask for by name (Scattah Studio 0.9): what each is for, and what does that job
// inside Scattah Studio when the person doesn't own it. Names belong to their makers and are used only to understand the
// request: nothing of those plugins is in here, no sound, no code, no preset. When the plugin itself is installed, Sk@H
// loads the real one (ui/SkahLocal). No JUCE.

#include <string>
#include <vector>

namespace lynx::plugins
{
struct Known
{
    const char* name;                 // as its maker writes it
    const char* maker;
    std::vector<const char*> aliases; // lower case, words as people type them
    bool instrument;
    const char* is;                   // what it is for
    // what does the job here: an instrument's sounds (words for set_sound, the first is the usual one), or an effect:
    // a chain (core/ChainPresets) or a built-in effect by its name
    std::vector<const char*> sounds;
    const char* chain;
    const char* effect;
    bool ordinary;                    // its name is an ordinary word too: counts only with a verb like "use" / "put", or its maker
};
const std::vector<Known>& all();
// The plugin a request names (the longest name that fits), nullptr = none
const Known* find (const std::string& text);
// "Serum (Xfer) is a wavetable synth... Here: ..." for the chat and the AI brains; empty when nothing is named
std::string lookup (const std::string& text);
} // namespace lynx::plugins
