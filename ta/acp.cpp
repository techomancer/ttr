#include "acp.h"

#include "agent.h"
#include "rpc.h"

#include <errno.h>
#include <poll.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

namespace ta {

namespace {

using json::Value;

Value* object() { return new Value(Value::T_OBJECT); }
Value* array() { return new Value(Value::T_ARRAY); }

/* {"type":"text","text":s} */
Value* text_block(const char* s, size_t n)
{
    Value* b = object();
    b->put("type", "text");
    b->put("text", json::new_string(s, n));
    return b;
}

const char* kind_name(ToolKind k)
{
    switch (k) {
    case KIND_SEARCH: return "search";
    case KIND_EDIT: return "edit";
    case KIND_EXECUTE: return "execute";
    default: return "read";
    }
}

const char* mode_id(Mode m) { return m == MODE_AUTO ? "auto" : m == MODE_READ ? "read" : "ask"; }

bool mode_from(const char* s, Mode* m)
{
    if (strcmp(s, "ask") == 0)
        *m = MODE_ASK;
    else if (strcmp(s, "auto") == 0)
        *m = MODE_AUTO;
    else if (strcmp(s, "read") == 0)
        *m = MODE_READ;
    else
        return false;
    return true;
}

class Server;
class Sess;

/* A tool the host offered in initialize (clientCapabilities._meta
 * "ttr/tools"); a call is a "_ttr/tool" request back to the host. */
struct HostToolSpec {
    Buf name, description, parameters;
    ToolKind kind;
};

class HostTool : public Tool {
public:
    HostTool(Sess* s, const HostToolSpec* spec) : s_(s), spec_(spec) {}
    virtual const char* name() const { return spec_->name.c_str(); }
    virtual const char* description() const { return spec_->description.c_str(); }
    virtual const char* parameters() const { return spec_->parameters.c_str(); }
    virtual ToolKind kind() const { return spec_->kind; }
    virtual void prepare(const json::Value* args, ToolCtx& c, Prepared* p);
    virtual bool execute(const json::Value* args, ToolCtx& c, const Prepared& p, Buf* result);

private:
    Sess* s_;
    const HostToolSpec* spec_;
};

/* One conversation: an agent, and both of the things an agent needs
 * from outside, each turned into messages to the host. */
class Sess : public AgentHost, public ToolEnv {
public:
    Sess(Server* srv, const char* cwd);
    virtual ~Sess();

    Server* srv;
    Buf id;
    ToolCtx ctx;
    Registry tools;
    Session file;
    LocalEnv local;
    Agent* agent;
    Buf announced;      /* the tool call the host was told about last */
    Buf running;        /* the tool call that is running */
    Buf term_id;        /* ... and the host's terminal it runs in */

    void update(Value* u);
    Value* call_update(const char* what, const ToolCall& call, ToolKind kind, const Prepared& p,
                       const char* status);
    void replay();

    /* AgentHost */
    virtual void text(const char* s, size_t n);
    virtual void thinking(const char* s, size_t n);
    virtual void tool_started(const ToolCall& call, ToolKind kind, const Prepared& p);
    virtual void tool_finished(const ToolCall& call, const Prepared& p, bool ok,
                               const Buf& result);
    virtual Decision ask(const ToolCall& call, ToolKind kind, const Prepared& p);
    virtual void notice(const char* s);
    virtual void usage(long used, long size);

    /* ToolEnv */
    virtual bool read_file(const char* path, Buf* out, Buf* err);
    virtual bool write_file(const char* path, const char* s, size_t n, Buf* err);
    virtual void run(const char* command, const char* cwd, int timeout_s, RunResult* r);

private:
    Value* params();
};

class Server : public Interrupter {
public:
    Server(const Settings& s, int in_fd, int out_fd);
    virtual ~Server();
    int run();

    /* Interrupter: the host's messages arrive where its "cancel" does,
     * so looking for one means taking in whatever came. */
    virtual int fd() const { return rpc.in_fd(); }
    virtual bool fired()
    {
        sort();
        return cancelled || rpc.closed();
    }

    /* The answer to our request id: its "result", or null with *err set
     * (the host's error, the host gone, the time up, or - if
     * stop_on_cancel - the turn cancelled). The caller deletes it. */
    Value* await(long id, int timeout_ms, bool stop_on_cancel, Buf* err);

