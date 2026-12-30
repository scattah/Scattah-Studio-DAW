#include "ui/SkahTools.h"

#include "engine/AudioEngine.h"

namespace lynx::skah
{
juce::String commandTest (AudioEngine&); // ui/SkahCommandTest.cpp (1.2)
namespace
{
juce::var parse (const char* json) { return juce::JSON::parse (juce::String (json)); }
}

juce::String Tools::selfTest (AudioEngine& engine)
{
    if (juce::SystemStats::getEnvironmentVariable ("SCATTAH_CMDTEST", {}).isNotEmpty())
        return commandTest (engine);
    Tools tools (engine);
    juce::String log;
    bool ok = true;
    auto step = [&] (const juce::String& name, const juce::var& input) {
        const auto r = tools.run (name, input);
        const auto failed = r.hasProperty ("error");
        ok = ok && ! failed;
        log << (failed ? "FAIL " : "ok   ") << name << " " << juce::JSON::toString (input, true).substring (0, 160) << "\n     -> "
            << juce::JSON::toString (r, true).substring (0, 400) << "\n";
        return r;
    };
    auto check = [&] (bool good, const juce::String& what) {
        ok = ok && good;
        log << (good ? "ok   " : "FAIL ") << what << "\n";
    };

    step ("get_session", parse ("{}"));
    // the instruments: the first available match for each role
    auto pick = [&] (const char* query, juce::StringArray preferred) -> juce::String {
        const auto r = tools.run ("find_instruments", juce::JSON::parse ("{\"query\":\"" + juce::String (query) + "\"}"));
        const auto* list = r["instruments"].getArray();
        if (list == nullptr || list->isEmpty()) return {};
        for (const auto& want : preferred)
            for (const auto& e : *list)
                if (e["name"].toString().equalsIgnoreCase (want)) return e["instrument_id"].toString();
        return (*list)[0]["instrument_id"].toString();
    };
    const auto everything = tools.run ("find_instruments", parse ("{}"));
    log << "     instruments available: " << everything["instruments"].size() << "\n";
    const auto kickId = pick ("kick", { "Scattah Kick", "Kick", "Fruit Kick" });
    const auto hatId = pick ("hat", { "Scattah Hat", "Hat" });
    const auto clapId = pick ("clap", { "Scattah Clap", "Clap" });
    const auto bassId = pick ("bass", { "Transistor Bass", "BooBass", "BassDrum" });
    auto keysId = pick ("keys", { "FL Keys" });
    if (keysId.isEmpty()) keysId = pick ("synth", { "Scattah Synth", "3x Osc" });
    check (kickId.isNotEmpty() && hatId.isNotEmpty() && clapId.isNotEmpty() && bassId.isNotEmpty() && keysId.isNotEmpty(),
           "found kick " + kickId + ", hat " + hatId + ", clap " + clapId + ", bass " + bassId + ", keys " + keysId);
    if (! ok) return "FAIL\n" + log;

    auto add = [&] (const juce::String& id, const char* name) {
        auto in = juce::var (new juce::DynamicObject());
        in.getDynamicObject()->setProperty ("instrument_id", id);
        in.getDynamicObject()->setProperty ("name", name);
        return (int) step ("add_instrument", in)["channel"];
    };
    const int kick = add (kickId, "Kick"), hats = add (hatId, "Hats"), clap = add (clapId, "Clap"), bass = add (bassId, "808"),
              keys = add (keysId, "Keys");
    check (kick >= 0 && hats == kick + 1 && keys == kick + 4, "five new channels in order");

    step ("set_tempo", parse ("{\"bpm\":140}"));
    check (std::abs (engine.getSong().bpm - 140.0) < 0.01, "tempo is 140");
    const auto pattern = (int) step ("new_pattern", parse ("{\"name\":\"Hook\",\"bars\":4}"))["pattern"];
    auto withPC = [&] (juce::String json, int channel) {
        return juce::JSON::parse (json.replace ("$P", juce::String (pattern)).replace ("$C", juce::String (channel)));
    };
    step ("write_drums", withPC ("{\"pattern\":$P,\"channel\":$C,\"steps\":\"x-----x-|--x-----|x-----x-|--x--x--\",\"bars\":4}", kick));
    step ("write_drums", withPC ("{\"pattern\":$P,\"channel\":$C,\"steps\":\"x-x-x-x-|x-x-rrx-|x-x-x-x-|x-txx-ff\",\"bars\":4,\"velocity\":0.7}", hats));
    step ("write_drums", withPC ("{\"pattern\":$P,\"channel\":$C,\"steps\":\"--------x-------\",\"bars\":4}", clap));
    step ("write_notes", withPC ("{\"pattern\":$P,\"channel\":$C,\"notes\":[{\"note\":\"A1\",\"start\":0,\"length\":3},{\"note\":\"A1\",\"start\":3.5,\"length\":0.5},"
                                 "{\"note\":\"F1\",\"start\":4,\"length\":4},{\"note\":\"C2\",\"start\":8,\"length\":3,\"slide\":true},{\"note\":\"G1\",\"start\":12,\"length\":4}]}", bass));
    step ("write_chords", withPC ("{\"pattern\":$P,\"channel\":$C,\"chords\":[{\"chord\":\"Am9\",\"beats\":4},{\"chord\":\"Fmaj7\",\"beats\":4},{\"chord\":\"C\",\"beats\":4},"
                                  "{\"chord\":\"G/B\",\"beats\":4}],\"octave\":4,\"rhythm\":\"sustain\",\"velocity\":0.6}", keys));
    const auto notes = step ("get_notes", withPC ("{\"pattern\":$P}", 0))["notes"];
    int perChannel[5] {};
    if (const auto* list = notes.getArray())
        for (const auto& n : *list)
            if (const auto c = (int) n["channel"] - kick; c >= 0 && c < 5) ++perChannel[c];
    log << "     notes per channel: kick " << perChannel[0] << ", hats " << perChannel[1] << ", clap " << perChannel[2] << ", 808 "
        << perChannel[3] << ", keys " << perChannel[4] << "\n";
    // kick 3+2+3+3 hits a bar... the step string is 32 steps (2 bars) repeated twice: 2 x (3 + 4) = 14
    check (perChannel[0] == 14, "kick: 14 hits");
    check (perChannel[1] == 2 * (4 + 7 + 4 + 14), "hats: 58 hits with the rolls");
    check (perChannel[2] == 4, "clap: on beat 3 of each bar");
    check (perChannel[3] == 5, "808: 5 notes");
    check (perChannel[4] == 5 + 4 + 3 + 4, "keys: Am9, Fmaj7, C, G/B voiced");

    // adding to a channel keeps what is there; replacing a channel leaves the others alone
    step ("write_drums", withPC ("{\"pattern\":$P,\"channel\":$C,\"steps\":\"x---------------\",\"bars\":1,\"mode\":\"replace\"}", kick));
    const auto after = tools.run ("get_notes", withPC ("{\"pattern\":$P}", 0))["notes"];
    check (after.size() == notes.size() - 14 + 1, "replacing the kick left the other channels' notes");

    step ("mix", withPC ("{\"channel\":$C,\"volume\":0.6,\"pan\":0.2}", hats));
    const auto effects = tools.run ("find_effects", parse ("{\"query\":\"limiter\"}"));
    if (effects["effects"].size() > 0)
        step ("add_effect", juce::JSON::parse ("{\"mixer_track\":0,\"effect_id\":\"" + effects["effects"][0]["effect_id"].toString() + "\"}"));
    else
        log << "     (no limiter in the effect catalog)\n";
    step ("arrange", withPC ("{\"clips\":[{\"pattern\":$P,\"start_bar\":0,\"bars\":4},{\"pattern\":$P,\"start_bar\":4,\"bars\":4}],\"clear_existing\":true}", 0));
    step ("play", parse ("{\"what\":\"song\"}"));
    step ("stop", parse ("{}"));
    step ("undo", parse ("{\"steps\":1}"));
    const auto bad = tools.run ("write_chords", withPC ("{\"pattern\":$P,\"channel\":$C,\"chords\":[{\"chord\":\"Qx7\",\"beats\":4}]}", keys));
    check (bad.hasProperty ("error"), "an unknown chord is an error for the model to fix: " + bad["error"].toString());
    const auto badChannel = tools.run ("write_notes", withPC ("{\"pattern\":$P,\"channel\":999,\"notes\":[{\"note\":\"C4\",\"start\":0,\"length\":1}]}", 0));
    check (badChannel.hasProperty ("error"), "a channel that doesn't exist is an error: " + badChannel["error"].toString());
    step ("get_session", parse ("{}"));
    return (ok ? "OK\n" : "FAIL\n") + log;
}
} // namespace lynx::skah
