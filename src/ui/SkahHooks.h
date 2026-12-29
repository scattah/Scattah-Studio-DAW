#pragma once

// What Sk@H asks of the main window and of the Playlist that its tools can't do on the song alone (Scattah Studio 0.5):
// show the clip grid (Session view), and Live's "Slice to New MIDI Track" on a clip. The main window fills these in;
// with no window (tests) they stay empty and the tools say so. Message thread.

#include <functional>
#include <vector>

#include "ui/ActionSearch.h"

namespace lynx
{
class AudioEngine;

// Playlist audio clip › Slice to New MIDI Track (ui/PlaylistComponent): a Drum Rack with one pad per slice from C1 and a
// pattern replaying them, on a new track under the clip. `per`: rack::SlicePer as an int (1 transient, 2 bar, 4 quarter,
// 5 eighth, 6 sixteenth). Returns the number of slices (0: the clip couldn't be sliced).
int sliceClipToPads (AudioEngine& engine, int clipIndex, int per, bool oneShot);
} // namespace lynx

namespace lynx::skah
{
struct AppHooks
{
    // switches to the Clip-launch layout and shows the clip grid; false when there is no window
    std::function<bool()> showClipGrid;
    // Scattah Studio 0.6 (find_action / run_action): the command palette's items, every menu item, key-map action,
    // switch and settings page with what it runs
    std::function<std::vector<PaletteItem>()> paletteItems;
};

AppHooks& appHooks();
} // namespace lynx::skah
