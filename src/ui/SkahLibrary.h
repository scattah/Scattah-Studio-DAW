#pragma once

// Scattah Studio 0.9, Sk@H Studio's library: the songs Sk@H has made (Music/Scattah Studio/Sk@H), each an audio file with
// its plan beside it (a .json of the same name: style, lyrics, tempo, key as the engine wrote them, and under "scattah" what
// the person did with it: its title, favourite, what it was made from). Also what a song looks like: its own cover, drawn
// from its name and mood, and its sound as a heat map.

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>
#include <vector>

namespace lynx::skah
{
struct LibrarySong
{
    juce::File file;
    juce::String title, styles, lyrics, key;
    double bpm = 0.0, seconds = 0.0, rate = 48000.0;
    bool favourite = false;
    bool instrumental = false;
    juce::String kind;   // "song", "remix", "extended", "edit", "around", "upload"
    juce::String parent; // the file name of the song it was made from
    int take = 0;        // 1, 2...: one of several takes of the same request
    juce::Time made;
};

namespace library
{
juce::File folder();
LibrarySong read (const juce::File& audio);
std::vector<LibrarySong> all (const juce::File& from = folder()); // newest first
// The title, favourite, kind, parent, take, styles and lyrics are written into the .json (what the engine wrote stays)
bool save (const LibrarySong&);
// 0.9, Upload audio: the person's own file (WAV, MP3, AIFF, FLAC, OGG, M4A) copied into the library as a song, its tempo and
// key found. Worker thread. Not there: `error` says why.
juce::File bringIn (const juce::File& source, const juce::File& to, juce::String& error);
// Audio and .json to the Trash
bool remove (const LibrarySong&);
// Every word of `query` is in its title, styles, lyrics, key or tempo
bool matches (const LibrarySong&, const juce::String& query);
// A changing text for the folder's contents (to notice new songs without reading them)
juce::String stamp (const juce::File& from = folder());
// "2:05"
juce::String clock (double seconds);
} // namespace library

// A song's cover: one of four pictures (the Scattah disc, a heat wave, a rug medallion, a night sun) in colours that fit its
// styles, always the same for the same song. Drawn once per size.
juce::Image coverArt (const LibrarySong&, int side);

// A song's sound, column by column: how loud, and how bright (0 dull .. 1 bright). Read on a worker; `ready` on the message
// thread. Kept for the session.
struct SoundMap
{
    struct Column { float peak = 0.0f, body = 0.0f, bright = 0.0f; };
    std::vector<Column> columns;
};
void soundMap (const juce::File&, std::function<void (std::shared_ptr<const SoundMap>)> ready);
std::shared_ptr<const SoundMap> makeSoundMap (juce::AudioFormatReader&, int columns = 900);
// cold to hot: navy, blue, yellow, orange, red (0..1)
juce::Colour heat (float amount);
} // namespace lynx::skah
