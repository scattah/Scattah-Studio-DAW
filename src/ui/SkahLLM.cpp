#include "ui/SkahLLM.h"

namespace lynx::skahllm
{
namespace
{
juce::var obj (std::initializer_list<std::pair<const char*, juce::var>> fields)
{
    auto* o = new juce::DynamicObject();
    for (const auto& [k, v] : fields) o->setProperty (k, v);
    return juce::var (o);
}

// (Hugging Face, unsloth's GGUF builds of Qwen3.5, Apache-2.0; pinned to a revision, checked by size and SHA-256)
const ModelFile standardModel { "Qwen3.5-4B-Q4_K_M.gguf", "unsloth/Qwen3.5-4B-GGUF", "e87f176479d0855a907a41277aca2f8ee7a09523",
                                2740937888LL, "00fe7986ff5f6b463e62455821146049db6f9313603938a70800d1fb69ef11a4" };
const ModelFile smartModel { "Qwen3.5-9B-Q4_K_M.gguf", "unsloth/Qwen3.5-9B-GGUF", "3885219b6810b007914f3a7950a8d1b469d598a5",
                             5680522464LL, "03b74727a860a56338e042c4420bb3f04b2fec5734175f4cb9fa853daf52b7e8" };

juce::String textOf (const juce::var& content)
{
    if (content.isString()) return content.toString();
    juce::StringArray parts;
    if (const auto* blocks = content.getArray())
        for (const auto& b : *blocks)
            if (b["type"].toString() == "text") parts.add (b["text"].toString());
    return parts.joinIntoString ("\n");
}

juce::String withoutThinking (juce::String t)
{
    for (;;)
    {
        const auto a = t.indexOf ("<think>");
        if (a < 0) break;
        const auto b = t.indexOf (a, "</think>");
        t = b < 0 ? t.substring (0, a) : t.substring (0, a) + t.substring (b + 8);
    }
    // (a reply that starts inside the thinking: the template opened <think> in the prompt)
    if (const auto b = t.indexOf ("</think>"); b >= 0) t = t.substring (b + 8);
    return t.trim();
}

int idCounter = 0;
juce::String newId() { return "call_" + juce::String (++idCounter) + "_" + juce::String::toHexString (juce::Random::getSystemRandom().nextInt()); }

juce::var toolUse (const juce::String& id, const juce::String& name, juce::var input)
{
    if (! input.isObject()) input = juce::var (new juce::DynamicObject());
    return obj ({ { "type", "tool_use" }, { "id", id.isNotEmpty() ? id : newId() }, { "name", name }, { "input", input } });
}
} // namespace

const ModelFile& model (Tier t) { return t == Tier::smart ? smartModel : standardModel; }
const char* tierId (Tier t) { return t == Tier::smart ? "smart" : "standard"; }
const char* tierName (Tier t) { return t == Tier::smart ? "Smart (Qwen3.5 9B)" : "Standard (Qwen3.5 4B)"; }
Tier tierFromId (const juce::String& id) { return id.trim().equalsIgnoreCase ("smart") ? Tier::smart : Tier::standard; }
Tier defaultTier (int ramMegabytes) { return ramMegabytes >= 15 * 1024 ? Tier::smart : Tier::standard; }

juce::String modelUrl (const ModelFile& m)
{
    return "https://huggingface.co/" + juce::String (m.repo) + "/resolve/" + m.revision + "/" + m.file;
}

juce::var chatRequest (const juce::String& system, const juce::var& tools, const juce::Array<juce::var>& messages, int maxTokens)
{
    juce::Array<juce::var> out;
    out.add (obj ({ { "role", "system" }, { "content", system } }));
    for (const auto& m : messages)
    {
        const auto role = m["role"].toString();
        const auto content = m["content"];
        if (role == "user")
        {
            if (content.isString()) { out.add (obj ({ { "role", "user" }, { "content", content } })); continue; }
            juce::StringArray texts;
            if (const auto* blocks = content.getArray())
                for (const auto& b : *blocks)
                {
                    const auto type = b["type"].toString();
                    if (type == "tool_result")
                    {
                        auto c = b["content"];
                        out.add (obj ({ { "role", "tool" }, { "tool_call_id", b["tool_use_id"] },
                                        { "content", c.isString() ? c.toString() : textOf (c) } }));
                    }
                    else if (type == "text") texts.add (b["text"].toString());
                }
            if (! texts.isEmpty()) out.add (obj ({ { "role", "user" }, { "content", texts.joinIntoString ("\n") } }));
        }
        else if (role == "assistant")
        {
            juce::Array<juce::var> calls;
            if (const auto* blocks = content.getArray())
                for (const auto& b : *blocks)
                    if (b["type"].toString() == "tool_use")
                        calls.add (obj ({ { "id", b["id"] }, { "type", "function" },
                                          { "function", obj ({ { "name", b["name"] }, { "arguments", juce::JSON::toString (b["input"], true) } }) } }));
            auto msg = obj ({ { "role", "assistant" }, { "content", textOf (content) } });
            if (! calls.isEmpty()) msg.getDynamicObject()->setProperty ("tool_calls", calls);
            out.add (msg);
        }
    }
    juce::Array<juce::var> fns;
    if (const auto* list = tools.getArray())
        for (const auto& t : *list)
            fns.add (obj ({ { "type", "function" },
                            { "function", obj ({ { "name", t["name"] }, { "description", t["description"] }, { "parameters", t["input_schema"] } }) } }));
    auto body = obj ({ { "messages", out }, { "max_tokens", maxTokens }, { "stream", false },
                       // (Qwen's advice for its instruct mode, a little cooler for tool calls)
                       { "temperature", 0.6 }, { "top_p", 0.9 }, { "top_k", 20 }, { "min_p", 0.0 }, { "cache_prompt", true } });
    if (! fns.isEmpty())
    {
        body.getDynamicObject()->setProperty ("tools", fns);
        body.getDynamicObject()->setProperty ("tool_choice", "auto");
        body.getDynamicObject()->setProperty ("parallel_tool_calls", true);
    }
    return body;
}

juce::var messagesReply (const juce::var& chatReply)
{
    const auto message = chatReply["choices"][0]["message"];
    juce::Array<juce::var> content;
    auto text = withoutThinking (message["content"].toString());

    // tool calls written as text: <tool_call>{"name": ..., "arguments": {...}}</tool_call>
    juce::Array<juce::var> textCalls;
    for (;;)
    {
        const auto a = text.indexOf ("<tool_call>");
        if (a < 0) break;
        const auto b = text.indexOf (a, "</tool_call>");
        const auto inner = text.substring (a + 11, b < 0 ? text.length() : b).trim();
        const auto call = juce::JSON::parse (inner);
        if (call.isObject() && call["name"].toString().isNotEmpty())
        {
            auto args = call["arguments"];
            if (args.isString()) args = juce::JSON::parse (args.toString());
            textCalls.add (toolUse ({}, call["name"].toString(), args));
        }
        text = (text.substring (0, a) + (b < 0 ? juce::String() : text.substring (b + 12))).trim();
    }
    if (text.isNotEmpty()) content.add (obj ({ { "type", "text" }, { "text", text } }));

    if (const auto* calls = message["tool_calls"].getArray())
        for (const auto& c : *calls)
        {
            const auto fn = c["function"];
            auto args = fn["arguments"];
            if (args.isString()) args = juce::JSON::parse (args.toString());
            if (fn["name"].toString().isNotEmpty()) content.add (toolUse (c["id"].toString(), fn["name"].toString(), args));
        }
    for (const auto& c : textCalls) content.add (c);

    bool anyTool = false;
    for (const auto& b : content) anyTool = anyTool || b["type"].toString() == "tool_use";
    return obj ({ { "content", content }, { "stop_reason", anyTool ? "tool_use" : "end_turn" } });
}

juce::var onlyTools (const juce::var& tools, const juce::StringArray& names)
{
    juce::Array<juce::var> out;
    if (const auto* list = tools.getArray())
        for (const auto& t : *list)
            if (names.contains (t["name"].toString())) out.add (t);
    return out;
}

juce::StringArray serverArgs (const juce::File& modelFile, int port, const juce::File& keyFile, const juce::File& cacheFolder, int threads, int contextTokens)
{
    juce::StringArray a { "-m", modelFile.getFullPathName(), "--host", "127.0.0.1", "--port", juce::String (port),
                          "--api-key-file", keyFile.getFullPathName(), "--jinja", "--reasoning", "off", "-c", juce::String (contextTokens),
                          "-np", "1", "-t", juce::String (juce::jmax (1, threads)), "--no-webui", "--cache-ram", "2048" };
    if (cacheFolder != juce::File()) a.addArray ({ "--cache-disk", cacheFolder.getFullPathName(), "--cache-disk-max-size", "1024" });
    return a;
}
} // namespace lynx::skahllm
