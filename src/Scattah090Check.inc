    // Scattah Studio 0.9, Sk@H Studio: the library's files, the words and parts of a song, the pages at both widths, and (with
    // stand-in engine programs in SCATTAH_ACE_DIR and a profile of the test's own) every job from request to library: two
    // takes, extend, a part replaced with the rest untouched, remix, lyrics, the queue. Included in the app class of
    // Main.cpp; --scattah090test <report> [<shot prefix>] and --selftest "scattah090" (without the engine part).
    static void writeTestSong (const juce::File& f, double seconds, const juce::String& json, int kind)
    {
        juce::AudioBuffer<float> b (2, (int) (seconds * 48000.0));
        juce::Random dice (kind + 1);
        float low = 0.0f;
        for (int i = 0; i < b.getNumSamples(); ++i)
        {
            const auto t = i / 48000.0, beat = std::fmod (t, 0.5), part = 0.35 + 0.6 * std::pow (std::sin (3.14159 * std::fmod (t / 16.0, 1.0)), 0.6);
            low += 0.05f * (dice.nextFloat() - 0.5f - low);
            auto v = 0.6 * std::sin (6.28318 * 55.0 * t) * std::exp (-beat * 5.0) + 0.22 * std::sin (6.28318 * (220.0 + 60.0 * kind) * t) * part
                     + 0.35 * (dice.nextFloat() - 0.5) * std::exp (-std::fmod (t, 0.25) * 28.0) * (t > seconds * 0.25 ? 1.0 : 0.2) + (double) low;
            for (int ch = 0; ch < 2; ++ch) b.setSample (ch, i, (float) (0.7 * v * part));
        }
        juce::WavAudioFormat wav;
        auto s = std::make_unique<juce::FileOutputStream> (f);
        std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (s.get(), 48000.0, 2, 24, {}, 0));
        s.release();
        w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
        w.reset();
        f.withFileExtension (".json").replaceWithText (json);
    }

    juce::String scattah090Check (juce::String& log, const juce::String& shotPrefix = {}, bool withEngine = false)
    {
        using namespace lynx;
        juce::String result = "OK";
        auto check = [&] (const juce::String& what, bool ok, const juce::String& detail = {}) {
            log << (ok ? "ok   " : "FAIL ") << what << (detail.isNotEmpty() ? ": " + detail : juce::String()) << "\n";
            if (! ok) result = "FAIL";
        };
        const auto folder = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("scattah-studio-test", {}, false);
        folder.createDirectory();
        struct Clean { juce::File f; ~Clean() { f.deleteRecursively(); } } clean { folder };
        const juce::String words = "[Intro]\\n[Verse 1]\\nStreetlights on the window, snow on Queen\\nYou left your jacket and a magazine\\nI been driving past the places we would go\\nRadio is playing something slow"
                                   "\\n[Chorus]\\nCall me when it's late\\nI'll be wide awake\\nEvery road I take\\nTakes me to your gate\\n[Verse 2]\\nTwo a.m. on Dundas, nobody around\\nBassline in the taxi is the only sound"
                                   "\\n[Chorus]\\nCall me when it's late\\nI'll be wide awake\\n[Outro]\\nWide awake";
        struct Made { const char* name; const char* styles; const char* key; int bpm; double seconds; bool sung; };
        static const Made list[] { { "Persian Rain", "santoor, oud, cinematic, slow 808s", "D minor", 92, 24.0, false }, { "Gold Teeth", "phonk, aggressive, cowbell, hype", "F minor", 145, 20.0, false },
                                   { "Sunday In Kensington", "lo-fi, jazz, chill, vinyl texture", "C major", 80, 22.0, true }, { "Patio Season", "afro house, summer, uplifting", "G major", 118, 24.0, true },
                                   { "Chrome Hearts", "hyperpop, synth, dreamy", "B minor", 160, 20.0, true }, { "Wide Awake", "dark trapwave, airy keys, male vocals", "A minor", 120, 64.0, true } };
        int i = 0;
        for (const auto& m : list)
        {
            const auto f = folder.getChildFile (juce::String (m.name) + " (Sk@H) 2026-12-30 1200" + juce::String (10 + i) + ".wav");
            writeTestSong (f, m.seconds, "{ \"caption\": \"" + juce::String (m.styles) + "\", \"bpm\": " + juce::String (m.bpm) + ", \"keyscale\": \"" + m.key + "\", \"lyrics\": \""
                                             + (m.sung ? words : juce::String ("[Instrumental]")) + "\", \"scattah\": { \"title\": \"" + m.name + "\", \"made\": " + juce::String (1798650000000LL + 60000LL * i)
                                             + (i == 3 ? ", \"favourite\": true" : "") + " } }", i);
            ++i;
        }
        // ---- 1. the library
        {
            auto all = skah::library::all (folder);
            check ("the library reads every song, newest first", all.size() == 6 && all.front().title == "Wide Awake", juce::String ((int) all.size()));
            auto s = all.front();
            check ("tempo, key, length, words", std::abs (s.bpm - 120.0) < 0.01 && s.key == "A minor" && std::abs (s.seconds - 64.0) < 0.01 && s.lyrics.contains ("Dundas"));
            s.title = "Renamed", s.favourite = true;
            const auto again = skah::library::save (s) ? skah::library::read (s.file) : skah::LibrarySong();
            check ("a new title and a favourite are kept, and so is the engine's plan", again.title == "Renamed" && again.favourite && again.key == "A minor" && again.styles == s.styles && again.lyrics == s.lyrics);
            s.title = "Wide Awake", s.favourite = false;
            skah::library::save (s);
            check ("search looks at titles, styles and words", skah::library::matches (s, "awake trapwave") && skah::library::matches (s, "dundas") && ! skah::library::matches (s, "polka"));
            const auto parts = acegen::sections (s.lyrics.toStdString(), s.seconds, s.bpm);
            check ("the song's parts lie end to end on bars", parts.size() == 6 && parts.front().start == 0.0 && std::abs (parts.back().end - 64.0) < 1.0e-6 && std::abs (std::fmod (parts[2].start, 2.0)) < 1.0e-6);
            check ("a title from the chorus", acegen::songTitle (s.lyrics.toStdString(), "x") == "Call Me When It's Late", juce::String (acegen::songTitle (s.lyrics.toStdString(), "x")));
            juce::Array<juce::uint32> looks;
            for (const auto& a : all)
            {
                const auto img = skah::coverArt (a, 64);
                looks.addIfNotAlreadyThere (img.getPixelAt (20, 40).getARGB());
            }
            check ("every song has its own cover", looks.size() >= 5, juce::String (looks.size()));
            // covers follow the genre, the vibe and the title
            if (shotPrefix.isNotEmpty())
            {
                struct Look { const char* title; const char* styles; };
                static const Look looksLike[] { { "Midnight on Dundas", "dark trapwave" }, { "Neon Highway", "80s synth-wave" }, { "Head Nod", "boom bap, hip hop" }, { "Warehouse", "tech house" }, { "Mad World", "psychedelic rap" },
                                                { "Patio Season", "afro house, summer" }, { "Rain on the Window", "dark R&B, moody" }, { "Gold Teeth", "phonk, aggressive" }, { "Santoor Dreams", "persian trap" },
                                                { "Cold Hearts", "melodic rap" }, { "Black Roses", "alternative r&b" }, { "Snow in Rexdale", "trapwave, wavey" } };
                juce::Image sheet (juce::Image::RGB, 4 * 310 + 10, 4 * 310 + 10, true);
                juce::Graphics g (sheet);
                g.fillAll (theme::colour::bg1);
                int k = 0;
                for (const auto& x : looksLike)
                {
                    skah::LibrarySong song;
                    song.file = folder.getChildFile (juce::String (x.title) + ".wav"), song.title = x.title, song.styles = x.styles;
                    g.drawImageAt (skah::coverArt (song, 300), 10 + 310 * (k % 4), 10 + 310 * (k / 4));
                    ++k;
                }
                for (int u = 0; u < 4; ++u) // (uploads: their own sound)
                {
                    auto song = all[(std::size_t) u];
                    song.kind = "upload";
                    song.title = "My Loop " + juce::String (u);
                    g.drawImageAt (skah::coverArt (song, 300), 10 + 310 * u, 10 + 310 * 3);
                }
                savePng (sheet, shotPrefix + "-covers.png");
            }
        }
        // ---- 1b. Upload audio: any file into the library with its tempo and key, and what can't be read said plainly
        {
            const auto shelf = folder.getChildFile ("shelf"), away = folder.getChildFile ("elsewhere");
            away.createDirectory();
            const auto mine = away.getChildFile ("Basement_Loop 92 bpm Am.wav");
            writeTestSong (mine, 60.0 / 92.0 * 32.0, "{}", 0);
            juce::String error;
            const auto up = skah::library::bringIn (mine, shelf, error);
            const auto s = skah::library::read (up);
            check ("an uploaded file is in the library with its tempo and key", error.isEmpty() && up.existsAsFile() && s.kind == "upload" && std::abs (s.bpm - 92.0) < 0.6 && s.key == "A minor"
                       && std::abs (s.seconds - 60.0 / 92.0 * 32.0) < 0.01 && mine.existsAsFile(), s.title + ", " + juce::String (s.bpm) + ", " + s.key + ", " + error);
            const auto text = away.getChildFile ("notes.wav");
            text.replaceWithText ("not audio");
            const auto bad = skah::library::bringIn (text, shelf, error);
            check ("a file that isn't audio is refused with a reason", bad == juce::File() && error.isNotEmpty() && skah::library::all (shelf).size() == 1, error);
            skah::SongsView v ({}, shelf);
            v.setSize (1100, 760);
            check ("the pages take dropped audio and nothing else", v.isInterestedInFileDrag ({ mine.getFullPathName() }) && ! v.isInterestedInFileDrag ({ "/tmp/x.pdf" }));
           #if JUCE_LINUX
            v.upload ({ mine.getFullPathName() });
            for (int k = 0; k < 100 && skah::library::all (shelf).size() < 2; ++k)
                for (const auto until = juce::Time::getMillisecondCounter() + 50; juce::Time::getMillisecondCounter() < until; juce::Thread::sleep (2))
                    while (juce::detail::dispatchNextMessageOnSystemQueue (true)) {}
            check ("the Upload audio button's way in", skah::library::all (shelf).size() == 2);
           #endif
        }
        // ---- 2. the pages
        const auto shoot = [&] (skah::SongsView& v, const juce::String& name) {
            const auto front = v.createComponentSnapshot (v.getLocalBounds(), false, 1.5f);
            juce::Image image (juce::Image::RGB, front.getWidth(), front.getHeight(), true);
            {
                juce::Graphics g (image);
                g.fillAll (theme::colour::bg1);
                g.drawImageAt (front, 0, 0);
            }
            check (name + " paints", image.isValid());
            if (shotPrefix.isNotEmpty()) savePng (image, shotPrefix + "-" + name + ".png");
        };
        const auto pump = [] (int ms) {
           #if JUCE_LINUX
            for (const auto until = juce::Time::getMillisecondCounter() + (juce::uint32) ms; juce::Time::getMillisecondCounter() < until; juce::Thread::sleep (2))
                while (juce::detail::dispatchNextMessageOnSystemQueue (true)) {}
           #else
            juce::ignoreUnused (ms); // (the jobs are tried on Linux; the pages are drawn without their heat maps here)
           #endif
        };
        for (const auto wide : { true, false })
        {
            skah::SongsView::Hooks h;
            h.doing = [] { return juce::String ("Composing the song"); };
            h.progress = [] { return 0.42; };
            h.waiting = [] { return 1; };
            skah::SongsView v (h, folder);
            v.setOpaque (false);
            v.setSize (wide ? 1100 : 580, wide ? 760 : 700);
            const juce::String w = wide ? "wide" : "narrow";
            v.showForTest (0);
            shoot (v, "create-" + w);
            v.showForTest (1);
            shoot (v, "library-" + w);
            for (const auto* e : { "", "extend", "replace", "remix" })
            {
                v.showForTest (2, 0, e);
                pump (400);
                shoot (v, "song-" + (*e ? juce::String (e) + "-" : juce::String()) + w);
            }
            v.playForTest (2, 0.45);
            v.showForTest (1);
            pump (300);
            shoot (v, "library-playing-" + w);
        }
        // ---- 2a. the AI brain's way: its server started, its key accepted, an answer back (a stand-in program in SCATTAH_LLM_DIR); and
        // which messages the quick rules take at once
        if (withEngine && skah::LocalMind::available())
        {
            bool ready = false, told = false;
            juce::String why;
            skah::LocalMind::get().whenReady ([&] (bool ok, juce::String e) { ready = ok, told = true, why = e; });
            for (int k = 0; k < 300 && ! told; ++k) pump (100);
            check ("the AI brain starts", ready, why);
            juce::String answer, trouble;
            bool over = false;
            skah::Brain brain ([] (const juce::String&, const juce::var&) { return juce::var(); }, [] (const juce::String& n, const juce::var&) { return n; }, skah::Tools::definitions(),
                               { [&] (const juce::String& t) { answer << t; }, {}, [&] (const juce::String& e) { trouble << e; }, [&] { over = true; }, {} });
            skah::Settings with;
            with.onThisMac = true, with.localEndpoint = skah::LocalMind::get().endpoint(), with.localKey = skah::LocalMind::get().key();
            brain.remember ("make a beat", "Here it is: trap at 140.");
            brain.send ("what should my second verse be about", {}, with);
            for (int k = 0; k < 300 && ! over; ++k) pump (100);
            check ("it answers: the key is accepted", answer.contains ("BRAIN HEARD") && trouble.isEmpty(), answer + trouble);
            skah::LocalMind::get().shutdown();
        }
        if (withEngine)
        {
            AudioEngine e (false);
            e.setSong (Song::makeDefault());
            e.dispatchPendingMessages();
            skah::Tools tools (e);
            juce::String said;
            skah::LocalBrain::Callbacks c;
            c.text = [&said] (const juce::String& t) { said << t << " "; };
            for (const auto& [text, quick] : { std::pair { "make a nav type beat", true }, { "yo", true }, { "put reverb on the kick", true }, { "what is zenology", true }, { "undo", true },
                                               { "what should my second verse be about", false }, { "why does my mix sound muddy", false }, { "make it feel like driving home alone after a fight", false }, { "help me finish this", false },
                                               { "I want the hook to hit harder but keep the verse calm", false } })
            {
                skah::LocalBrain rules ([&tools] (const juce::String& n, const juce::var& in) { return tools.run (n, in); }, c);
                rules.runImmediately = true;
                said = {};
                const auto took = rules.sendIfSure (text);
                check (juce::String (quick ? "at once: " : "for the brain: ") + text, took == quick && (quick || said.isEmpty()), said.substring (0, 120));
                e.stop();
                e.dispatchPendingMessages();
            }
        }
        // ---- 2b. the beats: every style from a sentence, then a sample flipped and a beat built around it. Rendered and heard
        // by Sk@H's own ears (ui/SkahListen)
        if (withEngine)
        {
            const auto build = [&] (AudioEngine& e, const std::function<void (skah::LocalBrain&)>& ask, juce::String& said) {
                skah::Tools tools (e);
                skah::LocalBrain::Callbacks c;
                c.text = [&said] (const juce::String& t) { said << t << "\n"; };
                skah::LocalBrain brain ([&tools] (const juce::String& n, const juce::var& in) { return tools.run (n, in); }, c);
                brain.runImmediately = true;
                int listening = 0;
                brain.hearBeat = [&] (std::function<void (juce::var, juce::String)> then) {
                    ++listening;
                    skah::listenToMix (e, false, [&, then] (juce::var v, juce::String t) { then (v, t); --listening; }, 16);
                };
                ask (brain);
                for (int k = 0; k < 4000 && listening > 0; ++k) pump (100);
                e.stop();
                e.dispatchPendingMessages();
            };
            const auto hear = [&] (AudioEngine& e) {
                juce::var got;
                bool done = false;
                skah::listenToMix (e, false, [&] (juce::var v, juce::String) { got = v, done = true; }, 20);
                for (int k = 0; k < 4000 && ! done; ++k) pump (100);
                return got;
            };
            const auto judge = [&] (const juce::String& name, const juce::var& v) {
                const auto m = v["mix"];
                const auto loud = (double) m["lufs"], peak = (double) m["true_peak_dbtp"];
                juce::String parts;
                if (const auto* list = v["channels"].getArray())
                    for (const auto& c : *list) parts << "\n        " << c["name"].toString() << " " << c["lufs"].toString() << " LUFS, low " << c["low_end_share_under_150hz"].toString() << "%";
                check (name + " is loud, clean and full", ! v.hasProperty ("error") && loud > -13.5 && loud < -6.0 && peak < 0.0, juce::JSON::toString (m, true).substring (0, 420) + parts);
            };
            const auto only = juce::SystemStats::getEnvironmentVariable ("SCATTAH_BEATS", "trap,drill,lofi,amapiano,phonk,house,toronto");
            juce::StringArray styles;
            styles.addTokens (only, ",", "");
            for (const auto& style : styles)
            {
                AudioEngine e (false);
                e.setSong (Song::makeDefault());
                e.dispatchPendingMessages();
                juce::String said;
                build (e, [&] (skah::LocalBrain& b) { b.send ("quick midi " + style + " beat"); }, said);
                const auto& s = e.getSong();
                int kits = 0;
                for (const auto& c : s.channels) kits += c.instrument == InstrumentKind::drummer ? 1 : 0;
                check (style + ": built with the Session Drummer, arranged", kits >= 4 && s.playlist.size() >= 12 && ! said.contains ("didn't go through"), juce::String (kits) + " parts, " + juce::String ((int) s.playlist.size()) + " clips" + (said.contains ("didn't go") ? said : juce::String()));
                judge (style, hear (e));
                log << "        " << said.fromLastOccurrenceOf ("I listened back", true, false).trim() << "\n";
                if (style == styles[0])
                {
                    // the desk: any part by its name
                    juce::String heard;
                    const auto ask = [&] (const juce::String& t) {
                        heard = {};
                        skah::Tools tools (e);
                        skah::LocalBrain::Callbacks c;
                        c.text = [&heard] (const juce::String& x) { heard << x << "\n"; };
                        skah::LocalBrain brain ([&tools] (const juce::String& n, const juce::var& in) { return tools.run (n, in); }, c);
                        brain.runImmediately = true;
                        brain.send (t);
                        e.stop();
                        e.dispatchPendingMessages();
                        log << "        \"" << t << "\" -> " << heard.trim().substring (0, 190).replace ("\n", " / ") << "\n";
                        return heard;
                    };
                    const auto at = [&e] (const juce::String& name) { for (const auto& c : e.getSong().channels) if (juce::String (c.name) == name) return c; return ChannelDef(); };
                    const auto kindBefore = at ("Piano").instrument;
                    ask ("change the piano to a santoor");
                    check ("another sound by name", e.getSong().channels.size() > 0 && at ("Santoor").instrument != kindBefore && heard.containsIgnoreCase ("santoor"), heard);
                    ask ("put reverb on the kazoo");
                    check ("what isn't there is said, and no beat is made of it", heard.contains ("I don't see that"), heard);
                    const auto bells = std::any_of (e.getSong().channels.begin(), e.getSong().channels.end(), [] (const ChannelDef& c) { return c.name == "Bells"; });
                    const juce::String part (bells ? "Bells" : "Santoor"); // (not every beat has bells)
                    if (! bells) { ask ("bells dry"); check ("a part that isn't there can't be dried", heard.contains ("I don't see that"), heard); }
                    ask ("put reverb on the " + part.toLowerCase());
                    check ("an effect by name", heard.contains ("Big Hall") && ! e.getSong().mixer[(std::size_t) at (part).mixerTrack].effects.empty(), heard);
                    ask (part.toLowerCase() + " dry");
                    check ("... and off", e.getSong().mixer[(std::size_t) at (part).mixerTrack].effects.empty(), heard);
                    ask ("pan the hats left 40");
                    check ("left and right", std::abs (at ("Hats").pan + 0.4f) < 0.02f, juce::String (at ("Hats").pan));
                    ask ("808 down 3 db");
                    check ("levels in dB", heard.contains ("down 3 dB"), heard);
                    ask ("show me choir sounds");
                    check ("what sounds there are", heard.containsIgnoreCase ("choir"), heard);
                    ask ("put rc-20 on the bells");
                    check ("a plugin by its name, not installed: the same job here", heard.contains ("Lo-Fi Tape"), heard);
                    ask ("use omnisphere for the bells");
                    check ("a synth by its name", heard.contains ("isn't installed on this Mac") && heard.contains ("on channel"), heard);
                    ask ("what is zenology");
                    check ("what a plugin is", heard.contains ("Roland"), heard);
                    ask ("do you have analog lab 5");
                    ask ("put valhalla vintage verb on the santoor");
                    ask ("make a nav and m huncho type trapwave beat");
                    check ("Nav and M Huncho", heard.contains ("Nav") && heard.contains ("M Huncho") && heard.contains ("wavey"), heard);
                    ask ("make a beat like Hotline Bling");
                    check ("a song and its artist are answered", heard.containsIgnoreCase ("drake") && heard.containsIgnoreCase ("hotline bling"), heard);
                }
                if (shotPrefix.isNotEmpty()) juce::File (shotPrefix + "-beat-" + style + ".lynx").replaceWithText (ProjectFile::toJson (s));
            }
            {
                const auto record = folder.getChildFile ("Old Record 88 bpm Am.wav");
                writeTestSong (record, 60.0 / 88.0 * 4.0 * 12.0, "{}", 0);
                AudioEngine e (false);
                e.setSong (Song::makeDefault());
                e.dispatchPendingMessages();
                const auto clip = skah::placeSampleOnPlaylist (e, record, true);
                juce::String said;
                build (e, [&] (skah::LocalBrain& b) { b.beatAround (clip, "trap", false); }, said);
                const auto& s = e.getSong();
                int flips = 0, beds = 0, under60 = 0;
                for (const auto& c : s.playlist)
                    if (c.kind == ClipKind::audio && c.channel >= 0) flips += s.channels[(std::size_t) c.channel].name == "Flip" ? 1 : 0, beds += s.channels[(std::size_t) c.channel].name == "Flip (verse)" ? 1 : 0;
                juce::ignoreUnused (under60);
                check ("a sample is flipped: chops in the hooks, a bed in the verses, the original quiet", flips >= 6 && beds >= 4 && s.playlist[(std::size_t) clip].muted, juce::String (flips) + " / " + juce::String (beds) + ", " + juce::String (s.bpm, 1) + " BPM\n" + said);
                judge ("the beat around the sample", hear (e));
                for (const auto& c : s.channels)
                    if (juce::String (c.name).startsWith ("Flip")) juce::File (juce::String (c.samplePath)).deleteFile();
            }
        }
        // ---- 3. the jobs, with the stand-in engine
        if (withEngine)
        {
            for (const auto& m : acegen::models (skah::MusicGen::quality()))
            {
                const auto f = skah::MusicGen::modelFolder().getChildFile (m.file);
                f.getParentDirectory().createDirectory();
                juce::FileOutputStream out (f);
                out.setPosition (m.bytes - 1);
                out.writeByte (0);
            }
            AudioEngine offline (false);
            offline.setSong (Song::makeDefault());
            offline.dispatchPendingMessages();
            const auto clips = offline.getSong().playlist.size();
            juce::Array<juce::File> made;
            juce::StringArray said;
            int done = 0;
            skah::MusicGen gen (offline, { [&] (const juce::String& t) { said.add (t); }, {}, {}, [&] (bool) { ++done; }, [&] (const juce::File& f) { made.add (f); } });
            const auto wait = [&] (int jobs) { for (int k = 0; k < 600 && done < jobs; ++k) pump (100); };
            acegen::SongRequest r;
            r.caption = "dark trapwave";
            r.takes = 2, r.seconds = 32.0, r.bpm = 120.0, r.exclude = "guitar", r.weirdness = 0.9;
            gen.create (r);
            gen.create ([&] { auto k = r; k.takes = 1; k.instrumental = true; k.title = "Second"; return k; }());
            check ("a second song waits in line", gen.running() && gen.waiting() == 1);
            wait (2);
            check ("two takes, then the waiting one: three songs in the library", made.size() == 3, said.joinIntoString (" / "));
            check ("the project is not touched", offline.getSong().playlist.size() == clips);
            if (made.size() == 3)
            {
                const auto a = skah::library::read (made[0]), b = skah::library::read (made[1]), c = skah::library::read (made[2]);
                check ("the takes are named and numbered", a.take == 1 && b.take == 2 && a.title == "Call Me Tonight" && c.title == "Second" && c.instrumental, a.title + ", " + b.title + ", " + c.title);
                acegen::EditRequest e;
                e.caption = a.styles.toStdString();
                e.lyrics = "[Chorus]\nNew words", e.bpm = 120.0;
                e.start = 8.3, e.end = 15.9;
                gen.edit (a.file, e, false, "[Verse 1]\nx\n\n[Chorus]\nNew words");
                e.start = a.seconds, e.end = a.seconds + 15.0;
                gen.edit (a.file, e, true, "[Verse 1]\nx\n\n[Verse 2]\nmore");
                gen.remix (a.file, [] { acegen::RemixRequest m; m.caption = "lo-fi jazz"; m.keepVocals = true; m.lyrics = "[Verse]\nx"; return m; }());
                wait (5);
                check ("the edit, the extension and the remix landed", made.size() == 6, said.joinIntoString (" / "));
                if (made.size() == 6)
                {
                    const auto load = [] (const juce::File& f) {
                        juce::WavAudioFormat wav;
                        std::unique_ptr<juce::AudioFormatReader> rd (wav.createReaderFor (f.createInputStream().release(), true));
                        juce::AudioBuffer<float> out (2, (int) rd->lengthInSamples);
                        rd->read (&out, 0, out.getNumSamples(), 0, true, true);
                        return out;
                    };
                    const auto was = load (made[0]), edit = load (made[3]), longer = load (made[4]);
                    float outside = 0.0f, inside = 0.0f, jump = 0.0f, before = 0.0f, step = 0.0f;
                    for (int k = 0; k < was.getNumSamples(); ++k)
                    {
                        const auto d = std::abs (was.getSample (0, k) - edit.getSample (0, k));
                        (k < 8 * 48000 || k >= 16 * 48000 ? outside : inside) = juce::jmax (k < 8 * 48000 || k >= 16 * 48000 ? outside : inside, d);
                        if (k < was.getNumSamples() - 4800) before = juce::jmax (before, std::abs (was.getSample (0, k) - longer.getSample (0, k)));
                    }
                    for (int k = 1; k < edit.getNumSamples(); ++k) jump = juce::jmax (jump, std::abs (edit.getSample (0, k) - edit.getSample (0, k - 1)));
                    for (int k = was.getNumSamples() - 9600; k < was.getNumSamples() + 9600; ++k) step = juce::jmax (step, std::abs (longer.getSample (0, k) - longer.getSample (0, k - 1)));
                    check ("outside the new part it is the same recording, sample for sample", edit.getNumSamples() == was.getNumSamples() && outside < 1.0e-6f, juce::String (outside, 8));
                    check ("the part is new, on whole bars", inside > 0.1f, juce::String (inside, 3));
                    check ("no click at the seams", jump < 0.15f && step < 0.15f, juce::String (jump, 3) + " / " + juce::String (step, 3));
                    check ("the extension is 15 s longer and starts as it did", std::abs (longer.getNumSamples() - was.getNumSamples() - 15 * 48000) < 48 && before < 1.0e-6f, juce::String (longer.getNumSamples() / 48000.0, 2));
                    const auto ei = skah::library::read (made[3]), li = skah::library::read (made[4]), ri = skah::library::read (made[5]);
                    check ("titles, words and where they come from", ei.title == "Call Me Tonight (Edit)" && li.title == "Call Me Tonight (Extended)" && ri.title == "Call Me Tonight (Remix)" && ei.parent == made[0].getFileName()
                                                                         && ei.lyrics.contains ("New words") && li.lyrics.contains ("more") && ri.styles == "lo-fi jazz", ei.title + " / " + li.title + " / " + ri.title);
                }
            }
            juce::String lyrics, problem;
            gen.writeLyrics (r, [&] (const juce::String& t, const juce::String& e) { lyrics = t, problem = e; });
            for (int k = 0; k < 100 && lyrics.isEmpty() && problem.isEmpty(); ++k) pump (100);
            check ("Write lyrics gives words to edit", lyrics.contains ("[Chorus]"), problem);
            gen.create (r);
            gen.create (r);
            pump (300);
            const auto before = made.size();
            gen.cancel();
            pump (1500);
            check ("Stop ends the song and forgets the line", ! gen.running() && gen.waiting() == 0 && made.size() == before);
            for (const auto& f : made) { f.withFileExtension (".json").deleteFile(); f.deleteFile(); }
        }
        return result;
    }
