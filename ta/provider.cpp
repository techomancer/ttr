#include "provider.h"

#include "json.h"

#include <stdio.h>
#include <string.h>

namespace ta {

/* ---- the stream ---------------------------------------------------------- */

ChatStream::ChatStream(Sink* sink, Reply* reply)
    : sink_(sink), reply_(reply), saw_finish_(false), failed_(false)
{
    reply_->finish = FINISH_STOP;
}

/* The message of an {"error": ...} answer: a string, or an object with a
 * "message". */
static void error_text(const json::Value* e, Buf* out)
{
    if (json::is_string(e))
        out->set(json::text(e));
    else if (json::is_string(json::member(e, "message")))
        out->set(json::text(json::member(e, "message")));
    else if (e) {
        out->clear();
        e->write(out);
    }
}

/* The text in a piece of the stream, whatever its shape: a string; an
 * array of strings or of parts; a part, {"type":"text","text":...}, or
 * Mistral's {"type":"thinking","thinking":[...]}. */
static void text_of(const json::Value* v, Buf* out)
{
    int i;
    if (!v)
        return;
    if (json::is_string(v)) {
        out->append(v->string.c_str(), v->string.size());
    } else if (v->type == json::Value::T_ARRAY) {
        for (i = 0; i < v->size(); i++)
            text_of(v->at(i), out);
    } else if (v->type == json::Value::T_OBJECT) {
        if (json::member(v, "text"))
            text_of(json::member(v, "text"), out);
        else if (json::member(v, "thinking"))
            text_of(json::member(v, "thinking"), out);
        else
            text_of(json::member(v, "content"), out);
    }
}

/* delta.content: a string, or parts, of which "thinking" ones are
 * thinking. */
static void content_of(const json::Value* v, Buf* said, Buf* think)
{
    int i;
    if (!v || v->type != json::Value::T_ARRAY) {
        text_of(v, said);
        return;
    }
    for (i = 0; i < v->size(); i++) {
        const json::Value* part = v->at(i);
        const char* type = json::text(json::member(part, "type"));
        if (strcmp(type, "thinking") == 0 || strcmp(type, "reasoning") == 0)
            text_of(part, think);
        else
            text_of(part, said);
    }
}

bool ChatStream::event(const char* data, size_t n)
{
    Buf err;
    json::Value* v;
    const json::Value* choice;
    const json::Value* delta;
    const json::Value* calls;
    const json::Value* usage;
    const json::Value* s;
    int i;

    while (n && (*data == ' ' || *data == '\t')) {
        data++;
        n--;
    }
    if (n == 6 && memcmp(data, "[DONE]", 6) == 0)
        return false;
    v = json::parse(data, n, &err);
    if (!v) {
        reply_->error.clear();
        reply_->error.appendf("the server sent what is not JSON: %s", err.c_str());
        failed_ = true;
        return false;
    }
    if (json::member(v, "error")) {
        error_text(json::member(v, "error"), &reply_->error);
        failed_ = true;
        delete v;
        return false;
    }

    usage = json::member(v, "usage");
    if (usage && usage->type == json::Value::T_OBJECT) {
        reply_->prompt_tokens = json::integer(json::member(usage, "prompt_tokens"), -1);
        reply_->completion_tokens = json::integer(json::member(usage, "completion_tokens"), -1);
    }

    choice = json::item(json::member(v, "choices"), 0);
    delta = json::member(choice, "delta");

    {
        Buf think, said;
        s = json::member(delta, "reasoning_content");
        if (!s || s->type == json::Value::T_NULL)
            s = json::member(delta, "reasoning");
        text_of(s, &think);
        content_of(json::member(delta, "content"), &said, &think);
        if (think.size()) {
            reply_->message.thinking.append(think.c_str(), think.size());
            if (sink_)
                sink_->thinking(think.c_str(), think.size());
        }
        if (said.size()) {
            reply_->message.content.append(said.c_str(), said.size());
            if (sink_)
                sink_->text(said.c_str(), said.size());
        }
    }

    /* Tool calls come in pieces: the id and the name once, the arguments
     * a few characters at a time, each piece saying which call it
     * belongs to. */
    calls = json::member(delta, "tool_calls");
    for (i = 0; i < json::count(calls); i++) {
        const json::Value* c = json::item(calls, i);
        const json::Value* fn = json::member(c, "function");
        long index = json::integer(json::member(c, "index"), reply_->message.call_count() - 1);
        ToolCall* tc;
        bool had_name;
        if (index < 0)
            index = 0;
        if (index > reply_->message.call_count() + 64)
            continue;
        while (reply_->message.call_count() <= index)
            reply_->message.add_call();
        tc = &reply_->message.call((int)index);
        had_name = !tc->name.empty();
        if (tc->id.empty())
            tc->id.set(json::text(json::member(c, "id")));
        if (!had_name) {
            tc->name.set(json::text(json::member(fn, "name")));
            if (!tc->name.empty() && sink_)
                sink_->tool_call_started((int)index, tc->name.c_str());
        }
        s = json::member(fn, "arguments");
        if (json::is_string(s))
            tc->args.append(s->string.c_str(), s->string.size());
    }

    s = json::member(choice, "finish_reason");
    if (json::is_string(s)) {
        saw_finish_ = true;
        if (strcmp(json::text(s), "length") == 0)
            reply_->finish = FINISH_LENGTH;
        else if (strcmp(json::text(s), "tool_calls") == 0)
            reply_->finish = FINISH_TOOLS;
        else
            reply_->finish = FINISH_STOP;
    }
    delete v;
    return true;
}

void ChatStream::end()
{
    int i;
    if (failed_) {
        reply_->finish = FINISH_ERROR;
        return;
    }
    if (!saw_finish_ && reply_->message.content.empty() && reply_->message.call_count() == 0) {
        reply_->finish = FINISH_ERROR;
        reply_->error.set("the server's answer ended before it began");
        return;
    }
    /* Calls decide, whatever reason the server gave: some say "stop"
     * after a tool call. A call with no arguments gets an empty object. */
    if (reply_->message.call_count() > 0 && reply_->finish != FINISH_LENGTH)
        reply_->finish = FINISH_TOOLS;
    for (i = 0; i < reply_->message.call_count(); i++) {
        ToolCall& tc = reply_->message.call(i);
        if (tc.args.empty())
            tc.args.set("{}");
        if (tc.id.empty())
            tc.id.appendf("call_%d", i);
    }
}

/* ---- the provider -------------------------------------------------------- */

OpenAIProvider::OpenAIProvider(Transport* t, const char* endpoint, const char* model,
                               const char* api_key)
    : t_(t), endpoint_(endpoint), model_(model)
{
    if (api_key && *api_key)
        auth_.appendf("Authorization: Bearer %s\r\n", api_key);
}

/* "name":number, with a point whatever the locale's decimal mark. */
static void number(Buf* out, const char* name, double d)
{
    char tmp[64];
    char* c;
    sprintf(tmp, "%.6g", d);
    for (c = tmp; *c; c++)
        if (*c == ',')
            *c = '.';
    out->appendf("\"%s\":%s,", name, tmp);
}

static const char* role_name(Role r)
{
    switch (r) {
    case ROLE_SYSTEM: return "system";
    case ROLE_ASSISTANT: return "assistant";
    case ROLE_TOOL: return "tool";
    default: return "user";
    }
}

void OpenAIProvider::build_request(const Transcript& t, const ToolDef* tools, int ntools,
                                   Buf* out) const
{
    int i, k;
    out->append("{");
    if (!model_.empty()) {
        out->append("\"model\":");
        json::quote(out, model_.c_str());
        out->append(",");
    }
    if (opt_.has_temperature)
        number(out, "temperature", opt_.temperature);
    if (opt_.has_top_p)
        number(out, "top_p", opt_.top_p);
    if (opt_.has_top_k)
        out->appendf("\"top_k\":%ld,", opt_.top_k);
    if (opt_.has_min_p)
        number(out, "min_p", opt_.min_p);
    if (!opt_.reasoning_effort.empty()) {
        out->append("\"reasoning_effort\":");
        json::quote(out, opt_.reasoning_effort.c_str());
        out->push(',');
    }
    out->append("\"stream\":true,\"stream_options\":{\"include_usage\":true},\"messages\":[");
    for (i = 0; i < t.size(); i++) {
        const Message& m = t.at(i);
        if (i)
            out->push(',');
        out->appendf("{\"role\":\"%s\"", role_name(m.role));
        if (m.role == ROLE_TOOL) {
            out->append(",\"tool_call_id\":");
            json::quote(out, m.tool_call_id.c_str());
        }
        out->append(",\"content\":");
        if (m.role == ROLE_ASSISTANT && m.content.empty() && m.call_count() > 0) {
            out->append("null");
        } else if (m.role == ROLE_USER && i + 1 < t.size() && t.at(i + 1).role == ROLE_USER) {
            /* User messages in a row (a turn that failed or was
             * cancelled before its answer, then the next) go as one:
             * some models' templates insist on taking turns. */
            Buf joined;
            joined.append(m.content.c_str(), m.content.size());
            while (i + 1 < t.size() && t.at(i + 1).role == ROLE_USER) {
                i++;
                joined.append("\n\n");
                joined.append(t.at(i).content.c_str(), t.at(i).content.size());
            }
            json::quote(out, joined.c_str(), joined.size());
        } else {
            json::quote(out, m.content.c_str(), m.content.size());
        }
        if (m.role == ROLE_ASSISTANT && opt_.send_thinking && !m.thinking.empty()) {
            /* The template decides whether the model sees it again. */
            out->append(",\"reasoning_content\":");
            json::quote(out, m.thinking.c_str(), m.thinking.size());
        }
        if (m.role == ROLE_ASSISTANT && m.call_count() > 0) {
            out->append(",\"tool_calls\":[");
            for (k = 0; k < m.call_count(); k++) {
                const ToolCall& tc = m.call(k);
                if (k)
                    out->push(',');
                out->append("{\"id\":");
                json::quote(out, tc.id.c_str());
                out->append(",\"type\":\"function\",\"function\":{\"name\":");
                json::quote(out, tc.name.c_str());
                out->append(",\"arguments\":");
                json::quote(out, tc.args.c_str(), tc.args.size());
                out->append("}}");
            }
            out->push(']');
        }
        out->push('}');
    }
    out->push(']');
    if (ntools > 0) {
        out->append(",\"tools\":[");
        for (i = 0; i < ntools; i++) {
            if (i)
                out->push(',');
            out->append("{\"type\":\"function\",\"function\":{\"name\":");
            json::quote(out, tools[i].name);
            out->append(",\"description\":");
            json::quote(out, tools[i].description);
            out->append(",\"parameters\":");
            out->append(tools[i].parameters);
            out->append("}}");
        }
        out->push(']');
    }
    out->push('}');
}

/* What a server says when it refuses: its JSON error's message, or the
 * start of whatever it sent. */
static void refusal(Http& http, Buf* out)
{
    Buf body, err;
    json::Value* v;
    http.read_all(&body);
    out->clear();
    out->appendf("HTTP %d", http.status());
    v = json::parse(body.c_str(), body.size(), 0);
    if (v && json::member(v, "error")) {
        error_text(json::member(v, "error"), &err);
        out->appendf(": %s", err.c_str());
    } else if (body.size()) {
        body.truncate(200);
        out->appendf(": %s", body.c_str());
    }
    delete v;
}

bool OpenAIProvider::chat(const Transcript& t, const ToolDef* tools, int ntools,
                          Sink* sink, Reply* reply)
{
    Url url;
    Buf body, line;
    Http http(t_);
    ChatStream stream(sink, reply);

    if (!url.parse(endpoint_.c_str(), &reply->error)) {
        reply->finish = FINISH_ERROR;
        return false;
    }
    build_request(t, tools, ntools, &body);
    if (!http.request("POST", url, "/chat/completions", auth_.c_str(), body.c_str(),
                      body.size())) {
        reply->finish = http.interrupted() ? FINISH_INTERRUPTED : FINISH_ERROR;
        reply->error.set(http.error());
        return false;
    }
    if (http.status() != 200) {
        refusal(http, &reply->error);
        reply->finish = FINISH_ERROR;
        return false;
    }
    /* Server-sent events: "data: ..." lines, blank lines between them;
     * anything else (comments, other fields) is not ours. */
    while (http.read_line(&line)) {
        if (line.size() < 5 || memcmp(line.c_str(), "data:", 5) != 0)
            continue;
        if (!stream.event(line.c_str() + 5, line.size() - 5))
            break;
    }
    http.close();
    stream.end();
    /* A connection that broke or was interrupted says more than what the
     * stream made of its remains. */
    if (http.failed()) {
        reply->finish = http.interrupted() ? FINISH_INTERRUPTED : FINISH_ERROR;
        reply->error.set(http.error());
    }
    return reply->finish != FINISH_ERROR && reply->finish != FINISH_INTERRUPTED;
}

bool OpenAIProvider::get(const Url& base, const char* path, Buf* body, Buf* err)
{
    Http http(t_);
    body->clear();
    if (!http.request("GET", base, path, auth_.c_str(), 0, 0)) {
        if (err)
            err->set(http.error());
        return false;
    }
    if (http.status() != 200) {
        Buf why;
        refusal(http, &why);
        if (err)
            *err = why;
        return false;
    }
    if (!http.read_all(body)) {
        if (err)
            err->set(http.error());
        return false;
    }
    return true;
}

bool OpenAIProvider::models(Buf* out, Buf* err)
{
    Url url;
    Buf body, perr;
    json::Value* v;
    const json::Value* data;
    int i;
    if (!url.parse(endpoint_.c_str(), err) || !get(url, "/models", &body, err))
        return false;
    v = json::parse(body.c_str(), body.size(), &perr);
    data = json::member(v, "data");
    if (!data) {
        if (err)
            err->set("the server's model list is not what was expected");
        delete v;
        return false;
    }
    out->clear();
    for (i = 0; i < json::count(data); i++) {
        out->append(json::text(json::member(json::item(data, i), "id")));
        out->push('\n');
    }
    delete v;
    return true;
}

/* Each server says it its own way, and none in the OpenAI form:
 * llama-server and radiance in /props, LM Studio in /api/v0/models. Both
 * are beside the endpoint's /v1, not under it. */
long OpenAIProvider::context_size()
{
    Url url, root;
    Buf body;
    json::Value* v;
    long n = 0;
    int i;
    if (!url.parse(endpoint_.c_str(), 0))
        return 0;
    root.host = url.host;
    root.port = url.port;

    if (get(root, "/props", &body, 0)) {
        v = json::parse(body.c_str(), body.size(), 0);
        n = json::integer(json::member(json::member(v, "default_generation_settings"), "n_ctx"));
        if (n <= 0)
            n = json::integer(json::member(v, "n_ctx"));
        delete v;
        if (n > 0)
            return n;
    }
    if (get(root, "/api/v0/models", &body, 0)) {
        const json::Value* data;
        v = json::parse(body.c_str(), body.size(), 0);
        data = json::member(v, "data");
        for (i = 0; i < json::count(data) && n <= 0; i++) {
            const json::Value* m = json::item(data, i);
            long loaded = json::integer(json::member(m, "loaded_context_length"));
            /* The named model; with none named, the one that is loaded. */
            if (model_.empty() ? loaded > 0
                               : strcmp(json::text(json::member(m, "id")), model_.c_str()) == 0)
                n = loaded > 0 ? loaded : json::integer(json::member(m, "max_context_length"));
        }
        delete v;
    }
    return n > 0 ? n : 0;
}

} /* namespace ta */
