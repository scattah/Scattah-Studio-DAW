#include "core/MusicKnowledge.h"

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
          "dark cinematic R&B, haunting reverb-soaked synths, airy falsetto male vocals, slow trap drums, deep 808, 80s synth textures", "wave" },
        { "rage", "Rage", { "rage", "rage beat", "opium", "rage rap" }, 140, 165, "half-time but frantic",
          "punchy kick, clap on 3, fast hats, lots of crash and FX hits", "overdriven 808s or distorted bass, simple root notes",
          "minor, one or two chords, arpeggiated", "loud detuned supersaw synth leads and arps (the signature), bit-crushed and wide",
          "energetic, distorted, shouted or high-pitched melodic rap, heavy autotune", "the synth lead is loud and wide; everything is saturated; very loud master",
          "a synth riff loop that never stops, switches on the 8s", "Playboi Carti, Ken Carson, Destroy Lonely, Yeat, Lil Uzi Vert; producers F1lthy, Outtatown",
          "rising again in producer searches in 2026 and borrowed by K-pop boy groups", "rage beat, distorted supersaw synth lead, hard 808, aggressive, energetic", "rage" },
        { "pluggnb", "PluggnB", { "pluggnb", "plugg n b", "plug n b", "pluggrnb" }, 140, 160, "half-time, floaty",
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
        { "rnb", "R&B", { "rnb", "r&b", "r and b", "soul", "slow jam", "alt rnb", "alternative r&b" }, 60, 90, "laid back, often double-time hats over a slow groove",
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
          "Splice x MIDiA's Sound of the Year for 2026 (downloads up 778%)", "afro house, tribal percussion, four on the floor, deep bass, soulful chant vocals", "house" },
        { "house", "House", { "house", "deep house", "dance", "club" }, 120, 128, "four on the floor", "kick on every beat, clap on 2 and 4, off-beat open hats",
          "bass on the off-beats", "minor 7ths, organ and piano stabs", "piano stabs, organ, filtered disco samples, pads", "soulful vocal hooks, chopped vocals",
          "kick and bass sidechained", "8-bar phrases, breakdowns", "Kaytranada, Fred again.., Disclosure, Chris Lake", "house became Splice's number 2 genre in 2025",
          "house music, four on the floor, off-beat hats, piano stabs, deep bass, vocal hook", "house" },
        { "melodic_house", "Melodic house / techno", { "melodic house", "melodic techno", "progressive house" }, 120, 128, "driving, emotional",
          "four on the floor, rolling hats", "arpeggiated bass", "minor, emotional progressions", "big pads, arps, plucks, atmospheric FX",
          "airy vocals", "wide and deep", "long builds and drops", "Anyma, Afterlife artists", "rising fast in 2026 alongside Afro house",
          "melodic house, emotional pads, arpeggios, driving four on the floor", "house" },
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
          "", "west coast hip hop, bouncy claps, synth bass, whistle lead", "trap" },
        { "altrock", "Alt / pop-punk revival", { "rock", "pop punk", "punk", "emo", "alt rock", "grunge" }, 140, 180, "driving", "live drums", "bass guitar",
          "power chords", "distorted guitars", "sung or shouted", "loud guitars", "verse, chorus", "Olivia Rodrigo, Machine Gun Kelly",
          "rock and metal revival among young producers in 2026", "pop punk, distorted guitars, live drums, energetic", "pop" },
    };
    return list;
}