    Rpc rpc;
    Settings settings;
    TcpTransport tcp;
    OpenAIProvider provider;
    bool cancelled;
    bool fs_read, fs_write, terminal, notices;
    long context_size;      /* -1: not asked yet */
    Buf sessions_dir;
    PtrArray host_tools;    /* HostToolSpec* */

private:
    void sort();
    void dispatch(const Value* m);
    Sess* find(const Value* params);
    Value* session_result(Sess* s);

    void on_initialize(const Value* id, const Value* p);
    void take_host_tools(const Value* list);
    void on_new(const Value* id, const Value* p);
    void on_load(const Value* id, const Value* p);
    void on_prompt(const Value* id, const Value* p);
    void on_set_mode(const Value* id, const Value* p);

    PtrArray requests_;     /* the host's, waiting their turn */
    PtrArray responses_;    /* to ours, not yet collected */
    PtrArray sessions_;
};

/* ---- a session ----------------------------------------------------------- */

Sess::Sess(Server* s, const char* cwd) : srv(s), agent(0)
{
    ctx.env = this;
    ctx.cwd.set(cwd);
    ctx.command_timeout = srv->settings.command_timeout;
    local.interrupter = srv;
    add_standard_tools(&tools);
    {
        int i;
        for (i = 0; i < srv->host_tools.size(); i++)
            tools.add(new HostTool(this, (const HostToolSpec*)srv->host_tools.at(i)));
    }
    agent = new Agent(&srv->provider, &tools, &ctx, this);
    agent->interrupter = srv;
    mode_from(srv->settings.mode.c_str(), &agent->mode);
    if (srv->context_size < 0) {
        srv->context_size = srv->settings.context_size > 0 ? srv->settings.context_size
                                                           : srv->provider.context_size();
        configure(&srv->provider, srv->settings);
    }
    agent->context_size = srv->context_size;
}

Sess::~Sess() { delete agent; }

Value* Sess::params()
{
    Value* p = object();
    p->put("sessionId", id.c_str());
    return p;
}

void Sess::update(Value* u)
{
    Value* p = params();
    p->put("update", u);
    srv->rpc.notify("session/update", p);
}

void Sess::text(const char* s, size_t n)
{
    Value* u = object();
    u->put("sessionUpdate", "agent_message_chunk");
    u->put("content", text_block(s, n));
    update(u);
}

void Sess::thinking(const char* s, size_t n)
{
    Value* u = object();
    u->put("sessionUpdate", "agent_thought_chunk");
    u->put("content", text_block(s, n));
    update(u);
}

void Sess::notice(const char* s)
{
    Value* u;
    if (!srv->notices)
        return;
    u = object();
    u->put("sessionUpdate", "notice");
    u->put("severity", "info");
    u->put("title", s);
    update(u);
}

void Sess::usage(long used, long size)
{
    Value* u;
    if (size <= 0)
        return;
    u = object();
    u->put("sessionUpdate", "usage_update");
    u->put("used", used);
    u->put("size", size);
    update(u);
}

/* A "tool_call" or "tool_call_update" with everything known before the
 * call runs: what it is, where, and for an edit the change. */
Value* Sess::call_update(const char* what, const ToolCall& call, ToolKind kind, const Prepared& p,
                         const char* status)
{
    Value* u = object();
    Value* raw;
    u->put("sessionUpdate", what);
    u->put("toolCallId", call.id.c_str());
    u->put("title", p.title.empty() ? call.name.c_str() : p.title.c_str());
    u->put("kind", kind_name(kind));
    u->put("status", status);
    if (!p.path.empty() && kind != KIND_EXECUTE) {
        Value* loc = object();
        loc->put("path", p.path.c_str());
        if (p.line > 0)
            loc->put("line", p.line);
        u->put("locations", array())->add(loc);
    }
    if (p.has_diff) {
        Value* d = object();
        d->put("type", "diff");
        d->put("path", p.path.c_str());
        if (p.is_new)
            d->put("oldText", new Value());
        else
            d->put("oldText", json::new_string(p.old_text.c_str(), p.old_text.size()));
        d->put("newText", json::new_string(p.new_text.c_str(), p.new_text.size()));
        u->put("content", array())->add(d);
    }
    raw = json::parse(call.args.c_str(), call.args.size(), 0);
    if (raw)
        u->put("rawInput", raw);
    return u;
}

Decision Sess::ask(const ToolCall& call, ToolKind kind, const Prepared& p)
{
    Value* q = params();
    Value* tc = object();
    Value* opts = array();
    Value* o;
    Value* res;
    const Value* outcome;
    Buf err;
    long rid;
    Decision d = REJECT;

    update(call_update("tool_call", call, kind, p, "pending"));
    announced = call.id;

    tc->put("toolCallId", call.id.c_str());
    q->put("toolCall", tc);
    o = object();
    o->put("optionId", "allow_once");
    o->put("name", "Allow");
    o->put("kind", "allow_once");
    opts->add(o);
    if (kind == KIND_EDIT || kind == KIND_EXECUTE) {
        o = object();
        o->put("optionId", "allow_always");
        o->put("name", kind == KIND_EDIT ? "Allow all edits" : "Always allow this command");
        o->put("kind", "allow_always");
        opts->add(o);
    }
    o = object();
    o->put("optionId", "reject_once");
    o->put("name", "Reject");
    o->put("kind", "reject_once");
    opts->add(o);
    q->put("options", opts);

    rid = srv->rpc.request("session/request_permission", q);
    res = srv->await(rid, -1, true, &err);
    if (!res)
        return srv->cancelled || srv->rpc.closed() ? CANCEL_TURN : REJECT;
    outcome = json::member(res, "outcome");
    /* Anything but a clear yes is a no. */
    if (strcmp(json::text(json::member(outcome, "outcome")), "cancelled") == 0) {
        d = CANCEL_TURN;
    } else if (strcmp(json::text(json::member(outcome, "outcome")), "selected") == 0) {
        const char* opt = json::text(json::member(outcome, "optionId"));
        if (strcmp(opt, "allow_once") == 0)
            d = ALLOW_ONCE;
        else if (strcmp(opt, "allow_always") == 0)
            d = ALLOW_ALWAYS;
    }
    delete res;
    return d;
}

void Sess::tool_started(const ToolCall& call, ToolKind kind, const Prepared& p)
{
    if (announced.equals(call.id.c_str())) {
        Value* u = object();
        u->put("sessionUpdate", "tool_call_update");
        u->put("toolCallId", call.id.c_str());
        u->put("status", "in_progress");
        update(u);
    } else {
        update(call_update("tool_call", call, kind, p, "in_progress"));
        announced = call.id;
    }
    running = call.id;
}

void Sess::tool_finished(const ToolCall& call, const Prepared& p, bool ok, const Buf& result)
{
    Value* u;
    Value* content;
    Value* c;
    if (announced.equals(call.id.c_str())) {
        u = object();
        u->put("sessionUpdate", "tool_call_update");
        u->put("toolCallId", call.id.c_str());
        u->put("status", ok ? "completed" : "failed");
    } else {
        /* It never ran, and the host has not heard of it: a call the
         * model got wrong, or one the rules refused. */
        Tool* t = tools.find(call.name.c_str());
        u = call_update("tool_call", call, t ? t->kind() : KIND_READ, p, "failed");
    }
    /* The whole content again: an update replaces it. A change that was
     * made keeps its diff; one that was not shows only why. */
    content = array();
    if (p.has_diff && ok) {
        Value* d = object();
        d->put("type", "diff");
        d->put("path", p.path.c_str());
        if (p.is_new)
            d->put("oldText", new Value());
        else
            d->put("oldText", json::new_string(p.old_text.c_str(), p.old_text.size()));
        d->put("newText", json::new_string(p.new_text.c_str(), p.new_text.size()));
        content->add(d);
    }
    if (!term_id.empty()) {
        Value* t = object();
        t->put("type", "terminal");
        t->put("terminalId", term_id.c_str());
        content->add(t);
    } else {
        c = object();
        c->put("type", "content");
        c->put("content", text_block(result.c_str(), strlen(result.c_str())));
        content->add(c);
    }
    u->put("content", content);
    update(u);
    announced.clear();
    running.clear();
    term_id.clear();
}

/* ---- files and commands, through the host -------------------------------- */

bool Sess::read_file(const char* path, Buf* out, Buf* err)
{
    Value* q;
    Value* res;
    const Value* content;
    if (!srv->fs_read)
        return local.read_file(path, out, err);
    q = params();
    q->put("path", path);
    res = srv->await(srv->rpc.request("fs/read_text_file", q), 60000, false, err);
    if (!res)
        return false;
    content = json::member(res, "content");
    out->clear();
    if (json::is_string(content))
        out->append(content->string.c_str(), content->string.size());
    delete res;
    return true;
}

bool Sess::write_file(const char* path, const char* s, size_t n, Buf* err)
{
    Value* q;
    Value* res;
    if (!srv->fs_write)
        return local.write_file(path, s, n, err);
    q = params();
    q->put("path", path);
    q->put("content", json::new_string(s, n));
    res = srv->await(srv->rpc.request("fs/write_text_file", q), 60000, false, err);
    if (!res)
        return false;
    delete res;
    return true;
}

void Sess::run(const char* command, const char* cwd, int timeout_s, RunResult* r)
{
    Value* q;
    Value* res;
    Value* args;
    const Value* status;
    Buf err, term;
    long wait_id;

    if (!srv->terminal) {
        local.run(command, cwd, timeout_s, r);
        return;
    }
    q = params();
    q->put("command", "/bin/sh");
    args = q->put("args", array());
    args->add(json::new_string("-c"));
    args->add(json::new_string(command));
    if (cwd)
        q->put("cwd", cwd);
    q->put("outputByteLimit", 65536L);
    res = srv->await(srv->rpc.request("terminal/create", q), 60000, false, &r->error);
    if (!res)
        return;
    term.set(json::text(json::member(res, "terminalId")));
    delete res;
    r->started = true;

    /* Show it where the call is shown. */
    if (!running.empty()) {
        Value* u = object();
        Value* t = object();
        u->put("sessionUpdate", "tool_call_update");
        u->put("toolCallId", running.c_str());
        t->put("type", "terminal");
        t->put("terminalId", term.c_str());
        u->put("content", array())->add(t);
        update(u);
        term_id = term;
    }

    q = params();
    q->put("terminalId", term.c_str());
    wait_id = srv->rpc.request("terminal/wait_for_exit", q);
    res = srv->await(wait_id, timeout_s > 0 ? timeout_s * 1000 : 120000, true, &err);
    if (!res && !srv->rpc.closed()) {
        /* Cancelled, or out of time: stop it, then let it end. */
        if (srv->cancelled)
            r->interrupted = true;
        else
            r->timed_out = true;
        q = params();
        q->put("terminalId", term.c_str());
        delete srv->await(srv->rpc.request("terminal/kill", q), 10000, false, &err);
        res = srv->await(wait_id, 10000, false, &err);
    }
    delete res;

    q = params();
    q->put("terminalId", term.c_str());
    res = srv->await(srv->rpc.request("terminal/output", q), 60000, false, &err);
    if (res) {
        const Value* out = json::member(res, "output");
        if (json::truth(json::member(res, "truncated")))
            r->output.append("[... the start of the output was left out ...]\n");
        if (json::is_string(out))
            r->output.append(out->string.c_str(), out->string.size());
        status = json::member(res, "exitStatus");
        if (json::member(status, "exitCode") &&
            json::member(status, "exitCode")->type == Value::T_NUMBER) {
            r->exited = true;
            r->code = (int)json::integer(json::member(status, "exitCode"));
        } else if (json::is_string(json::member(status, "signal"))) {
            /* The protocol names signals; the result wants a number. */
            r->code = 0;
            r->output.appendf("\n[ended by signal %s]\n",
                              json::text(json::member(status, "signal")));
        }
        delete res;
    }
    q = params();
    q->put("terminalId", term.c_str());
    delete srv->await(srv->rpc.request("terminal/release", q), 10000, false, &err);
}

/* ---- the host's own tools ------------------------------------------------ */

void HostTool::prepare(const json::Value* args, ToolCtx&, Prepared* p)
{
    Buf a;
    p->title.set(spec_->name.c_str());
    if (json::count(args) > 0) {
        args->write(&a);
        if (a.size() > 80) {
            a.truncate(77);
            a.append("...");
        }
        p->title.appendf(" %s", a.c_str());
    }
    /* What "Always allow" remembers; not a shell command. */
    if (spec_->kind == KIND_EXECUTE)
        p->command.appendf("@%s", spec_->name.c_str());
}

bool HostTool::execute(const json::Value* args, ToolCtx&, const Prepared&, Buf* result)
{
    Server* srv = s_->srv;
    Value* q = object();
    Value* res;
    Buf text, err;
    const Value* content;
    long rid;
    bool ok;
    int i;

    q->put("sessionId", s_->id.c_str());
    q->put("toolCallId", s_->running.c_str());
    q->put("name", spec_->name.c_str());
    args->write(&text);
    q->put("arguments", json::parse(text.c_str(), text.size(), 0));
    rid = srv->rpc.request("_ttr/tool", q);
    res = srv->await(rid, -1, true, &err);
    if (!res && srv->cancelled && !srv->rpc.closed()) {
        /* The host was told of the cancel too: it stops the tool and
         * answers. Give it a moment to. */
        err.clear();
        res = srv->await(rid, 10000, false, &err);
    }
    if (!res) {
        result->set(err.c_str());
        return false;
    }
    /* As MCP's tools/call result: content blocks, and isError. */
    content = json::member(res, "content");
    for (i = 0; i < json::count(content); i++) {
        const Value* t = json::member(json::item(content, i), "text");
        if (json::is_string(t))
            result->append(t->string.c_str(), t->string.size());
    }
    ok = !json::truth(json::member(res, "isError"));
    delete res;
    return ok;
}

/* A loaded conversation, told to the host as it was. */
void Sess::replay()
{
    Transcript& t = agent->transcript();
    int i, k;
    for (i = 0; i < t.size(); i++) {
        const Message& m = t.at(i);
        Value* u;
        if (m.role == ROLE_SYSTEM)
            continue;
        if (m.role == ROLE_TOOL) {
            Value* c = object();
            u = object();
            u->put("sessionUpdate", "tool_call_update");
            u->put("toolCallId", m.tool_call_id.c_str());
            u->put("status", "completed");
            c->put("type", "content");
            c->put("content", text_block(m.content.c_str(), strlen(m.content.c_str())));
            u->put("content", array())->add(c);
            update(u);
            continue;
        }
        if (!m.content.empty()) {
            u = object();
            u->put("sessionUpdate",
                   m.role == ROLE_USER ? "user_message_chunk" : "agent_message_chunk");
            u->put("content", text_block(m.content.c_str(), m.content.size()));
            update(u);
        }
        for (k = 0; k < m.call_count(); k++) {
            const ToolCall& call = m.call(k);
            Tool* tool = tools.find(call.name.c_str());
            Value* args = json::parse(call.args.c_str(), call.args.size(), 0);
            Prepared p;
            /* The title, without doing anything: prepare() of read,
             * list, search and run only looks at the arguments. */
            if (tool && args && args->type == Value::T_OBJECT && tool->kind() != KIND_EDIT)
                tool->prepare(args, ctx, &p);
            delete args;
            update(call_update("tool_call", call, tool ? tool->kind() : KIND_READ, p,
                               "in_progress"));
        }
    }
}

/* ---- the server ---------------------------------------------------------- */

Server::Server(const Settings& s, int in_fd, int out_fd)
    : rpc(in_fd, out_fd), settings(s),
      provider(&tcp, s.endpoint.c_str(), s.model.c_str(), s.api_key.c_str()),
      cancelled(false), fs_read(false), fs_write(false), terminal(false), notices(false),
      context_size(-1)
{
    tcp.set_interrupter(this);
    config_path("sessions", &sessions_dir);
}

Server::~Server()
{
    int i;
    for (i = 0; i < sessions_.size(); i++)
        delete (Sess*)sessions_.at(i);
    for (i = 0; i < requests_.size(); i++)
        delete (Value*)requests_.at(i);
    for (i = 0; i < responses_.size(); i++)
        delete (Value*)responses_.at(i);
    for (i = 0; i < host_tools.size(); i++)
        delete (HostToolSpec*)host_tools.at(i);
}

void Server::sort()
{
    Value* m;
    rpc.pump();
    while ((m = rpc.take()) != 0) {
        if (Rpc::is_response(m)) {
            responses_.add(m);
        } else if (Rpc::is_notification(m) &&
                   strcmp(json::text(json::member(m, "method")), "session/cancel") == 0) {
            cancelled = true;
            delete m;
        } else {
            requests_.add(m);
        }
    }
}

Value* Server::await(long id, int timeout_ms, bool stop_on_cancel, Buf* err)
{
    time_t deadline = time(0) + (timeout_ms > 0 ? (timeout_ms + 999) / 1000 : 0);
    for (;;) {
        struct pollfd pf;
        int i;
        sort();
        for (i = 0; i < responses_.size(); i++) {
            Value* m = (Value*)responses_.at(i);
            if (json::integer(json::member(m, "id"), -1) != id)
                continue;
            responses_.remove(i);
            if (json::member(m, "error")) {
                const char* msg = json::text(json::member(json::member(m, "error"), "message"),
                                             "the host refused");
                err->set(msg);
                delete m;
                return 0;
            } else {
                /* Hand over the result alone: an object of its own. */
                Buf text;
                Value* res;
                if (json::member(m, "result"))
                    json::member(m, "result")->write(&text);
                else
                    text.set("{}");
                res = json::parse(text.c_str(), text.size(), 0);
                delete m;
                return res ? res : object();
            }
        }
        if (rpc.closed()) {
            err->set("the host is gone");
            return 0;
        }
        if (stop_on_cancel && cancelled) {
            err->set("cancelled");
            return 0;
        }
        if (timeout_ms > 0 && time(0) >= deadline) {
            err->set("the host did not answer");
            return 0;
        }
        pf.fd = rpc.in_fd();
        pf.events = POLLIN;
        pf.revents = 0;
        poll(&pf, 1, timeout_ms > 0 ? 1000 : -1);
    }
}

Sess* Server::find(const Value* params)
{
    const char* id = json::text(json::member(params, "sessionId"));
    int i;
    for (i = 0; i < sessions_.size(); i++)
        if (((Sess*)sessions_.at(i))->id.equals(id))
            return (Sess*)sessions_.at(i);
    return 0;
}

void Server::on_initialize(const Value* id, const Value* p)
{
    const Value* caps = json::member(p, "clientCapabilities");
    Value* r = object();
    Value* ac = object();
    Value* pc = object();
    Value* info = object();
    fs_read = json::truth(json::member(json::member(caps, "fs"), "readTextFile"));
    fs_write = json::truth(json::member(json::member(caps, "fs"), "writeTextFile"));
    terminal = json::truth(json::member(caps, "terminal"));
    notices = json::member(json::member(caps, "session"), "notices") != 0;
    take_host_tools(json::member(json::member(caps, "_meta"), "ttr/tools"));
    r->put("protocolVersion", 1L);
    ac->put("loadSession", true);
    pc->put("image", false);
    pc->put("audio", false);
    pc->put("embeddedContext", true);
    ac->put("promptCapabilities", pc);
    r->put("agentCapabilities", ac);
    info->put("name", "ttra");
    info->put("title", "ttra");
    info->put("version", "0.1");
    r->put("agentInfo", info);
    r->put("authMethods", array());
    rpc.respond(id, r);
}

/* [{"name", "description", "inputSchema", "kind"}, ...]: the host's
 * tools, for the sessions opened from here on. A name the agent has
 * already is left out. */
void Server::take_host_tools(const Value* list)
{
    Registry standard;
    int i;
    add_standard_tools(&standard);
    for (i = 0; i < host_tools.size(); i++)
        delete (HostToolSpec*)host_tools.at(i);
    host_tools.truncate(0);
    for (i = 0; i < json::count(list); i++) {
        const Value* t = json::item(list, i);
        const char* name = json::text(json::member(t, "name"));
        const char* kind = json::text(json::member(t, "kind"));
        const Value* schema = json::member(t, "inputSchema");
        HostToolSpec* spec;
        int k;
        bool dup = standard.find(name) != 0;
        for (k = 0; k < host_tools.size(); k++)
            if (((HostToolSpec*)host_tools.at(k))->name.equals(name))
                dup = true;
        if (!*name || dup || strspn(name, "abcdefghijklmnopqrstuvwxyz0123456789_-") !=
                                 strlen(name)) {
            fprintf(stderr, "ttra: the host's tool \"%s\" is left out\n", name);
            continue;
        }
        spec = new HostToolSpec;
        spec->name.set(name);
        spec->description.set(json::text(json::member(t, "description")));
        if (schema && schema->type == Value::T_OBJECT)
            schema->write(&spec->parameters);
        else
            spec->parameters.set("{\"type\":\"object\",\"properties\":{}}");
        spec->kind = strcmp(kind, "read") == 0     ? KIND_READ
                     : strcmp(kind, "search") == 0 ? KIND_SEARCH
                     : strcmp(kind, "edit") == 0   ? KIND_EDIT
                                                   : KIND_EXECUTE;
        host_tools.add(spec);
    }
}

/* {"sessionId":..., "modes":{...}} */
Value* Server::session_result(Sess* s)
{
    static const char* const ids[] = { "ask", "auto", "read" };
    static const char* const names[] = { "Ask", "Auto", "Read only" };
    static const char* const about[] = {
        "Edits and commands ask first",
        "Edits and commands in the working directory do not ask",
        "No edits and no commands"
    };
    Value* r = object();
    Value* modes = object();
    Value* list = array();
    int i;
    r->put("sessionId", s->id.c_str());
    modes->put("currentModeId", mode_id(s->agent->mode));
    for (i = 0; i < 3; i++) {
        Value* m = object();
        m->put("id", ids[i]);
        m->put("name", names[i]);
        m->put("description", about[i]);
        list->add(m);
    }
    modes->put("availableModes", list);
    r->put("modes", modes);
    return r;
}

void Server::on_new(const Value* id, const Value* p)
{
    const char* cwd = json::text(json::member(p, "cwd"));
    Sess* s;
    Buf err;
    if (cwd[0] != '/') {
        rpc.respond_error(id, RPC_INVALID_PARAMS, "cwd must be an absolute path");
        return;
    }
    if (json::count(json::member(p, "mcpServers")) > 0) {
        rpc.respond_error(id, RPC_INVALID_PARAMS, "ttra has no MCP: mcpServers must be empty");
        return;
    }
    s = new Sess(this, cwd);
    if (s->file.create(sessions_dir.c_str(), cwd, &err)) {
        s->id.set(s->file.id());
        s->agent->set_session(&s->file);
    } else {
        /* Not saved; it still needs a name. */
        s->id.appendf("unsaved-%d", sessions_.size() + 1);
        fprintf(stderr, "ttra: the conversation will not be saved: %s\n", err.c_str());
    }
    s->agent->start();
    sessions_.add(s);
    rpc.respond(id, session_result(s));
}

void Server::on_load(const Value* id, const Value* p)
{
    const char* sid = json::text(json::member(p, "sessionId"));
    const char* cwd = json::text(json::member(p, "cwd"));
    Sess* s;
    Buf path, old_cwd, err;
    Value* r;
    if (!*sid || strchr(sid, '/') || cwd[0] != '/') {
        rpc.respond_error(id, RPC_INVALID_PARAMS, "sessionId and an absolute cwd are needed");
        return;
    }
    path.appendf("%s/%s.jsonl", sessions_dir.c_str(), sid);
    s = new Sess(this, cwd);
    if (!s->file.load(path.c_str(), &s->agent->transcript(), &old_cwd, &err)) {
        delete s;
        rpc.respond_error(id, RPC_NOT_FOUND, err.c_str());
        return;
    }
    s->id.set(sid);
    s->agent->set_session(&s->file);
    sessions_.add(s);
    s->replay();
    r = session_result(s);
    rpc.respond(id, r);
}

/* The prompt's blocks as the text the model gets. */
static void prompt_text(const Value* blocks, Buf* out)
{
    int i;
    for (i = 0; i < json::count(blocks); i++) {
        const Value* b = json::item(blocks, i);
        const char* type = json::text(json::member(b, "type"));
        if (strcmp(type, "text") == 0) {
            const Value* t = json::member(b, "text");
            if (json::is_string(t))
                out->append(t->string.c_str(), t->string.size());
        } else if (strcmp(type, "resource_link") == 0) {
            /* A file the user points at: its name; the model reads it. */
            const char* uri = json::text(json::member(b, "uri"));
            if (strncmp(uri, "file://", 7) == 0)
                uri += 7;
            if (!out->empty())
                out->push('\n');
            out->appendf("[The user refers to the file %s]\n", uri);
        } else if (strcmp(type, "resource") == 0) {
            /* Text the host sends along: a selection, an unsaved file. */
            const Value* res = json::member(b, "resource");
            const Value* t = json::member(res, "text");
            const char* uri = json::text(json::member(res, "uri"));
            if (strncmp(uri, "file://", 7) == 0)
                uri += 7;
            if (json::is_string(t)) {
                /* "path#L3-L9": lines 3 to 9 of the file. */
                const char* hash = strstr(uri, "#L");
                long l1 = 0, l2 = 0;
                if (!out->empty())
                    out->push('\n');
                if (hash && sscanf(hash, "#L%ld-L%ld", &l1, &l2) == 2 && l1 > 0 && l2 > l1)
                    out->appendf("[Lines %ld-%ld of %.*s:]\n", l1, l2, (int)(hash - uri), uri);
                else if (hash && sscanf(hash, "#L%ld", &l1) == 1 && l1 > 0)
                    out->appendf("[Line %ld of %.*s:]\n", l1, (int)(hash - uri), uri);
                else
                    out->appendf("[From %s:]\n", uri);
                out->append(t->string.c_str(), t->string.size());
                out->push('\n');
            }
        }
    }
}

void Server::on_prompt(const Value* id, const Value* p)
{
    Sess* s = find(p);
    Buf text, err;
    StopReason r;
    Value* res;
    const char* why = "end_turn";
    if (!s) {
        rpc.respond_error(id, RPC_NOT_FOUND, "no such session");
        return;
    }
    prompt_text(json::member(p, "prompt"), &text);
    if (text.empty()) {
        rpc.respond_error(id, RPC_INVALID_PARAMS, "the prompt has no text");
        return;
    }
    cancelled = false;
    r = s->agent->prompt(text.c_str(), &err);
    switch (r) {
    case STOP_ERROR:
        rpc.respond_error(id, RPC_INTERNAL_ERROR, err.c_str());
        return;
    case STOP_MAX_TOKENS: why = "max_tokens"; break;
    case STOP_MAX_REQUESTS: why = "max_turn_requests"; break;
    case STOP_CANCELLED: why = "cancelled"; break;
    default: break;
    }
    res = object();
    res->put("stopReason", why);
    rpc.respond(id, res);
}

void Server::on_set_mode(const Value* id, const Value* p)
{
    Sess* s = find(p);
    if (!s)
        rpc.respond_error(id, RPC_NOT_FOUND, "no such session");
    else if (!mode_from(json::text(json::member(p, "modeId")), &s->agent->mode))
        rpc.respond_error(id, RPC_INVALID_PARAMS, "the modes are ask, auto and read");
    else
        rpc.respond(id, 0);
}

void Server::dispatch(const Value* m)
{
    const char* method = json::text(json::member(m, "method"));
    const Value* id = json::member(m, "id");
    const Value* p = json::member(m, "params");
    if (!id)
        return;     /* a notification we have no use for */
    if (strcmp(method, "initialize") == 0)
        on_initialize(id, p);
    else if (strcmp(method, "authenticate") == 0)
        rpc.respond(id, 0);
    else if (strcmp(method, "session/new") == 0)
        on_new(id, p);
    else if (strcmp(method, "session/load") == 0)
        on_load(id, p);
    else if (strcmp(method, "session/prompt") == 0)
        on_prompt(id, p);
    else if (strcmp(method, "session/set_mode") == 0)
        on_set_mode(id, p);
    else
        rpc.respond_error(id, RPC_METHOD_NOT_FOUND, method);
}

int Server::run()
{
    for (;;) {
        sort();
        if (requests_.size() > 0) {
            Value* m = (Value*)requests_.at(0);
            requests_.remove(0);
            dispatch(m);
            delete m;
            continue;
        }
        if (rpc.closed())
            return 0;
        {
            struct pollfd pf;
            pf.fd = rpc.in_fd();
            pf.events = POLLIN;
            pf.revents = 0;
            if (poll(&pf, 1, -1) < 0 && errno != EINTR)
                return 1;
        }
    }
}

} /* namespace */

int acp_serve(const Settings& settings, int in_fd, int out_fd)
{
    Server server(settings, in_fd, out_fd);
    return server.run();
}

} /* namespace ta */
