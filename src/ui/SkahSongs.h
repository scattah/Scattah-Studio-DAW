#pragma once

// Sk@H Studio (Scattah Studio 0.9; "Songs" in Sk@H's window): Suno's Create, Library and song editor, on this computer.
//  Create:  what it's about, styles from the catalogue or typed, sounds to keep out, lyrics (yours, or written by Sk@H and
//           edited before the song is made), voice, length, one or two takes, how wild and how strict. Songs wait in line.
//  Library: every song with its cover: search, favourites, versions.
//  Song:    its cover, its sound as a heat map with its parts marked, its words following along; go on from any point,
//           make a part again (the rest stays the original recording), remix, split into stems, put it in the project,
//           build a song around it, save the cover.

#include "core/AceGen.h"
#include "ui/SkahLibrary.h"

#include <juce_gui_basics/juce_gui_basics.h>
#include <functional>

namespace lynx::skah
{
class SongsView final : public juce::Component, public juce::FileDragAndDropTarget, private juce::Timer
{
public:
    struct Hooks
    {
        std::function<void (acegen::SongRequest)> create;
        std::function<void (const juce::File&, acegen::EditRequest, bool extend, const juce::String& wholeLyrics)> edit;
        std::function<void (const juce::File&, acegen::RemixRequest)> remix;
        std::function<void (acegen::SongRequest, std::function<void (const juce::String& lyrics, const juce::String& error)>)> writeLyrics;
        std::function<void (const juce::File&)> songAround;           // a whole song built around it (in the project)
        std::function<void (const juce::File&)> makeBeat;             // an instant beat from it: flipped, with drums and an 808
        std::function<void (const juce::File&)> addToSong;            // onto the Playlist
        std::function<void (const juce::File&)> stems;                // onto the Playlist, split into stems
        std::function<void (const juce::File&, double fraction)> play; // from there to its end; an invalid file: stop
        std::function<double()> playing;                               // the frame being played, -1: silent
        // the music engine now: what it does ("" = idle), how far (0..1), how many songs wait
        std::function<juce::String()> doing;
        std::function<double()> progress;
        std::function<int()> waiting;
        std::function<void()> stop;
        std::function<std::pair<double, juce::String>()> project;     // its tempo and key ("" = not known)
    };

    explicit SongsView (Hooks, juce::File folder = library::folder());
    ~SongsView() override;

    void refresh();                          // reads the library again
    void landed (const juce::File& song);    // a new song is ready: shown and offered to play
    void paint (juce::Graphics&) override;
    void resized() override;
    void paintOverChildren (juce::Graphics&) override;
    // audio dropped anywhere on the pages is uploaded, like the Upload audio buttons
    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void fileDragEnter (const juce::StringArray&, int, int) override;
    void fileDragExit (const juce::StringArray&) override;
    void filesDropped (const juce::StringArray&, int, int) override;
    void upload (const juce::StringArray& paths);

    static juce::File libraryFolder() { return library::folder(); }

    // (tests, pictures) the page shown: 0 create, 1 library, 2 the song `index` of the library; and the song page's editor
    void playForTest (int index, double fraction);
    void showForTest (int page, int index = 0, const juce::String& editor = {});

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
    void timerCallback() override;
};
} // namespace lynx::skah
