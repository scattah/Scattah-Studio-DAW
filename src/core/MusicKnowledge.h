#pragma once

// Sk@H's music knowledge (Scattah Studio 0.6): the genres and sounds producers are making in 2026, and the artists
// people name when they ask for a beat, each with what makes the sound: tempo, groove, drums, bass, harmony, sounds,
// vocals, mix, arrangement, and the 2026 picture (what's rising, what's cooling). Sk@H's brains look things up here
// (the music_knowledge tool, the quick rules' styles), and the music engine gets descriptions instead of artist names
// (it makes music in a style; it doesn't imitate anyone). Written December 2026 from Splice x MIDiA's Sounds of 2026,
// Billboard's 2026 year-end charts and producer guides. No JUCE: tested on its own.

#include <string>
#include <vector>

namespace lynx::knowledge
{
struct Genre
{
    const char* id;
    const char* name;
    std::vector<const char*> aliases;   // lower case
    int bpmLo, bpmHi;
    const char* feel;                   // half-time, swing, four on the floor...
    const char* drums;
    const char* bass;
    const char* harmony;                // keys, scales, progressions
    const char* sounds;                 // the instruments and textures
    const char* vocals;                 // the vocal style and chain
    const char* mix;
    const char* arrangement;
    const char* references;             // artists and records that define it (for context, not imitation)
    const char* trend2026;              // where it stands in 2026
    const char* engineTags;             // what the music engine is told ("dark trap, 808, eerie piano...")
    const char* nearestStyle;           // the quick rules' beat style (ui/SkahLocal: trap, drill, rnb, afrobeats...)
};

struct Artist
{
    const char* name;
    std::vector<const char*> aliases;   // lower case
    const char* genre;                  // a Genre id
    const char* sound;                  // the production and vocal traits, as tags
};

const std::vector<Genre>& genres();
const std::vector<Artist>& artists();

// lookups by name or alias, words inside a sentence too ("a beat like Metro Boomin"); nullptr: none
const Genre* findGenre (const std::string& text);
const Artist* findArtist (const std::string& text);
const Genre* genreById (const std::string& id);

// what's rising and cooling in 2026, a few lines
std::string trends2026();

// A caption for the music engine: artist names become the sound they stand for, a named genre gets its tags
// ("song like Drake about Toronto" -> "... moody Toronto R&B and rap, airy pads, half-time drums, melodic male rap ...")
std::string engineCaption (const std::string& caption);

// A plain-text card for the brains (music_knowledge): the genre and / or the artist matching `query`, or the 2026
// trends for "trends" / "what's hot"
std::string lookup (const std::string& query);
} // namespace lynx::knowledge
