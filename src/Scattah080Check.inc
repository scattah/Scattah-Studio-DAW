    // Scattah Studio 0.8: the Session Drummer, Scattah World, Beat Repeat, the Rotary Speaker, the One press chains and
    // Sk@H's tools for them, in the app: every window builds and paints at 100 % and 150 %, a project with all of them
    // saves and opens with the same values, and Sk@H's session_drummer / world_instrument do what they say.
    // Included in the app class of Main.cpp; --scattah080test <report> [<shot prefix>] and --selftest "scattah080".
    juce::String scattah080Check (juce::String& log, const juce::String& shotPrefix = {})
    {
        using namespace lynx;
        juce::String result = "OK";
        auto check = [&] (const juce::String& what, bool ok, const juce::String& detail = {}) {
            log << (ok ? "ok   " : "FAIL ") << what << (detail.isNotEmpty() ? ": " + detail : juce::String()) << "\n";
            if (! ok) result = "FAIL";
        };

        // ---- 1. the project file
        {
            auto song = Song::makeDefault();
            for (const auto kind : { InstrumentKind::drummer, InstrumentKind::world })
            {
                auto channel = banks::defaultChannel (kind, kind == InstrumentKind::drummer ? "Session Drummer" : "Scattah World");
                check ("a channel of the new kind", channel.has_value());
                if (channel) song.channels.push_back (*channel);
            }
            const auto at = song.channels.size() - 2;
            drummer::setValue (song.channels[at], drummer::p::kit, 8.0f);
            drummer::setValue (song.channels[at], drummer::p::complexity, 81.0f);
            world::setValue (song.channels[at + 1], world::p::instrument, 11.0f);
            song.mixer[1].effects = { makeEffectSlot (EffectKind::beatRepeat), makeEffectSlot (EffectKind::rotary) };
            song.mixer[1].effects[0].params[3] = 0.7f;
            juce::String error;
            const auto again = ProjectFile::fromJson (ProjectFile::toJson (song), error);
            const auto same = again && again->channels.size() == song.channels.size() && again->channels[at].instrument == InstrumentKind::drummer
                              && again->channels[at + 1].instrument == InstrumentKind::world
                              && std::abs (drummer::value (again->channels[at], drummer::p::kit) - 8.0f) < 0.01f
                              && std::abs (drummer::value (again->channels[at], drummer::p::complexity) - 81.0f) < 0.01f
                              && std::abs (world::value (again->channels[at + 1], world::p::instrument) - 11.0f) < 0.01f
                              && again->mixer[1].effects.size() == 2 && again->mixer[1].effects[0].kind == EffectKind::beatRepeat
                              && again->mixer[1].effects[1].kind == EffectKind::rotary && std::abs (again->mixer[1].effects[0].params[3] - 0.7f) < 0.001f;
            check ("a project with all four saves and opens the same", same, error);
        }

        // ---- 2. the windows
        const auto shoot = [&] (juce::Component* editor, const juce::String& name, float scale) {
            check (name + " builds", editor != nullptr && editor->getWidth() > 300 && editor->getHeight() > 150,
                   editor != nullptr ? juce::String (editor->getWidth()) + " x " + juce::String (editor->getHeight()) : juce::String ("none"));
            if (editor == nullptr) return;
            const auto image = editor->createComponentSnapshot (editor->getLocalBounds(), true, scale);
            check ("... and paints", image.isValid());
            if (shotPrefix.isNotEmpty()) savePng (image, shotPrefix + "-" + name + ".png");
        };
        setNativeEditorDemo (true);
        for (const auto kind : { EffectKind::beatRepeat, EffectKind::rotary, EffectKind::howl, EffectKind::bassbox, EffectKind::sieve, EffectKind::stepper })
            for (const auto scale : { 1.0f, 1.5f })
            {
                AudioEngine offline (false);
                Song song;
                song.mixer = Song::defaultMixer (2);
                song.mixer[1].effects.push_back (makeEffectSlot (kind));
                offline.setSong (std::move (song));
                offline.dispatchPendingMessages();
                const auto editor = makeNativeEffectEditor (offline, 1, 0, scale, 0);
                shoot (editor.get(), juce::String (kind == EffectKind::rotary ? "rotary" : "beatrepeat") + (scale > 1.0f ? "-150" : ""), 1.0f);
            }
        setNativeEditorDemo (false);
        for (const auto drums : { true, false })
            for (int pick = 0; pick < (drums ? drummer::kitCount : world::instrumentCount); pick += drums ? 1 : 11)
            {
                AudioEngine offline (false);
                auto song = Song::makeDefault();
                song.channels.clear();
                song.channels.push_back (*banks::defaultChannel (drums ? InstrumentKind::drummer : InstrumentKind::world, drums ? "Session Drummer" : "Scattah World"));
                if (drums) drummer::setValue (song.channels[0], drummer::p::kit, (float) pick);
                else world::setValue (song.channels[0], world::p::instrument, (float) pick);
                offline.setSong (std::move (song));
                offline.dispatchPendingMessages();
                const auto editor = makeChannelFrame (offline, 0, 0);
                shoot (editor.get(), juce::String (drums ? "drummer-" : "world-") + juce::String (pick), 1.5f);
            }

        // ---- 3. Sk@H's tools
        {
            AudioEngine offline (false);
            offline.setSong (Song::makeDefault());
            offline.dispatchPendingMessages();
            skah::Tools tools (offline);
            const auto o = [] (std::initializer_list<std::pair<const char*, juce::var>> list) {
                auto* d = new juce::DynamicObject();
                for (const auto& [k, v] : list) d->setProperty (k, v);
                return juce::var (d);
            };
            const auto before = offline.getSong().channels.size();
            const auto first = tools.run ("session_drummer", o ({ { "kit", "phonk" }, { "complexity", 0.8 } }));
            check ("Sk@H adds a drummer", ! first.hasProperty ("error") && (int) first["notes_written"] > 8 && offline.getSong().channels.size() == before + 1, juce::JSON::toString (first, true));
            const auto second = tools.run ("session_drummer", o ({ { "new_take", true }, { "bars", 2 } }));
            check ("... asks the same one for another take", ! second.hasProperty ("error") && offline.getSong().channels.size() == before + 1 && second["kit"].toString() == "Phonk", juce::JSON::toString (second, true));
            const auto third = tools.run ("world_instrument", o ({ { "instrument", "santoor" } }));
            check ("... and a santoor", ! third.hasProperty ("error") && offline.getSong().channels.back().instrument == InstrumentKind::world && third["instrument"].toString() == "Santoor", juce::JSON::toString (third, true));
            const auto wrong = tools.run ("world_instrument", o ({ { "instrument", "kazoo" } }));
            check ("an instrument it doesn't have is an error that lists what there is", wrong["error"].toString().contains ("Santoor"));

            // the same by typing, with no internet
            juce::String said;
            skah::LocalBrain::Callbacks callbacks;
            callbacks.text = [&said] (const juce::String& t) { said << t; };
            skah::LocalBrain brain ([&tools] (const juce::String& name, const juce::var& input) { return tools.run (name, input); }, callbacks);
            brain.runImmediately = true;
            offline.setSong (Song::makeDefault());
            offline.dispatchPendingMessages();
            const auto type = [&] (const juce::String& text) { said = {}; brain.send (text); offline.dispatchPendingMessages(); return said; };
            const auto drummers = [&offline] { int n = 0; for (const auto& c : offline.getSong().channels) n += c.instrument == InstrumentKind::drummer ? 1 : 0; return n; };
            const auto last = [&offline] { return juce::String (offline.getSong().channels.back().name); };
            auto told = type ("add a phonk drummer");
            check ("typed: add a phonk drummer", drummers() == 1 && last() == "Phonk", told);
            told = type ("busier drummer with more fills");
            check ("typed: busier drummer", drummers() == 1 && drummer::value (offline.getSong().channels.back(), drummer::p::complexity) > 80.0f, told);
            told = type ("another take");
            check ("typed: another take", drummers() == 1 && drummer::value (offline.getSong().channels.back(), drummer::p::take) > 1.5f, told);
            told = type ("add a santoor");
            check ("typed: add a santoor", offline.getSong().channels.back().instrument == InstrumentKind::world && last() == "Santoor", told);
            told = type ("can you give me an oud");
            check ("typed: give me an oud", last() == "Oud", told);
        }
        return result;
    }
