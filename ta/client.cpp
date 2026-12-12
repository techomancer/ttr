#include "client.h"

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

namespace ta {

using json::Value;

Client::Client(ClientHandler* h)
    : h_(h), rpc_(0), pid_(-1), to_(-1), from_(-1), init_id_(0), session_req_id_(0),
      prompt_id_(0), tools_(0), told_gone_(false)
{
}

Client::~Client()
{
    stop();
    delete tools_;
}

void Client::add_tool(const char* name, const char* description, const char* input_schema,
                      const char* kind)
{
    Value* t;
    Value* schema = input_schema ? json::parse(input_schema, strlen(input_schema), 0) : 0;
    if (!tools_)
        tools_ = new Value(Value::T_ARRAY);
    t = tools_->add(new Value(Value::T_OBJECT));
    t->put("name", name);
    t->put("description", description);
    if (schema)
        t->put("inputSchema", schema);
    t->put("kind", kind);
}

int Client::fd() const { return from_; }

void Client::stop()
{
    int i;
    delete rpc_;
    rpc_ = 0;
    if (to_ >= 0)
        close(to_);
    if (from_ >= 0)
        close(from_);
    to_ = from_ = -1;
    if (pid_ > 0) {
        /* Closing its stdin ends it; make sure, and do not leave a
         * zombie. */
        int status;
        for (i = 0; i < 20 && waitpid(pid_, &status, WNOHANG) == 0; i++)
            usleep(25000);
        if (i == 20) {
            kill(pid_, SIGTERM);
            waitpid(pid_, &status, 0);
        }
    }
    pid_ = -1;
    for (i = 0; i < owed_ids_.size(); i++)
        delete (Value*)owed_ids_.at(i);
    owed_ids_.truncate(0);
    session_.clear();
    init_id_ = session_req_id_ = prompt_id_ = 0;
}

bool Client::start(const char* program, const char* cwd, unsigned caps, const char* const* env,
                   const char* session_id, Buf* err)
{
    int in[2], out[2];
    Value* p;
    Value* cc;
    Value* fs;
    Value* info;

    stop();
    told_gone_ = false;
    if (pipe(in) != 0)
        goto fail;
    if (pipe(out) != 0) {
        close(in[0]);
        close(in[1]);
        goto fail;
    }
    pid_ = fork();
    if (pid_ < 0) {
        close(in[0]);
        close(in[1]);
        close(out[0]);
        close(out[1]);
        goto fail;
    }
    if (pid_ == 0) {
        int i;
        dup2(in[0], 0);
        dup2(out[1], 1);
        close(in[0]);
        close(in[1]);
        close(out[0]);
        close(out[1]);
        for (i = 0; env && env[i]; i++) {
            /* putenv keeps the pointer; the child never returns. */
            char* copy = (char*)malloc(strlen(env[i]) + 1);
            if (copy) {
                strcpy(copy, env[i]);
                putenv(copy);
            }
        }
        signal(SIGINT, SIG_IGN);    /* the host's Ctrl+C is not ours */
        execlp(program, program, "--acp", (char*)0);
        _exit(127);
    }
    close(in[0]);
    close(out[1]);
    to_ = in[1];
    from_ = out[0];
    fcntl(to_, F_SETFD, FD_CLOEXEC);
    fcntl(from_, F_SETFD, FD_CLOEXEC);
    /* A ttra that died must be an error from write(), not our end. */
    signal(SIGPIPE, SIG_IGN);
    rpc_ = new Rpc(from_, to_);
    cwd_.set(cwd);
    load_id_.set(session_id ? session_id : "");

    p = new Value(Value::T_OBJECT);
    p->put("protocolVersion", 1L);
    cc = p->put("clientCapabilities", new Value(Value::T_OBJECT));
    fs = cc->put("fs", new Value(Value::T_OBJECT));
    fs->put("readTextFile", (caps & CAP_FS_READ) != 0);
    fs->put("writeTextFile", (caps & CAP_FS_WRITE) != 0);
    cc->put("terminal", (caps & CAP_TERMINAL) != 0);
    if (tools_) {
        /* Our own, where the protocol leaves room for it. */
        Buf text;
        tools_->write(&text);
        cc->put("_meta", new Value(Value::T_OBJECT))
            ->put("ttr/tools", json::parse(text.c_str(), text.size(), 0));
    }
    info = p->put("clientInfo", new Value(Value::T_OBJECT));
    info->put("name", "ttr");
    info->put("title", "ttr");
    info->put("version", "0.1");
    init_id_ = rpc_->request("initialize", p);
    return true;

fail:
    err->set(strerror(errno));
    pid_ = -1;
    return false;
}

void Client::gone(const char* why)
{
    if (told_gone_)
        return;
    told_gone_ = true;
    if (prompt_id_) {
        prompt_id_ = 0;
        h_->turn_ended("", why);
    }
    session_.clear();
    h_->agent_gone(why);
}

void Client::readable()
{
    Value* m;
    if (!rpc_)
        return;
    rpc_->pump();
    while (rpc_ && (m = rpc_->take()) != 0) {
        handle(m);
        delete m;
    }
    if (rpc_ && rpc_->closed()) {
        /* Did it start at all? 127 is exec's failure. */
        int status = 0;
        const char* why = "the agent ended";
        /* The pipe closes a moment before the process can be reaped:
         * wait for that, briefly (100 ms), not for one that lives on. */
        int tries = 0, r = 0;
        while (pid_ > 0 && (r = waitpid(pid_, &status, WNOHANG)) == 0 && tries++ < 100)
            usleep(1000);
        if (pid_ > 0 && r == pid_) {
            if (WIFEXITED(status) && WEXITSTATUS(status) == 127)
                why = "ttra could not be started";
            pid_ = -1;
        }
        gone(why);
    }
}

void Client::handle(const Value* m)
{
    if (Rpc::is_response(m))
        on_response(m);
    else if (Rpc::is_request(m))
        on_request(m);
    else if (strcmp(json::text(json::member(m, "method")), "session/update") == 0)
        on_update(json::member(m, "params"));
}

void Client::on_response(const Value* m)
{
    long id = json::integer(json::member(m, "id"), -1);
    const Value* error = json::member(m, "error");
    const Value* result = json::member(m, "result");
    const char* msg = json::text(json::member(error, "message"), "the agent refused");

    if (id == init_id_) {
        Value* p;
        init_id_ = 0;
        if (error || json::integer(json::member(result, "protocolVersion"), 0) != 1) {
            gone(error ? msg : "the agent speaks another version of the protocol");
            return;
        }
        p = new Value(Value::T_OBJECT);
        p->put("cwd", cwd_.c_str());
        p->put("mcpServers", new Value(Value::T_ARRAY));
        if (!load_id_.empty()) {
            p->put("sessionId", load_id_.c_str());
            session_req_id_ = rpc_->request("session/load", p);
        } else {
            session_req_id_ = rpc_->request("session/new", p);
        }
    } else if (id == session_req_id_) {
        session_req_id_ = 0;
        if (error) {
            gone(msg);
            return;
        }
        session_.set(load_id_.empty() ? json::text(json::member(result, "sessionId"))
                                      : load_id_.c_str());
        h_->agent_ready(session_.c_str(),
                        json::text(json::member(json::member(result, "modes"), "currentModeId"),
                                   "ask"));
    } else if (id == prompt_id_) {
        prompt_id_ = 0;
        if (error)
            h_->turn_ended("", msg);
        else
            h_->turn_ended(json::text(json::member(result, "stopReason"), "end_turn"), "");
    }
    /* Anything else answers a request whose answer we do not need
     * (set_mode). */
}

/* The text of a content block, onto out. */
static void block_text(const Value* block, Buf* out)
{
    const Value* t = json::member(block, "text");
    if (strcmp(json::text(json::member(block, "type")), "text") == 0 && json::is_string(t))
        out->append(t->string.c_str(), t->string.size());
}

static void read_call(const Value* u, ToolCallInfo* c)
{
    const Value* loc = json::item(json::member(u, "locations"), 0);
    const Value* content = json::member(u, "content");
    int i;
    c->id.set(json::text(json::member(u, "toolCallId")));
    c->title.set(json::text(json::member(u, "title")));
    c->kind.set(json::text(json::member(u, "kind")));
    c->status.set(json::text(json::member(u, "status")));
    c->path.set(json::text(json::member(loc, "path")));
    c->line = json::integer(json::member(loc, "line"), 0);
    c->has_content = content != 0 && content->type == Value::T_ARRAY;
    for (i = 0; i < json::count(content); i++) {
        const Value* item = json::item(content, i);
        const char* type = json::text(json::member(item, "type"));
        if (strcmp(type, "diff") == 0) {
            const Value* o = json::member(item, "oldText");
            const Value* n = json::member(item, "newText");
            c->has_diff = true;
            c->diff_path.set(json::text(json::member(item, "path")));
            c->diff_is_new = !json::is_string(o);
            if (json::is_string(o))
                c->old_text.append(o->string.c_str(), o->string.size());
            if (json::is_string(n))
                c->new_text.append(n->string.c_str(), n->string.size());
        } else if (strcmp(type, "terminal") == 0) {
            c->terminal_id.set(json::text(json::member(item, "terminalId")));
        } else if (strcmp(type, "content") == 0) {
            block_text(json::member(item, "content"), &c->text);
        }
    }
}

void Client::on_update(const Value* params)
{
    const Value* u = json::member(params, "update");
    const char* what = json::text(json::member(u, "sessionUpdate"));
    Buf text;
    if (strcmp(what, "agent_message_chunk") == 0) {
        block_text(json::member(u, "content"), &text);
        h_->agent_text(text.c_str(), text.size());
    } else if (strcmp(what, "agent_thought_chunk") == 0) {
        block_text(json::member(u, "content"), &text);
        h_->agent_thought(text.c_str(), text.size());
    } else if (strcmp(what, "user_message_chunk") == 0) {
        block_text(json::member(u, "content"), &text);
        h_->user_text(text.c_str(), text.size());
    } else if (strcmp(what, "tool_call") == 0 || strcmp(what, "tool_call_update") == 0) {
        ToolCallInfo c;
        read_call(u, &c);
        h_->tool_call(c, what[9] == '_');
    } else if (strcmp(what, "usage_update") == 0) {
        h_->usage(json::integer(json::member(u, "used")), json::integer(json::member(u, "size")));
    } else if (strcmp(what, "current_mode_update") == 0) {
        h_->mode_changed(json::text(json::member(u, "currentModeId")));
    }
    /* What we do not know is not for us. */
}

long Client::keep(const Value* id)
{
    Buf text;
    id->write(&text);
    owed_ids_.add(json::parse(text.c_str(), text.size(), 0));
    return owed_ids_.size();
}

Value* Client::owed(long token)
{
    /* Each token answers once. */
    Value* id;
    if (token < 1 || token > owed_ids_.size())
        return 0;
    id = (Value*)owed_ids_.at((int)token - 1);
    owed_ids_.set((int)token - 1, 0);
    return id;
}

void Client::on_request(const Value* m)
{
    const char* method = json::text(json::member(m, "method"));
    const Value* id = json::member(m, "id");
    const Value* p = json::member(m, "params");
    Buf err;

    if (strcmp(method, "session/request_permission") == 0) {
        const Value* opts = json::member(p, "options");
        int n = json::count(opts), i;
        PermissionOption* list = new PermissionOption[n ? n : 1];
        ToolCallInfo c;
        read_call(json::member(p, "toolCall"), &c);
        for (i = 0; i < n; i++) {
            const Value* o = json::item(opts, i);
            list[i].id.set(json::text(json::member(o, "optionId")));
            list[i].name.set(json::text(json::member(o, "name")));
            list[i].kind.set(json::text(json::member(o, "kind")));
        }
        h_->permission(keep(id), c, list, n);
        delete[] list;
    } else if (strcmp(method, "fs/read_text_file") == 0) {
        Buf out;
        if (h_->read_text_file(json::text(json::member(p, "path")), &out, &err)) {
            Value* r = new Value(Value::T_OBJECT);
            r->put("content", json::new_string(out.c_str(), out.size()));
            rpc_->respond(id, r);
        } else {
            rpc_->respond_error(id, RPC_INTERNAL_ERROR, err.c_str());
        }
    } else if (strcmp(method, "fs/write_text_file") == 0) {
        const Value* content = json::member(p, "content");
        const char* text = json::is_string(content) ? content->string.c_str() : "";
        size_t n = json::is_string(content) ? content->string.size() : 0;
        if (h_->write_text_file(json::text(json::member(p, "path")), text, n, &err))
            rpc_->respond(id, 0);
        else
            rpc_->respond_error(id, RPC_INTERNAL_ERROR, err.c_str());
    } else if (strcmp(method, "terminal/create") == 0) {
        const Value* args = json::member(p, "args");
        int n = json::count(args), i;
        const char** argv = new const char*[n + 1];
        Buf tid;
        for (i = 0; i < n; i++)
            argv[i] = json::text(json::item(args, i));
        argv[n] = 0;
        if (h_->terminal_create(json::text(json::member(p, "command")), argv, n,
                                json::text(json::member(p, "cwd"), 0),
                                json::integer(json::member(p, "outputByteLimit"), 0), &tid,
                                &err)) {
            Value* r = new Value(Value::T_OBJECT);
            r->put("terminalId", tid.c_str());
            rpc_->respond(id, r);
        } else {
            rpc_->respond_error(id, RPC_INTERNAL_ERROR, err.c_str());
        }
        delete[] argv;
    } else if (strcmp(method, "terminal/output") == 0) {
        Buf out;
        bool truncated = false;
        TerminalStatus st;
        Value* r = new Value(Value::T_OBJECT);
        h_->terminal_output(json::text(json::member(p, "terminalId")), &out, &truncated, &st);
        r->put("output", json::new_string(out.c_str(), strlen(out.c_str())));
        r->put("truncated", truncated);
        if (st.exited) {
            Value* e = r->put("exitStatus", new Value(Value::T_OBJECT));
            if (st.has_code)
                e->put("exitCode", (long)st.code);
            else
                e->put("exitCode", new Value());
            if (st.signal.empty())
                e->put("signal", new Value());
            else
                e->put("signal", st.signal.c_str());
        }
        rpc_->respond(id, r);
    } else if (strcmp(method, "terminal/wait_for_exit") == 0) {
        h_->terminal_wait(keep(id), json::text(json::member(p, "terminalId")));
    } else if (strcmp(method, "terminal/kill") == 0) {
        h_->terminal_kill(json::text(json::member(p, "terminalId")));
        rpc_->respond(id, 0);
    } else if (strcmp(method, "terminal/release") == 0) {
        h_->terminal_release(json::text(json::member(p, "terminalId")));
        rpc_->respond(id, 0);
    } else if (strcmp(method, "_ttr/tool") == 0) {
        long token = keep(id);
        const char* name = json::text(json::member(p, "name"));
        if (!h_->host_tool(token, name, json::member(p, "arguments"),
                           json::text(json::member(p, "toolCallId")))) {
            Value* owed_id = owed(token);
            Buf why;
            why.appendf("there is no tool \"%s\"", name);
            if (owed_id)
                rpc_->respond_error(owed_id, RPC_METHOD_NOT_FOUND, why.c_str());
            delete owed_id;
        }
    } else {
        rpc_->respond_error(id, RPC_METHOD_NOT_FOUND, method);
    }
}

bool Client::prompt(const char* text, const char* const* files, int nfiles,
                    const PromptText* texts, int ntexts)
{
    Value* p;
    Value* blocks;
    Value* b;
    int i;
    if (!rpc_ || session_.empty() || prompt_id_)
        return false;
    p = new Value(Value::T_OBJECT);
    p->put("sessionId", session_.c_str());
    blocks = p->put("prompt", new Value(Value::T_ARRAY));
    b = blocks->add(new Value(Value::T_OBJECT));
    b->put("type", "text");
    b->put("text", text);
    for (i = 0; i < nfiles; i++) {
        Buf uri;
        const char* slash = strrchr(files[i], '/');
        uri.appendf("file://%s", files[i]);
        b = blocks->add(new Value(Value::T_OBJECT));
        b->put("type", "resource_link");
        b->put("uri", uri.c_str());
        b->put("name", slash ? slash + 1 : files[i]);
    }
    for (i = 0; i < ntexts; i++) {
        Value* r;
        b = blocks->add(new Value(Value::T_OBJECT));
        b->put("type", "resource");
        r = b->put("resource", new Value(Value::T_OBJECT));
        r->put("uri", texts[i].uri);
        r->put("mimeType", "text/plain");
        r->put("text", json::new_string(texts[i].text, texts[i].n));
    }
    prompt_id_ = rpc_->request("session/prompt", p);
    return true;
}

void Client::cancel()
{
    Value* p;
    if (!rpc_ || session_.empty() || !prompt_id_)
        return;
    p = new Value(Value::T_OBJECT);
    p->put("sessionId", session_.c_str());
    rpc_->notify("session/cancel", p);
}

void Client::set_mode(const char* mode)
{
    Value* p;
    if (!rpc_ || session_.empty())
        return;
    p = new Value(Value::T_OBJECT);
    p->put("sessionId", session_.c_str());
    p->put("modeId", mode);
    rpc_->request("session/set_mode", p);
}

void Client::answer_permission(long token, const char* option_id)
{
    Value* id = owed(token);
    Value* r;
    Value* o;
    if (!id || !rpc_) {
        delete id;
        return;
    }
    r = new Value(Value::T_OBJECT);
    o = r->put("outcome", new Value(Value::T_OBJECT));
    if (option_id) {
        o->put("outcome", "selected");
        o->put("optionId", option_id);
    } else {
        o->put("outcome", "cancelled");
    }
    rpc_->respond(id, r);
    delete id;
}

void Client::terminal_exited(long token, const TerminalStatus& st)
{
    Value* id = owed(token);
    Value* r;
    if (!id || !rpc_) {
        delete id;
        return;
    }
    r = new Value(Value::T_OBJECT);
    if (st.has_code)
        r->put("exitCode", (long)st.code);
    else
        r->put("exitCode", new Value());
    if (st.signal.empty())
        r->put("signal", new Value());
    else
        r->put("signal", st.signal.c_str());
    rpc_->respond(id, r);
    delete id;
}

void Client::tool_result(long token, bool failed, const char* text, size_t n)
{
    Value* id = owed(token);
    Value* r;
    Value* b;
    if (!id || !rpc_) {
        delete id;
        return;
    }
    r = new Value(Value::T_OBJECT);
    b = r->put("content", new Value(Value::T_ARRAY))->add(new Value(Value::T_OBJECT));
    b->put("type", "text");
    b->put("text", json::new_string(text, n));
    r->put("isError", failed);
    rpc_->respond(id, r);
    delete id;
}

} /* namespace ta */
