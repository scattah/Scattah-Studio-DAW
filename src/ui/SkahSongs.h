#pragma once

// Scattah Studio 0.7.4, Sk@H Songs: Suno's Create and Library, inside Sk@H. Create: describe the song, pick styles
// from the catalogue (genres, moods, voices, instruments) or type your own, add lyrics or leave them to Sk@H, choose
// instrumental and length, and press Create. Library: every song Sk@H has made (Music/Scattah Studio/Sk@H), newest
// first, each with its cover, styles, length and its moves: play, put it in the song, remix it into a new style,
// build a whole song around it, find it on disk, delete it.

#include "core/AceGen.h"

#include <juce_gui_basics/juce_gui_basics.h>
#include <functional>

namespace lynx::skah
{
class SongsView final : public juce::Component, private juce::Timer
{
public:
    struct Hooks
    {
        std::function<bool()> busy;                                       // the music engine is making something
        std::function<void (acegen::SongRequest)> create;
        std::function<void (const juce::File&, const juce::String& style)> remix;
        std::function<void (const juce::File&)> songAround;              // a whole song built around it
        std::function<void (const juce::File&)> addToSong;               // onto the Playlist
        std::function<void (const juce::File&)> preview;                 // invalid file: stop
    };

    explicit SongsView (Hooks);
    ~SongsView() override;

    void refresh();      // reads the library again
    void paint (juce::Graphics&) override;
    void resized() override;

    static juce::File libraryFolder();

private:
    struct Card;
    struct Impl;
    std::unique_ptr<Impl> impl;
    void timerCallback() override;
};
} // namespace lynx::skah
