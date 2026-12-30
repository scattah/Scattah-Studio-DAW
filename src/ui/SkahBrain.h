#pragma once

// Sk@H, Scattah Studio's built-in producer: the conversation with the model (Anthropic's Messages API) and the loop
// that lets it use its tools. The network work runs on a background thread; tools run on the message thread through
// `runTool`; every callback arrives on the message thread.

#include <juce_core/juce_core.h>
#include <juce_events/juce_events.h>
#include <atomic>
#include <functional>
#include <mutex>

namespace lynx::skah
{
struct Settings
{
    // "auto" (the default): Claude when a key is set, else the AI brain on this Mac when it's downloaded, else the quick
    // built-in rules; "mac": the AI brain on this Mac; "local": the quick built-in rules (ui/SkahLocal.h); "claude"
    juce::String engine = "auto";
    juce::String apiKey;
    juce::String model = "claude-sonnet-5-5";
    juce::String endpoint = "https://api.anthropic.com/v1/messages";
    bool speakAll = false;
    bool handsFree = false; // 0.7: "Hey Scattah" while Sk@H's window is open (saved) // Sk@H says every answer out loud (answers to spoken requests are always said)
    bool teach = false; // teach mode: Sk@H explains each step and how to do it by hand (saved)

    // (at run time, not saved) think with the AI brain on this computer (ui/SkahMind.h) instead of the Claude API
    bool onThisMac = false;
    juce::String localEndpoint, localKey;

    static juce::File file();             // skah.json in Scattah Studio's settings folder (owner-only on macOS / Linux)
    static Settings load();
    void save() const;
};

// The models the panel offers: id and a short label
struct ModelChoice { const char* id; const char* label; };
const std::vector<ModelChoice>& modelChoices();

// Sk@H's instructions: who it is, how it produces, how Scattah Studio works, how to use its tools
juce::String systemPrompt();
// The shorter instructions for the AI brain on this Mac (a small model on a laptop CPU: every word costs time)
juce::String localSystemPrompt();
// The tools the AI brain on this Mac gets (a subset: the prompt stays short)
juce::StringArray localToolNames();
// What teach mode adds to either prompt
juce::String teachPrompt();

class Brain final : private juce::Thread
{
public:
    using ToolRunner = std::function<juce::var (const juce::String& name, const juce::var& input)>; // message thread
    using Describer = std::function<juce::String (const juce::String& name, const juce::var& input)>;
    // A tool that finishes later (produce, analyze_mix): return true and call `done (result)` once (message thread)
    using AsyncToolRunner = std::function<bool (const juce::String& name, const juce::var& input, std::function<void (juce::var)> done)>;
    AsyncToolRunner asyncTool;

    struct Callbacks
    {
        std::function<void (const juce::String&)> text;     // a piece of Sk@H's answer
        std::function<void (const juce::String&)> activity; // "Programming drums…"
        std::function<void (const juce::String&)> error;
        std::function<void()> finished;                     // the turn ended (also after an error or Stop)
        // 0.7, the brain on this Mac: the answer as it's written (the whole text so far), before `text` gets it whole
        std::function<void (const juce::String&)> streaming;
    };

    Brain (ToolRunner, Describer, juce::var toolDefinitions, Callbacks);
    ~Brain() override;

    // Sends the person's message with `context` (a line about what they are looking at; may be empty).
    // Ignored while a turn is running.
    void send (const juce::String& message, const juce::String& context, const Settings&);
    void stop();         // ends the running turn after the current request
    void newChat();      // forgets the conversation
    // What the quick rules did for a message, so the AI brain knows it when it is asked next
    void remember (const juce::String& asked, const juce::String& answered);
    bool busy() const noexcept { return isThreadRunning(); }

private:
    void run() override;
    juce::var request (const juce::var& body, juce::String& errorOut);
    juce::var requestLocal (const juce::var& body, juce::String& errorOut);
    juce::var runOneTool (const juce::String& name, const juce::var& input, bool& exiting);
    void post (std::function<void()>);

    ToolRunner runTool;
    Describer describe;
    juce::var tools, localTools;
    Callbacks callbacks;
    Settings settings;
    std::mutex lock;
    juce::Array<juce::var> messages; // the conversation, in the API's shape
    std::atomic<bool> stopRequested { false };
    std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>> (true);
};
} // namespace lynx::skah
