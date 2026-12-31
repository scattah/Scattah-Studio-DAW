#pragma once

// The start page (Scattah Studio 1.6), over the blurred window: after "Where are you coming from?", and from Help.
//  - Bring your work: what the person can open or do first, for the program they come from
//  - Beats to take apart: finished beats in twelve styles, made with Sk@H, every note and knob editable
//  - What's new: this version's two newest things, with a picture and a button that goes there

#include <functional>
#include <memory>
#include <optional>

#include <juce_gui_basics/juce_gui_basics.h>

#include "core/Onboarding.h"
#include "core/Song.h"

namespace lynx::starthub
{
struct Demo
{
    const char* id;      // resources/demos/<id>.lynx.gz
    const char* name;
    const char* style;
    std::uint32_t colour;
};
const std::vector<Demo>& demos();
std::optional<Song> open (const Demo& demo); // nullopt: not in this build

enum class Go { openFile, record, loops, channelRack, clipGrid, mixer, instrument, tour, toolsTour, finder, skah, touchBar };

struct Host
{
    std::function<void (Go)> go;
    std::function<void (const Demo&)> play; // opens the beat and plays it
    std::function<void()> close;
};

// `behind`: the window's picture before the page opened
std::unique_ptr<juce::Component> make (onboarding::Choice from, Host host, const juce::Image& behind);
} // namespace lynx::starthub
