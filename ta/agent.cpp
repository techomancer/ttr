#include "agent.h"

#include <stdio.h>
#include <string.h>
#include <sys/utsname.h>

namespace ta {

/* ---- the system prompt --------------------------------------------------- */

void build_system_prompt(const char* cwd, Buf* out)
{
    struct utsname u;
    Buf path, text;
    FILE* f;
    out->clear();
    out->append(
        "You are ttra, a coding agent working in a directory on the user's machine. "
        "You work on what the user asks by using your tools: read, list and search to "
        "look, edit and write to change files, run to run commands.\n"
        "\n"
        "- Look before you answer or change anything: read the files, do not guess what "
        "is in them.\n"
        "- Make the change that was asked for and no more. Keep the style of the code "
        "around it.\n"
        "- After changing code, check it if there is a way: build it, run its tests.\n"
        "- A tool call the user refuses is not to be tried again another way; ask or go "
        "on without it.\n"
        "- Be brief. Say what you found or did, and what is left undone or unchecked. "
        "No preamble, no summary of what the user just said.\n"
        "- Paths may be relative to the working directory.\n");
    if (uname(&u) == 0)
        out->appendf("\nSystem: %s %s %s.\n", u.sysname, u.release, u.machine);
    out->appendf("Working directory: %s\n", cwd);

    /* The project's own instructions. */
    path.appendf("%s/AGENTS.md", cwd);
    f = fopen(path.c_str(), "r");
    if (f) {
        char tmp[4096];
        size_t n;
        while ((n = fread(tmp, 1, sizeof(tmp), f)) > 0 && text.size() < 32 * 1024)
            text.append(tmp, n);
        fclose(f);
        if (text.size() && !memchr(text.c_str(), 0, text.size())) {
            out->append("\nThe project's instructions (AGENTS.md):\n\n");
            out->append(text.c_str(), text.size());
            out->push('\n');
        }
    }
}

/* ---- the agent ----------------------------------------------------------- */

/* The stream, passed on to the host. */
class Agent::Forward : public Sink {
public:
    explicit Forward(AgentHost* h) : host_(h) {}
    virtual void text(const char* s, size_t n) { host_->text(s, n); }
    virtual void thinking(const char* s, size_t n) { host_->thinking(s, n); }

private:
    AgentHost* host_;
};

Agent::Agent(Provider* provider, Registry* tools, ToolCtx* ctx, AgentHost* host)
    : mode(MODE_ASK), max_requests(50), context_size(0), interrupter(0),
      provider_(provider), tools_(tools), ctx_(ctx), host_(host), session_(0), used_(-1),
      always_edits_(false), offer_(0), summary_apart_(false)
{
}

Agent::~Agent()
{
    forget_repeats();
    delete[] offer_;
}

int Agent::offered(const ToolDef** defs)
{
    int i, n = 0;
    if (mode != MODE_READ) {
        *defs = tools_->defs();
        return tools_->size();
    }
    /* A model offered tools it may not use tries them anyway, one
     * refusal at a time. */
    delete[] offer_;
    offer_ = new ToolDef[tools_->size() + 1];
    for (i = 0; i < tools_->size(); i++) {
        Tool* t = tools_->at(i);
        if (t->kind() == KIND_READ || t->kind() == KIND_SEARCH) {
            offer_[n].name = t->name();
            offer_[n].description = t->description();
            offer_[n].parameters = t->parameters();
            n++;
        }
    }
    *defs = offer_;
    return n;
}

/* ---- going round in circles ---------------------------------------------- */

struct Seen {
    Buf call;               /* the name, a NUL, the arguments as JSON */
    unsigned long result;   /* a hash of the result */
    int count;
};

static unsigned long hash(const char* s, size_t n)
{
    unsigned long h = 2166136261UL;     /* FNV-1a */
    size_t i;
    for (i = 0; i < n; i++) {
        h ^= (unsigned char)s[i];
        h = (h * 16777619UL) & 0xffffffffUL;
    }
    return h;
}

void Agent::forget_repeats()
{
    int i;
    for (i = 0; i < seen_.size(); i++)
        delete (Seen*)seen_.at(i);
    seen_.truncate(0);
}

int Agent::repeats(const ToolCall& call, const json::Value* args, const Buf& result)
{
    Buf key;
    unsigned long h = hash(result.c_str(), result.size());
    Seen* s;
    int i;
    key.append(call.name.c_str(), call.name.size());
    key.push('\0');
    /* Written again, so spacing and escapes do not make it new. */
    if (args)
        args->write(&key);
    else
        key.append(call.args.c_str(), call.args.size());
    for (i = 0; i < seen_.size(); i++) {
        s = (Seen*)seen_.at(i);
        if (s->result == h && s->call.size() == key.size() &&
            memcmp(s->call.c_str(), key.c_str(), key.size()) == 0)
            return ++s->count;
    }
    s = new Seen;
    s->call = key;
    s->result = h;
    s->count = 1;
    seen_.add(s);
    return 1;
}

/* ---- tool calls written as text ------------------------------------------- */

static bool is_call_object(const json::Value* v, const Registry& tools)
{
    const json::Value* fn = json::member(v, "function");
    if (fn && fn->type == json::Value::T_OBJECT)
        v = fn;
    return json::is_string(json::member(v, "name")) &&
           tools.find(json::text(json::member(v, "name"))) &&
           (json::member(v, "arguments") || json::member(v, "parameters"));
}

bool looks_like_tool_call(const char* text, size_t n, const Registry& tools)
{
    static const char* const markers[] = {
        "<tool_call>", "[TOOL_CALLS]", "<|tool_call", "<function=", "<|python_tag|>",
        "<|message_model|>", "<|content_invoke_tool_json|>", 0
    };
    Buf t;
    const char* open;
    const char* close;
    json::Value* v;
    bool call = false;
    int i;
    t.append(text, n);
    for (i = 0; markers[i]; i++)
        if (strstr(t.c_str(), markers[i]))
            return true;
    /* JSON: from the first { or [ to the last } or ], fenced or not. */
    open = t.c_str() + strcspn(t.c_str(), "{[");
    close = t.c_str() + t.size();
    while (close > open && close[-1] != '}' && close[-1] != ']')
        close--;
    if (close <= open)
        return false;
    v = json::parse(open, (size_t)(close - open), 0);
    if (!v)
        return false;
    if (v->type == json::Value::T_ARRAY) {
        for (i = 0; i < v->size() && !call; i++)
            call = is_call_object(v->at(i), tools);
    } else {
        call = is_call_object(v, tools);
    }
    delete v;
    return call;
}

bool Agent::interrupted() { return interrupter && interrupter->fired(); }

void Agent::add(Message* m)
{
    t_.add(m);
    if (session_)
        session_->append(*m);
}

void Agent::start()
{
    Buf sys;
    Message* m = new Message(ROLE_SYSTEM);
    t_.clear();
    used_ = -1;
    always_edits_ = false;
    always_commands_.set("\n");
    build_system_prompt(ctx_->cwd.c_str(), &sys);
    m->content = sys;
    add(m);
}

/* The first word of a command, if the command is one simple command:
 * anything the shell would take apart (;, |, &, $, ...) could run more
 * than the word says. */
static bool simple_command_word(const char* cmd, Buf* word)
{
    size_t n;
    word->clear();
    if (strpbrk(cmd, ";|&<>$`()\n\\"))
        return false;
    while (*cmd == ' ')
        cmd++;
    n = strcspn(cmd, " \t");
    if (!n)
        return false;
    word->append(cmd, n);
    return true;
}

bool Agent::allowed(const ToolCall& call, Tool* tool, const Prepared& p, Buf* refusal,
                    bool* cancel)
{
    ToolKind kind = tool->kind();
    Buf word;
    bool ask = true;
    *cancel = false;

    if (kind == KIND_READ || kind == KIND_SEARCH) {
        ask = p.outside;
    } else if (mode == MODE_READ) {
        refusal->set("Refused: this session is read-only; no edits and no commands. "
                     "Use read, list and search.");
        return false;
    } else if (kind == KIND_EDIT) {
        ask = p.outside || !(mode == MODE_AUTO || always_edits_);
    } else if (kind == KIND_EXECUTE) {
        if (mode == MODE_AUTO) {
            ask = false;
        } else if (simple_command_word(p.command.c_str(), &word)) {
            Buf key;
            key.appendf("\n%s\n", word.c_str());
            ask = strstr(always_commands_.c_str(), key.c_str()) == 0;
        }
    }
    if (!ask)
        return true;

    switch (host_->ask(call, kind, p)) {
    case ALLOW_ONCE:
        return true;
    case ALLOW_ALWAYS:
        if (kind == KIND_EDIT)
            always_edits_ = true;
        else if (kind == KIND_EXECUTE && simple_command_word(p.command.c_str(), &word))
            always_commands_.appendf("%s\n", word.c_str());
        return true;
    case CANCEL_TURN:
        *cancel = true;
        refusal->set("Cancelled by the user.");
        return false;
    default:
        refusal->set("The user refused this.");
        return false;
    }
}

bool Agent::run_call(const ToolCall& call)
{
    Message* m = new Message(ROLE_TOOL);
    Tool* tool = tools_->find(call.name.c_str());
    Buf err;
    json::Value* args = 0;
    Prepared p;
    bool cancel = false;
    bool ok = false;

    m->tool_call_id = call.id;
    if (!tool) {
        int i;
        m->content.appendf("There is no tool \"%s\". The tools are:", call.name.c_str());
        for (i = 0; i < tools_->size(); i++)
            m->content.appendf(" %s", tools_->at(i)->name());
        m->content.push('.');
    } else if (!(args = json::parse(call.args.c_str(), call.args.size(), &err)) ||
               args->type != json::Value::T_OBJECT) {
        m->content.appendf("The arguments are not a JSON object%s%s.", err.empty() ? "" : ": ",
                           err.c_str());
    } else {
        tool->prepare(args, *ctx_, &p);
        if (p.failed) {
            m->content = p.error;
        } else if (allowed(call, tool, p, &m->content, &cancel)) {
            host_->tool_started(call, tool->kind(), p);
            ok = tool->execute(args, *ctx_, p, &m->content);
        }
    }
    if (m->content.empty())
        m->content.set("(nothing)");
    if (!cancel) {
        /* Small models in particular can go round in circles: the same
         * failing build, the same edit that does not apply. */
        int n = repeats(call, args, m->content);
        if (n >= k_repeats_noted)
            m->content.appendf("\n\n[This exact call has now given this exact result %d times "
                               "in this turn. Doing it again will not change anything: try "
                               "another way, or stop and tell the user what is in the way.]",
                               n);
    }
    delete args;
    host_->tool_finished(call, p, ok, m->content);
    add(m);
    return !cancel && !interrupted();
}

StopReason Agent::prompt(const char* text, Buf* err)
{
    int requests;
    Forward sink(host_);

    if (t_.size() == 0)
        start();
    /* Before the new prompt, so the summary is of what is finished. */
    if (context_size > 0 && used_ > context_size * 3 / 4) {
        Buf cerr;
        if (!compact(&cerr)) {
            Buf note;
            note.appendf("Could not compact the conversation: %s", cerr.c_str());
            host_->notice(note.c_str());
        }
    }
    forget_repeats();
    /* One result may take an eighth of the context (three bytes to a
     * token, about), so a whole file read cannot fill a small one. */
    if (context_size > 0) {
        long b = context_size * 3 / 8;
        ctx_->result_bytes = (size_t)(b < 8192 ? 8192 : b);
    }
    {
        Message* u = new Message(ROLE_USER);
        u->content.append(text);
        add(u);
    }

    for (requests = 0;; requests++) {
        Reply reply;
        Message* m;
        int i;
        if (requests >= max_requests)
            return STOP_MAX_REQUESTS;
        if (interrupted())
            return STOP_CANCELLED;

        {
            const ToolDef* defs;
            int ndefs = offered(&defs);
            provider_->chat(t_, defs, ndefs, &sink, &reply);
        }
        if (reply.finish == FINISH_INTERRUPTED)
            return STOP_CANCELLED;
        if (reply.finish == FINISH_ERROR) {
            *err = reply.error;
            return STOP_ERROR;
        }
        if (reply.prompt_tokens >= 0) {
            used_ = reply.prompt_tokens +
                    (reply.completion_tokens > 0 ? reply.completion_tokens : 0);
            host_->usage(used_, context_size);
        }

        m = new Message(ROLE_ASSISTANT);
        m->content = reply.message.content;
        m->thinking = reply.message.thinking;
        /* Cut at the token limit, a call's arguments are not whole. */
        if (reply.finish != FINISH_LENGTH) {
            for (i = 0; i < reply.message.call_count(); i++) {
                ToolCall* c = m->add_call();
                *c = reply.message.call(i);
            }
        }
        /* Some servers hand over a whole answer as thinking and leave
         * the content empty (seen with Qwen after a tool's result). An
         * answer nobody is shown is worse than one in the wrong box. */
        if (m->content.empty() && m->call_count() == 0 && !m->thinking.empty() &&
            reply.finish != FINISH_LENGTH) {
            m->content = m->thinking;
            m->thinking.clear();
            host_->text(m->content.c_str(), m->content.size());
        }
        add(m);
        if (reply.finish == FINISH_LENGTH)
            return STOP_MAX_TOKENS;
        if (m->call_count() == 0) {
            if (looks_like_tool_call(m->content.c_str(), m->content.size(), *tools_))
                host_->notice("The model wrote a tool call as text and the server did not make "
                              "it a call, so nothing was run. The server's tool-call parser or "
                              "chat template for this model may be missing or out of date.");
            return STOP_END_TURN;
        }

        for (i = 0; i < m->call_count(); i++) {
            if (!run_call(m->call(i))) {
                /* Every call needs its answer, or the conversation
                 * cannot be sent again. */
                int k;
                for (k = i + 1; k < m->call_count(); k++) {
                    Message* r = new Message(ROLE_TOOL);
                    r->tool_call_id = m->call(k).id;
                    r->content.set("Cancelled by the user.");
                    add(r);
                }
                return STOP_CANCELLED;
            }
        }

        if (context_size > 0 && used_ > context_size * 3 / 4) {
            Buf cerr;
            if (!compact(&cerr)) {
                Buf note;
                note.appendf("Could not compact the conversation: %s", cerr.c_str());
                host_->notice(note.c_str());
            }
        }
    }
}

/* s onto out, its middle left out past max bytes. */
static void clipped(Buf* out, const char* s, size_t n, size_t max)
{
    if (n <= max) {
        out->append(s, n);
        return;
    }
    out->append(s, max * 2 / 3);
    out->appendf("\n[... %lu bytes left out ...]\n", (unsigned long)(n - max));
    out->append(s + n - max / 3, max / 3);
}

bool Agent::summary_apart(Reply* reply)
{
    static const char sys[] =
        "You write the summary of a coding agent's conversation with a user, which is too "
        "long to keep. The agent will go on from your summary alone, so it must hold "
        "everything needed to go on. You do not do the work yourself and have no tools: "
        "answer with the summary only, as plain text.";
    static const char ask[] =
        "Above is the conversation. Write its summary. Put in it: what the user asked for, "
        "in their words where it matters; what has been done, with the names of the files "
        "read and changed; what was found out that is needed to go on; what remains to do, "
        "and what was being done right now.";
    Transcript s;
    Buf text;
    int i, k;
    s.add(ROLE_SYSTEM, sys);
    text.append("The conversation:\n");
    for (i = 0; i < t_.size(); i++) {
        const Message& m = t_.at(i);
        switch (m.role) {
        case ROLE_SYSTEM:
            continue;
        case ROLE_USER:
            text.append("\n## User\n");
            clipped(&text, m.content.c_str(), m.content.size(), 8000);
            break;
        case ROLE_ASSISTANT:
            text.append("\n## Agent\n");
            clipped(&text, m.content.c_str(), m.content.size(), 4000);
            for (k = 0; k < m.call_count(); k++) {
                const ToolCall& c = m.call(k);
                text.appendf("\n[calls %s ", c.name.c_str());
                clipped(&text, c.args.c_str(), c.args.size(), 600);
                text.push(']');
            }
            break;
        case ROLE_TOOL:
            text.append("\n## Tool result\n");
            clipped(&text, m.content.c_str(), m.content.size(), 1500);
            break;
        }
        text.push('\n');
    }
    text.append("\n---\n\n");
    text.append(ask);
    s.add(ROLE_USER, text.c_str());
    return provider_->chat(s, 0, 0, 0, reply);
}

bool Agent::compact(Buf* err)
{
    static const char ask[] =
        "The conversation is about to be cut off here to make room. Write the summary that "
        "will replace everything above; you will go on from it alone. Do not call tools. "
        "Put in it: what the user asked for, in their words where it matters; what has "
        "been done, with the names of the files read and changed; what was found out that "
        "is needed to go on; what remains to do, and what was being done right now.";
    Reply reply;
    Message* keep = 0;
    bool ok;

    if (t_.size() < 3) {
        err->set("there is nothing to compact yet");
        return false;
    }
    host_->notice("Compacting the conversation...");
    if (!summary_apart_) {
        /* The same request as any other, tools included, so the
         * server's computed prefix is used; only the question is new. */
        t_.add(ROLE_USER, ask);
        {
            const ToolDef* defs;
            int ndefs = offered(&defs);
            ok = provider_->chat(t_, defs, ndefs, 0, &reply);
        }
        t_.truncate(t_.size() - 1);
        if (!ok) {
            *err = reply.error;
            if (reply.finish == FINISH_INTERRUPTED)
                err->set("interrupted");
            return false;
        }
        /* Some models go on with the work instead, tools offered or
         * not (Inkling). */
        if (reply.message.content.empty() || reply.message.call_count() > 0 ||
            looks_like_tool_call(reply.message.content.c_str(), reply.message.content.size(),
                                 *tools_))
            summary_apart_ = true;
    }
    if (summary_apart_) {
        Reply apart;
        if (!summary_apart(&apart)) {
            *err = apart.error;
            if (apart.finish == FINISH_INTERRUPTED)
                err->set("interrupted");
            return false;
        }
        reply.message.content = apart.message.content;
        if (reply.message.content.empty() ||
            looks_like_tool_call(reply.message.content.c_str(), reply.message.content.size(),
                                 *tools_)) {
            err->set("the model gave no summary");
            return false;
        }
    }
    if (t_.at(0).role == ROLE_SYSTEM) {
        keep = new Message(ROLE_SYSTEM);
        keep->content = t_.at(0).content;
    }
    t_.clear();
    if (keep)
        t_.add(keep);
    t_.add(summary_message(reply.message.content.c_str()));
    if (session_)
        session_->append_compaction(reply.message.content.c_str());
    used_ = -1;
    return true;
}

} /* namespace ta */
