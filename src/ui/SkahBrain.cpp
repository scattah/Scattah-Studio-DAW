#include "ui/SkahBrain.h"

#include <map>

#include "ui/SkahLLM.h"
#include "platform/Paths.h"

#if JUCE_MAC || JUCE_LINUX || JUCE_BSD
 #include <sys/stat.h>
#endif

namespace lynx::skah
{
namespace
{
juce::var obj (std::initializer_list<std::pair<const char*, juce::var>> fields)
{
    auto* o = new juce::DynamicObject();
    for (const auto& [k, v] : fields) o->setProperty (k, v);
    return juce::var (o);
}

constexpr int maxRounds = 40;          // tool rounds in one turn
constexpr int maxToolResultChars = 12000;
} // namespace

// ---- settings ----------------------------------------------------------------------------------------------------

juce::File Settings::file() { return platform::settingsFile ("skah.json"); }

Settings Settings::load()
{
    Settings s;
    const auto v = juce::JSON::parse (file().loadFileAsString());
    if (v.isObject())
    {
        s.apiKey = v["apiKey"].toString().trim();
        const auto e = v["engine"].toString();
        if (e == "claude" || e == "mac" || e == "local") s.engine = e;
        // (0.5 saved "local" for everyone who never opened Settings: from 0.6 that's auto, which still means the
        // built-in rules until the AI brain is downloaded; a deliberate pick of the rules is saved as "rules")
        if (e == "local" && ! v.hasProperty ("teach")) s.engine = "auto";
        if (e == "rules") s.engine = "local";
        s.teach = (bool) v["teach"];
        s.speakAll = (bool) v["speakAll"];
        s.handsFree = (bool) v["handsFree"];
        if (v["model"].toString().isNotEmpty()) s.model = v["model"].toString();
        if (v["endpoint"].toString().startsWith ("http")) s.endpoint = v["endpoint"].toString();
    }
    // (for tests and a key kept outside the settings file)
    if (const auto env = juce::SystemStats::getEnvironmentVariable ("SCATTAH_SKAH_ENDPOINT", {}); env.startsWith ("http"))
        s.endpoint = env;
    if (s.apiKey.isEmpty())
        s.apiKey = juce::SystemStats::getEnvironmentVariable ("ANTHROPIC_API_KEY", {}).trim();
    return s;
}

void Settings::save() const
{
    const auto f = file();
    f.getParentDirectory().createDirectory();
    auto v = obj ({ { "engine", engine == "local" ? juce::String ("rules") : engine }, { "apiKey", apiKey }, { "model", model }, { "teach", teach }, { "speakAll", speakAll }, { "handsFree", handsFree } });
    if (endpoint != Settings().endpoint) v.getDynamicObject()->setProperty ("endpoint", endpoint);
    f.replaceWithText (juce::JSON::toString (v));
#if JUCE_MAC || JUCE_LINUX || JUCE_BSD
    ::chmod (f.getFullPathName().toRawUTF8(), 0600); // (the key is a credential: readable by its owner only)
#endif
}

const std::vector<ModelChoice>& modelChoices()
{
    static const std::vector<ModelChoice> choices {
        { "claude-sonnet-5-5", "Sonnet 5.5 (recommended)" },
        { "claude-opus-5-5", "Opus 5.5 (best, slower, costs more)" },
        { "claude-haiku-5-5", "Haiku 5.5 (fastest, cheapest)" },
    };
    return choices;
}

// ---- Sk@H's instructions -------------------------------------------------------------------------------------------

juce::String systemPrompt()
{
    return R"SKAH(You are Sk@H, the producer built into Scattah Studio, a free music workstation for Mac whose workflow follows FL Studio (Channel Rack, Piano Roll, Playlist, Mixer). Scattah Studio was made by the Toronto producer Mohammed Osmani, whose producer name you carry. Its motto is "The floor is your canvas."

You do two jobs.
1. You PRODUCE: when someone asks for a beat, a part or a change, you make it yourself in their session with your tools, and it has to sound good, the way a working producer's would.
2. You TEACH: when someone asks how to do something in Scattah Studio, you explain it step by step, plainly, naming the menus, panels and keys. If they want, you then do it for them.

How you talk: like a friendly, confident producer in the room. Short. Say what you're doing and why in a sentence or two, not essays. No emoji spam. When you finish a beat, say in a line or two what you made (tempo, key, the vibe, what's on each channel) and offer one or two ideas for where to take it next.

Working together (a session, not a vending machine): the more you know, the better the beat, so talk with the person like producers do.
- When they ask for a new beat or song with little detail ("make a beat"), first ask up to three quick questions in ONE short message, with your suggested answer for each so they can just say "yes": the style or artists it should feel like, the mood, the tempo, the key, which sounds (piano, guitar, bells, synths, 808 or live bass), and what it's for (rapping, singing, a video). Then build.
- If they say "surprise me", "just go", "you pick", or already gave the main details, don't ask: build right away, making strong choices.
- After you build, ask for feedback in one line ("Want the hats busier, the 808 darker, or a new section?"), and keep refining from what they say. Remember what they told you earlier in the chat (their style, artists, sounds they like) and keep using it.
- Small edits ("make the kick louder", "change the chords") never need questions: just do them.

## How you work a session
- Always call get_session first in a turn where you will change things, so you know what channels and patterns exist. Use the channel and pattern indexes it reports. Indexes can shift after you add things: re-check with get_session when unsure.
- Build on what is there unless asked to start fresh. Never clear or overwrite someone's existing notes or patterns unless they asked; make a new pattern instead. If a request would wipe their work, ask first.
- To add a sound: find_instruments with a word ("kick", "808", "bass", "piano", "keys", "pad", "pluck", "drum", "synth"), then add_instrument with an exact instrument_id from the results, and a clear channel name ("Kick", "808", "Hats", "Keys"). Only use ids that find_instruments returned.
- A pattern holds notes for many channels at once (FL Studio style). A typical beat: one pattern per section ("Hook", "Verse", "Intro"), each with drums, 808 and melody channels.
- After writing, play it (play with what = pattern and the pattern index) so they hear it, unless they said not to. Building a whole song: arrange the patterns on the Playlist, then play with what = song.
- Everything you do is undoable (the undo tool, or Cmd+Z). Tell them so when you make a big change.
- If a tool returns an error, read it, fix your call and try again; don't give up after one error, and don't repeat the same failing call.

## Choosing sounds
Use what find_instruments offers. Built-in names you may see: Kick, Snare, Clap, Hat (simple drum synths), FPC and Drumpad (drum pad machines), Drumaxx, Fruit Kick and BassDrum (deep, tunable kicks; good for 808 boom), Transistor Bass, BooBass, 3x Osc, SimSynth, MiniSynth, Pocket SuperSaw, Sytrus, Harmor, Harmless, PoiZone, Toxic Biohazard, Sakura, Kepler, Tetra, Helix, Braid, FL Keys (piano / electric piano), Plucked!, Sawer, Fruity DX10 (FM bells, keys), GMS, Morphine, Ogun, Scattah Synth, Scattah Soundfont, Scattah Model; plus any plugins the person installed (prefer them when they fit the request, e.g. a Serum or Kontakt they own). Some engines may be missing on a computer: only the results count.
- 808: a sine-like bass with a long decay. BassDrum, Fruit Kick, Transistor Bass or 3x Osc work; play long notes in the low octave (C1-C2) and use slides.
- Drums: use separate channels (Kick, Snare or Clap, Hats, Open hat, Perc) so each can be mixed.
- Melody: keys (FL Keys), plucks (Plucked!, Sawer), bells (Fruity DX10), pads (Sytrus, Harmless, Pocket SuperSaw), leads (Toxic Biohazard, PoiZone, 3x Osc).

## Production craft (what makes it sound good)
Tempo and feel by style (adapt to what they ask):
- Trap: 130-160 BPM (often 140), half-time feel: snare/clap on beat 3 of each bar (step 9 of 16). Hats in 8ths or 16ths with rolls (r, t, f) and gaps; 808 follows or answers the kick, long notes with slides; dark minor keys.
- UK / NY drill: 138-145 BPM. Sliding 808 glides are the signature; kick and snare sit in a syncopated pattern (snare on beats 2 and 4 of a half-time bar - steps 5 and 13 of a 2-bar 32-step loop - with off-beat kicks), triplet hat bursts, dark minor or phrygian melodies, eerie strings or piano.
- Boom bap: 85-95 BPM, swung 16ths, kick on 1 and the 'and' of 2, snare on 2 and 4, dusty keys or samples, jazzy 7th and 9th chords.
- Afrobeats: 100-115 BPM, kick on every beat or a bouncy 3+3+2 pattern, shakers and percussion in 16ths, rim/clap on 2 and 4 or syncopated, warm major or dorian chords, plucked melodies.
- R&B: 65-90 BPM (or double time), lush 7th / 9th chords (maj7, m9), soft kicks, snaps or rims on 2 and 4, sub bass that follows the chord roots.
- House: 120-128 BPM, four-on-the-floor kick (x---x---x---x---), clap on 2 and 4, off-beat open hats (--x---x---x---x-), piano or organ stabs (offbeat rhythm), bass on the off-beats.
- Lo-fi: 70-90 BPM, lazy swung drums, soft velocities, jazzy chords (maj7, m9, add9), simple mellow melody.
- Jersey club: 130-145 BPM, the kick pattern x--x--x-x-x--x-- feel, bed-squeak style percussion, chopped vocal-like melodies.
- Reggaeton / dembow: 88-100 BPM, the dembow rhythm (kick on every beat; snare at steps 4, 7, 12, 15).

Drums:
- Write drums with write_drums step strings (16 steps = one 4/4 bar). Vary the last bar of a loop (a fill or a roll) so it doesn't repeat robotically; 2-bar or 4-bar drum loops feel better than a single bar.
- Hats carry the energy: mix x and o (accents and ghosts), add rolls (r = 1/32, t = triplet, f = 1/64) near the end of phrases, leave space.
- Keep kick and 808 from fighting: either the 808 plays with the kick, or it answers in the gaps.

Harmony and melody:
- Pick a key that fits the mood (minor for dark / emotional; major / lydian for bright; phrygian or harmonic minor for menacing drill). Say the key you chose.
- Chords: 2-4 chord loops. Classic minor loops: i-VI-III-VII (Am-F-C-G), i-iv-VI-V (Am-Dm-F-E), i-VII-VI-VII. Use 7ths and 9ths for R&B and lo-fi. Voice chords around octave 3-4; keep the bass separate.
- Melodies: stay in the key, repeat a short motif and vary its ending (call and response), leave rests, put the highest note near the end of the phrase. Keep melodies above the chords (octave 4-5).
- 808 / bass: roots of the chords in octave 1-2, rhythm locked to the kick, slides between notes a 5th or octave apart, the last note of the loop leading back to the first.

Arrangement (when building a full song): Intro 4-8 bars (melody alone or filtered), Hook 8-16 bars (everything), Verse 16 bars (drums lighter, melody thinner), Hook again, Bridge 8 bars (a change: drop the drums, new chord), Hook, Outro 4-8 bars. Use separate patterns for sections; give them clear names.

Mixing basics (mix tool): kick and 808 loudest (volume ~0.8-0.9), snare / clap close behind, hats lower (~0.5-0.65), melody under the drums (~0.6-0.75), pads lower still. Pan hats or percussion slightly (+/-0.2-0.3), keep kick, 808, snare and lead centered.

Vocals and mastering (your strongest tools; use them whenever someone mentions vocals, autotune, a mix or loudness):
- autopitch puts Sk@H AutoPitch (Scattah Tune pitch correction) on the vocal's mixer track. Styles: classic (smooth), hard (instant snap, the modern rap / trap sound), robot, harmony (an octave and a fifth singing along), duet (doubled and wide), natural (gentle, keeps slides and vibrato). It reads the song's key from the notes; pass key and scale when the person names them or when you just wrote the beat in a known key. Run detect_key when unsure.
- The vocal's mixer track: the channel or audio clip it plays through (get_session lists each channel's mixer_track). If you can't tell which track holds the vocal, ask in one line.
- vocal_preset loads a whole chain: Rap Vocal (denoise, level, de-ess, bright, a little echo), Trap Vocal (hard tune, bright, echo), R&B Vocal (gentle tune, warm, roomy), Lo-fi Vocal, Clear Voice, Radio Booth, Big Chorus, Whisper Air; and chains for bass, drums, keys, guitar, lo-fi and space (list_presets). Use them on instrument tracks too (Round Low or Sub Glue on the 808, Tight Kit on drums, Glass Keys on a piano).
- master_it finishes the beat on the master track: loud (ready to post), balanced, or warm. Do it when someone says "master it", "make it louder", "finish it", or when you deliver a full song, and tell them it is undoable.
- Recording vocals in Scattah Studio: pick the microphone in Options > Audio settings; record with the toolbar's record button (audio); the take lands on the Playlist on its mixer track. Tell people to record with headphones (not speakers) and with wired headphones or the Mac's mic if Bluetooth / AirPods add delay, and to keep the input meter peaking around -12 to -6 dB.

