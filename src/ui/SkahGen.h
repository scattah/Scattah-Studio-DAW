#pragma once

// Sk@H Music Engine (Scattah Studio 0.5): Suno-style songs from a prompt, with sung vocals or instrumental, and AI
// remixes of a sample, made on this computer by ACE-Step 1.5 through acestep.cpp (core/AceGen.h). The result lands on
// the Playlist as an audio clip on its own track, at the project's tempo, ready to drag, chop, warp or slice.
//
// The two programs ship inside the app (Contents/Helpers/ace on a Mac; an "ace" folder next to the program elsewhere,
// or SCATTAH_ACE_DIR). The model files are downloaded once, after the person agrees, and checked by size and SHA-256.
// The work runs on a low-priority worker and in a child process at low priority, so playback stays smooth; Cancel
// ends it at once. Message thread.

#include "core/AceGen.h"

#include <juce_gui_basics/juce_gui_basics.h>
#include <functional>
#include <memory>

namespace lynx
{
class AudioEngine;
}

namespace lynx::skah
{
class MusicGen final
{
public:
    struct Callbacks
    {
        std::function<void (const juce::String&)> say;      // a chat message
        std::function<void (const juce::String&)> activity; // a step ("Composing the song")
        std::function<void (const juce::String&)> status;   // the status line ("Composing the song... 34%")
        std::function<void (bool ok)> done;                 // finished, failed or cancelled (the reason was said)
    };

    MusicGen (AudioEngine&, Callbacks);
    ~MusicGen();

    bool running() const;

    // A song from a prompt at the project's tempo, on a new Playlist track from bar 1.
    void song (acegen::SongRequest);
    // A remix of a Playlist audio clip (-1: the last one), on a new track under it, aligned; the original is muted.
    void remixClip (int clipIndex, acegen::RemixRequest);
    // A remix of a file: it goes on the Playlist first (the project follows its tempo when the Playlist is empty).
    void remixFile (const juce::File&, acegen::RemixRequest);
    // Scattah Studio 0.6, sample to song: the clip's sample (-1: the last audio clip) is looped to the song's length and
    // the engine writes a whole song around it (drums, bass, keys, vocals...: ACE-Step's "complete" on the base model),
    // at the sample's tempo and key, on a new track from bar 1 (the sample's own clip is muted). With `stems` the song
    // is then split into stems on their own tracks (vocals, drums, bass, other), ready to mix.
    void sampleToSong (int clipIndex, acegen::SampleSongRequest, bool stems);
    // Stops the running job (the child process is ended at once).
    void cancel();

    // Where the programs are, and whether the engine can run here
    static juce::File programFolder();
    static bool programsPresent();
    static bool modelsInstalled();
    // the quality level (saved beside the models; first time: by the computer's memory) and its one-line description
    static acegen::Quality quality();
    static void setQuality (acegen::Quality);
    static juce::String qualityText (acegen::Quality);
    static juce::File modelFolder();
    // One line for the chat or Settings: "Ready", "Needs its 3.3 GB model (downloaded once)", "Not in this build"
    static juce::String about();

private:
    struct Impl;
    std::shared_ptr<Impl> impl;
};

// Puts an audio file on the Playlist on a new track from bar 1 and returns the clip's index (-1: not readable). With
// `followTempo` the project takes the file's detected tempo first when the Playlist has no audio yet. `bpm` gets the
// detected tempo (0: none found).
int placeSampleOnPlaylist (AudioEngine&, const juce::File&, bool followTempo, double* bpm = nullptr);

// The last audio clip on the Playlist that plays a file, or -1.
int lastAudioClip (const AudioEngine&);
} // namespace lynx::skah
