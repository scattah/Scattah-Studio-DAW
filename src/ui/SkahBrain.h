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
    juce::String engine = "local"; // "local": Sk@H's own free, offline brain (ui/SkahLocal.h); "claude": the Claude API
    juce::String apiKey;
    juce::String model = "claude-sonnet-5-5";
    juce::String endpoint = "https://api.anthropic.com/v1/messages";

    static juce::File file();             // skah.json in Scattah Studio's settings folder (owner-only on macOS / Linux)
    static Settings load();
    void save() const;
};

// The models the panel offers: id and a short label
struct ModelChoice { const char* id; const char* label; };
const std::vector<ModelChoice>& modelChoices();

// Sk@H's instructions: who it is, how it produces, how Scattah Studio works, how to use its tools
juce::String systemPrompt();

class Brain final : private juce::Thread
{
public:
    using ToolRunner = std::function<juce::var (const juce::String& name, const juce::var& input)>; // message thread
    using Describer = std::function<juce::String (const juce::String& name, const juce::var& input)>;

    struct Callbacks
    {
        std::function<void (const juce::String&)> text;     // a piece of Sk@H's answer
        std::function<void (const juce::String&)> activity; // "Programming drums…"
        std::function<void (const juce::String&)> error;
        std::function<void()> finished;                     // the turn ended (also after an error or Stop)
    };

    Brain (ToolRunner, Describer, juce::var toolDefinitions, Callbacks);
    ~Brain() override;

    // Sends the person's message with `context` (a line about what they are looking at; may be empty).
    // Ignored while a turn is running.
    void send (const juce::String& message, const juce::String& context, const Settings&);
    void stop();         // ends the running turn after the current request
    void newChat();      // forgets the conversation
    bool busy() const noexcept { return isThreadRunning(); }

private:
    void run() override;
    juce::var request (const juce::var& body, juce::String& errorOut);
    void post (std::function<void()>);

    ToolRunner runTool;
    Describer describe;
    juce::var tools;
    Callbacks callbacks;
    Settings settings;
    std::mutex lock;
    juce::Array<juce::var> messages; // the conversation, in the API's shape
    std::atomic<bool> stopRequested { false };
    std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>> (true);
};
} // namespace lynx::skah
