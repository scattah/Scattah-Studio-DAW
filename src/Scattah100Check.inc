    // Scattah Studio 0.10: Scattah Nova in the app: its window builds and paints on all four pages, a project with it saves and
    // opens the same, "Surprise me", the browser and the arrows change the sound (and undo brings it back), and Sk@H finds its
    // sounds. Included in the app class of Main.cpp; --scattah100test <report> [<shot prefix>] and --selftest "scattah100".
    juce::String scattah100Check (juce::String& log, const juce::String& shotPrefix = {})
    {
        using namespace lynx;
        juce::String result = "OK";
        const auto pump = [] (int ms) {
           #if JUCE_LINUX
            for (const auto until = juce::Time::getMillisecondCounter() + (juce::uint32) ms; juce::Time::getMillisecondCounter() < until; juce::Thread::sleep (2))
                while (juce::detail::dispatchNextMessageOnSystemQueue (true)) {}
           #else
            juce::ignoreUnused (ms); // (the jobs are tried on Linux; the pages are drawn without their heat maps here)
           #endif
        };
        auto check = [&] (const juce::String& what, bool ok, const juce::String& detail = {}) {
            log << (ok ? "ok   " : "FAIL ") << what << (detail.isNotEmpty() ? ": " + detail : juce::String()) << "\n";
            if (! ok) result = "FAIL";
        };
        const auto withNova = [&] (AudioEngine& engine, int sound) {
            auto song = Song::makeDefault();
            song.channels.clear();
            auto c = banks::defaultChannel (InstrumentKind::nova, "Scattah Nova");
            check ("a Nova channel", c.has_value());
            nova::apply (*c, sound);
            c->name = nova::sounds()[(std::size_t) sound].name;
            song.channels.push_back (*c);
            juce::String error;
            const auto again = ProjectFile::fromJson (ProjectFile::toJson (song), error);
            check ("... saves and opens the same", again && again->channels.size() == 1 && again->channels[0].instrument == InstrumentKind::nova && nova::soundOf (again->channels[0]) == sound, error);
            engine.setSong (std::move (song));
            engine.dispatchPendingMessages();
        };
        const auto shoot = [&] (juce::Component* editor, const juce::String& name, float scale) {
            check (name + " builds", editor != nullptr && editor->getWidth() > 900, editor != nullptr ? juce::String (editor->getWidth()) + " x " + juce::String (editor->getHeight()) : juce::String ("none"));
            if (editor == nullptr) return;
            const auto t = juce::Time::getMillisecondCounterHiRes();
            const auto image = editor->createComponentSnapshot (editor->getLocalBounds(), true, scale);
            check ("... and paints", image.isValid(), juce::String (juce::Time::getMillisecondCounterHiRes() - t, 1) + " ms");
            if (shotPrefix.isNotEmpty()) savePng (image, shotPrefix + "-" + name + ".png");
        };
        for (int n = 0; n < 4; ++n)
        {
            AudioEngine offline (false);
            const int picks[] { 0, 50, 72, 120 };
            withNova (offline, picks[n]);
            const auto frame = makeChannelFrame (offline, 0, 0);
            shoot (frame.get(), "nova-" + juce::String (n), 1.5f);
            // the window itself, driven by its own controls
            const auto locate = [] (Song& s) -> ChannelDef* { return s.channels.empty() ? nullptr : &s.channels[0]; };
            const auto editor = makeNovaEditor (offline, locate, 0);
            const auto click = [&] (juce::Point<int> at) {
                const auto now = juce::Time::getCurrentTime();
                editor->mouseDown (juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), at.toFloat(), juce::ModifierKeys::leftButtonModifier, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                                                     editor.get(), editor.get(), now, at.toFloat(), now, 1, false));
            };
            click ({ 270 + n * 106 + 50, 400 }); // (a page each)
            shoot (editor.get(), "nova-page-" + juce::String (n), 1.0f);
        }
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
            const auto found = tools.run ("find_sounds", o ({ { "sound", "nova bell" } }));
            check ("Sk@H finds Nova's bells", found["sounds"].size() > 8, juce::JSON::toString (found, true).substring (0, 300));
            const auto set = tools.run ("set_sound", o ({ { "channel", 0 }, { "sound", "huncho drift" } }));
            check ("... and puts one on a channel", set["sound"].toString() == "Huncho Drift" && offline.getSong().channels[0].instrument == InstrumentKind::nova, juce::JSON::toString (set, true));

            juce::String said;
            skah::LocalBrain::Callbacks callbacks;
            callbacks.text = [&said] (const juce::String& t) { said << t; };
            skah::LocalBrain brain ([&tools] (const juce::String& name, const juce::var& input) { return tools.run (name, input); }, callbacks);
            brain.runImmediately = true;
            const auto type = [&] (const juce::String& text) { said = {}; brain.send (text); offline.dispatchPendingMessages(); return said; };
            const auto novas = [&offline] { int n = 0; for (const auto& c : offline.getSong().channels) n += c.instrument == InstrumentKind::nova ? 1 : 0; return n; };
            for (const auto* text : { "use zenology for the melody", "add serum", "add analog lab", "add nova", "what is nova", "what is scattah nova" })
            {
                offline.setSong (Song::makeDefault());
                offline.dispatchPendingMessages();
                const auto told = type (text);
                const auto asks = juce::String (text).startsWith ("what");
                check (juce::String ("typed: ") + text, asks ? told.containsIgnoreCase ("nova") : novas() > 0, juce::String (novas()) + " Nova: " + told.substring (0, 260));
            }
        }
        // ---- 0.10: with the music engine there, a beat is still built at once; its AI version only when asked for
        {
            AudioEngine offline (false);
            skah::Tools tools (offline);
            juce::String said;
            skah::LocalBrain::Callbacks callbacks;
            callbacks.text = [&said] (const juce::String& t) { said << t; };
            skah::LocalBrain brain ([&tools] (const juce::String& name, const juce::var& input) { return tools.run (name, input); }, callbacks);
            brain.runImmediately = true;
            int slow = 0, copies = 0;
            juce::var asked;
            brain.aiBeats = [] { return true; };
            brain.makeAiBeat = [&] (const juce::var& in) { ++slow; asked = in; };
            brain.midiCopy = [&] { ++copies; };
            const auto type = [&] (const juce::String& text) { said = {}; brain.send (text); offline.dispatchPendingMessages(); };
            for (const auto* text : { "make a dark trap beat", "drill beat at 142", "make me a beat like nav", "surprise me", "make another beat" })
            {
                offline.setSong (Song::makeDefault());
                offline.dispatchPendingMessages();
                const auto before = slow;
                const auto t = juce::Time::getMillisecondCounterHiRes();
                type (text);
                const auto ms = juce::Time::getMillisecondCounterHiRes() - t;
                int notes = 0;
                for (const auto& p : offline.getSong().patterns) notes += (int) p.notes.size();
                check (juce::String ("at once: ") + text, slow == before && offline.getSong().playlist.size() > 4 && notes > 60, juce::String (ms / 1000.0, 2) + " s, " + juce::String (notes) + " notes, " + juce::String ((int) offline.getSong().playlist.size()) + " clips");
            }
            type ("AI version");
            check ("... \"AI version\" takes it to the music engine", slow == 1 && (double) asked["seconds"] > 20.0, juce::JSON::toString (asked, true));
            type ("stems and midi");
            check ("... and \"stems and MIDI\" makes the editable copy", copies == 1, said.substring (0, 200));
        }
        // ---- 0.11: the Touch Bar's strip, touched as a finger would
        {
            AudioEngine offline (false);
            skah::Tools tools (offline);
            skah::LocalBrain brain ([&tools] (const juce::String& name, const juce::var& input) { return tools.run (name, input); }, {});
            brain.runImmediately = true;
            brain.send ("dark trap beat in F minor");
            offline.dispatchPendingMessages();
            LiveVisuals visuals (offline, false);
            int skahs = 0, plays = 0, records = 0;
            double at = 0.0;
            std::vector<std::pair<int, bool>> notes;
            TouchStrip::Hooks h;
            h.skah = [&] { ++skahs; };
            h.play = [&] { ++plays; };
            h.record = [&] { ++records; };
            h.playing = h.recording = h.skahShown = [] { return false; };
            h.playhead = [&] { return at; };
            h.view = [&] { return std::pair<double, double> { 0.0, offline.getSong().songLength() * 0.3 }; };
            h.seek = [&] (double t) { at = t; };
            h.note = [&] (int k, bool on) { notes.push_back ({ k, on }); };
            h.song = [&]() -> const Song& { return offline.getSong(); };
            h.songState = [&] { return (juce::int64) offline.getPublishCount(); };
            h.visuals = &visuals;
            TouchStrip strip (std::move (h));
            const auto shot = [&] (const char* name) {
                const auto t = juce::Time::getMillisecondCounterHiRes();
                const auto image = strip.frame (685);
                check (juce::String ("Touch Bar, ") + name, image.getWidth() == 1370 && image.getHeight() == 60, juce::String (juce::Time::getMillisecondCounterHiRes() - t, 1) + " ms");
                if (shotPrefix.isNotEmpty()) savePng (image, shotPrefix + "-touch-" + name + ".png");
            };
            const auto tap = [&] (float x) { strip.touch (1, x, TouchStrip::Phase::began); strip.touch (1, x, TouchStrip::Phase::ended); };
            shot ("song");
            tap (16.0f); tap (60.0f); tap (112.0f);
            check ("... the disc, Play and Record", skahs == 1 && plays == 1 && records == 1);
            strip.touch (2, 60.0f, TouchStrip::Phase::began);
            strip.touch (2, 300.0f, TouchStrip::Phase::ended);
            check ("... a finger that slides off a button does nothing", plays == 1);
            strip.touch (3, 200.0f, TouchStrip::Phase::began);
            const auto first = at;
            strip.touch (3, 400.0f, TouchStrip::Phase::moved);
            strip.touch (3, 400.0f, TouchStrip::Phase::ended);
            check ("... a drag on the song moves through it", at > first && at < offline.getSong().songLength(), juce::String (first) + " to " + juce::String (at));
            shot ("song-moved");
            tap (670.0f);
            check ("... the next page: the visuals", strip.page == TouchStrip::Page::visuals);
            shot ("visuals");
            tap (670.0f);
            check ("... and the keys", strip.page == TouchStrip::Page::keys);
            shot ("keys");
            const auto key = projectkey::get (offline.getSong());
            auto inKey = ! strip.keysShown().empty();
            if (key)
                for (const auto n : strip.keysShown())
                {
                    const auto& steps = projectkey::intervals (*key);
                    inKey = inKey && std::find (steps.begin(), steps.end(), ((n - key->root) % 12 + 12) % 12) != steps.end();
                }
            check ("... every key is in the song's key", inKey && key.has_value() && key->root == 5, key ? juce::String (acegen::keyText (key->root, projectkey::isMinor (*key))) : juce::String ("no key set"));
            strip.touch (5, 250.0f, TouchStrip::Phase::began);
            strip.touch (6, 400.0f, TouchStrip::Phase::began);
            shot ("keys-held");
            strip.touch (5, 290.0f, TouchStrip::Phase::moved);
            strip.touch (6, 400.0f, TouchStrip::Phase::ended);
            strip.letGo();
            int on = 0, off = 0;
            for (const auto& [k, down] : notes) (down ? on : off) += 1;
            check ("... two fingers play two notes, a slide the next one, and none stays held", on == 3 && off == 3, juce::String (on) + " on, " + juce::String (off) + " off");
        }
        // ---- 0.11: Sk@H's bar comes and goes with the disc; the glass strip pulled up tall
        {
            AudioEngine offline (false);
            offline.setSong (Song::makeDefault());
            offline.dispatchPendingMessages();
            const auto was = LiveVisuals::options();
            LiveVisuals::options() = {};
            MainComponent ui (offline, false);
            ui.setSize (1500, 950);
            check ("Sk@H's bar is hidden at first", ui.skahForSnapshot() == nullptr);
            const auto low = ui.liveVisualsForSnapshot().getHeight();
            ui.showSkah (true);
            auto* bar = ui.skahForSnapshot();
            check ("the disc brings it", bar != nullptr && bar->isVisible() && ui.liveVisualsForSnapshot().getHeight() == low, juce::String (low) + " to " + juce::String (ui.liveVisualsForSnapshot().getHeight()));
            check ("... only its glass takes the mouse", bar != nullptr && ! bar->hitTest (bar->getWidth() / 2, 60));
            if (bar != nullptr)
            {
                for (const auto page : { 1, 2, 3, 0 }) bar->showPageForSnapshot (page, page == 1);
                bar->sendForTest ("quick midi trap beat");
                for (int k = 0; k < 600 && offline.getSong().playlist.size() < 5; ++k) pump (50);
                pump (400);
                check ("... and does what it is told", offline.getSong().playlist.size() > 4, bar->subtitlesForCheck().substring (0, 200));
            }
            ui.showSkah (false);
            check ("... and puts it away", ! bar->isVisible() && ui.liveVisualsForSnapshot().getHeight() == low);
            LiveVisuals::options().height = 900;
            ui.liveVisualsForSnapshot().onChange();
            const auto tall = ui.liveVisualsForSnapshot().getHeight();
            check ("the glass can be pulled up", tall > low * 3, juce::String (tall) + " of " + juce::String (ui.getHeight()));
            ui.liveVisualsForSnapshot().createComponentSnapshot (ui.liveVisualsForSnapshot().getLocalBounds(), true, 2.0f);
            const auto image = ui.liveVisualsForSnapshot().createComponentSnapshot (ui.liveVisualsForSnapshot().getLocalBounds(), true, 2.0f);
            check ("... and is glass", image.isValid() && ui.liveVisualsForSnapshot().glassCostMs() > 0.0, "the glass " + juce::String (ui.liveVisualsForSnapshot().glassCostMs(), 1) + " ms, of it " + juce::String (ui.liveVisualsForSnapshot().glassSeenMs(), 1) + " for what is behind");
            LiveVisuals::options().height = 118;
            ui.liveVisualsForSnapshot().onChange();
            for (int k = 0; k < 2; ++k) ui.liveVisualsForSnapshot().createComponentSnapshot (ui.liveVisualsForSnapshot().getLocalBounds(), true, 2.0f);
            check ("... at its usual size", true, "the glass " + juce::String (ui.liveVisualsForSnapshot().glassCostMs(), 1) + " ms, of it " + juce::String (ui.liveVisualsForSnapshot().glassSeenMs(), 1) + " for what is behind");
            LiveVisuals::options() = was;
        }
        // ---- the live visuals: fed a loud chord with a kick, then silence
        {
            AudioEngine offline (false);
            const auto was = LiveVisuals::options();
            for (int c = 0; c < (int) LiveVisuals::Colours::count + 1; ++c)
            {
                LiveVisuals::options().colours = (LiveVisuals::Colours) (c % (int) LiveVisuals::Colours::count);
                LiveVisuals v (offline, false);
                v.setSize (1440, 118);
                v.setRecording (c == (int) LiveVisuals::Colours::count);
                std::array<float, LiveVisuals::size> m {}, s {};
                juce::Random dice (7);
                double cost = 0.0;
                for (int f = 0; f < 60; ++f)
                {
                    for (int i = 0; i < LiveVisuals::size; ++i)
                    {
                        const auto t = f / 30.0 + i / 48000.0;
                        const auto kick = 0.62 * std::sin (6.28318 * 55.0 * t) * (0.6 + 0.4 * std::sin (t * 3.0));
                        auto chord = 0.0, wide = 0.0;
                        for (int k = 0; k < 9; ++k)
                        {
                            const auto hz = 220.0 * std::pow (1.4983, k);
                            chord += 0.09 / (1 + k * 0.4) * std::sin (6.28318 * hz * t);
                            wide += 0.07 / (1 + k * 0.3) * std::sin (6.28318 * hz * 1.003 * t + k);
                        }
                        m[(std::size_t) i] = (float) (kick + chord + 0.05 * (dice.nextFloat() - 0.5));
                        s[(std::size_t) i] = (float) (wide + 0.04 * (dice.nextFloat() - 0.5));
                    }
                    const auto t0 = juce::Time::getMillisecondCounterHiRes();
                    v.step (m.data(), s.data(), 48000.0, 1.0 / 30.0);
                    cost += juce::Time::getMillisecondCounterHiRes() - t0;
                }
                const auto t0 = juce::Time::getMillisecondCounterHiRes();
                const auto image = v.createComponentSnapshot (v.getLocalBounds(), true, 2.0f);
                check ("live visuals, colours " + juce::String (c), image.isValid() && ! v.resting(), "a step " + juce::String (cost / 60.0, 2) + " ms, a picture " + juce::String (juce::Time::getMillisecondCounterHiRes() - t0, 1) + " ms");
                if (shotPrefix.isNotEmpty()) savePng (image, shotPrefix + "-visuals-" + juce::String (c) + ".png");
                if (c > 0) continue;
                // the loudness against the exact meter's answer for a 1 kHz tone at -20 dBFS on both sides: -20 LUFS
                for (int f = 0; f < 120; ++f)
                {
                    for (int i = 0; i < LiveVisuals::size; ++i) m[(std::size_t) i] = 0.1f * std::sin (6.2831853f * 997.0f * (float) i / 48000.0f), s[(std::size_t) i] = 0.0f;
                    v.step (m.data(), s.data(), 48000.0, 1.0 / 30.0);
                }
                check ("... a tone at -20 dBFS reads about -20 LUFS", std::abs (v.loudnessNow() + 20.0f) < 0.8f, juce::String (v.loudnessNow(), 2));
                m.fill (0.0f);
                for (int f = 0; f < 240; ++f) v.step (m.data(), s.data(), 48000.0, 1.0 / 30.0);
                check ("... and silence comes to rest", v.resting());
            }
            LiveVisuals::options() = was;
        }
        return result;
    }
