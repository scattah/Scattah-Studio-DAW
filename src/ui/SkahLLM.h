#pragma once

// Sk@H's AI brain on the person's own computer (Scattah Studio 0.6): an open language model (Qwen3.5, Apache-2.0)
// run by llama.cpp's llama-server (MIT) on this Mac, with no account, no key and no internet after the one download.
// Here: the models Sk@H can think with (pinned files with their sizes and SHA-256), and the conversion between the
// conversation's shape (Anthropic's Messages API, the one Brain keeps) and the OpenAI chat format llama-server speaks,
// so one tool loop drives both brains. No GUI: tested on its own.

#include <juce_core/juce_core.h>
#include <map>

namespace lynx::skahllm
{
// How big a brain: standard runs on any Mac with 8 GB; smart is the bigger model (16 GB or more), slower and better;
// fast is the small one, for older or busy Macs (quicker answers, simpler understanding).
enum class Tier { standard, smart, fast };

struct ModelFile
{
    const char* file;
    const char* repo;
    const char* revision;
    std::int64_t bytes;
    const char* sha256;
};

const ModelFile& model (Tier);
const char* tierId (Tier);            // "standard" / "smart"
const char* tierName (Tier);          // "Standard (4B)" / "Smart (9B)"
Tier tierFromId (const juce::String&);
Tier defaultTier (int ramMegabytes);  // standard (fast under 6 GB); smart only when picked
juce::String modelUrl (const ModelFile&);

// The request body for llama-server's /v1/chat/completions from the Messages-API shapes: `system` (text),
// `tools` (the Anthropic tool definitions: name, description, input_schema) and `messages` (user / assistant turns
// whose content is a string or an array of text / tool_use / tool_result blocks).
juce::var chatRequest (const juce::String& system, const juce::var& tools, const juce::Array<juce::var>& messages, int maxTokens);

// llama-server's reply as a Messages-API reply: { content: [text / tool_use blocks], stop_reason: "tool_use" or
// "end_turn" }. Thinking (<think>...</think>) is dropped. A tool call the model wrote as text (<tool_call>{...}
// </tool_call>, as Qwen's template does when the server's parser missed it) becomes a tool_use block too.
juce::var messagesReply (const juce::var& chatReply);

// llama-server's streamed reply (server-sent events, "data: {...}" lines) put back together as it arrives
class StreamReader
{
public:
    void feed (const char* bytes, std::size_t size); // any piece of the stream (lines are cut on bytes: UTF-8 stays whole)
    bool finished() const noexcept { return done; }
    juce::String visible() const;                 // the words so far, up to any markup (thinking, tool calls)
    juce::var reply() const;                      // the whole reply as messagesReply makes it
private:
    std::string pending;
    juce::String content, finish;
    std::map<int, std::pair<juce::String, juce::String>> calls;
    std::map<int, juce::String> ids;
    bool done = false;
};

// Only the tools named (in their order in `tools`), for a small model's shorter prompt
juce::var onlyTools (const juce::var& tools, const juce::StringArray& names);

// The command line arguments for llama-server (after the program), for `threads` CPU threads
juce::StringArray serverArgs (const juce::File& model, int port, const juce::File& keyFile, const juce::File& cacheFolder, int threads, int contextTokens);
} // namespace lynx::skahllm
