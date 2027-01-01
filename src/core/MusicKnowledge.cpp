#include "core/MusicKnowledge.h"

#include <algorithm>

#include <algorithm>
#include <cctype>
#include <sstream>

namespace lynx::knowledge
{
namespace
{
std::string lower (std::string s)
{
    for (auto& c : s) c = (char) std::tolower ((unsigned char) c);
    return s;
}

// " word " matching on a cleaned sentence (letters, digits, '&' kept; everything else a space)
std::string clean (const std::string& s)
{
    std::string out = " ";
    for (char c : lower (s)) out += (std::isalnum ((unsigned char) c) || c == '&' || c == '$') ? c : ' ';
    out += ' ';
    std::string squeezed;
    for (char c : out)
        if (! (c == ' ' && ! squeezed.empty() && squeezed.back() == ' ')) squeezed += c;
    return squeezed;
}

bool contains (const std::string& cleaned, const char* phrase) { return cleaned.find (clean (phrase)) != std::string::npos; }
} // namespace

const std::vector<Genre>& genres()
{
    static const std::vector<Genre> list {
        { "trap", "Trap", { "trap", "atl trap", "atlanta", "southern trap" }, 130, 160, "half-time: the snare / clap on beat 3 of each bar",
          "hard kick, clap on 3, 16th hats with 1/32 and triplet rolls and gaps; open hat on the last 16th before the downbeat; fills every 4th bar",
          "808 with a long decay following or answering the kick, glides between notes a 5th or an octave apart, distortion for presence",
          "minor or harmonic minor, 2-4 chord loops (i-VI-III-VII, i-iv-VI-V), often just a dark melody over a pedal note",
          "piano, bells, flutes, choirs, dark plucks, orchestral hits", "rap or melodic rap; tight autotune (hard), doubles and ad-libs panned wide",
          "kick and 808 lead; sidechain or notch the 808 under the kick; hats at -10 to -14 dB under the kick; master around -8 to -10 LUFS",
          "intro 4-8, hook 16, verse 16, hook 16, verse 16, hook 16, outro; drop the drums for the last bar into a hook",
          "Metro Boomin, Southside, Wheezy, Future, 21 Savage, Young Thug; Metro Boomin's A Futuristic Summa (2025) went back to classic 2010s Atlanta",
          "still hip hop's backbone in 2026, but producers are moving past it: melodic, darker, more R&B and more genre blending",
          "trap, hard 808 bass, rolling hi-hats, dark piano and bells, half-time drums", "trap" },
        { "hiphop", "Hip hop / rap", { "hip hop", "hiphop", "rap", "rap beat", "modern hip hop", "freestyle beat" }, 82, 100, "head-nod, a touch of swing",
          "punchy kick, cracking snare on 2 and 4, swung hats, small fills every 4 or 8 bars", "round 808 or bass guitar under the kick, a few passing notes",
          "minor and dorian loops, 7th chords, one strong sample-like phrase", "piano, soul keys, horns, strings, vocal chops, vinyl texture", "clear upfront rap, a doubled hook, ad-libs at the sides",
          "drums and voice in front, the loop filtered to leave them room", "4 or 8 bar intro, 16 bar verses, 8 bar hooks, drop-outs before the punchlines",
          "Kanye West, Jay-Z, J. Cole, Drake, Kendrick Lamar, Eminem; producers from DJ Premier to Hit-Boy", "the root of everything on the charts; sample flips and live drums are back in 2026",
          "modern hip hop, punchy drums, piano and horns, round bass, head-nod groove, confident male rap", "hiphop" },
        { "melodic_rap", "Melodic rap", { "melodic rap", "guitar trap", "emo rap", "pain rap", "melodic trap rap" }, 134, 158, "half-time trap",
          "crisp clap on 3, bouncy kicks, hats with triplets and rolls", "warm gliding 808 that follows the kick", "natural minor, i-VI-III-VII and i-iv loops",
          "plucked guitar, soft piano, bells, airy pads", "sung rap, tight tuning, doubles wide, melodic ad-libs", "voice loud and bright, guitar wide, 808 mono",
          "the hook first, 12 to 16 bar verses, a stripped bridge", "Lil Baby, Gunna, Lil Durk, Rod Wave, Juice WRLD, Polo G", "still the most streamed kind of rap",
          "melodic trap, plucked guitar loop, soft piano, crisp drums, warm 808s, melodic autotuned male rap", "melodic" },
        { "psych_rap", "Psychedelic rap (Utopia-era sound)", { "psychedelic rap", "psychedelic trap", "utopia type", "psych rap" }, 118, 156, "half-time, switches tempo and beat",
          "distorted drums in huge rooms, clay and tribal percussion, chants", "broken, overdriven 808s and Moog-like bass", "phrygian and minor, one or two chords held as a drone, chromatic turns",
          "organ and choir drones, warped detuned leads, sirens, flutes, vocal textures, big synth solos", "hard-tuned rap with octave layers, echoing ad-libs", "loud, saturated, wide; long filtered transitions",
          "two or three beats in one song, long intros and outros", "Travis Scott's Utopia and Astroworld, Mike Dean, WondaGurl, Kanye West's Yeezus", "producers still chase it: big, strange, cinematic",
          "psychedelic trap, distorted drums, organ drone, warped synth lead, broken 808, cinematic, heavy autotune male rap", "utopia" },
        { "space_rnb", "Spacey melodic R&B trap", { "space rnb", "spacey rnb", "trap rnb", "psychedelic rnb" }, 118, 152, "half-time with bounce",
          "silky trap drums, bubbling percussion, wide snaps", "glowing 808 with long slides", "9th chords, ii-V colours in minor", "electric piano through a phaser, smooth gliding leads, plucks, soft choirs",
          "high smooth sung rap with vibrato, medium-fast tuning, harmonies far back", "warm, wide and glossy", "hook-led, a beat switch late", "Don Toliver, Bryson Tiller, PartyNextDoor, Brent Faiyaz", "R&B and trap keep melting together in 2026",
          "melodic trap R&B, phasey electric piano, smooth synth lead, silky drums, 808 slides, smooth autotuned male vocals", "spacernb" },
        { "altrnb", "Alternative R&B", { "alternative rnb", "alternative r&b", "alt r&b", "alt-r&b", "mood rnb" }, 60, 90, "slow and heavy",
          "big reverbed snare, sparse kick, soft hats", "long sub, distorted swells", "minor 9ths, few chords, long tension", "hazy pads, electric guitar, reversed textures, strings",
          "tenor with runs and falsetto, stacked harmonies, long plates", "dark, wide, wet; the voice floats on top", "whispered verses, a hook that opens up, harmonies stacked at the end",
          "The Weeknd's early records, Zayn, FKA twigs, 6LACK, Sevdaliza", "its darkness is in half of today's pop", "alternative R&B, slow heavy drums, distorted bass, hazy pads, electric guitar, silky male falsetto with harmonies", "altrnb" },
        { "techhouse", "Tech house", { "tech house", "bass house", "minimal house" }, 124, 130, "four on the floor", "hard short kick, off-beat hats, claps, bongos, fills on the 8s", "rolling, rubbery off-beat bass",
          "one note or two, minor", "vocal chops, bleeps, stabs", "short looped phrases", "kick and bass in front, everything else dry and tight", "32-bar builds, breakdown, drop", "Fisher, Chris Lake, John Summit, Dom Dolla",
          "the festival main stage's house", "tech house, rolling bassline, punchy kick, percussion, vocal chops", "techhouse" },
        { "deephouse", "Deep house", { "deep house", "soulful house", "organic house" }, 118, 126, "four on the floor, laid back", "round kick, shakers, congas, soft claps", "warm sub bass that answers the chords",
          "minor 7th and 9th chords moved in parallel", "chord stabs through echo, electric piano, organ, soft pads", "soulful, breathy phrases", "warm, deep, wide echoes", "slow builds, long blends", "Larry Heard, Kerri Chandler, Disclosure, Kaytranada",
          "back in lounges and on radio", "deep house, warm chord stabs, rubbery bass, congas, soulful", "deephouse" },
        { "dark_trap", "Dark / cinematic trap", { "dark trap", "cinematic trap", "horror trap", "eerie trap", "villain" }, 140, 160, "half-time, slow and heavy",
          "sparse hard drums, big claps, hats with long gaps then sudden rolls", "distorted 808, long slides, sometimes pitched down at the turnaround",
          "harmonic minor and phrygian, diminished passing chords, chromatic lines", "eerie piano, choirs, strings, music-box bells, reversed textures, risers",
          "menacing rap, dark ad-libs", "keep the piano and choir wide and the 808 mono; lots of reverb on the melody, dry drums",
          "a long eerie intro, hard drop into the hook", "Metro Boomin (Heroes & Villains), Southside, 21 Savage",
          "very present in 2026 hip hop and in K-pop girl groups' darker singles", "dark cinematic trap, eerie piano, choir, distorted 808, sparse hard drums", "trap" },
        { "trapwave", "Cinematic dark melodic trapwave", { "trapwave", "trap wave", "wave", "wavey", "wavy", "dark wave", "dark wavey", "wavey trap",
                                                              "dark melodic trap", "melodic dark trap", "cinematic trap", "ambient trap", "atmospheric trap", "toronto trap" },
          136, 150, "half-time, slow-motion, lots of air",
          "sparse hard kicks, clap on 3 drenched in reverb, hats that drop out and come back with rolls; reversed cymbals into sections",
          "long gliding 808s carrying a second melody, slides an octave or a 5th, low and clean (distortion only for presence)",
          "natural and harmonic minor, slow 2-chord or 4-chord loops (i-VI, i-VI-III-VII, i-iv), suspended and add9 colours, pedal tones",
          "ambient dark pads and choirs, airy detuned synth leads (Nav-style), reversed and pitched vocal chops, cinematic strings, bells through big reverb, risers and sweeps",
          "melodic autotuned rap and singing, tight tuning (hard to classic), doubles and wide ad-libs in delay; M Huncho-style low, hazy melodies",
          "the 808 and the vocal own the center; pads wide and washed (long reverbs, ping-pong delays), drums dry and punchy; master -9 to -11 LUFS",
          "a long ambient intro (pads alone, filtered), the drop into the hook, verses with fewer hats, a beat switch near the end",
          "Nav, Travis Scott, Don Toliver, M Huncho, Nafe Smallz, The Weeknd's darker side; producers Wheezy, Pvlace, Cubeatz, Murda Beatz",
          "the moody melodic side of trap that 2026 hip hop leans into: darker, more R&B, more atmosphere",
          "cinematic dark melodic trap, ambient reverb pads, airy synth lead, gliding 808, sparse half-time drums, melodic autotuned male vocals, wavey, atmospheric", "wave" },
        { "xo", "XO sound (dark R&B / synth-wave)", { "xo", "xo sound", "dark rnb", "dark r&b", "pbr&b", "synthwave rnb", "80s rnb", "house of balloons", "after hours", "dawn fm" },
          136, 150, "two moods: slow, dark and druggy (written at 136-150 in half-time, felt at 68-75), or driving 80s synth-pop (110-171 BPM)",
          "slow: sparse trap drums, huge reverb on the snare, hats that come and go; synth-wave: gated 80s snares, LinnDrum-style kicks, tambourines",
          "deep 808 on the slow side; pulsing 8th-note synth bass on the 80s side",
          "minor, haunting, 2-4 chords; borrowed major chords for drama; 80s side: bright minor anthems (i-VI-III-VII)",
          "haunting reverb-soaked pads, detuned analog synths, Juno-style arpeggios, eerie samples, choirs, gated drums, saxophone on the 80s side",
          "airy falsetto lead, stacked harmonies and wide doubles, long delays, light tuning; dark lyrics",
          "dark, wide and wet: long plate and hall reverbs on the vocal and the snare; analog warmth; the vocal floats above everything",
          "long atmospheric intros and outros, songs that bleed into each other, a big final chorus",
          "The Weeknd (House of Balloons, After Hours, Dawn FM), Don Toliver's darker songs, producers Illangelo, Doc McKinney, Metro Boomin, Max Martin",
          "a top-40 sound of 2026 (The Weeknd was among Billboard's top 25 artists of the year)",
          "dark cinematic R&B, haunting reverb-soaked synths, airy falsetto male vocals, slow trap drums, deep 808, 80s synth textures", "altrnb" },
        { "rage", "Rage", { "rage", "rage beat", "opium", "rage rap" }, 140, 165, "half-time but frantic",
          "punchy kick, clap on 3, fast hats, lots of crash and FX hits", "overdriven 808s or distorted bass, simple root notes",
          "minor, one or two chords, arpeggiated", "loud detuned supersaw synth leads and arps (the signature), bit-crushed and wide",
          "energetic, distorted, shouted or high-pitched melodic rap, heavy autotune", "the synth lead is loud and wide; everything is saturated; very loud master",
          "a synth riff loop that never stops, switches on the 8s", "Playboi Carti, Ken Carson, Destroy Lonely, Yeat, Lil Uzi Vert; producers F1lthy, Outtatown",
          "rising again in producer searches in 2026 and borrowed by K-pop boy groups", "rage beat, distorted supersaw synth lead, hard 808, aggressive, energetic", "rage" },
        { "pluggnb", "PluggnB", { "pluggnb", "plugg n b", "plug n b", "pluggrnb", "plugg", "plugg beat", "pluggin" }, 140, 160, "half-time, floaty",
          "soft punchy kicks, snappy claps, bouncy hats with plenty of space, little percussion", "smooth 808s or sine bass that follows the chords",
          "lush jazzy 7th and 9th chords, major 7ths, warm and nostalgic", "glossy bells, plucks, electric piano, vocal chops, airy pads, sparkle FX",
          "sung and rapped R&B melodies, soft autotune, stacked harmonies", "airy and bright; reverbs and delays on the chords; gentle low end",
          "short songs (2 minutes), hook first", "Summrs, Autumn!, Kankan; producers like Swoope; crossed into K-pop",
          "Splice's 'sound of 2024', still growing in 2026 (and tipped by producers as going mainstream)", "pluggnb, dreamy jazzy chords, soft 808, bells, bouncy hats, melodic sung rap", "trap" },
        { "jerk", "Jerk (hood trap)", { "jerk", "jerk trap", "hood trap", "jerk drill" }, 140, 160, "fast and choppy, punk energy",
          "tight syncopated grooves, crisp snares on 2 and 4 with claps or rims, constant variation: swap hat patterns, drop the kick, fills every few bars",
          "808 in the sub range, tight and short", "minimal, often one weird sample or a lo-fi loop", "lo-fi samples, bit-crushed bells, odd vocal snippets",
          "deadpan, playful, half-sung rap", "keep the low end tight and let the percussion cut through; carve space around 60-80 Hz for the kick",
          "short tracks, chaotic switches", "xaviersobased, Nettspend, fakemink, phreshboyswag",
          "16x growth in producer searches by 2026 (Splice): an underground sound on the rise", "jerk trap, choppy syncopated drums, crisp snares, short sub 808, lo-fi sample", "trap" },
        { "cloud", "Cloud rap", { "cloud rap", "cloud", "ethereal rap" }, 130, 150, "half-time, hazy", "soft drums, washed hats", "deep sub 808",
          "major 7ths and suspended chords, dreamy", "reverb-drenched pads, ambient samples, vocal choirs, synth washes", "mumbled, airy melodic rap",
          "everything in reverb except the drums", "loops that drift", "Clams Casino, Yung Lean, A$AP Rocky (early)", "a texture producers keep reaching for in 2026",
          "cloud rap, dreamy reverb pads, hazy, soft drums, deep sub", "wave" },
        { "drill", "Drill (UK / NY / Brooklyn)", { "drill", "uk drill", "ny drill", "brooklyn drill", "bronx drill", "chicago drill" }, 138, 146,
          "half-time with a skippy, syncopated feel", "sliding kicks off the grid, snare on 3 (and a ghost before), triplet hat bursts and skips, percussion fills",
          "the sliding 808: long glides that carry the melody", "minor, phrygian and harmonic minor; dark 3-note motifs", "eerie piano, strings, choirs, flutes, dark bells",
          "aggressive rap with a stop-start flow", "808 glides loud and centered; hats and perc panned", "intro with the melody, hook, verse; beat switches",
          "Central Cee, Headie One, Digga D, Pop Smoke, Fivio Foreign; producers 808Melo, AXL Beats",
          "classic drill cooled down in 2025 (Splice downloads fell), and turned into local hybrids and sexy drill", "UK drill, sliding 808, skippy hats, dark piano and strings", "drill" },
        { "sexy_drill", "Sexy drill", { "sexy drill", "rnb drill", "r&b drill", "slizzy drill", "drill rnb", "love drill" }, 138, 146,
          "drill's bounce, but sensual", "drill's sliding kicks and skippy hats, softer and swung; snaps and claps",
          "gliding 808s, smoother", "R&B chords: maj7, min9, sampled early-2000s R&B hooks flipped and pitched", "R&B vocal samples and chops, soft keys, guitars",
          "smooth melodic rap and R&B singing, flirty", "warm and wide; the vocal sample sits up front", "sample-based hook loops, short songs",
          "Cash Cobain (who popularized it), Ice Spice, Jordan Adetunji ('KEHLANI')",
          "the fastest-growing genre search on Splice (+569%) and its pick as the genre to watch in 2026", "sexy drill, R&B drill, sliding 808, flipped R&B vocal sample, smooth chords, bouncy drums", "drill" },
        { "boombap", "Boom bap", { "boom bap", "boombap", "golden era", "90s hip hop", "east coast", "griselda" }, 84, 96, "swung 16ths, head-nod",
          "punchy kick on 1 and the 'and' of 2, cracking snare on 2 and 4, swung open hats, vinyl drums", "deep bass on the kick, upright or sub",
          "jazzy minor 7ths and 9ths, soul samples", "chopped soul and jazz samples, Rhodes, horns, vinyl crackle, scratches",
          "lyrical rap, punch-ins", "drums loud and dusty; tape saturation; the sample filtered under the vocal", "16-bar verses, 8-bar hooks with cuts",
          "DJ Premier, Pete Rock, J Dilla, Alchemist, Westside Gunn, Joey Bada$$",
          "coming back in 2026: New York led the biggest jump in boom bap sample downloads (Splice)", "boom bap, dusty swung drums, chopped soul sample, upright bass, vinyl", "boombap" },
        { "lofi", "Lo-fi hip hop", { "lofi", "lo fi", "lo-fi", "chillhop", "study beats" }, 70, 90, "lazy swing", "soft kicks, brushed snares, swung hats",
          "warm sub following the roots", "jazzy maj7 / min9 / add9 chords", "Rhodes, nylon guitar, vinyl crackle, tape wobble, rain",
          "none or soft hums", "low-passed, wobbly, quiet master (-14 LUFS)", "2-3 minute loops", "Nujabes, J Dilla, Jinsang",
          "declined on Splice in 2025 but still huge on study playlists", "lo-fi hip hop, jazzy chords, dusty swung drums, vinyl crackle, warm", "lofi" },
        { "botanica", "Botanica (petalcore)", { "botanica", "petalcore", "glitch pop", "collage" }, 70, 140, "free, collage-like, constantly moving",
          "glitchy chopped drums, stutters, sometimes none", "soft sub swells", "nostalgic, emotional, extended chords",
          "acoustic piano, strings, guitars and vocals, processed with spectral, granular and glitch effects, reverses", "airy, chopped and pitched vocals",
          "motion is everything: automate filters, granular, reverse tails", "lush ambient start that transforms",
          "phritz, cli, Kihara Kenji, Suji", "the fastest-growing genre search on Splice (25x) going into 2026",
          "botanica, glitchy granular piano and strings, chopped vocals, nostalgic, ambient", "lofi" },
        { "rnb", "R&B", { "rnb", "r&b", "r and b", "soul", "slow jam", "alt rnb" }, 60, 90, "laid back, often double-time hats over a slow groove",
          "soft kicks, snaps or rims on 2 and 4, gentle hat rolls", "sub bass on the roots, slides", "lush maj7, min9, 11ths; ii-V movements, borrowed chords",
          "Rhodes, warm pads, guitars, strings, vocal chops", "smooth lead with stacked harmonies, gentle tuning, breathy doubles, ad-libs",
          "warm and intimate; the vocal on top; gentle compression", "verse, pre-chorus, chorus, verse, chorus, bridge, chorus",
          "SZA, Kehlani, Brent Faiyaz, Leon Thomas, Daniel Caesar, Summer Walker, Olivia Dean",
          "R&B had a big 2026: Kehlani's 'Folded' topped R&B airplay, Leon Thomas won Best R&B Album, Olivia Dean won Best New Artist",
          "modern R&B, lush jazzy chords, warm Rhodes, soft drums, sub bass, smooth layered vocals", "rnb" },
        { "neosoul", "Neo soul / retro soul", { "neo soul", "neosoul", "retro soul", "soul pop" }, 70, 100, "live, swung, behind the beat", "live drums, brushes, ghost notes",
          "melodic electric bass", "rich jazz harmony, 9ths, 13ths, gospel passing chords", "Rhodes, Wurlitzer, organ, live guitar, horns, strings",
          "warm soulful lead, real harmonies", "analog warmth, tape", "song form with a bridge", "Olivia Dean, Leon Thomas, D'Angelo, Erykah Badu",
          "Olivia Dean's retro-soul pop was one of 2026's biggest sounds ('Man I Need' was #2 on the year-end Hot 100)", "neo soul, live drums, Rhodes, warm bass, horns, soulful vocals", "rnb" },
        { "toronto", "Toronto R&B / OVO sound", { "toronto", "ovo", "the 6", "6ix", "toronto sound" }, 130, 145, "half-time, spacious",
          "sparse drums, filtered and muffled; claps on 3", "long 808s, filtered", "minor, ambient, often just 2 chords", "underwater pads, filtered samples, airy keys",
          "melodic rap and sung hooks, intimate", "low-passed, moody, lots of space", "beat switches mid-song", "Drake, PartyNextDoor, Noah \"40\" Shebib, Majid Jordan",
          "Drake was Billboard's top R&B / hip-hop artist of 2026 (a record ninth time) with ICEMAN", "moody Toronto R&B and rap, filtered ambient pads, sparse half-time drums, long 808, melodic", "toronto" },
        { "afrobeats", "Afrobeats", { "afrobeats", "afrobeat", "afropop", "afro pop", "afro" }, 98, 116, "bouncy, swung 16ths",
          "kick in a 3-3-2 or on every beat, rims and claps, shakers and percussion in 16ths, log-drum-free (that's amapiano)", "rolling bass, syncopated",
          "major or dorian, simple 2-4 chord loops", "guitar licks, plucks, marimba, flutes, horns, synth pads",
          "melodic sung hooks, call and response, ad-libs, Yoruba / Pidgin phrases", "percussion wide, bass warm, vocal up front", "hook-first, short",
          "Burna Boy, Wizkid, Rema, Tems, Ayra Starr, Asake, Davido", "a global dialect by 2026, mixing with trap, pop and R&B",
          "afrobeats, bouncy percussion, shakers, guitar licks, warm bass, melodic vocals", "afrobeats" },
        { "amapiano", "Amapiano", { "amapiano", "log drum", "private school", "yanos" }, 110, 116, "laid back house groove",
          "soft four on the floor (or none), shakers, cross-stick, open hats on the off-beat; the log drum carries it",
          "the log drum: a pitched, punchy percussive bass", "jazzy deep-house chords, minor 7ths", "log drum, deep pads, jazzy piano, flutes, vocal chants, whistles",
          "chant-like vocals, call and response", "the log drum loud and gritty", "long builds, 5-7 minutes", "Kabza De Small, DJ Maphorisa, Uncle Waffles, Tyla",
          "still loved in 2026, with producers drifting into Afro house", "amapiano, log drum bass, jazzy piano, shakers, deep house groove", "amapiano" },
        { "afrohouse", "Afro house", { "afro house", "afrohouse", "afro tech", "3 step" }, 118, 126, "hypnotic four on the floor",
          "four on the floor, tribal percussion, congas, shakers, rolling toms", "deep rolling basslines", "minor, modal, hypnotic",
          "organic percussion, kalimba, flutes, choirs, warm pads", "soulful chants and vocal hooks", "warm, organic, wide percussion",
          "long DJ builds and breakdowns", "Black Coffee, Keinemusik, Shimza, Da Capo",
          "Splice x MIDiA's Sound of the Year for 2026 (downloads up 778%)", "afro house, tribal percussion, four on the floor, deep bass, soulful chant vocals", "afrohouse" },
        { "house", "House", { "house", "house music", "dance", "club" }, 120, 128, "four on the floor", "kick on every beat, clap on 2 and 4, off-beat open hats",
          "bass on the off-beats", "minor 7ths, organ and piano stabs", "piano stabs, organ, filtered disco samples, pads", "soulful vocal hooks, chopped vocals",
          "kick and bass sidechained", "8-bar phrases, breakdowns", "Kaytranada, Fred again.., Disclosure, Chris Lake", "house became Splice's number 2 genre in 2025",
          "house music, four on the floor, off-beat hats, piano stabs, deep bass, vocal hook", "house" },
        { "melodic_house", "Melodic house / techno", { "melodic house", "melodic techno", "progressive house" }, 120, 128, "driving, emotional",
          "four on the floor, rolling hats", "arpeggiated bass", "minor, emotional progressions", "big pads, arps, plucks, atmospheric FX",
          "airy vocals", "wide and deep", "long builds and drops", "Anyma, Afterlife artists", "rising fast in 2026 alongside Afro house",
          "melodic house, emotional pads, arpeggios, driving four on the floor", "deephouse" },
        { "speed_garage", "UK / speed garage", { "speed garage", "uk garage", "ukg", "garage", "2 step", "2step" }, 130, 140, "swung, skippy 2-step",
          "2-step kicks, shuffled hats, skipping percussion", "big wobbling or rolling basslines", "minor, soulful", "chopped vocals, organ stabs, bass wobbles",
          "pitched vocal chops, R&B hooks", "bass loud and warm", "DJ-friendly", "Sammy Virji, Interplanetary Criminal ('Damager'), KETTAMA",
          "a 625% download jump on Splice in 2025 and still rising", "speed garage, UK garage, swung 2-step drums, rolling bassline, pitched vocal chops", "house" },
        { "dnb", "Drum & bass / jump up", { "drum and bass", "dnb", "jungle", "jump up", "liquid" }, 170, 176, "fast breakbeats", "chopped breaks, snare on 2 and 4 at 170+",
          "reese bass, wobbling mid bass", "minor", "reese, stabs, pads, vocal samples", "MC or vocal hooks", "huge sub, loud",
          "intro, drop, break, drop", "Chase & Status, Sub Focus, Dimension", "jump-up DnB posted triple-digit growth in 2025-26",
          "drum and bass, fast breakbeats, reese bass, energetic", "house" },
        { "hard_techno", "Hard techno / hard dance", { "hard techno", "hard dance", "hardstyle", "rave", "gabber", "hardgroove" }, 140, 160, "relentless",
          "distorted rumbling kick on every beat", "the kick is the bass", "minor, dark stabs", "acid lines, industrial noise, screaming leads",
          "shouted chants", "loud and distorted", "DJ tracks", "Sara Landry, Charlotte de Witte", "triple-digit growth on Splice in 2025-26",
          "hard techno, distorted rumbling kick, acid, industrial, 150 BPM", "house" },
        { "jersey", "Jersey club", { "jersey club", "jersey", "club bounce", "baltimore club" }, 130, 145, "stuttering kicks",
          "the triplet kick pattern (x--x--x-x-x--x--), bed-squeak, chops", "808 or none", "simple, sampled", "vocal chops, bed squeaks, samples of pop hits",
          "chanted hooks, sampled vocals", "loud, punchy", "short, remix-y", "Bandmanrill, Cookiee Kawaii, DJ Jayhood", "past its peak in 2025 (Splice downloads -21%) but triple its 2023 size",
          "jersey club, stuttering triplet kicks, bed squeak, vocal chops", "jersey" },
        { "phonk", "Phonk / drift phonk", { "phonk", "drift phonk", "memphis", "brazilian phonk" }, 120, 160, "aggressive, drifting",
          "Memphis cowbells, hard kicks, rattling hats", "distorted 808", "minor, menacing", "cowbell melodies, Memphis vocal samples, distortion", "chopped Memphis rap samples",
          "everything saturated", "loops built for car videos", "Kordhell, DVRST, Ghostface Playa", "huge on YouTube and gaming, more spread out than on Spotify",
          "drift phonk, cowbell melody, distorted 808, Memphis vocal samples, aggressive", "phonk" },
        { "reggaeton", "Reggaeton / dembow", { "reggaeton", "dembow", "perreo", "latin urban" }, 88, 100, "the dembow rhythm",
          "kick on every beat, snare at the 4th and 7th 16ths of the bar (boom-ch-boom-chick)", "sub bass on the roots", "minor, 4-chord loops",
          "plucks, pads, synths, guitars", "sung and rapped Spanish hooks", "loud low end", "hook-first", "Bad Bunny, Karol G, Feid, Rauw Alejandro",
          "a global staple", "reggaeton, dembow rhythm, deep bass, Latin plucks, Spanish vocals", "reggaeton" },
        { "corridos", "Corridos tumbados / regional Mexican", { "corridos", "corridos tumbados", "corrido", "regional mexican", "sierreño", "norteño" }, 120, 170,
          "waltz-like 3/4 or 6/8, or trap-infused", "often no drums; tuba or bass drives it; newer hits add trap or reggaeton drums", "tuba or bass guitar",
          "major and minor folk progressions", "requinto and acoustic guitars, tuba, trumpets, accordion", "storytelling vocals in Spanish",
          "guitars up front", "verse, hook, guitar solo", "Peso Pluma, Fuerza Regida, Natanael Cano, Junior H", "one of the biggest regional sounds going global, mixing with trap and Jersey club",
          "corridos tumbados, requinto guitar, tuba, Spanish vocals, trap-infused", "pop" },
        // Scattah Studio 0.9
        { "persian", "Persian", { "persian", "iranian", "farsi", "dastgah", "bandari" }, 90, 130, "6/8 reng and bandari, or a slow free opening into a steady 4/4",
          "tombak and daf, finger rolls and ring shakes; modern versions add claps, 808s and trap hats", "deep synth or 808 under the drone note",
          "shur, homayoun and mahour: harmonic minor and phrygian colours, melody over a drone", "santoor, setar, tar, kamancheh, ney, orchestral strings",
          "expressive singing with tahrir ornaments", "acoustic instruments up front, long halls", "a free intro (santoor or ney alone), then the groove, verses, a long outro",
          "Googoosh, Hayedeh, Ebi, Shajarian, Mohsen Namjoo, Hichkas", "Persian samples keep turning up in rap and house",
          "Persian music, santoor and setar melody, tombak and daf percussion, warm strings, deep bass", "trap" },
        { "desi", "Desi (Bollywood, Punjabi, qawwali)", { "desi", "bollywood", "punjabi", "bhangra", "qawwali", "indian", "hindi" }, 85, 105, "dhol swing (chaal), keherwa",
          "dhol and tabla with claps; modern Punjabi adds 808s and trap hats", "808 following the tumbi or the harmonium", "phrygian and harmonic minor ragas, drones",
          "tumbi, harmonium, bansuri, sarangi, sitar, tabla, strings", "powerful Punjabi or Hindi vocals, call and response", "drums and voice loud, tumbi cutting through",
          "hook first, verse, dhol break", "Diljit Dosanjh, AP Dhillon, Sidhu Moose Wala, A. R. Rahman, Nusrat Fateh Ali Khan, Arijit Singh", "Punjabi rap keeps growing worldwide",
          "Punjabi desi hip hop, tumbi hook, dhol and tabla, hard 808s", "reggaeton" },
        { "arabic", "Arabic", { "arabic", "arab", "middle eastern", "khaleeji", "dabke", "egyptian" }, 90, 125, "maqsoum, saidi and malfouf rhythms",
          "darbuka and riq, claps; modern pop adds a dance kick", "warm sub or synth bass", "hijaz and bayati: phrygian dominant colours", "oud, qanun, ney, violins in unison",
          "ornamented vocals", "strings wide, darbuka crisp", "instrumental opening, verses, a string answer after each line", "Umm Kulthum, Fairuz, Amr Diab, Nancy Ajram", "",
          "Arabic music, oud and qanun, darbuka percussion, unison strings", "afrobeats" },
        { "dancehall", "Dancehall", { "dancehall", "bashment", "afroswing" }, 90, 110, "the riddim", "syncopated kicks and claps, rims", "deep bouncing bass",
          "simple, minor", "riddim synths, horns, percussion", "patois toasting and sung hooks", "low end and vocal", "riddim-based",
          "Vybz Kartel, Popcaan, Shenseea", "", "dancehall riddim, bouncy bass, Caribbean percussion", "reggaeton" },
        { "funk_br", "Brazilian funk", { "brazilian funk", "funk carioca", "baile funk", "funk br", "mandelao" }, 125, 135, "tamborzão",
          "tamborzão drums, heavy kicks", "distorted bass", "minimal", "vocal chops, sirens, distortion", "chanted Portuguese hooks", "loud and distorted",
          "short", "MC Ryan SP, DJ Arana", "", "brazilian funk, tamborzao drums, distorted bass, vocal chops", "reggaeton" },
        { "pop", "Pop", { "pop", "mainstream pop", "radio pop", "synth pop", "dance pop" }, 95, 125, "four on the floor or half-time",
          "tight modern drums, claps, snaps", "synth bass or 808", "I-V-vi-IV and friends, strong toplines", "synths, guitars, pianos, vocal chops",
          "big chorus, stacked harmonies, polished tuning", "bright and loud; vocal on top", "verse, pre, chorus, verse, pre, chorus, bridge, chorus (under 3 minutes)",
          "Taylor Swift, Sabrina Carpenter, Dua Lipa, Olivia Rodrigo", "Taylor Swift was Billboard's top artist of 2026",
          "modern pop, catchy chorus, polished synths and drums, bright vocals", "pop" },
        { "kpop", "K-pop", { "kpop", "k pop", "korean pop" }, 90, 140, "genre-switching", "trap and dance drums, big switches", "808 or synth bass",
          "pop progressions with dramatic changes", "rage synths, dark trap pianos, EDM drops, strings", "group vocals, rap verses, big hooks",
          "huge and polished", "multiple beat switches, dance breaks", "BTS, BLACKPINK, Stray Kids, NewJeans",
          "BTS returned with ARIRANG ('SWIM' passed a billion Spotify streams); in 2026 K-pop leans on rage and dark trap", "K-pop, beat switches, trap drums, rage synths, catchy group hooks", "pop" },
        { "hyperpop", "Hyperpop / digicore", { "hyperpop", "digicore", "glitchcore", "pc music" }, 140, 170, "maximal", "glitchy, distorted, crushed drums",
          "distorted 808", "major, sugary", "pitched vocals, supersaws, bitcrush", "pitched-up vocals, heavy autotune", "clipped and loud", "short and chaotic",
          "100 gecs, Charli xcx", "its glitch vocals live on inside 2026 rap", "hyperpop, glitchy distorted drums, pitched vocals, sugary synths", "pop" },
        { "country_trap", "Country / country-rap", { "country", "country rap", "country trap", "western", "honky tonk" }, 75, 110, "straight or shuffled",
          "live drums or trap hats under country", "bass guitar or 808", "major, I-IV-V and vi", "acoustic guitars, banjo, steel, fiddle",
          "storytelling vocals, twang", "warm and natural", "verse, chorus, bridge", "Ella Langley, Morgan Wallen, Shaboozey",
          "Ella Langley's 'Choosin' Texas' topped Billboard's 2026 year-end Hot 100", "modern country, acoustic guitars, steel guitar, storytelling vocals", "pop" },
        { "gospel", "Gospel", { "gospel", "worship", "church" }, 70, 120, "live", "live drums, claps", "bass guitar", "gospel chords, 7ths, 9ths, passing diminished",
          "Hammond organ, piano, choir", "lead with a choir", "warm", "vamp-heavy", "CeCe Winans, Maverick City Music, Kirk Franklin",
          "CeCe Winans was Billboard's top gospel artist of 2026", "gospel, Hammond organ, piano, choir, uplifting", "rnb" },
        { "detroit", "Detroit / Flint", { "detroit", "flint", "michigan" }, 90, 110, "off-kilter bounce", "punchy kicks off the grid, claps, sparse hats",
          "bouncing bass, piano bass lines", "minor, piano riffs", "fast piano runs, eerie keys", "fast, offbeat flows", "raw", "short", "Babyface Ray, Rio Da Yung OG, BossMan Dlow",
          "", "Detroit rap beat, bouncing piano riff, punchy off-grid drums", "trap" },
        { "westcoast", "West Coast / ratchet", { "west coast", "bay area", "ratchet", "g funk", "gfunk" }, 95, 105, "bouncy", "claps and snaps, hand claps on 2 and 4",
          "bouncing synth bass", "minor, synth riffs", "whistle leads, synth bass, G-funk talkbox", "melodic rap", "punchy", "hook-first", "Mustard, Kendrick Lamar, Dr. Dre",
          "", "west coast hip hop, bouncy claps, synth bass, whistle lead", "westcoast" },
        { "altrock", "Alt / pop-punk revival", { "rock", "pop punk", "punk", "emo", "alt rock", "grunge" }, 140, 180, "driving", "live drums", "bass guitar",
          "power chords", "distorted guitars", "sung or shouted", "loud guitars", "verse, chorus", "Olivia Rodrigo, Machine Gun Kelly",
          "rock and metal revival among young producers in 2026", "pop punk, distorted guitars, live drums, energetic", "pop" },
#include "core/GenreCatalog.inc" // (1.7.4: more genres)
    };
    return list;
}

const std::vector<Artist>& artists()
{
    static const std::vector<Artist> list {
        { "Drake", { "drake", "drizzy", "champagne papi" }, "toronto", "moody Toronto R&B and rap, filtered pads, sparse half-time drums, long 808s, melodic male rap and singing" },
        { "PartyNextDoor", { "partynextdoor", "pnd" }, "toronto", "dark alternative R&B, ambient pads, slow drums, sultry male vocals" },
        { "The Weeknd", { "the weeknd", "weeknd", "abel", "abel tesfaye", "xo", "xo sound", "xo till", "house of balloons", "after hours", "dawn fm", "starboy album", "hurry up tomorrow" }, "xo",
          "dark cinematic R&B, haunting reverb-soaked pads, 80s synths, slow heavy drums or driving gated snares, deep bass, airy falsetto male vocals with stacked harmonies" },
        { "Zayn", { "zayn", "zayn malik", "mind of mine", "icarus falls", "nobody is listening", "room under the stairs" }, "altrnb", "sensual alternative R&B pop, slow heavy drums, distorted bass swells, hazy pads and electric guitar, silky high tenor male vocals with runs, falsetto and layered harmonies" },
        { "Metro Boomin", { "metro boomin", "metro" }, "dark_trap", "dark cinematic trap, eerie piano and choirs, hard 808s, sparse hard drums" },
        { "Future", { "future", "pluto" }, "trap", "dark melodic trap, heavy autotune male rap, hard 808s, rolling hats" },
        { "21 Savage", { "21 savage", "21" }, "dark_trap", "menacing dark trap, eerie piano, deep 808, low-voiced male rap" },
        { "Travis Scott", { "travis scott", "travis", "la flame", "cactus jack", "utopia", "astroworld", "rodeo" }, "psych_rap", "psychedelic rap, warped detuned synths, organ and choir drones, distorted 808s, huge cave-like drums, beat switches, heavy autotune male vocals with octave ad-libs" },
        { "Young Thug", { "young thug", "thug" }, "trap", "melodic trap, quirky melodic male vocals, bouncy 808s, bright plucks" },
        { "Lil Baby", { "lil baby" }, "trap", "melodic street trap, piano and guitar loops, hard 808s, fast male rap" },
        { "Gunna", { "gunna", "wunna" }, "trap", "smooth melodic trap, guitar and flute loops, bouncy 808s, laid back male rap" },
        { "Playboi Carti", { "playboi carti", "carti" }, "rage", "rage, distorted synth leads, hard 808s, high-pitched energetic male vocals" },
        { "Ken Carson", { "ken carson" }, "rage", "rage, loud distorted synths, aggressive 808s, chaotic male vocals" },
        { "Yeat", { "yeat" }, "rage", "rage, bell synths, distorted 808s, autotuned male vocals" },
        { "Lil Uzi Vert", { "lil uzi vert", "lil uzi", "uzi" }, "rage", "energetic melodic trap, bright synth leads, bouncy 808s, high melodic male vocals" },
        { "Don Toliver", { "don toliver", "don", "toliver", "hardstone psycho", "life of a don", "love sick" }, "space_rnb", "spacey melodic trap and R&B, soulful electric piano, smooth gliding synth lead, silky drums, warm 808 slides, high smooth autotuned male vocals with vibrato" },
        { "Kendrick Lamar", { "kendrick lamar", "kendrick", "k dot" }, "westcoast", "west coast hip hop, bouncy minimal drums, deep synth bass, expressive male rap" },
        { "J. Cole", { "j cole", "cole" }, "boombap", "soulful boom bap, piano and soul samples, warm drums, lyrical male rap" },
        { "Central Cee", { "central cee", "cench" }, "drill", "melodic UK drill, sliding 808, guitar or vocal sample, laid back male rap" },
        { "Pop Smoke", { "pop smoke" }, "drill", "Brooklyn drill, booming 808 slides, dark synths, deep raspy male rap" },
        { "Cash Cobain", { "cash cobain", "slizzy" }, "sexy_drill", "sexy drill, flipped R&B samples, sliding 808s, smooth male vocals" },
        { "Ice Spice", { "ice spice" }, "sexy_drill", "bouncy drill, playful female rap, sliding 808s" },
        { "Sexyy Red", { "sexyy red" }, "trap", "bouncy club trap, minimal drums, playful female rap" },
        { "Cardi B", { "cardi b", "cardi" }, "trap", "bold trap and club rap, punchy drums, confident female rap" },
        { "Nicki Minaj", { "nicki minaj", "nicki" }, "trap", "punchy trap and pop rap, big hooks, animated female rap" },
        { "GloRilla", { "glorilla", "glo" }, "trap", "Memphis trap, hard drums, loud female rap" },
        { "SZA", { "sza" }, "rnb", "alternative R&B, airy guitars and synths, soft drums, intimate female vocals" },
        { "Kehlani", { "kehlani" }, "rnb", "smooth modern R&B, warm chords, soft drums, silky female vocals with harmonies" },
        { "Summer Walker", { "summer walker" }, "rnb", "laid back R&B, mellow guitar and keys, soft drums, sultry female vocals" },
        { "Brent Faiyaz", { "brent faiyaz", "brent" }, "rnb", "moody alternative R&B, lush chords, slow drums, smooth male vocals" },
        { "Daniel Caesar", { "daniel caesar" }, "neosoul", "soulful R&B, gospel chords, warm guitar, gentle male vocals" },
        { "Leon Thomas", { "leon thomas" }, "neosoul", "retro soul R&B, live band, warm guitars and keys, soulful male vocals" },
        { "Olivia Dean", { "olivia dean" }, "neosoul", "retro soul pop, live drums, horns, warm keys, soulful female vocals" },
        { "Frank Ocean", { "frank ocean", "frank" }, "rnb", "experimental R&B, sparse keys and guitars, pitched vocals, intimate male vocals" },
        { "Bryson Tiller", { "bryson tiller", "trapsoul" }, "rnb", "trap soul, slow trap drums, dark R&B chords, smooth male vocals" },
        { "Burna Boy", { "burna boy", "burna" }, "afrobeats", "afro-fusion, bouncy percussion, horns, warm bass, raspy male vocals" },
        { "Wizkid", { "wizkid", "big wiz" }, "afrobeats", "smooth afrobeats, mellow percussion, guitar licks, laid back male vocals" },
        { "Rema", { "rema" }, "afrobeats", "afro-rave, bouncy percussion, catchy synths, melodic male vocals" },
        { "Tems", { "tems" }, "afrobeats", "soulful afro R&B, warm bass, soft percussion, rich female vocals" },
        { "Ayra Starr", { "ayra starr", "ayra" }, "afrobeats", "afropop, bright percussion, catchy hooks, sweet female vocals" },
        { "Asake", { "asake" }, "amapiano", "amapiano-afrobeats fusion, log drums, choir chants, male vocals" },
        { "Tyla", { "tyla" }, "amapiano", "pop amapiano, log drum, smooth female vocals" },
        { "Bad Bunny", { "bad bunny", "benito" }, "reggaeton", "reggaeton and Latin trap, dembow drums, deep bass, male Spanish vocals" },
        { "Karol G", { "karol g" }, "reggaeton", "reggaeton pop, dembow, bright synths, female Spanish vocals" },
        { "Peso Pluma", { "peso pluma" }, "corridos", "corridos tumbados, requinto guitar, tuba, male Spanish vocals" },
        { "Fuerza Regida", { "fuerza regida" }, "corridos", "corridos with trap and club drums, guitars, tuba, male Spanish vocals" },
        { "Taylor Swift", { "taylor swift", "taylor" }, "pop", "polished pop, bright synths and guitars, storytelling female vocals" },
        { "Sabrina Carpenter", { "sabrina carpenter", "sabrina" }, "pop", "retro pop, groovy bass, live drums, playful female vocals" },
        { "Dua Lipa", { "dua lipa", "dua" }, "pop", "disco pop, four on the floor, funky bass, female vocals" },
        { "Olivia Rodrigo", { "olivia rodrigo" }, "altrock", "pop punk, guitars, live drums, emotional female vocals" },
        { "Billie Eilish", { "billie eilish", "billie" }, "pop", "dark minimal pop, deep sub, whispered female vocals" },
        { "Ella Langley", { "ella langley" }, "country_trap", "modern country, guitars and steel, twangy female vocals" },
        { "Morgan Wallen", { "morgan wallen" }, "country_trap", "country pop, acoustic guitars, programmed drums, twangy male vocals" },
        { "BTS", { "bts", "bangtan" }, "kpop", "K-pop, polished pop and hip hop, beat switches, group vocals" },
        { "Fred again..", { "fred again", "fred" }, "house", "emotional house, chopped vocal samples, warm chords, four on the floor" },
        { "Kaytranada", { "kaytranada", "kaytra" }, "house", "funky house, bouncy drums, R&B chords, warm bass" },
        { "Black Coffee", { "black coffee" }, "afrohouse", "deep Afro house, tribal percussion, warm pads, soulful vocals" },
        { "Sammy Virji", { "sammy virji" }, "speed_garage", "speed garage, swung 2-step drums, rolling bass, pitched vocal chops" },
        { "Nettspend", { "nettspend" }, "jerk", "jerk, choppy drums, lo-fi synths, deadpan male rap" },
        { "Nav", { "nav", "navraj" }, "trapwave", "dark melodic Toronto trapwave, icy airy detuned synth lead, ambient pads, frozen bells, sparse half-time drums, gliding 808s, detached autotuned melodic male rap with doubles" },
        { "M Huncho", { "m huncho", "huncho", "huncholini", "chasing euphoria" }, "trapwave", "dark wavey UK trapwave, hazy low pads, slow melodies on guitar and piano, deep 808s, cinematic, low husky melodic autotuned male vocals" },
        { "Nafe Smallz", { "nafe smallz" }, "trapwave", "melodic UK trap, dreamy pads, smooth autotuned male vocals, bouncy 808s" },
        { "Lil Tecca", { "lil tecca", "tecca" }, "trapwave", "bright melodic trap, airy synth leads and bells, bouncy 808s, catchy male vocals" },
        { "Pvlace", { "pvlace" }, "trapwave", "cinematic melodic trap, guitars and pads, gliding 808s" },
        { "Murda Beatz", { "murda beatz", "murda" }, "trapwave", "dark melodic trap, eerie synths and bells, hard 808s" },
        { "Rod Wave", { "rod wave" }, "trap", "soul trap, emotional piano and guitar, singing male vocals" },
        { "NBA YoungBoy", { "nba youngboy", "youngboy" }, "trap", "emotional street trap, piano, hard 808s, raspy male vocals" },
        { "Lil Durk", { "lil durk", "durk" }, "drill", "melodic Chicago drill and trap, piano, sliding 808s, autotuned male vocals" },
        { "Michael Jackson", { "michael jackson", "mj" }, "pop", "classic pop and funk, tight drums, funky bass, energetic male vocals" },
        { "Mustard", { "mustard", "dj mustard" }, "westcoast", "ratchet west coast, claps and snaps, bouncy synth bass" },
        { "Pierre Bourne", { "pierre bourne", "pi erre" }, "trap", "plugg trap, bright synth melodies, bouncy 808s" },
        { "Southside", { "southside", "808 mafia" }, "dark_trap", "hard dark trap, distorted 808s, aggressive hats" },
        { "Wheezy", { "wheezy" }, "trapwave", "melodic trap, guitar and flute loops, bouncy 808s" },
#define SCATTAH_ARTISTS
#include "core/ArtistCatalog.inc"
#undef SCATTAH_ARTISTS
#include "core/ArtistCatalog2.inc" // (1.7.4: more artists)
    };
    return list;
}

namespace
{
template <typename T>
const T* bestMatch (const std::vector<T>& items, const std::string& text)
{
    const auto c = clean (text);
    const T* best = nullptr;
    std::size_t bestLen = 0;
    for (const auto& item : items)
        for (auto a : item.aliases)
        {
            const auto len = std::string (a).size();
            // (short aliases only as a whole word: "la", "21", "mj" never inside another word)
            if (len > bestLen && contains (c, a)) { best = &item; bestLen = len; }
        }
    return best;
}
} // namespace

const Genre* findGenre (const std::string& text) { return bestMatch (genres(), text); }
const Artist* findArtist (const std::string& text)
{
    const auto* a = bestMatch (artists(), text);
    // aliases that are ordinary words count only next to music words ("like future" yes, "the future of" no)
    if (a == nullptr) return nullptr;
    static const char* risky[] = { "future", "don", "frank", "taylor", "21", "metro", "fred", "glo", "billie", "travis", "thug", "mj", "cole", "dua", "sabrina", "ayra", "brent", "cardi", "nicki",
                                    "offset", "takeoff", "megan", "breezy", "doja", "snoop", "ebi", "usher", "latto", "fisher", "tap", "utopia", "rodeo" };
    const auto c = clean (text);
    for (auto w : risky)
    {
        bool aliasIsRisky = false;
        for (auto alias : a->aliases) aliasIsRisky = aliasIsRisky || std::string (alias) == w;
        if (! aliasIsRisky) continue;
        bool longerHit = false;
        for (auto alias : a->aliases)
            if (std::string (alias) != w && contains (c, alias)) longerHit = true;
        if (longerHit) return a;
        if (! (contains (c, (std::string ("like ") + w).c_str()) || contains (c, (std::string (w) + " type").c_str()) || contains (c, (std::string (w) + " style").c_str())
               || contains (c, (std::string ("by ") + w).c_str()) || contains (c, (std::string (w) + " vibe").c_str())))
            return nullptr;
    }
    return a;
}

const std::vector<Track>& tracks()
{
    static const std::vector<Track> list {
#define SCATTAH_TRACKS
#include "core/ArtistCatalog.inc"
#undef SCATTAH_TRACKS
    };
    return list;
}

Mentions mentions (const std::string& text)
{
    Mentions out;
    auto left = clean (text);
    const auto whole = left;
    // songs first: their names go, so "Doja" the song isn't also an artist
    for (int guard = 0; guard < 3; ++guard)
    {
        const Track* best = nullptr;
        std::string hit;
        for (const auto& t : tracks())
        {
            std::vector<std::string> names { clean (t.title) };
            for (auto a : t.aliases) names.push_back (clean (a));
            for (const auto& name : names)
            {
                const auto at = left.find (name);
                if (at == std::string::npos || name.size() <= hit.size()) continue;
                if (t.common)
                {
                    // ordinary words: with their artist, in quotes, or named as a song
                    const auto artist = clean (t.artist);
                    bool ok = whole.find (artist) != std::string::npos;
                    for (const auto& a : artists())
                        if (std::string (a.name) == t.artist)
                            for (auto alias : a.aliases) ok = ok || contains (whole, alias);
                    const auto raw = lower (text), title = lower (t.title);
                    for (auto q : { "\"", "\xe2\x80\x9c", "'", "\xe2\x80\x98" }) ok = ok || raw.find (std::string (q) + title) != std::string::npos;
                    for (auto pre : { " the song", " song called", " track" }) ok = ok || whole.find (std::string (pre) + name) != std::string::npos;
                    if (! ok) continue;
                }
                best = &t;
                hit = name;
            }
        }
        if (best == nullptr) break;
        out.tracks.push_back (best);
        left.replace (left.find (hit), hit.size(), " ");
    }
    // the artists, in the order written
    std::vector<std::pair<std::size_t, const Artist*>> found;
    auto rest = left;
    for (int guard = 0; guard < 4; ++guard)
    {
        const auto* a = findArtist (rest);
        if (a == nullptr) break;
        std::string longest;
        for (auto alias : a->aliases)
            if (contains (rest, alias) && std::string (alias).size() > longest.size()) longest = alias;
        const auto name = clean (longest);
        found.push_back ({ whole.find (name), a });
        for (auto at = rest.find (name); at != std::string::npos; at = rest.find (name)) rest.replace (at, name.size(), " ");
    }
    std::sort (found.begin(), found.end(), [] (const auto& x, const auto& y) { return x.first < y.first; });
    for (const auto& [at, a] : found)
        if (std::find (out.artists.begin(), out.artists.end(), a) == out.artists.end() && out.artists.size() < 3) out.artists.push_back (a);
    for (const auto* t : out.tracks) // (a song brings its artist)
        for (const auto& a : artists())
            if (std::string (a.name) == t->artist && std::find (out.artists.begin(), out.artists.end(), &a) == out.artists.end() && out.artists.size() < 3) out.artists.push_back (&a);
    // names that aren't in the notes: capitalised words after "like", "in the style of", or before "type beat"
    if (out.artists.empty() && out.tracks.empty())
    {
        std::vector<std::string> words;
        std::string w;
        for (char ch : text + " ")
        {
            if (ch == ' ' || ch == ',' || ch == '.' || ch == '!' || ch == '?' || ch == '\n' || ch == '"')
            {
                if (! w.empty()) words.push_back (w);
                if (ch != ' ') words.push_back (",");
                w.clear();
            }
            else w += ch;
        }
        auto is = [&] (std::size_t i, const char* x) { return i < words.size() && lower (words[i]) == x; };
        auto known = [] (const std::string& x) { return findGenre (x) != nullptr; };
        static const char* const plain[] { "a", "an", "the", "it", "this", "that", "my", "me", "something", "in", "on", "with", "for", "and", "at", "to", "i", "you", "make", "beat", "song", "of", "but", "hard", "soft", "rain", "fire", "crazy", "dark" };
        auto ordinary = [&] (const std::string& x) { return std::any_of (std::begin (plain), std::end (plain), [&] (const char* p) { return lower (x) == p; }); };
        std::string name;
        for (std::size_t i = 0; i < words.size() && name.empty(); ++i)
        {
            if (is (i, "type") && is (i + 1, "beat"))
            {
                std::size_t from = i;
                while (from > 0 && i - from < 3 && words[from - 1] != "," && ! ordinary (words[from - 1])) --from;
                for (auto k = from; k < i; ++k) name += (name.empty() ? "" : " ") + words[k];
            }
            else if ((is (i, "like") || is (i, "by")) && i + 1 < words.size() && std::isupper ((unsigned char) words[i + 1][0]))
                for (auto k = i + 1; k < words.size() && k < i + 4 && std::isalnum ((unsigned char) words[k][0]) && (std::isupper ((unsigned char) words[k][0]) || std::isdigit ((unsigned char) words[k][0])); ++k)
                    name += (name.empty() ? "" : " ") + words[k];
            // 1.1.1: "mix it like UK drill", "like West Coast": a genre's first word is capitalised, so the words after
            // the capitals belong to it. A style is not a stranger to ask about.
            if (! name.empty() && (is (i, "like") || is (i, "by")))
            {
                std::string phrase;
                for (auto k = i + 1; k < words.size() && k < i + 5 && words[k] != ","; ++k)
                {
                    phrase += (phrase.empty() ? "" : " ") + words[k];
                    if (known (phrase)) { name.clear(); break; }
                }
            }
        }
        if (! name.empty() && ! known (name) && ! ordinary (name)) out.strangers.push_back (name);
    }
    return out;
}

std::string acknowledge (const Mentions& m)
{
    std::string out;
    for (std::size_t i = 0; i < m.artists.size(); ++i) out += (i == 0 ? "" : i + 1 == m.artists.size() ? " and " : ", ") + std::string (m.artists[i]->name);
    if (! m.tracks.empty())
    {
        out += out.empty() ? "" : ", ";
        for (std::size_t i = 0; i < m.tracks.size(); ++i) out += (i == 0 ? "" : " and ") + std::string ("\"") + m.tracks[i]->title + "\"";
        const auto* t = m.tracks.front();
        out += ": " + std::string (t->sound);
        if (t->bpm > 0) out += ", around " + std::to_string (t->bpm) + " BPM";
        return out + ".";
    }
    if (! m.artists.empty()) return out + ": " + m.artists.front()->sound + ".";
    if (! m.strangers.empty()) return m.strangers.front() + " isn't in my notes yet, so tell me how they sound (the drums, the instruments, the voice) and I'll go by that.";
    return {};
}

std::string soundOf (const Mentions& m)
{
    std::string out;
    for (const auto* t : m.tracks) out += (out.empty() ? "" : ", ") + std::string (t->sound);
    for (const auto* a : m.artists) out += (out.empty() ? "" : ", ") + std::string (a->sound);
    return out;
}

const Genre* genreById (const std::string& id)
{
    for (const auto& g : genres())
        if (id == g.id) return &g;
    return nullptr;
}

std::string trends2026()
{
    return "Music in 2026 (Splice x MIDiA Sounds of 2026, Billboard's 2026 year-end charts):\n"
           "- Rising: Afro house (Sound of the Year, downloads +778%), speed garage / UK garage (+625%), melodic house, hard techno, jump-up DnB, "
           "sexy drill (the fastest-growing genre search, +569%), botanica (25x searches), jerk (16x), rage, pluggnb, the boom bap return (led by New York), "
           "corridos tumbados going global, lekompo and other African scenes.\n"
           "- Cooling: classic drill, Jersey club, lo-fi hip hop, dream pop and tropical house all dropped in 2025.\n"
           "- Hip hop is still the most downloaded genre, in transition beyond trap: more melodic, darker, more R&B and genre blending; vocal production as part of the song.\n"
           "- 2026's biggest: Drake (ICEMAN, a ninth Top R&B/Hip-Hop Artist title), Taylor Swift (top artist), Kehlani's 'Folded', Olivia Dean, Leon Thomas, Don Toliver, "
           "Cardi B, BTS's ARIRANG, and Ella Langley's 'Choosin' Texas' (the year's number 1 song).";
}

// 1.7.5: how a genre's melodies and lyrics are written (the craft only), for Sk@H's own songs in that style
struct StyleNote { const char* genre; const char* melody; const char* lyrics; };
const StyleNote* styleNote (const char* genreId)
{
    static const StyleNote notes[] {
#include "core/StyleNotes.inc"
    };
    if (genreId == nullptr) return nullptr;
    for (const auto& n : notes)
        if (std::string (n.genre) == genreId) return &n;
    return nullptr;
}

std::string engineCaption (const std::string& caption)
{
    std::string out = caption;
    // the genre is read from what the person wrote (the artists' descriptions name other genres in passing)
    const Genre* genre = findGenre (caption);
    // songs become how they sound (0.9)
    for (const auto* t : mentions (caption).tracks)
    {
        std::vector<std::string> names { lower (t->title) };
        for (auto a : t->aliases) names.push_back (a);
        for (const auto& name : names)
        {
            const auto at = lower (out).find (name);
            if (at == std::string::npos) continue;
            auto from = at, to = at + name.size();
            if (from > 0 && (out[from - 1] == '"' || out[from - 1] == '\'')) --from;
            if (to < out.size() && (out[to] == '"' || out[to] == '\'')) ++to;
            const auto low = lower (out);
            for (auto pre : { "like ", "in the style of ", "sounds like ", "similar to " })
                if (const auto p = std::string (pre); from >= p.size() && low.compare (from - p.size(), p.size(), p) == 0) { from -= p.size(); break; }
            out = out.substr (0, from) + t->sound + out.substr (to);
            break;
        }
        if (genre == nullptr)
            for (const auto& a : artists())
                if (std::string (a.name) == t->artist) genre = genreById (a.genre);
    }
    // artist names become their sound (the engine makes a style; it doesn't imitate a person)
    for (int guard = 0; guard < 4; ++guard)
    {
        const auto* a = findArtist (out);
        if (a == nullptr) break;
        if (genre == nullptr) genre = genreById (a->genre);
        const auto c = lower (out);
        bool replaced = false;
        for (auto alias : a->aliases)
        {
            const auto cleaned = clean (c);
            if (! contains (cleaned, alias)) continue;
            auto at = c.find (alias);
            while (at != std::string::npos && ((at > 0 && std::isalnum ((unsigned char) c[at - 1])) || std::isalnum ((unsigned char) c[at + std::string (alias).size()])))
                at = c.find (alias, at + 1);
            if (at == std::string::npos) continue;
            // the words around it: "like Drake", "Drake type", "a Drake song"
            auto from = at, to = at + std::string (alias).size();
            for (auto pre : { "like ", "in the style of ", "sounds like ", "similar to " })
            {
                const auto p = std::string (pre);
                if (from >= p.size() && c.compare (from - p.size(), p.size(), p) == 0) { from -= p.size(); break; }
            }
            for (auto post : { " type beat", " type", " style", " vibes", " vibe", " sound" })
            {
                const auto p = std::string (post);
                if (c.compare (to, p.size(), p) == 0) { to += p.size(); break; }
            }
            out = out.substr (0, from) + a->sound + out.substr (to);
            replaced = true;
            break;
        }
        if (! replaced) break;
    }
    // the genre's tags when the caption doesn't already carry them
    if (genre != nullptr && lower (out).find (lower (genre->engineTags)) == std::string::npos)
        out += std::string (", ") + genre->engineTags;
    if (genre != nullptr)
        if (const auto* sn = styleNote (genre->id); sn != nullptr && lower (out).find ("melody:") == std::string::npos)
            out += std::string (". melody: ") + sn->melody + ". lyrics: " + sn->lyrics;
    return out;
}

std::string lookup (const std::string& query)
{
    const auto c = clean (query);
    std::ostringstream o;
    if (contains (c, "trend") || contains (c, "trends") || contains (c, "hot") || contains (c, "popular") || contains (c, "2026") || contains (c, "right now") || contains (c, "new sound"))
        o << trends2026() << "\n\n";
    const auto* a = findArtist (query);
    const Genre* g = a != nullptr ? genreById (a->genre) : nullptr;
    if (const auto* named = findGenre (query); named != nullptr && (a == nullptr || contains (c, named->aliases.front()))) g = named;
    for (const auto* t : mentions (query).tracks)
        o << "Song: \"" << t->title << "\" by " << t->artist << ": " << t->sound << (t->bpm > 0 ? ", around " + std::to_string (t->bpm) + " BPM" : std::string()) << ".\n";
    if (a != nullptr) o << "Artist: " << a->name << ": " << a->sound << " (genre: " << (genreById (a->genre) ? genreById (a->genre)->name : a->genre) << ").\n";
    if (g != nullptr)
        o << "Genre: " << g->name << ", " << g->bpmLo << "-" << g->bpmHi << " BPM, " << g->feel << ".\n"
          << "Drums: " << g->drums << ".\nBass: " << g->bass << ".\nHarmony: " << g->harmony << ".\nSounds: " << g->sounds << ".\nVocals: " << g->vocals
          << ".\nMix: " << g->mix << ".\nArrangement: " << g->arrangement << ".\nReferences: " << g->references << "."
          << (std::string (g->trend2026).empty() ? std::string() : "\n2026: " + std::string (g->trend2026) + ".")
          << "\nFor the music engine: " << g->engineTags << ". For produce: " << g->nearestStyle << " at " << (g->bpmLo + g->bpmHi) / 2 << " BPM.\n";
    if (g != nullptr)
        if (const auto* sn = styleNote (g->id))
            o << "Melody style: " << sn->melody << ".\nLyric style (write new words in this manner, never an existing song's): " << sn->lyrics << ".\n";
    if (o.str().empty())
    {
        o << "Not in Sk@H's music notes. Genres it knows: ";
        bool first = true;
        for (const auto& x : genres()) { o << (first ? "" : ", ") << x.name; first = false; }
        o << ".";
    }
    return o.str();
}
} // namespace lynx::knowledge
