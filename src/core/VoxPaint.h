#pragma once

// Scattah Studio 0.7.3, Vox Paint: paint a vocal effect onto part of a recording. Select a word or a phrase in the
// audio editor, pick an effect and how much, preview it, accept it: only that part changes (with short crossfades at
// its edges), and the time effects throw their tails past it into what follows, the way producers automate a vocal
// throw. Scattah's own DSP; pure C++ (no JUCE).

#include "core/AudioEdit.h"
#include "core/AudioEditTools.h"

namespace lynx::audioedit
{
enum class VoxEffect
{
    echoThrow,   // a dotted / straight echo whose repeats ring on after the selection
    reverbWash,  // a big wash of reverb, with its tail after the selection
    telephone,   // band-limited and driven: a phone / radio voice
    tapeStop,    // the tape slows to a stop over the selection
    stutter,     // the first slice of the selection repeated across it
    reverse,     // the selection backwards (a reverse vocal)
    filterSweep, // a low-pass closing over the selection
    crush,       // bit and rate reduction
    count
};

const char* voxEffectName (VoxEffect e); // English, for tr()

struct VoxPaintSettings
{
    VoxEffect effect = VoxEffect::echoThrow;
    double amount = 0.7;   // 0..1: the wet share (time effects: their level)
    double timeMs = 375.0; // echo time / stutter slice
};

void voxPaint (Document& doc, Range r, const VoxPaintSettings& s, Progress* progress = nullptr);
} // namespace lynx::audioedit