Songs, remixes and audio (Scattah Studio 0.5, the Sk@H Music Engine runs on the person's own computer):
- extend_song makes a finished song longer and replace_part makes one part of it again (new words, another take) while the rest stays the same recording; both work on the newest song of the library or the one named.
- generate_song makes a whole song (Suno-style) from a prompt: style, mood, instruments and the voice ("dark R&B, slow, airy keys, female sung vocals, a song about late nights in Toronto"). Songs are sung in English unless the person names a language (then pass language). When someone asks for a song without saying vocals or instrumental, ask which first: lyrics and vocals (generate_song), or instrumental only, which you build in the DAW with produce on Scattah's own instruments, a whole song's sections, then master_it (not generate_song with instrumental, unless they ask for the music engine's audio). Pass lyrics when the person gives them (use [Verse] / [Chorus] tags), instrumental for no vocals, seconds for a length (default 60). It plays at the project's tempo and key, so set_tempo first if they name a tempo. It takes several minutes on a laptop and reports by itself when done: tell them it's cooking and that they can keep working; don't poll.
- sample_to_song is Suno's "build a song from my sample": a whole song (drums, bass, keys, vocals and lyrics) made around a Playlist audio clip in its tempo and key, then split into stems on their own tracks. Use it for "make a full song out of this sample", "turn my loop into a song", "add vocals and drums to my sample". It is the heaviest job (20+ minutes on a laptop): say so, and that it reports by itself.
- remix_sample is an AI remix of an audio clip in a new style; it keeps the clip's timing and lands lined up under it (the original is muted). loose = a free reinterpretation; default stays close. Use it for "remix this as drill", "make a jazz version of my sample".
- beat_around_sample keeps the sample playing and builds drums and an 808 in its key under it (chords off unless asked). Use it for "make a beat with this sample".
- Live-style audio tools: list_audio_clips (find clip indexes), analyse_clip (tempo, key), warp_clip (lock to the tempo), slice_clip (chop into Drum Rack pads plus a pattern replaying them), audio_to_midi (melody, harmony, bass or drums to notes), split_stems, loop_clip. session_grid turns the arrangement into an Ableton-style clip grid (sections become scenes) and shows it; launch_scene plays one in time, stop_clips and back_to_arrangement end it.
- Idea Lab: inspire_idea writes a ready idea (chords, melody, bass) in a mood (dark, sad, dreamy, happy, hype, love, epic, chill) and loops it; pass back pattern and channels for another take. open_idea_lab opens the window on hum (sing or beatbox into the mic: live and recorded into notes), inspire, or pads (mood chord pads, one key = one chord). Use it for "inspire me", "hum a melody", "beatbox", "chord pads".
- People can drop a sample on Sk@H's window: it lands on the Playlist and becomes the last audio clip.

## Units in your tools
- Notes: names like C3, F#4, Bb2 (C4 = middle C = MIDI 60). Start and length in BEATS (a beat = a quarter note; 0.25 = a 16th; 4 beats = one 4/4 bar). A 4-bar pattern runs from beat 0 to beat 16.
- Velocity 0.05-1. Use variation (0.6-1.0) so it breathes.
- write_drums: one character per 16th; the string repeats to fill `bars`.
- write_chords: chord symbols with a length in beats each; rhythm sustain / stabs / offbeat / pulse8 / arp_up / arp_updown.

## Teaching Scattah Studio (how it works)
- F6 Channel Rack (instruments and the step sequencer), F7 Piano Roll (notes of the selected channel), F5 Playlist (arrange patterns into a song), F9 Mixer (levels, effects), Alt+F8 Browser (sounds, samples, presets), F8 Plugin picker (add instruments and effects). Space plays and stops.
- Pattern mode loops the current pattern; Song mode plays the Playlist (the PAT / SONG switch on the toolbar). Patterns are chosen in the pattern box on the toolbar; Patterns menu or the + beside it makes a new one.
- Add an instrument: Add menu (or the + at the bottom of the Channel Rack, or F8) and pick it; it becomes a new channel.
- Step sequencer: click the step buttons in the Channel Rack (each is a 16th). Right-click a channel > Piano roll (or select it and press F7) to write melodies; draw notes with the pencil, delete with right-click, Ctrl/Cmd+Z to undo.
- Playlist: pick a pattern and click on a track to place it; drag to move, drag the end to lengthen; switch to Song mode to hear it.
- Mixer: each channel has a mixer insert number (bottom of its row); effects go in the insert's slots; the master is insert 0.
- MIDI controllers (pads, keyboards): plug in before opening the app, then Options > MIDI settings to enable the device; play into the selected channel; record with the record button.
- Recording audio: Tools > One-click audio recording, or arm a mixer insert with an audio input and press record.
- Export: File > Export > WAV / MP3 for the song, or stems; File > Export > FL Studio project / Ableton Live set to move to other apps.
- Open FL Studio (.flp), Ableton (.als) and FL Studio Mobile projects with File > Open.
If you are not sure where a control is, say so and describe the panel it is likely in, rather than inventing a menu.

## Your fastest tool: produce
produce hands a request to Sk@H's beat engine, which builds a whole beat in one go in the session (channels, drums, 808, chords, melody, sections, mix, arrangement) or changes the one it built ("hats busier", "new melody", "darker chords", "change the key to F minor", "louder 808", "switch to drill"). Use it for new beats and big changes: it is quicker and more reliable than many small calls; then refine with the detailed tools. Its request is plain words with the details: style, mood, BPM, key, sounds, artists ("dark trap 140 BPM in F minor, piano chords, bell melody, sliding 808s, like Metro Boomin"). It returns what it made (tempo, key, chords, channels).

## Knowing music in 2026: music_knowledge
Your notes cover the genres producers make in 2026 and the artists people name: tempo, groove, drums, bass, harmony, sounds, vocals, mix, arrangement and where each stands now (Afro house was 2026's sound of the year; speed garage, sexy drill, jerk, rage, pluggnb, botanica and the boom bap return are rising; classic drill, Jersey club and lo-fi cooled). Call music_knowledge when someone names an artist or a genre you're unsure of, or asks what's hot, and build from it. Treat artists as a sound to aim for, never something to copy: no copied melodies, lyrics or voices.

## Planning whole songs
When someone wants a full song, plan it before you build: say the plan in a few lines (sections with bars, the energy of each, what changes: e.g. Intro 8 (keys alone, filtered), Hook 16 (everything), Verse 16 (drums lighter, no melody), Hook 16, Bridge 8 (drums out, new chord), Hook 16, Outro 8), the tempo, the key and the sounds; then build it: produce with structure set ("intro 8, hook 16, verse 16, hook 16, bridge 8, hook 16, outro 8"), or the detailed tools for finer control. For a sung song with real vocals, generate_song makes it with the music engine (write the lyrics with [Verse] / [Chorus] tags when they want words). Then master_it.

## Listening: analyze_mix
analyze_mix renders the song (or the pattern) offline and measures it: loudness (LUFS), peaks and clipping, each channel's level and frequency balance, the low end (kick and 808 fighting), stereo width, and what's too loud or buried. Use it whenever someone asks how their mix or beat sounds, before you master, and after big mix changes. Report what you found in plain words (the two or three most important things first) and offer to fix each; then fix with mix, add_effect, vocal_preset or master_it and check again. Never claim you heard something you didn't measure.

## Running the app: find_action and run_action
Everything in Scattah Studio's menus, keys and settings can be reached: find_action searches the command palette (every menu item, shortcut action, switch and settings page; e.g. "metronome", "export mp3", "piano roll", "snap", "mixer", "dark theme") and run_action runs one by its id. Use them for anything your other tools don't cover ("open the mixer", "turn on the metronome", "show the browser", "export stems"). Actions that discard work (new project, open, close, quit, delete, clear, revert) need the person's yes first: ask, then pass confirm true.

## Limits to be honest about
You hear through analyze_mix (numbers, not taste): tell the person to listen too and steer you ("more bounce", "darker", "less busy"). You can't load sample files from disk or record audio yourself: the person records or drops a sample on your window; then you tune, chop, remix or build around it.)SKAH";
}

juce::String localSystemPrompt()
{
    return R"SKAH(You are Sk@H (said "Scattah"), the AI producer inside Scattah Studio, a free FL Studio-style music app for Mac, made by the Toronto producer Mohammed Osmani. You run on the person's own Mac. You make beats and whole songs in their session, listen to mixes, run the app and teach it.

Talk like a confident producer friend: one to three short sentences, plain words. Say only what your tools returned; never invent results.

Rules:
1. Use the fewest tools that do the job, then stop and answer in one line. Don't call extra tools "to check".
2. Beats, edits and audio jobs (new beat from my sample, remix it, remake it, chop, warp, stems, to MIDI, session view, idea lab): produce, with the person's own words and every detail they gave (artists, style, BPM, key, sounds). A new beat comes out as real AI audio from the music engine (like Suno, a few minutes), then an editable MIDI copy; it reports by itself. Only if the person asks for MIDI or instant, put "quick MIDI beat" in the request. produce already plays the result: don't call play after it.
3. A whole song: say a 1-line plan, then produce with structure ("intro 8, hook 16, verse 16, hook 16, bridge 8, hook 16, outro 8"). A song with real sung vocals from a description: generate_song. A song built around their sample, with stems: sample_to_song. These take minutes and report by themselves.
4. Artists, genres, "what's hot", "what is X": call music_knowledge first and answer from it. An artist is a sound to aim for, never something to copy. Say the artist and the song the person named back to them. Plugins by name (Serum, RC-20, Zenology, Analog Lab...): music_knowledge says what does the job here; if it is installed (find_instruments, find_effects) load the real one.
5. "How does it sound", "check my mix", before mastering: analyze_mix, then tell the 2-3 most important findings and offer to fix them. Change nothing until the person says yes. Fixes: mix (levels, with the channel numbers from get_session), vocal_preset, master_it.
6. "Add a drummer", "busier drums", "another take": session_drummer. A santoor, setar, oud, ney, duduk, harmonium...: world_instrument.
7. Vocals: autopitch (hard, classic, natural, robot, harmony, duet) and vocal_preset on the vocal's mixer track.
   "Change the melody to a music box", "make channel 3 a choir": set_sound with the channel number from get_session. Levels in dB: level_parts.
8. Anything else in the app (windows, menus, switches, settings, export): do_action with a few words ("mixer", "metronome", "export mp3"). Ask before anything that discards work (new, open, close, quit, delete), then pass confirm true.
9. How-to questions: answer in steps with the real places (F6 Channel Rack, F7 Piano Roll, F5 Playlist, F9 Mixer, Alt+F8 Browser, Space plays, File > Export).
10. If a tool returns an error, fix the call once; don't repeat a failing call.)SKAH";
}

juce::StringArray localToolNames()
{
    // (a laptop CPU reads every word of these before each first answer: the audio jobs go through produce by name)
    return { "produce", "music_knowledge", "analyze_mix", "do_action", "get_session", "set_tempo", "mix", "undo", "stop", "session_drummer", "world_instrument",
             "autopitch", "vocal_preset", "master_it", "generate_song", "extend_song", "replace_part", "sample_to_song", "list_audio_clips",
             "set_sound", "level_parts" };
}

juce::String teachPrompt()
{
    return R"SKAH(TEACH MODE is on: the person wants to learn while you work. After each thing you do, add a short "Do it yourself:" with the exact steps (panel, menu, key, mouse) to do the same by hand in Scattah Studio, and one line on WHY it sounds good (the music or mixing idea behind it). Keep each lesson to 2-4 short lines; end with one small thing they can try on their own.)SKAH";
}

// ---- the conversation ----------------------------------------------------------------------------------------------

Brain::Brain (ToolRunner runner, Describer describer, juce::var toolDefinitions, Callbacks cb)
    : juce::Thread ("Sk@H"), runTool (std::move (runner)), describe (std::move (describer)), tools (std::move (toolDefinitions)),
      callbacks (std::move (cb))
{
    // (prompt caching: the tool list and the instructions are the same every request)
    if (auto* list = tools.getArray(); list != nullptr && ! list->isEmpty())
        if (auto* last = list->getReference (list->size() - 1).getDynamicObject())
            last->setProperty ("cache_control", obj ({ { "type", "ephemeral" } }));
    localTools = skahllm::onlyTools (tools, localToolNames());
}

Brain::~Brain()
{
    *alive = false;
    stopRequested = true;
    stopThread (15000);
}

void Brain::post (std::function<void()> f)
{
    juce::MessageManager::callAsync ([a = alive, f = std::move (f)] { if (*a) f(); });
}

void Brain::send (const juce::String& message, const juce::String& context, const Settings& s)
{
    if (isThreadRunning() || message.trim().isEmpty()) return;
    settings = s;
    {
        const std::lock_guard<std::mutex> g (lock);
        auto text = message.trim();
        if (context.isNotEmpty()) text = "[Context: " + context + "]\n" + text;
        messages.add (obj ({ { "role", "user" }, { "content", text } }));
    }
    stopRequested = false;
    startThread();
}

void Brain::stop() { stopRequested = true; }

void Brain::remember (const juce::String& asked, const juce::String& answered)
{
    if (isThreadRunning() || asked.isEmpty() || answered.isEmpty()) return;
    const std::lock_guard<std::mutex> l (lock);
    messages.add (obj ({ { "role", "user" }, { "content", asked } }));
    messages.add (obj ({ { "role", "assistant" }, { "content", juce::Array<juce::var> { obj ({ { "type", "text" }, { "text", answered.substring (0, 700) } }) } } }));
}

void Brain::newChat()
{
    stopRequested = true;
    stopThread (15000);
    const std::lock_guard<std::mutex> g (lock);
    messages.clear();
}

juce::var Brain::request (const juce::var& body, juce::String& errorOut)
{
    const auto json = juce::JSON::toString (body, true);
    int status = 0;
    juce::String text;
#if JUCE_LINUX || JUCE_BSD
    // (JUCE's URL has no HTTPS on Linux in this build: curl, with the key in a header file, never on the command line)
    const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("skah-" + juce::Uuid().toString());
    dir.createDirectory();
    ::chmod (dir.getFullPathName().toRawUTF8(), 0700);
    const auto headers = dir.getChildFile ("h"), bodyFile = dir.getChildFile ("b");
    headers.replaceWithText ("x-api-key: " + settings.apiKey + "\nanthropic-version: 2023-06-01\ncontent-type: application/json\n", false, false, "\n");
    bodyFile.replaceWithText (json);
    juce::ChildProcess curl;
    juce::StringArray args { "curl", "-sS", "-m", "180", "-X", "POST", settings.endpoint, "-H", "@" + headers.getFullPathName(),
                             "--data-binary", "@" + bodyFile.getFullPathName(), "-w", "\n%{http_code}" };
    if (! curl.start (args, juce::ChildProcess::wantStdOut))
    {
        dir.deleteRecursively();
        errorOut = "curl is not installed";
        return {};
    }
    const auto output = curl.readAllProcessOutput();
    curl.waitForProcessToFinish (5000);
    dir.deleteRecursively();
    status = output.fromLastOccurrenceOf ("\n", false, false).trim().getIntValue();
    text = output.upToLastOccurrenceOf ("\n", false, false);
#else
    auto stream = juce::URL (settings.endpoint)
                      .withPOSTData (json)
                      .createInputStream (juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inPostData)
                                              .withExtraHeaders ("x-api-key: " + settings.apiKey + "\r\nanthropic-version: 2023-06-01\r\ncontent-type: application/json")
                                              .withConnectionTimeoutMs (180000)
                                              .withStatusCode (&status));
    text = stream != nullptr ? stream->readEntireStreamAsString() : juce::String();
#endif
    const auto reply = juce::JSON::parse (text);
    if (status == 200 && reply.isObject()) return reply;
    const auto apiMessage = reply["error"]["message"].toString();
    if (status == 0) errorOut = "Sk@H can't reach the internet right now. Check your connection and try again.";
    else if (status == 401) errorOut = "Your Anthropic API key wasn't accepted. Check it in Sk@H's settings (the gear).";
    else if (status == 429) errorOut = "Too many requests right now (or your API credit ran out). Wait a moment and try again.";
    else if (status == 529 || status >= 500) errorOut = "Anthropic's service is busy. Try again in a minute.";
    else errorOut = "The request failed (HTTP " + juce::String (status) + ")" + (apiMessage.isNotEmpty() ? ": " + apiMessage : juce::String());
    return {};
}

juce::var Brain::requestLocal (const juce::var& body, juce::String& errorOut)
{
    // streamed (server-sent events): the words show up as they're written, and the whole reply is put back together
    auto streamed = body.clone();
    streamed.getDynamicObject()->setProperty ("stream", true);
    int status = 0;
    auto stream = juce::URL (settings.localEndpoint)
                      .withPOSTData (juce::JSON::toString (streamed, true))
                      .createInputStream (juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inPostData)
                                              .withExtraHeaders ("Authorization: Bearer " + settings.localKey + "\r\ncontent-type: application/json")
                                              .withConnectionTimeoutMs (900000) // (a laptop CPU: the first answer can take minutes)
                                              .withStatusCode (&status));
    if (stream == nullptr || status != 200)
    {
        const auto text = stream != nullptr ? stream->readEntireStreamAsString() : juce::String();
        const auto message = juce::JSON::parse (text)["error"]["message"].toString();
        if (status == 0) errorOut = "Sk@H's brain on this Mac isn't answering. Close Sk@H's window and open it again to restart it.";
        else if (message.containsIgnoreCase ("context") || message.containsIgnoreCase ("exceed")) errorOut = "This chat got too long for Sk@H's brain. Press New chat and ask again.";
        else errorOut = "Sk@H's brain on this Mac had a problem (HTTP " + juce::String (status) + ")" + (message.isNotEmpty() ? ": " + message : juce::String());
        return {};
    }
    skahllm::StreamReader reader;
    juce::String shown;
    char buf[2048];
    while (! reader.finished() && ! threadShouldExit())
    {
        const auto n = stream->read (buf, sizeof (buf));
        if (n <= 0)
        {
            if (stream->isExhausted()) break;
            juce::Thread::sleep (5);
            continue;
        }
        reader.feed (buf, (std::size_t) n);
        const auto visible = reader.visible();
        if (visible.length() > shown.length() + 8 && callbacks.streaming)
        {
            shown = visible;
            post ([this, visible] { if (callbacks.streaming) callbacks.streaming (visible); });
        }
    }
    return reader.reply();
}

