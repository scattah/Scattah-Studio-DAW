#pragma once

// The windows of Scattah's own instruments (Scattah Studio 0.8): Session Drummer (its kits, its pads and the player that
// writes the part) and Scattah World (the instruments, by family, and their sound).

#include <functional>
#include <memory>

#include <juce_gui_basics/juce_gui_basics.h>

namespace lynx
{
class AudioEngine;
struct ChannelDef;
struct Song;

std::unique_ptr<juce::Component> makeDrummerEditor (AudioEngine& engine, std::function<ChannelDef* (Song&)> locate, int channel);
std::unique_ptr<juce::Component> makeWorldEditor (AudioEngine& engine, std::function<ChannelDef* (Song&)> locate, int channel);
std::unique_ptr<juce::Component> makeNovaEditor (AudioEngine& engine, std::function<ChannelDef* (Song&)> locate, int channel); // 0.10
} // namespace lynx
