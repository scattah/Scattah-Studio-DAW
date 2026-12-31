// Scattah Studio 1.2: every command Sk@H's quick engine is meant to do, typed one after another on an engine with no
// window, and every plugin it knows by name asked for ("use Serum for the melody", "put OTT on the 808"). The report
// says what each one answered; a line starts FAIL when the answer is empty, an error, or a "couldn't".
// Run: SCATTAH_CMDTEST=1 "Scattah Studio" --skahtest report.txt

#include "ui/SkahTools.h"
#include "ui/SkahLocal.h"

#include "core/PluginKnowledge.h"
#include "engine/AudioEngine.h"

namespace lynx::skah
{
juce::String commandTest (AudioEngine& engine)
{
    Tools tools (engine);
    juce::String said, log;
    int fails = 0, count = 0;
    LocalBrain::Callbacks callbacks;
    callbacks.text = [&said] (const juce::String& t) { said << t << " "; };
    callbacks.error = [&said] (const juce::String& t) { said << "ERROR " << t << " "; };
    LocalBrain brain ([&tools] (const juce::String& name, const juce::var& input) { return tools.run (name, input); }, callbacks);
    brain.runImmediately = true;

    static const juce::StringArray bad { "couldn't", "could not", "error", "i can't", "i cannot", "don't know", "not sure what", "something went wrong", "isn't installed here, and", "didn't catch", "i don't see that", "isn't in my notes" };
    const auto progressPath = juce::SystemStats::getEnvironmentVariable ("SCATTAH_CMDTEST", {});
    const juce::File progress = juce::File::isAbsolutePath (progressPath) ? juce::File (progressPath) : juce::File();
    auto type = [&] (const juce::String& text) {
        said = {};
        if (progress != juce::File()) progress.appendText ("> " + text + "\n");
        try
        {
            brain.send (text);
            engine.dispatchPendingMessages();
        }
        catch (const std::exception& e) { said << "ERROR exception " << e.what(); }
        catch (...) { said << "ERROR exception"; }
        auto answer = said.trim();
        bool failed = answer.isEmpty();
        for (const auto& b : bad) failed = failed || answer.toLowerCase().contains (b);
        ++count;
        fails += failed ? 1 : 0;
        log << (failed ? "FAIL " : "ok   ") << text << "\n     -> " << answer.replace ("\n", " / ").substring (0, 300) << "\n";
        if (progress != juce::File()) progress.appendText ((failed ? "FAIL " : "ok   ") + answer.replace ("\n", " / ").substring (0, 300) + "\n");
        return answer;
    };

    engine.setSong (Song::makeDefault());
    engine.dispatchPendingMessages();

    log << "== beats\n";
    for (auto s : { "make a dark trap beat in F minor", "make a UK drill beat", "make a house beat", "make a boom bap beat", "make an afrobeats beat",
                    "make a plugg beat", "make a rage beat", "make a melodic trap beat like Travis Scott", "make a lo-fi beat", "make a dark trap beat with piano and bells at 140" })
        type (s);

    log << "== the beat\n";
    for (auto s : { "make it darker", "add a drummer", "phonk drummer, busier", "another take", "add a santoor", "give me an oud",
                    "change the piano to a santoor", "put reverb on the 808", "808 dry", "pan the hats left 40", "808 down 3 dB",
                    "mute the hats", "unmute the hats", "tempo 150", "faster", "slower", "transpose up 2", "louder", "quieter",
                    "show me choir sounds", "use Nova for the melody", "surprise me", "play", "stop", "undo",
                    "put beat repeat on the drums", "put howl on the keys", "put bassbox on the 808", "add a rotary speaker to the keys",
                    "add a bitcrusher to the drums", "put reverb on the drums", "drums louder", "mute the drums", "unmute the drums", "put OTT on the drums", "put beat repeat on the drums", "drums dry", "put sieve on the keys", "add a spectral gate to the bells", "put stepper on the keys", "put step fx on the piano", "use tape strings for the melody", "use funk clavinet for the chords", "show me ensemble sounds", "put a tape delay on the 808", "sidechain the 808 to the kick", "make the 808 slide",
                    "add hi hat rolls", "make the hats faster", "what key is it in", "what bpm is it", "teach mode on", "teach mode off", "louder", "quieter", "turn it up", "what tempo is it", "transpose up 2", "up 3 semitones", "pitch it down 1", "make the hats faster", "add hi hat rolls", "use gross beat on the drums", "put atrium on the bells", "add echoform to the keys", "put nebula on the piano", "change the bells to a flute", "swap the piano for a harp", "what is beat machine",
                    "inspire me", "use pro", "master it" })
        type (s);

    log << "== plugins by name (" << (int) plugins::all().size() << ")\n";
    type ("make a dark trap beat in F minor");
    int stacked = 0;
    for (const auto& p : plugins::all())
    {
        if (! p.instrument && ++stacked % 15 == 0) type ("808 dry"); // (a mixer track holds 25)
        const auto alias = juce::String (p.aliases.empty() ? p.name : p.aliases.front());
        type (p.instrument ? "use " + alias + " for the melody" : "put " + alias + " on the 808");
        type ("what is " + alias);
    }

    return juce::String (fails == 0 ? "OK" : "FAIL") + " " + juce::String (count - fails) + "/" + juce::String (count) + " commands answered\n" + log;
}
} // namespace lynx::skah
