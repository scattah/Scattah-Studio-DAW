#pragma once

// The Persian rug that moves behind the glass (Scattah Studio 0.10): the video of the website as a small loop, drawn under the
// toolbar, the desktop, the Browser and the pickers. One picture at a time is decoded; it rests while the app is in the
// background, while the machine is busy with the song, and when Options › Theme (or the View menu) says still.

#include <functional>

#include <juce_gui_basics/juce_gui_basics.h>

namespace lynx::rug
{
bool shown(); // the glass look is on (Options › Theme › Appearance)
bool moving(); // the person's choice (View › Moving rug)
void setMoving (bool on);

// The rug across `whole` (as wide as it), its line `focus` (0 top … 1 bottom) in the middle of `whole`, under a glass of
// `tint` as dark as `dark` (0 … 1). Only the clip is drawn.
void paint (juce::Graphics& g, juce::Rectangle<int> whole, float focus, juce::Colour tint, float dark);

// Repaints `areaOf (component)` with every new picture while the component shows
void follow (juce::Component& component, std::function<juce::Rectangle<int>()> areaOf);
void setBusyTest (std::function<bool()> busy); // true: the song needs the machine, the rug waits
} // namespace lynx::rug