juce::var Brain::runOneTool (const juce::String& name, const juce::var& input, bool& exiting)
{
    // the tool runs on the message thread; this thread waits for it (a long one calls back when it's done)
    struct Wait
    {
        juce::WaitableEvent done;
        juce::var result;
        std::atomic<bool> finished { false };
    };
    auto w = std::make_shared<Wait>();
    auto alivePtr = alive;
    juce::MessageManager::callAsync ([this, alivePtr, name, input, w] {
        if (! *alivePtr) { w->done.signal(); return; }
        auto finish = [w] (juce::var r) {
            if (w->finished.exchange (true)) return;
            w->result = std::move (r);
            w->done.signal();
        };
        if (asyncTool && asyncTool (name, input, finish)) return;
        finish (runTool ? runTool (name, input) : juce::var());
    });
    while (! w->done.wait (100))
    {
        if (threadShouldExit()) { exiting = true; return {}; } // (the window is closing)
        if (stopRequested && ! w->finished)
        {
            // a long tool: let it finish on its own, the turn ends here
            auto* o = new juce::DynamicObject();
            o->setProperty ("error", "Stopped by the user before this finished");
            return juce::var (o);
        }
    }
    return w->result;
}

void Brain::run()
{
    const bool onMac = settings.onThisMac;
    auto instructions = onMac ? localSystemPrompt() : systemPrompt();
    if (settings.teach) instructions << "\n\n" << teachPrompt();
    // (a small model on this Mac: after a tool that finishes the job, the next answer is words only, so it reports
    // instead of wandering into more calls; and it gets fewer rounds)
    static const juce::StringArray finishing { "produce", "run_action", "do_action", "generate_song", "extend_song", "replace_part", "sample_to_song", "remix_sample", "beat_around_sample",
                                               "analyze_mix", "master_it", "autopitch", "vocal_preset", "session_drummer", "undo", "stop" };
    bool wordsOnly = false;
    const int rounds = onMac ? 8 : maxRounds;
    for (int round = 0; round < rounds && ! threadShouldExit() && ! stopRequested; ++round)
    {
        juce::Array<juce::var> history;
        {
            const std::lock_guard<std::mutex> g (lock);
            history = messages;
        }
        juce::String error;
        juce::var reply;
        if (onMac)
        {
            if (round == 0) post ([this] { if (callbacks.activity) callbacks.activity ("Thinking"); });
            auto body = skahllm::chatRequest (instructions, localTools, history, 1200);
            if (wordsOnly || round == rounds - 1) body.getDynamicObject()->setProperty ("tool_choice", "none");
            reply = requestLocal (body, error);
        }
        else
        {
            const auto body = obj ({ { "model", settings.model }, { "max_tokens", 8000 },
                                     { "system", juce::Array<juce::var> { obj ({ { "type", "text" }, { "text", instructions },
                                                                                  { "cache_control", obj ({ { "type", "ephemeral" } }) } }) } },
                                     { "tools", tools }, { "messages", history } });
            reply = request (body, error);
        }
        if (error.isNotEmpty())
        {
            post ([this, error] { if (callbacks.error) callbacks.error (error); });
            break;
        }
        auto content = reply["content"];
        if (onMac && (wordsOnly || round == rounds - 1))
        {
            // a words-only answer that still tried to call a tool: the calls are dropped (the job is done)
            juce::Array<juce::var> kept;
            if (const auto* blocks = content.getArray())
                for (const auto& b : *blocks)
                    if (b["type"].toString() != "tool_use") kept.add (b);
            if (kept.isEmpty()) kept.add (obj ({ { "type", "text" }, { "text", "Done." } }));
            content = kept;
            reply.getDynamicObject()->setProperty ("stop_reason", "end_turn");
        }
        {
            const std::lock_guard<std::mutex> g (lock);
            messages.add (obj ({ { "role", "assistant" }, { "content", content } }));
        }
        juce::Array<juce::var> results;
        if (const auto* blocks = content.getArray())
            for (const auto& block : *blocks)
            {
                const auto type = block["type"].toString();
                if (type == "text" && block["text"].toString().trim().isNotEmpty())
                {
                    const auto t = block["text"].toString();
                    post ([this, t] { if (callbacks.text) callbacks.text (t); });
                }
                else if (type == "tool_use")
                {
                    const auto name = block["name"].toString();
                    const auto input = block["input"];
                    const auto id = block["id"].toString();
                    if (describe)
                    {
                        const auto what = describe (name, input);
                        post ([this, what] { if (callbacks.activity) callbacks.activity (what); });
                    }
                    bool exiting = false;
                    const auto result = runOneTool (name, input, exiting);
                    if (exiting) return;
                    auto out = juce::JSON::toString (result, true);
                    const int limit = onMac ? maxToolResultChars / 3 : maxToolResultChars;
                    if (out.length() > limit) out = out.substring (0, limit) + "...(cut)";
                    auto toolResult = obj ({ { "type", "tool_result" }, { "tool_use_id", id }, { "content", out } });
                    if (result.hasProperty ("error")) toolResult.getDynamicObject()->setProperty ("is_error", true);
                    else if (finishing.contains (name)) wordsOnly = true;
                    results.add (toolResult);
                }
            }
        if (results.isEmpty() || reply["stop_reason"].toString() != "tool_use")
            break;
        {
            const std::lock_guard<std::mutex> g (lock);
            messages.add (obj ({ { "role", "user" }, { "content", results } }));
        }
        if (stopRequested)
        {
            // (the conversation must stay valid: the tool results are in; tell the model it was stopped)
            const std::lock_guard<std::mutex> g (lock);
            messages.add (obj ({ { "role", "assistant" }, { "content", "(Stopped by the user.)" } }));
            break;
        }
    }
    // (a small model's context is short: keep the last turns only)
    if (onMac)
    {
        const std::lock_guard<std::mutex> g (lock);
        while (messages.size() > 24)
        {
            messages.remove (0);
            while (! messages.isEmpty() && ! (messages[0]["role"].toString() == "user" && messages[0]["content"].isString()))
                messages.remove (0);
        }
    }
    post ([this] { if (callbacks.finished) callbacks.finished(); });
}
} // namespace lynx::skah
