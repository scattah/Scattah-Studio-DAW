    // Scattah Studio 1.4, Sk@H Pro: what is sent and read (always), the arranged flip, and with SCATTAH_PRO_URL at a stand-in
    // service (tools: any server that speaks ACE-Step's chat-completions API) every job end to end. --skahprotest <report>
    juce::String skahProCheck (juce::String& log)
    {
        using namespace lynx;
        namespace pro = lynx::skah::pro;
        juce::String result = "OK";
        auto check = [&] (const juce::String& what, bool ok, const juce::String& detail = {}) {
            log << (ok ? "ok   " : "FAIL ") << what << (detail.isNotEmpty() ? ": " + detail : juce::String()) << "\n";
            if (! ok) result = "FAIL";
        };
        // the plan of a beat
        for (int bars : { 4, 12, 16, 24, 32, 48, 71, 96 })
        {
            int sum = 0;
            juce::StringArray names;
            for (const auto& p : flip::beatPlan (bars, 3)) sum += p.bars, names.add (juce::String (p.name) + " " + juce::String (p.bars));
            check ("a beat of " + juce::String (bars) + " bars adds up", sum == bars, names.joinIntoString (", "));
        }
        juce::AudioBuffer<float> loop (1, 48000 * 8); // 4 bars at 120
        for (int i = 0; i < loop.getNumSamples(); ++i)
        {
            const auto t = i / 48000.0, p = std::fmod (t, 0.5);
            loop.setSample (0, i, (float) (0.5 * std::exp (-p * 6.0) * std::sin (2.0 * juce::MathConstants<double>::pi * (220.0 + 55.0 * (int) (t / 0.5)) * t)));
        }
        const flip::Source src { loop.getReadPointer (0), nullptr, loop.getNumSamples(), 48000.0, 120.0, 0.0 };
        const auto a1 = flip::arrangeBeat (src, 120.0, 32, 5), a2 = flip::arrangeBeat (src, 120.0, 32, 5);
        check ("the arranged flip has its length", a1.left.size() == (std::size_t) 32 * 96000, juce::String ((juce::int64) a1.left.size()));
        check ("... and is the same for a seed", a1.left == a2.left);
        float peak = 0;
        for (auto v : a1.left) peak = juce::jmax (peak, std::abs (v));
        check ("... and sounds, without clipping", peak > 0.05f && peak <= 1.2f, juce::String (peak, 2));
        {
            // it isn't the loop over and over: the hook differs from the plain sample
            double same = 0, all = 0;
            for (int i = 0; i < 48000 * 6; ++i) { const auto x = a1.left[(std::size_t) (4 * 96000 + i)]; same += x * loop.getSample (0, i); all += x * x; }
            check ("... and the hook is a flip, not the loop", all > 0 && std::abs (same) / all < 0.9, juce::String (same / juce::jmax (1.0e-9, all), 2));
        }
        // the request and the answer
        pro::Request q;
        q.prompt = "dark <drill>";
        q.instrumental = true;
        q.seconds = 60;
        q.bpm = 142;
        q.key = "C minor";
        const auto v = juce::JSON::parse (pro::body (q, "m"));
        check ("the request says the style, the tempo and the key", v["messages"][0]["content"].toString().contains ("dark (drill)") && (int) v["audio_config"]["bpm"] == 142 && v["audio_config"]["key_scale"] == "C minor" && (bool) v["audio_config"]["instrumental"]);
        check ("wild picks more freely", (double) juce::JSON::parse ([&] { q.wild = 0.95; return pro::body (q, "m"); }())["temperature"] > 1.0);
        check ("the largest model is taken", pro::pickModel (juce::JSON::parse (R"({"data":[{"id":"a/acestep-v15-turbo"},{"id":"a/acestep-v15-xl-turbo"},{"id":"other"}]})")) == "a/acestep-v15-xl-turbo");
        pro::Answer bad;
        pro::read (R"({"detail":"Invalid API key"})", bad);
        check ("a refusal is read", bad.error == "Invalid API key" && pro::problem (401, {}).contains ("key"));

        if (juce::SystemStats::getEnvironmentVariable ("SCATTAH_PRO_URL", {}).isEmpty()) return result;
        const auto pump = [] (int ms, const std::function<bool()>& until) {
           #if JUCE_LINUX
            for (const auto end = juce::Time::getMillisecondCounter() + (juce::uint32) ms; juce::Time::getMillisecondCounter() < end && ! until(); juce::Thread::sleep (2))
                while (juce::detail::dispatchNextMessageOnSystemQueue (true)) {}
           #else
            juce::ignoreUnused (ms, until);
           #endif
        };
        pro::Settings s;
        s.on = true;
        s.key = "wrong";
        s.save();
        AudioEngine engine (false);
        engine.setSong (Song::makeDefault());
        engine.dispatchPendingMessages();
        juce::String said, statuses;
        bool finished = false, good = false;
        std::vector<juce::File> landed;
        skah::MusicGen gen (engine, { [&] (const juce::String& t) { said << t << "\n"; }, [] (const juce::String&) {}, [&] (const juce::String& t) { statuses << t << " | "; },
                                      [&] (bool ok) { finished = true; good = ok; }, [&] (const juce::File& f) { landed.push_back (f); } });
        const auto go = [&] (const juce::String& what, const std::function<void()>& start, bool wantGood) {
            said = {}; statuses = {}; finished = good = false; landed.clear();
            start();
            pump (90000, [&] { return finished && ! gen.running(); });
            check (what, finished && good == wantGood, said.replace ("\n", " / ").substring (0, 420));
        };
        const auto audioClips = [&] { int n = 0; for (const auto& c : engine.getSong().playlist) n += c.kind == ClipKind::audio && ! c.muted; return n; };
        acegen::SongRequest song;
        song.caption = "dark drill";
        song.instrumental = true;
        song.seconds = 20;
        go ("a wrong key is told plainly", [&] { gen.song (song); }, false);
        check ("... with where to get one", said.contains ("acemusic.ai"));
        s.key = "good";
        s.save();
        go ("a beat from words", [&] { gen.song (song); }, true);
        check ("... is on the Playlist", audioClips() == 1);
        // a sample
        const auto wavFile = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("skahpro-loop.wav");
        {
            wavFile.deleteFile();
            juce::WavAudioFormat wav;
            std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (new juce::FileOutputStream (wavFile), 48000.0, 1, 16, {}, 0));
            w->writeFromAudioSampleBuffer (loop, 0, loop.getNumSamples());
        }
        const auto clip = skah::placeSampleOnPlaylist (engine, wavFile, false);
        check ("the sample is on the Playlist", clip >= 0);
        acegen::SampleSongRequest flipIt;
        flipIt.caption = "UK drill, dark";
        flipIt.instrumental = true;
        flipIt.seconds = 40;
        go ("a sample flipped into a beat", [&] { gen.sampleToSong (clip, flipIt, false); }, true);
        check ("... the sample's own clip is quiet", engine.getSong().playlist[(std::size_t) clip].muted);
        check ("... two takes were compared", statuses.contains ("take 1 of 2") && statuses.contains ("take 2 of 2"));
        const auto voice = skah::placeSampleOnPlaylist (engine, wavFile, false);
        flipIt.acapella = true;
        go ("a beat for an acapella", [&] { gen.sampleToSong (voice, flipIt, false); }, true);
        check ("... the voice still plays", ! engine.getSong().playlist[(std::size_t) voice].muted);
        const auto& last = engine.getSong().playlist.back();
        check ("... and the beat starts with it", last.kind == ClipKind::audio && last.start == engine.getSong().playlist[(std::size_t) voice].start);
        acegen::RemixRequest remix;
        remix.caption = "jazz";
        go ("a remix", [&] { gen.remixClip (voice, remix); }, true);
        song.takes = 2;
        go ("two songs for the library", [&] { gen.create (song); }, true);
        check ("... both landed", landed.size() == 2, juce::String ((int) landed.size()));
        if (! landed.empty())
        {
            const auto from = landed.front();
            acegen::EditRequest e;
            e.caption = "drill";
            e.start = 8;
            e.end = 12;
            go ("a part made again", [&] { gen.edit (from, e, false, {}); }, true);
            e.start = 20;
            e.end = 28;
            go ("a song made longer", [&] { gen.edit (from, e, true, {}); }, true);
            check ("... and it is longer", ! landed.empty() && skah::library::read (landed.back()).seconds > 26.0, landed.empty() ? juce::String() : juce::String (skah::library::read (landed.back()).seconds, 1));
        }
        song.caption = "busy";
        song.takes = 1;
        go ("a full service is waited for", [&] { gen.song (song); }, true);
        // stopped half way
        finished = false;
        gen.song (song);
        pump (1200, [] { return false; });
        gen.cancel();
        pump (20000, [&] { return finished && ! gen.running(); });
        check ("cancel stops it", finished && ! gen.running());
        s.on = false;
        s.save();
        check ("off: nothing goes online", ! pro::ready());
        return result;
    }
