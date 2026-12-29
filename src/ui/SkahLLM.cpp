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
const ModelFile fastModel { "Qwen3.5-2B-Q4_K_M.gguf", "unsloth/Qwen3.5-2B-GGUF", "f6d5376be1edb4d416d56da11e5397a961aca8ae",
                            1280835840LL, "aaf42c8b7c3cab2bf3d69c355048d4a0ee9973d48f16c731c0520ee914699223" };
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

const ModelFile& model (Tier t) { return t == Tier::smart ? smartModel : t == Tier::fast ? fastModel : standardModel; }
const char* tierId (Tier t) { return t == Tier::smart ? "smart" : t == Tier::fast ? "fast" : "standard"; }
const char* tierName (Tier t) { return t == Tier::smart ? "Smart (Qwen3.5 9B)" : t == Tier::fast ? "Fast (Qwen3.5 2B)" : "Standard (Qwen3.5 4B)"; }
Tier tierFromId (const juce::String& id)
{
    const auto i = id.trim().toLowerCase();
    return i == "smart" ? Tier::smart : i == "fast" ? Tier::fast : Tier::standard;
}
Tier defaultTier (int ramMegabytes) { return ramMegabytes < 6 * 1024 ? Tier::fast : Tier::standard; } // (smart is a choice: slower on a laptop CPU)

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

    // tool calls written as text (when the server's parser missed them, or the reply wasn't allowed tools), in either
    // of Qwen's shapes: <tool_call>{"name": ..., "arguments": {...}}</tool_call>, or
    // <tool_call><function=NAME><parameter=KEY>VALUE</parameter>...</function></tool_call>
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
        else if (inner.contains ("<function="))
        {
            const auto name = inner.fromFirstOccurrenceOf ("<function=", false, false).upToFirstOccurrenceOf (">", false, false).trim();
            auto* args = new juce::DynamicObject();
            auto rest = inner;
            for (;;)
            {
                const auto p = rest.indexOf ("<parameter=");
                if (p < 0) break;
                const auto key = rest.substring (p + 11).upToFirstOccurrenceOf (">", false, false).trim();
                auto value = rest.substring (p + 11).fromFirstOccurrenceOf (">", false, false);
                const auto end = value.indexOf ("</parameter>");
                rest = end < 0 ? juce::String() : value.substring (end + 12);
                value = (end < 0 ? value : value.substring (0, end)).trim();
                // numbers, booleans and JSON stay typed
                const auto parsed = juce::JSON::parse (value);
                args->setProperty (key, (value.containsOnly ("0123456789.-") && value.isNotEmpty()) || value == "true" || value == "false" || value.startsWithChar ('{') || value.startsWithChar ('[')
                                            ? (parsed.isVoid() ? juce::var (value) : parsed) : juce::var (value));
            }
            if (name.isNotEmpty()) textCalls.add (toolUse ({}, name, juce::var (args)));
        }
        text = (text.substring (0, a) + (b < 0 ? juce::String() : text.substring (b + 12))).trim();
    }
    // (stray markup never reaches the chat)
    for (auto tag : { "<tool_call>", "</tool_call>", "<function=", "</function>", "<parameter=", "</parameter>" })
        if (text.contains (tag)) text = text.upToFirstOccurrenceOf (tag, false, false).trim();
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

void StreamReader::feed (const char* bytes, std::size_t size)
{
    pending.append (bytes, size);
    for (;;)
    {
        const auto nl = pending.find ('\n');
        if (nl == std::string::npos) break;
        const auto line = juce::String::fromUTF8 (pending.data(), (int) nl).trim();
        pending.erase (0, nl + 1);
        if (! line.startsWith ("data:")) continue;
        const auto data = line.substring (5).trim();
        if (data == "[DONE]") { done = true; continue; }
        const auto chunk = juce::JSON::parse (data);
        const auto choice = chunk["choices"][0];
        const auto delta = choice["delta"];
        if (choice["finish_reason"].isString()) finish = choice["finish_reason"].toString();
        if (delta["content"].isString()) content += delta["content"].toString();
        if (const auto* tc = delta["tool_calls"].getArray())
            for (const auto& c : *tc)
            {
                const int i = (int) c["index"];
                if (c["id"].isString() && c["id"].toString().isNotEmpty()) ids[i] = c["id"].toString();
                auto& call = calls[i];
                if (c["function"]["name"].isString()) call.first += c["function"]["name"].toString();
                if (c["function"]["arguments"].isString()) call.second += c["function"]["arguments"].toString();
            }
    }
}

juce::String StreamReader::visible() const
{
    auto v = content;
    if (const auto t = v.indexOf ("</think>"); t >= 0) v = v.substring (t + 8);
    for (auto tag : { "<think>", "<tool_call>", "<function=" })
        if (v.contains (tag)) v = v.upToFirstOccurrenceOf (tag, false, false);
    return v.trim();
}

juce::var StreamReader::reply() const
{
    juce::Array<juce::var> toolCalls;
    for (const auto& [i, call] : calls)
    {
        const auto it = ids.find (i);
        toolCalls.add (obj ({ { "id", it != ids.end() ? it->second : juce::String() }, { "type", "function" },
                              { "function", obj ({ { "name", call.first }, { "arguments", call.second } }) } }));
    }
    auto message = obj ({ { "role", "assistant" }, { "content", content } });
    if (! toolCalls.isEmpty()) message.getDynamicObject()->setProperty ("tool_calls", toolCalls);
    return messagesReply (obj ({ { "choices", juce::Array<juce::var> { obj ({ { "message", message }, { "finish_reason", finish } }) } } }));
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
                          "-np", "1", "-t", juce::String (juce::jmax (1, threads)), "--no-webui", "--cache-ram", "512" };
    // (the instructions and tools, processed once, are saved here and restored at each start: the first answer comes in
    // seconds instead of minutes)
    if (cacheFolder != juce::File()) a.addArray ({ "--slot-save-path", cacheFolder.getFullPathName() });
    return a;
}
} // namespace lynx::skahllm
