#pragma once

// The MacBook's Touch Bar (Scattah Studio 0.11): shows TouchStrip's picture and brings it the touches. Macs without the bar:
// nothing is ever drawn. Other systems: nothing is there. Message thread.

#include <functional>

#include <juce_gui_basics/juce_gui_basics.h>

namespace lynx::touchbar
{
struct Host
{
    std::function<juce::Image (int widthPoints)> frame;                 // an ARGB software image, two pixels a point
    std::function<void (int finger, float x, int phase)> touch;         // 0 began, 1 moved, 2 ended
    std::function<void()> gone;                                         // the bar isn't shown any more
};
#if JUCE_MAC
void install (Host);
void remove();
bool showing(); // the bar is there and shows the app's picture
#else
inline void install (Host) {}
inline void remove() {}
inline bool showing() { return false; }
#endif
} // namespace lynx::touchbar
