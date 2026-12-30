#include "ui/SkahMind.h"

#include "core/Offline.h"
#include "core/Sha256.h"
#include "platform/Paths.h"

#include <mutex>

#if JUCE_MAC || JUCE_LINUX || JUCE_BSD
 #include <sys/stat.h>
 #include <unistd.h>
#endif

namespace lynx::skah
{
namespace
{
void onMessageThread (std::function<void()> f)
{
    if (juce::MessageManager::getInstanceWithoutCreating() != nullptr) juce::MessageManager::callAsync (std::move (f));
}

juce::File tierFile() { return LocalMind::modelFolder().getChildFile ("brain.txt"); }

bool hasModel (skahllm::Tier t)
{
    const auto& m = skahllm::model (t);
    return LocalMind::modelFolder().getChildFile (m.file).getSize() == m.bytes;
}

// GET / POST to the local server with this run's key; returns the HTTP status (0: no answer)
int http (const juce::String& url, const juce::String& key, const juce::String& postJson, juce::String& reply, int timeoutMs)
{
    juce::URL u (url);
    if (postJson.isNotEmpty()) u = u.withPOSTData (postJson);
    int status = 0;
    auto options = juce::URL::InputStreamOptions (postJson.isNotEmpty() ? juce::URL::ParameterHandling::inPostData : juce::URL::ParameterHandling::inAddress)
                       .withExtraHeaders ("Authorization: Bearer " + key + "\r\ncontent-type: application/json")
                       .withConnectionTimeoutMs (timeoutMs)
                       .withStatusCode (&status);
    auto stream = u.createInputStream (options);
    reply = stream != nullptr ? stream->readEntireStreamAsString() : juce::String();
    return status;
}
} // namespace

struct LocalMind::Impl
{
    std::mutex lock;
    juce::String phase;
    std::atomic<bool> cancelled { false };
    std::atomic<bool> working { false };
    std::unique_ptr<juce::ChildProcess> server;
    juce::File runFolder;   // the key file, the stop file, the log (owner-only)
    int port = 0;
    juce::String secret;
    std::vector<std::function<void (bool, juce::String)>> waiting;
};

LocalMind& LocalMind::get()
{
    static LocalMind mind;
    return mind;
}

LocalMind::LocalMind() : impl (std::make_unique<Impl>()) {}
LocalMind::~LocalMind() { shutdown(); }

juce::File LocalMind::programFolder()
{
    const auto env = juce::SystemStats::getEnvironmentVariable ("SCATTAH_LLM_DIR", {});
    if (env.isNotEmpty() && juce::File::isAbsolutePath (env)) return juce::File (env);
    const auto exe = juce::File::getSpecialLocation (juce::File::currentExecutableFile);
   #if JUCE_MAC
    return exe.getParentDirectory().getSiblingFile ("Helpers").getChildFile ("llm");
   #else
    return exe.getParentDirectory().getChildFile ("llm");
   #endif
}

static juce::File serverProgram()
{
   #if JUCE_WINDOWS
    return LocalMind::programFolder().getChildFile ("llama-server.exe");
   #else
    return LocalMind::programFolder().getChildFile ("llama-server");
   #endif
}

bool LocalMind::programPresent() { return serverProgram().existsAsFile(); }

juce::File LocalMind::modelFolder()
{
    if (const auto env = juce::SystemStats::getEnvironmentVariable ("SCATTAH_LLM_MODELS", {}); env.isNotEmpty() && juce::File::isAbsolutePath (env))
        return juce::File (env);
    return platform::settingsFile ("models").getChildFile ("skah-brain");
}

skahllm::Tier LocalMind::tier()
{
    const auto saved = tierFile().loadFileAsString().trim();
    if (saved.isNotEmpty()) return skahllm::tierFromId (saved);
    // nothing picked: a model already downloaded, or the default for this Mac's memory
    if (hasModel (skahllm::Tier::smart)) return skahllm::Tier::smart;
    if (hasModel (skahllm::Tier::standard)) return skahllm::Tier::standard;
    if (hasModel (skahllm::Tier::fast)) return skahllm::Tier::fast;
    return skahllm::defaultTier (juce::SystemStats::getMemorySizeInMegabytes());
}

void LocalMind::setTier (skahllm::Tier t)
{
    if (t == tier() && tierFile().existsAsFile()) return;
    modelFolder().createDirectory();
    tierFile().replaceWithText (skahllm::tierId (t));
    get().shutdown(); // (the next message starts the other model)
}

bool LocalMind::installed() { return hasModel (tier()); }

juce::String LocalMind::about()
{
    const auto t = tier();
    const auto& m = skahllm::model (t);
    if (! programPresent()) return "Sk@H's AI brain isn't in this build of Scattah Studio (it comes with the Mac app).";
    if (installed()) return juce::String ("Sk@H's AI brain: ") + skahllm::tierName (t) + ", installed. It runs on this Mac, free, with no internet.";
    return juce::String ("Sk@H's AI brain: ") + skahllm::tierName (t) + ", not downloaded yet (" + juce::String ((double) m.bytes / 1.0e9, 1)
           + " GB, once). Until then Sk@H uses its quick built-in rules.";
}

juce::String LocalMind::consentText()
{
    const auto t = tier();
    const auto& m = skahllm::model (t);
    return juce::String ("Sk@H's brain is built on Qwen3.5, an open model (Apache-2.0 license, by the Qwen team at Alibaba), run by llama.cpp (MIT). It isn't "
                         "part of the Scattah Studio download: it's downloaded once (")
           + juce::String ((double) m.bytes / 1.0e9, 1) + " GB, from Hugging Face) and kept in\n" + modelFolder().getFullPathName()
           + "\n\nAfter that Sk@H thinks on this Mac: free, with no account, no key and no internet, and nothing you type leaves your computer. "
             "It understands plain requests, plans songs, uses every tool and explains what it does. On an Intel Mac an answer takes a few "
             "seconds to a minute (the very first one longer).";
}

juce::String LocalMind::status() const
{
    const std::lock_guard<std::mutex> l (impl->lock);
    return impl->phase;
}

juce::String LocalMind::endpoint() const { return "http://127.0.0.1:" + juce::String (impl->port) + "/v1/chat/completions"; }
juce::String LocalMind::key() const { return impl->secret; }

void LocalMind::cancel() { impl->cancelled = true; }

void LocalMind::download (std::function<void (bool, juce::String)> done)
{
    if (impl->working.exchange (true))
    {
        if (done) done (false, "Sk@H's brain is already downloading");
        return;
    }
    if (offline::enabled())
    {
        impl->working = false;
        if (done) done (false, "Scattah Studio is in offline mode, so Sk@H's brain isn't downloaded");
        return;
    }
    impl->cancelled = false;
    st = State::downloading;
    prog = 0.0;
    const auto m = skahllm::model (tier());
    juce::Thread::launch ([this, m, done] {
        juce::String error;
        const auto target = modelFolder().getChildFile (m.file);
        target.getParentDirectory().createDirectory();
        const auto part = target.withFileExtension ("part");
        part.deleteFile();
        {
            juce::WebInputStream web (juce::URL (skahllm::modelUrl (m)), false);
            web.withConnectionTimeout (20000).withNumRedirectsToFollow (8);
            if (! web.connect (nullptr) || web.getStatusCode() != 200)
                error = web.getStatusCode() > 0 ? "the download failed (HTTP " + juce::String (web.getStatusCode()) + ")" : juce::String ("there's no internet connection for the download");
            else
            {
                Sha256Stream hash;
                juce::FileOutputStream out (part);
                if (! out.openedOk()) error = "can't write " + part.getFullPathName();
                juce::HeapBlock<char> buf (1 << 16);
                std::int64_t got = 0;
                while (error.isEmpty() && ! web.isExhausted())
                {
                    if (impl->cancelled) { error = "the download was stopped"; break; }
                    const auto n = web.read (buf, 1 << 16);
                    if (n < 0 || (n == 0 && web.isError())) { error = "the connection was lost during the download"; break; }
                    if (n == 0) continue;
                    if (! out.write (buf, (std::size_t) n)) { error = "can't write " + part.getFullPathName() + " (is the disk full?)"; break; }
                    hash.update (reinterpret_cast<const std::uint8_t*> (buf.get()), (std::size_t) n);
                    got += n;
                    if (got > m.bytes) { error = "the downloaded model is not the expected file"; break; }
                    prog = (double) got / (double) m.bytes;
                    const std::lock_guard<std::mutex> l (impl->lock);
                    impl->phase = "Downloading Sk@H's brain: " + juce::String ((double) got / 1.0e9, 2) + " of " + juce::String ((double) m.bytes / 1.0e9, 1) + " GB";
                }
                out.flush();
                if (error.isEmpty() && (got != m.bytes || hash.hex() != m.sha256)) error = "the downloaded model failed its checksum, so it was not used";
            }
        }
        if (error.isEmpty() && ! part.moveFileTo (target)) error = "can't write " + target.getFullPathName();
        if (error.isNotEmpty()) part.deleteFile();
        {
            const std::lock_guard<std::mutex> l (impl->lock);
            impl->phase = {};
        }
        st = State::off;
        impl->working = false;
        onMessageThread ([done, error] { if (done) done (error.isEmpty(), error); });
    });
}

void LocalMind::whenReady (std::function<void (bool, juce::String)> then)
{
    if (st == State::ready && impl->server != nullptr && impl->server->isRunning())
    {
        if (then) then (true, {});
        return;
    }
    if (! available())
    {
        if (then) then (false, programPresent() ? "Sk@H's brain isn't downloaded yet" : "Sk@H's brain isn't in this build");
        return;
    }
    {
        const std::lock_guard<std::mutex> l (impl->lock);
        impl->waiting.push_back (std::move (then));
        if (st == State::starting) return;
    }
    shutdown();
    st = State::starting;
    {
        const std::lock_guard<std::mutex> l (impl->lock);
        impl->phase = "Waking up Sk@H's brain...";
    }

    // the run's folder: the key (never on the command line), the stop file, the log
    auto folder = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("skah-brain-" + juce::Uuid().toString().substring (0, 12));
    folder.createDirectory();
   #if JUCE_MAC || JUCE_LINUX || JUCE_BSD
    ::chmod (folder.getFullPathName().toRawUTF8(), 0700);
   #endif
    juce::String secret;
    for (int i = 0; i < 4; ++i) secret << juce::String::toHexString (juce::Random::getSystemRandom().nextInt64());
    const auto keyFile = folder.getChildFile ("key");
    // (0.9: exactly the key. JUCE's replaceWithText writes Windows line ends unless told not to, and the server read the key
    // with a carriage return at its end: every question was refused with "Invalid API Key")
    keyFile.replaceWithText (secret, false, false, "\n");
   #if JUCE_MAC || JUCE_LINUX || JUCE_BSD
    ::chmod (keyFile.getFullPathName().toRawUTF8(), 0600);
   #endif

    int port = 0;
    {
        juce::StreamingSocket probe;
        if (probe.createListener (0, "127.0.0.1")) port = probe.getBoundPort();
        probe.close();
    }
    if (port <= 0) port = 38000 + juce::Random::getSystemRandom().nextInt (2000);

    const auto cache = modelFolder().getChildFile ("cache");
    cache.createDirectory();
    const int cores = juce::SystemStats::getNumPhysicalCpus();
    const int threads = cores >= 4 ? cores - 1 : juce::jmax (1, cores); // (one core stays free for the audio)
    const auto modelFile = modelFolder().getChildFile (skahllm::model (tier()).file);

    // sh watches Scattah Studio and the stop file, and ends the server when either goes
    juce::StringArray cmd { "/bin/sh", "-c",
                            "app=$1; stop=$2; log=$3; shift 3; "
                            "if [ -x /usr/bin/nice ]; then /usr/bin/nice -n 5 \"$@\" >\"$log\" 2>&1 & else \"$@\" >\"$log\" 2>&1 & fi; srv=$!; "
                            "while kill -0 \"$app\" 2>/dev/null && kill -0 \"$srv\" 2>/dev/null && [ ! -e \"$stop\" ]; do sleep 1; done; "
                            "kill \"$srv\" 2>/dev/null; sleep 2; kill -9 \"$srv\" 2>/dev/null; wait \"$srv\" 2>/dev/null",
                            "skah-brain" };
   #if JUCE_MAC || JUCE_LINUX || JUCE_BSD
    cmd.add (juce::String ((int) ::getpid()));
   #else
    cmd.add ("0");
   #endif
    cmd.add (folder.getChildFile ("stop").getFullPathName());
    cmd.add (folder.getChildFile ("log").getFullPathName());
    cmd.add (serverProgram().getFullPathName());
    cmd.addArray (skahllm::serverArgs (modelFile, port, keyFile, cache, threads, 16384));

    auto process = std::make_unique<juce::ChildProcess>();
    if (! process->start (cmd, 0))
    {
        st = State::failed;
        folder.deleteRecursively();
        std::vector<std::function<void (bool, juce::String)>> w;
        {
            const std::lock_guard<std::mutex> l (impl->lock);
            w.swap (impl->waiting);
            impl->phase = {};
        }
        for (auto& f : w) if (f) f (false, "Sk@H's brain couldn't start");
        return;
    }
    {
        const std::lock_guard<std::mutex> l (impl->lock);
        impl->server = std::move (process);
        impl->runFolder = folder;
        impl->port = port;
        impl->secret = secret;
    }

    juce::Thread::launch ([this, port, secret, folder] {
        juce::String error;
        const auto health = "http://127.0.0.1:" + juce::String (port) + "/health";
        const auto started = juce::Time::getMillisecondCounterHiRes();
        for (;;)
        {
            juce::Thread::sleep (500);
            {
                const std::lock_guard<std::mutex> l (impl->lock);
                if (impl->server == nullptr || impl->runFolder != folder) return; // (shut down meanwhile)
                if (! impl->server->isRunning())
                {
                    const auto log = juce::StringArray::fromLines (folder.getChildFile ("log").loadFileAsString());
                    juce::String last;
                    for (int i = log.size(); --i >= 0 && last.isEmpty();)
                        if (log[i].trim().isNotEmpty()) last = log[i].trim();
                    error = "Sk@H's brain stopped while starting" + (last.isNotEmpty() ? ": " + last.substring (0, 200) : juce::String());
                    break;
                }
            }
            juce::String reply;
            if (http (health, secret, {}, reply, 2000) == 200) break;
            if (juce::Time::getMillisecondCounterHiRes() - started > 240000.0) { error = "Sk@H's brain took too long to start"; break; }
        }
        st = error.isEmpty() ? State::ready : State::failed;
        std::vector<std::function<void (bool, juce::String)>> w;
        {
            const std::lock_guard<std::mutex> l (impl->lock);
            w.swap (impl->waiting);
            impl->phase = {};
        }
        if (error.isNotEmpty()) shutdown();
        onMessageThread ([w, error] { for (auto& f : w) if (f) f (error.isEmpty(), error); });
    });
}

void LocalMind::warmUp (const juce::var& chatBody)
{
    if (st != State::ready) return;
    auto body = chatBody.clone();
    if (auto* o = body.getDynamicObject()) o->setProperty ("max_tokens", 1);
    const auto json = juce::JSON::toString (body, true);
    const auto url = endpoint(), k = key();
    const auto base = url.upToLastOccurrenceOf ("/v1/", false, false);
    // the saved prompt is named after the instructions, the tools and the model: any change makes a new one
    const auto name = "warm-" + juce::String::toHexString ((juce::int64) (json + skahllm::model (tier()).file).hashCode64()) + ".bin";
    const auto folder = modelFolder().getChildFile ("cache");
    juce::Thread::launch ([url, k, json, base, name, folder] {
        juce::String reply;
        const auto slotFile = [&name] {
            auto* o = new juce::DynamicObject();
            o->setProperty ("filename", name);
            return juce::JSON::toString (juce::var (o));
        };
        if (folder.getChildFile (name).existsAsFile() && http (base + "/slots/0?action=restore", k, slotFile(), reply, 120000) == 200)
            return; // (restored: the next answer starts from it)
        http (url, k, json, reply, 900000);
        // keep this one, drop the older ones
        for (const auto& f : folder.findChildFiles (juce::File::findFiles, false, "warm-*.bin"))
            if (f.getFileName() != name) f.deleteFile();
        http (base + "/slots/0?action=save", k, slotFile(), reply, 120000);
    });
}

void LocalMind::shutdown()
{
    std::unique_ptr<juce::ChildProcess> process;
    juce::File folder;
    {
        const std::lock_guard<std::mutex> l (impl->lock);
        process = std::move (impl->server);
        folder = impl->runFolder;
        impl->runFolder = juce::File();
        impl->port = 0;
        impl->secret = {};
    }
    if (folder != juce::File())
    {
        folder.getChildFile ("stop").create(); // (the watcher ends the server within a second)
        if (process != nullptr) process->waitForProcessToFinish (5000);
        folder.deleteRecursively();
    }
    if (st == State::ready || st == State::starting) st = State::off;
}
} // namespace lynx::skah