const std::vector<Artist>& artists()
{
    static const std::vector<Artist> list {
        { "Drake", { "drake", "drizzy", "champagne papi" }, "toronto", "moody Toronto R&B and rap, filtered pads, sparse half-time drums, long 808s, melodic male rap and singing" },
        { "PartyNextDoor", { "partynextdoor", "pnd" }, "toronto", "dark alternative R&B, ambient pads, slow drums, sultry male vocals" },
        { "The Weeknd", { "the weeknd", "weeknd", "abel", "xo", "xo sound", "xo till", "house of balloons", "after hours", "dawn fm" }, "xo",
          "dark cinematic R&B, haunting reverb-soaked synths and pads, slow trap drums or 80s synth-pop drums, deep 808, airy falsetto male vocals" },
        { "Metro Boomin", { "metro boomin", "metro" }, "dark_trap", "dark cinematic trap, eerie piano and choirs, hard 808s, sparse hard drums" },
        { "Future", { "future", "pluto" }, "trap", "dark melodic trap, heavy autotune male rap, hard 808s, rolling hats" },
        { "21 Savage", { "21 savage", "21" }, "dark_trap", "menacing dark trap, eerie piano, deep 808, low-voiced male rap" },
        { "Travis Scott", { "travis scott", "travis", "la flame", "cactus jack" }, "trapwave", "psychedelic dark trap, distorted 808s, reverb-soaked synths, heavy autotune male vocals with ad-libs" },
        { "Young Thug", { "young thug", "thug" }, "trap", "melodic trap, quirky melodic male vocals, bouncy 808s, bright plucks" },
        { "Lil Baby", { "lil baby" }, "trap", "melodic street trap, piano and guitar loops, hard 808s, fast male rap" },
        { "Gunna", { "gunna", "wunna" }, "trap", "smooth melodic trap, guitar and flute loops, bouncy 808s, laid back male rap" },
        { "Playboi Carti", { "playboi carti", "carti" }, "rage", "rage, distorted synth leads, hard 808s, high-pitched energetic male vocals" },
        { "Ken Carson", { "ken carson" }, "rage", "rage, loud distorted synths, aggressive 808s, chaotic male vocals" },
        { "Yeat", { "yeat" }, "rage", "rage, bell synths, distorted 808s, autotuned male vocals" },
        { "Lil Uzi Vert", { "lil uzi vert", "lil uzi", "uzi" }, "rage", "energetic melodic trap, bright synth leads, bouncy 808s, high melodic male vocals" },
        { "Don Toliver", { "don toliver", "don" }, "trapwave", "psychedelic melodic trap and R&B, smooth autotuned male vocals, spacey synths" },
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
        { "Nav", { "nav", "navraj" }, "trapwave", "dark melodic Toronto trap, airy detuned synth leads, ambient pads, gliding 808s, autotuned melodic male rap" },
        { "M Huncho", { "m huncho", "huncho" }, "trapwave", "dark wavey UK trap, hazy ambient pads, slow melodic autotuned male vocals, deep 808s, cinematic" },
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
    static const char* risky[] = { "future", "don", "frank", "taylor", "21", "metro", "fred", "glo", "billie", "travis", "thug", "mj", "cole", "dua", "sabrina", "ayra", "brent", "cardi", "nicki" };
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

std::string engineCaption (const std::string& caption)
{
    std::string out = caption;
    // the genre is read from what the person wrote (the artists' descriptions name other genres in passing)
    const Genre* genre = findGenre (caption);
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
    if (a != nullptr) o << "Artist: " << a->name << ": " << a->sound << " (genre: " << (genreById (a->genre) ? genreById (a->genre)->name : a->genre) << ").\n";
    if (g != nullptr)
        o << "Genre: " << g->name << ", " << g->bpmLo << "-" << g->bpmHi << " BPM, " << g->feel << ".\n"
          << "Drums: " << g->drums << ".\nBass: " << g->bass << ".\nHarmony: " << g->harmony << ".\nSounds: " << g->sounds << ".\nVocals: " << g->vocals
          << ".\nMix: " << g->mix << ".\nArrangement: " << g->arrangement << ".\nReferences: " << g->references << "."
          << (std::string (g->trend2026).empty() ? std::string() : "\n2026: " + std::string (g->trend2026) + ".")
          << "\nFor the music engine: " << g->engineTags << ". For produce: " << g->nearestStyle << " at " << (g->bpmLo + g->bpmHi) / 2 << " BPM.\n";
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
