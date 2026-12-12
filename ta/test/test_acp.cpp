/*
 * The protocol, end to end: a scripted host (ta::Client, as ttrcode will
 * use it) runs the real ttra --acp, whose model is a small HTTP server
 * in a child process that answers each request with the next reply of a
 * script. Usage: ta_acp_test PATH-TO-TTRA
 */
#include "../client.h"
#include "../tools.h"

#include <errno.h>
#include <netinet/in.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

using namespace ta;

static int failures = 0;
static int checks = 0;

#define CHECK(cond)                                                           \
    do {                                                                      \
        checks++;                                                             \
        if (!(cond)) {                                                        \
            failures++;                                                       \
            fprintf(stderr, "%s:%d: FAIL: %s\n", __FILE__, __LINE__, #cond);  \
        }                                                                     \
    } while (0)

static Buf g_tmp;

/* ---- the model ----------------------------------------------------------- */

struct Step {
    const char* text;
    const char* tool;       /* null: no call */
    const char* args;
    bool slow;              /* headers, then nothing: for cancelling */
};

static const Step k_script[] = {
    /* A: a turn through the host's files and terminal. */
    { "", "read", "{\"path\":\"buffer.c\"}", false },
    { "", "edit", "{\"path\":\"buffer.c\",\"old_text\":\"unsaved\",\"new_text\":\"edited\"}", false },
    { "", "run", "{\"command\":\"echo from-the-host\"}", false },
    { "All done.", 0, 0, false },
    /* B: cancelled while the model is answering; then on as before. */
    { "", 0, 0, true },
    { "After the cancel.", 0, 0, false },
    /* C: cancelled at a question. */
    { "", "run", "{\"command\":\"true\"}", false },
    /* D: a refusal. */
    { "", "write", "{\"path\":\"refused.txt\",\"content\":\"x\"}", false },
    { "Then not.", 0, 0, false },
    /* E: a command stopped while it runs. */
    { "", "run", "{\"command\":\"sleep 30\"}", false },
    /* F: read-only mode. */
    { "", "run", "{\"command\":\"true\"}", false },
    { "I may not.", 0, 0, false },
    /* G: a host that offers nothing: ttra's own files and processes. */
    { "", "write", "{\"path\":\"on-disk.txt\",\"content\":\"real\\n\"}", false },
    { "", "run", "{\"command\":\"cat on-disk.txt; echo ran-locally\"}", false },
    { "Local.", 0, 0, false },
    /* H: the host's own tools. */
    { "", "build", "{\"target\":\"all\"}", false },
    { "", "build", "{}", false },
    { "", "where", "{}", false },
    { "Built.", 0, 0, false },
    { "", "build", "{\"slow\":true}", false }
};

static void sse(Buf* out, const Step& s, int n)
{
    if (*s.text) {
        out->append("data: {\"choices\":[{\"delta\":{\"content\":");
        json::quote(out, s.text);
        out->append("}}]}\n\n");
    }
    if (s.tool) {
        out->appendf("data: {\"choices\":[{\"delta\":{\"tool_calls\":[{\"index\":0,\"id\":\"call%d\","
                     "\"function\":{\"name\":\"%s\",\"arguments\":", n, s.tool);
        json::quote(out, s.args);
        out->append("}}]}}]}\n\n");
    }
    out->appendf("data: {\"choices\":[{\"delta\":{},\"finish_reason\":\"%s\"}]}\n\n",
                 s.tool ? "tool_calls" : "stop");
    out->append("data: {\"choices\":[],\"usage\":{\"prompt_tokens\":100,\"completion_tokens\":5}}\n\n"
                "data: [DONE]\n\n");
}

/* Serves the script, one reply per chat request, and keeps each
 * request's body in a file for the test to look at. Never returns. */
static void serve(int ls)
{
    int n = 0;
    for (;;) {
        int fd = accept(ls, 0, 0);
        Buf req, reply, body;
        const char* end = 0;
        size_t need = 0;
        if (fd < 0)
            continue;
        for (;;) {
            char tmp[4096];
            long got = (long)read(fd, tmp, sizeof(tmp));
            if (got <= 0)
                break;
            req.append(tmp, (size_t)got);
            if (!end && (end = strstr(req.c_str(), "\r\n\r\n")) != 0) {
                const char* cl = strstr(req.c_str(), "Content-Length:");
                need = (size_t)(end + 4 - req.c_str()) + (cl ? (size_t)atol(cl + 15) : 0);
            }
            if (end && req.size() >= need)
                break;
            /* The buffer may have moved. */
            end = end ? strstr(req.c_str(), "\r\n\r\n") : 0;
        }
        end = strstr(req.c_str(), "\r\n\r\n");
        if (!end || strncmp(req.c_str(), "POST ", 5) != 0 ||
            !strstr(req.c_str(), "/chat/completions")) {
            reply.set("HTTP/1.1 404 Not Found\r\nContent-Length: 2\r\n\r\n{}");
        } else if (n >= (int)(sizeof(k_script) / sizeof(k_script[0]))) {
            reply.set("HTTP/1.1 500 Oops\r\nContent-Length: 30\r\n\r\n{\"error\":\"the script ran out\"}");
        } else {
            Buf path;
            FILE* f;
            path.appendf("%s/request-%d.json", g_tmp.c_str(), n);
            f = fopen(path.c_str(), "w");
            if (f) {
                fputs(end + 4, f);
                fclose(f);
            }
            if (k_script[n].slow) {
                /* Headers, and then the model "thinks" until the
                 * connection is given up. */
                const char* h = "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n";
                char tmp[64];
                if (write(fd, h, strlen(h)) > 0)
                    while (read(fd, tmp, sizeof(tmp)) > 0)
                        ;
                n++;
                close(fd);
                continue;
            }
            sse(&body, k_script[n], n);
            n++;
            reply.appendf("HTTP/1.1 200 OK\r\nContent-Type: text/event-stream\r\n"
                          "Content-Length: %lu\r\n\r\n", (unsigned long)body.size());
            reply.append(body.c_str(), body.size());
        }
        if (write(fd, reply.c_str(), reply.size()) < 0) {
            /* The agent went away; so be it. */
        }
        close(fd);
    }
}

static bool request_has(int n, const char* what)
{
    Buf path, text;
    char tmp[4096];
    size_t got;
    FILE* f;
    path.appendf("%s/request-%d.json", g_tmp.c_str(), n);
    f = fopen(path.c_str(), "r");
    if (!f)
        return false;
    while ((got = fread(tmp, 1, sizeof(tmp), f)) > 0)
        text.append(tmp, got);
    fclose(f);
    return strstr(text.c_str(), what) != 0;
}

/* ---- the host ------------------------------------------------------------ */

class Host : public ClientHandler {
public:
    Client* client;
    Buf log;            /* what happened, in order */
    Buf said, thought, users;
    Buf session, mode, stop, error, gone;
    bool ready, ended;
    long used, size;
    /* An open document with unsaved text: not on disk at all. */
    Buf doc_path, doc;
    /* Permissions: what to answer, in order; then "reject_once". */
    const char* const* answers;
    int nanswers, next;
    bool cancel_at_permission;
    /* The terminal: one command at a time. */
    Buf term_cmd, term_out;
    TerminalStatus term_st;
    long term_wait;         /* a wait owed an answer; 0: none */
    bool term_released;
    bool cancel_at_wait;
    /* The host's tools: a call answered on the next turn of the loop. */
    long tool_token;
    bool tool_failed;
    Buf tool_answer;

    Host() : client(0), ready(false), ended(false), used(-1), size(-1), answers(0), nanswers(0),
             next(0), cancel_at_permission(false), term_wait(0), term_released(false),
             cancel_at_wait(false), tool_token(0), tool_failed(false) {}

    virtual void agent_ready(const char* id, const char* m)
    {
        session.set(id);
        mode.set(m);
        ready = true;
    }
    virtual void agent_gone(const char* why) { gone.set(why); }
    virtual void agent_text(const char* s, size_t n) { said.append(s, n); }
    virtual void agent_thought(const char* s, size_t n) { thought.append(s, n); }
    virtual void user_text(const char* s, size_t n)
    {
        users.append(s, n);
        users.push('|');
    }
    virtual void tool_call(const ToolCallInfo& c, bool is_update)
    {
        log.appendf("%s:%s:%s", is_update ? "update" : "call", c.kind.c_str(), c.status.c_str());
        if (c.has_diff)
            log.appendf(":diff(%s->%s)", c.diff_is_new ? "(new)" : c.old_text.c_str(),
                        c.new_text.c_str());
        if (!c.terminal_id.empty())
            log.appendf(":term(%s)", c.terminal_id.c_str());
        if (!is_update)
            log.appendf(":[%s]", c.title.c_str());
        log.push(' ');
    }
    virtual void usage(long u, long s)
    {
        used = u;
        size = s;
    }
    virtual void turn_ended(const char* s, const char* e)
    {
        stop.set(s);
        error.set(e);
        ended = true;
    }
    virtual void permission(long token, const ToolCallInfo& c, const PermissionOption* o, int n)
    {
        int i;
        log.appendf("ask:%s:", c.id.c_str());
        for (i = 0; i < n; i++)
            log.appendf("%s%s", i ? "," : "", o[i].id.c_str());
        log.push(' ');
        if (cancel_at_permission) {
            client->cancel();
            client->answer_permission(token, 0);
            return;
        }
        client->answer_permission(token, next < nanswers ? answers[next++] : "reject_once");
    }
    virtual bool read_text_file(const char* path, Buf* out, Buf* err)
    {
        log.appendf("fsread:%s ", relative_to(path, g_tmp.c_str()));
        if (doc_path.equals(path)) {
            *out = doc;
            return true;
        }
        err->set("No such file");
        return false;
    }
    virtual bool write_text_file(const char* path, const char* text, size_t n, Buf*)
    {
        log.appendf("fswrite:%s ", relative_to(path, g_tmp.c_str()));
        if (doc_path.equals(path)) {
            doc.clear();
            doc.append(text, n);
        }
        return true;
    }
    virtual bool terminal_create(const char* command, const char* const* args, int nargs,
                                 const char* cwd, long, Buf* id, Buf*)
    {
        log.appendf("term:%s", command);
        term_cmd.clear();
        if (nargs == 2 && strcmp(args[0], "-c") == 0)
            term_cmd.set(args[1]);
        log.appendf(":%s ", term_cmd.c_str());
        term_out.clear();
        term_st = TerminalStatus();
        term_released = false;
        if (strncmp(term_cmd.c_str(), "sleep", 5) != 0) {
            /* A real terminal runs it while the loop goes on; a short
             * command may as well be done by now. */
            LocalEnv env;
            RunResult r;
            env.run(term_cmd.c_str(), cwd, 20, &r);
            term_out = r.output;
            term_st.exited = true;
            term_st.has_code = r.exited;
            term_st.code = r.code;
        }
        id->set("term-1");
        return true;
    }
    virtual void terminal_output(const char*, Buf* out, bool* truncated, TerminalStatus* st)
    {
        *out = term_out;
        *truncated = false;
        *st = term_st;
    }
    virtual void terminal_wait(long token, const char*)
    {
        if (term_st.exited) {
            client->terminal_exited(token, term_st);
            return;
        }
        term_wait = token;
        if (cancel_at_wait)
            client->cancel();
    }
    virtual void terminal_kill(const char*)
    {
        log.append("kill ");
        term_st.exited = true;
        term_st.has_code = false;
        term_st.signal.set("SIGTERM");
        if (term_wait)
            client->terminal_exited(term_wait, term_st);
        term_wait = 0;
    }
    virtual void terminal_release(const char*) { term_released = true; }
    virtual bool host_tool(long token, const char* name, const json::Value* args,
                           const char* call_id)
    {
        Buf a;
        if (args)
            args->write(&a);
        log.appendf("tool:%s:%s:%s ", name, a.c_str(), call_id);
        if (strcmp(name, "where") == 0) {
            client->tool_result(token, false, "here", 4);
        } else if (strcmp(name, "build") == 0) {
            if (json::truth(json::member(args, "slow"))) {
                /* A long one, which the user stops: the host ends it
                 * and answers. */
                client->cancel();
                client->tool_result(token, true, "Build stopped.", 14);
                return true;
            }
            tool_token = token;
            tool_failed = json::count(args) == 0;
            tool_answer.set(tool_failed ? "main.c:3:1: error: oops" : "Built all.");
        } else {
            return false;
        }
        return true;
    }
    /* What the host does when its loop comes round again. */
    void idle()
    {
        if (tool_token) {
            long t = tool_token;
            tool_token = 0;
            client->tool_result(t, tool_failed, tool_answer.c_str(), tool_answer.size());
        }
    }

    void fresh()
    {
        log.clear();
        said.clear();
        stop.clear();
        error.clear();
        ended = false;
    }
};

static Host* g_idle_host = 0;

/* The host's event loop, until *flag or the time is up. */
static bool run_until(Client& c, const bool* flag, int seconds)
{
    time_t deadline = time(0) + seconds;
    while (!*flag && time(0) < deadline) {
        struct pollfd p;
        if (g_idle_host)
            g_idle_host->idle();
        p.fd = c.fd();
        p.events = POLLIN;
        p.revents = 0;
        if (p.fd < 0)
            break;
        if (poll(&p, 1, 200) > 0)
            c.readable();
    }
    return *flag;
}

static bool turn(Client& c, Host& h, const char* text, int seconds = 30)
{
    h.fresh();
    if (!c.prompt(text, 0, 0))
        return false;
    return run_until(c, &h.ended, seconds);
}

int main(int argc, char** argv)
{
    const char* ttra;
    struct sockaddr_in addr;
#ifdef __sgi
    int alen = sizeof(addr);        /* IRIX's getsockname takes an int */
#else
    socklen_t alen = sizeof(addr);
#endif
    int ls;
    pid_t server;
    Buf home, endpoint, xdg, err, first_session;
    const char* env[4];

    if (argc < 2) {
        fputs("usage: ta_acp_test PATH-TO-TTRA\n", stderr);
        return 2;
    }
    ttra = argv[1];
    g_tmp.appendf("%s/ta-acp-test.%ld", getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp",
                  (long)getpid());
    if (mkdir(g_tmp.c_str(), 0700) != 0) {
        perror(g_tmp.c_str());
        return 1;
    }

    ls = socket(AF_INET, SOCK_STREAM, 0);
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (ls < 0 || bind(ls, (struct sockaddr*)&addr, sizeof(addr)) != 0 || listen(ls, 8) != 0 ||
        getsockname(ls, (struct sockaddr*)&addr, &alen) != 0) {
        perror("the model's socket");
        return 1;
    }
    server = fork();
    if (server == 0)
        serve(ls);
    close(ls);

    /* ttra's own settings, away from the user's. */
    home.appendf("HOME=%s/home", g_tmp.c_str());
    xdg.appendf("XDG_CONFIG_HOME=%s/home/.config", g_tmp.c_str());
    endpoint.appendf("TTRA_ENDPOINT=http://127.0.0.1:%d/v1", (int)ntohs(addr.sin_port));
    env[0] = home.c_str();
    env[1] = xdg.c_str();
    env[2] = endpoint.c_str();
    env[3] = 0;
    {
        Buf cmd, path;
        FILE* f;
        cmd.appendf("mkdir -p '%s/home/.config/ttra'", g_tmp.c_str());
        if (system(cmd.c_str()) != 0)
            return 1;
        path.appendf("%s/home/.config/ttra/settings", g_tmp.c_str());
        f = fopen(path.c_str(), "w");
        fputs("contextSize: 5000\nmodel: scripted\n", f);
        fclose(f);
    }

    /* A program that is not there. */
    {
        Host h;
        Client c(&h);
        bool gone = false;
        time_t deadline = time(0) + 10;
        h.client = &c;
        CHECK(c.start("/nonexistent/ttra", g_tmp.c_str(), 0, env, 0, &err));
        while (h.gone.empty() && time(0) < deadline)
            run_until(c, &gone, 1);
        CHECK(h.gone.equals("ttra could not be started"));
        CHECK(!h.ready);
    }

    {
        static const char* const yes[] = { "allow_once", "allow_once" };
        Host h;
        Client c(&h);
        h.client = &c;
        h.doc_path.appendf("%s/buffer.c", g_tmp.c_str());
        h.doc.set("int unsaved;\n");
        h.answers = yes;
        h.nanswers = 2;

        CHECK(c.start(ttra, g_tmp.c_str(), CAP_FS_READ | CAP_FS_WRITE | CAP_TERMINAL, env, 0, &err));
        CHECK(!c.prompt("too early", 0, 0));
        CHECK(run_until(c, &h.ready, 20));
        CHECK(!h.session.empty() && h.mode.equals("ask"));
        first_session = h.session;

        /* A: read, edit and run, all through the host. */
        {
            const char* files[1];
            Buf other, uri;
            PromptText sel;
            other.appendf("%s/other.h", g_tmp.c_str());
            files[0] = other.c_str();
            uri.appendf("file://%s/sel.c#L3-L4", g_tmp.c_str());
            sel.uri = uri.c_str();
            sel.text = "int a;\nint b;\n";
            sel.n = strlen(sel.text);
            h.fresh();
            CHECK(c.prompt("Change it.", files, 1, &sel, 1));
            CHECK(c.in_turn());
            CHECK(!c.prompt("two at once", 0, 0));
            CHECK(run_until(c, &h.ended, 30));
        }
        CHECK(h.stop.equals("end_turn") && h.error.empty());
        CHECK(h.said.equals("All done."));
        CHECK(h.log.equals(
            "call:read:in_progress:[Read buffer.c] fsread:buffer.c update::completed "
            /* the edit reads the document to work out the change */
            "fsread:buffer.c "
            "call:edit:pending:diff(int unsaved;\n->int edited;\n):[Edit buffer.c] "
            "ask:call1:allow_once,allow_always,reject_once "
            "update::in_progress fswrite:buffer.c "
            "update::completed:diff(int unsaved;\n->int edited;\n) "
            "call:execute:pending:[Run echo from-the-host] "
            "ask:call2:allow_once,allow_always,reject_once "
            "update::in_progress term:/bin/sh:echo from-the-host update:::term(term-1) "
            "update::completed:term(term-1) ") ||
              (fprintf(stderr, "log: %s\n", h.log.c_str()), false));
        /* The document changed in the host; nothing is on disk. */
        CHECK(h.doc.equals("int edited;\n"));
        CHECK(access(h.doc_path.c_str(), F_OK) != 0);
        CHECK(h.term_released);
        CHECK(h.used == 105 && h.size == 5000);
        /* What the model was told: the prompt and the file pointed at,
         * the unsaved text, the command's output from the terminal. */
        CHECK(request_has(0, "Change it."));
        CHECK(request_has(0, "other.h"));
        /* and the selection sent with it */
        CHECK(request_has(0, "[Lines 3-4 of "));
        CHECK(request_has(0, "/sel.c:]\\nint a;\\nint b;\\n"));
        CHECK(request_has(0, "\"model\":\"scripted\""));
        CHECK(request_has(1, "1\\tint unsaved;"));
        CHECK(request_has(3, "Exit status 0.\\nfrom-the-host"));

        /* B: cancelled while the model answers. */
        h.fresh();
        CHECK(c.prompt("Think long.", 0, 0));
        {
            bool never = false;
            run_until(c, &never, 1);
        }
        c.cancel();
        CHECK(run_until(c, &h.ended, 20));
        CHECK(h.stop.equals("cancelled"));
        CHECK(turn(c, h, "And now?"));
        CHECK(h.stop.equals("end_turn") && h.said.equals("After the cancel."));

        /* C: cancelled at a question; the question is answered so. */
        h.cancel_at_permission = true;
        CHECK(turn(c, h, "Run true."));
        CHECK(h.stop.equals("cancelled"));
        CHECK(strstr(h.log.c_str(), "ask:call6:") != 0);
        CHECK(strstr(h.log.c_str(), "term:") == 0);
        h.cancel_at_permission = false;

        /* D: a refusal; the turn goes on. */
        CHECK(turn(c, h, "Write it."));
        CHECK(h.stop.equals("end_turn") && h.said.equals("Then not."));
        CHECK(strstr(h.log.c_str(), "call:edit:pending:diff((new)->x):[Create refused.txt] ") != 0);
        CHECK(strstr(h.log.c_str(), "update::failed") != 0);
        CHECK(strstr(h.log.c_str(), "fswrite") == 0);
        CHECK(request_has(8, "The user refused this."));

        /* E: a command stopped while it runs. */
        {
            static const char* const once[] = { "allow_once" };
            h.answers = once;
            h.nanswers = 1;
            h.next = 0;
            h.cancel_at_wait = true;
            CHECK(turn(c, h, "Sleep."));
            CHECK(h.stop.equals("cancelled"));
            CHECK(strstr(h.log.c_str(), "term:/bin/sh:sleep 30 ") != 0);
            CHECK(strstr(h.log.c_str(), "kill ") != 0);
            CHECK(h.term_released);
            h.cancel_at_wait = false;
        }

        /* F: read-only mode refuses without asking. */
        c.set_mode("read");
        CHECK(turn(c, h, "Run true."));
        CHECK(h.stop.equals("end_turn") && h.said.equals("I may not."));
        CHECK(strstr(h.log.c_str(), "ask:") == 0);
        CHECK(strstr(h.log.c_str(), "call:execute:failed:[Run true] ") != 0);
        CHECK(request_has(11, "read-only"));
        c.stop();
        CHECK(!c.running());
    }

    /* G: a host that offers nothing; auto mode. */
    {
        Host h;
        Client c(&h);
        Buf path, text;
        char tmp[64];
        FILE* f;
        size_t n;
        h.client = &c;
        CHECK(c.start(ttra, g_tmp.c_str(), 0, env, 0, &err));
        CHECK(run_until(c, &h.ready, 20));
        c.set_mode("auto");
        CHECK(turn(c, h, "Do it yourself."));
        CHECK(h.stop.equals("end_turn") && h.said.equals("Local."));
        CHECK(strstr(h.log.c_str(), "ask:") == 0 && strstr(h.log.c_str(), "fs") == 0 &&
              strstr(h.log.c_str(), "term:") == 0);
        path.appendf("%s/on-disk.txt", g_tmp.c_str());
        f = fopen(path.c_str(), "r");
        CHECK(f != 0);
        if (f) {
            n = fread(tmp, 1, sizeof(tmp) - 1, f);
            tmp[n] = 0;
            fclose(f);
            CHECK(strcmp(tmp, "real\n") == 0);
        }
        CHECK(request_has(14, "real\\nran-locally"));
    }

    /* H: a host with tools of its own. */
    {
        static const char* const always[] = { "allow_always" };
        Host h;
        Client c(&h);
        h.client = &c;
        h.answers = always;
        h.nanswers = 1;
        g_idle_host = &h;
        c.add_tool("build", "Builds the project; returns the errors.",
                   "{\"type\":\"object\",\"properties\":{\"target\":{\"type\":\"string\"}}}",
                   "execute");
        c.add_tool("where", "Says where the user is.", 0, "read");
        c.add_tool("read", "Not this one: ttra has a read.", 0, "read");
        c.add_tool("Bad Name", "Nor this.", 0, "read");
        CHECK(c.start(ttra, g_tmp.c_str(), 0, env, 0, &err));
        CHECK(run_until(c, &h.ready, 20));
        CHECK(turn(c, h, "Build it."));
        CHECK(h.stop.equals("end_turn") && h.said.equals("Built."));
        CHECK(h.log.equals(
            "call:execute:pending:[build {\"target\":\"all\"}] "
            "ask:call15:allow_once,allow_always,reject_once "
            "update::in_progress tool:build:{\"target\":\"all\"}:call15 update::completed "
            /* allowed always: not asked again; a failure is the tool's */
            "call:execute:in_progress:[build] tool:build:{}:call16 update::failed "
            "call:read:in_progress:[where] tool:where:{}:call17 update::completed ") ||
              (fprintf(stderr, "log: %s\n", h.log.c_str()), false));
        /* The model is offered them as its own, with their schemas. */
        CHECK(request_has(15, "\"name\":\"build\""));
        CHECK(request_has(15, "Builds the project; returns the errors."));
        CHECK(request_has(15, "\"target\":{\"type\":\"string\"}"));
        CHECK(request_has(15, "\"name\":\"where\""));
        CHECK(!request_has(15, "Not this one") && !request_has(15, "Nor this"));
        CHECK(request_has(16, "Built all."));
        CHECK(request_has(17, "main.c:3:1: error: oops"));
        CHECK(request_has(18, "here"));

        /* Stopped while it runs: the host's answer still comes back. */
        CHECK(turn(c, h, "Build slowly."));
        CHECK(h.stop.equals("cancelled"));
        CHECK(strstr(h.log.c_str(), "tool:build:{\"slow\":true}:call19 update::failed ") != 0);

        /* The script is used up: the server's error ends the turn as
         * one. */
        CHECK(turn(c, h, "Once more."));
        CHECK(h.stop.empty() && strstr(h.error.c_str(), "the script ran out") != 0);
        g_idle_host = 0;
    }

    /* The first conversation again, as it was. */
    {
        Host h;
        Client c(&h);
        h.client = &c;
        CHECK(c.start(ttra, g_tmp.c_str(), 0, env, first_session.c_str(), &err));
        CHECK(run_until(c, &h.ready, 20));
        CHECK(h.session.equals(first_session.c_str()));
        CHECK(strncmp(h.users.c_str(), "Change it.", 10) == 0);
        CHECK(strstr(h.users.c_str(), "|And now?|") != 0);
        CHECK(strstr(h.said.c_str(), "All done.") != 0 && strstr(h.said.c_str(), "I may not.") != 0);
        CHECK(strstr(h.log.c_str(), "call:read:in_progress:[Read buffer.c] update::completed ") != 0);
    }
    /* One that never was. */
    {
        Host h;
        Client c(&h);
        bool never = false;
        time_t deadline = time(0) + 10;
        h.client = &c;
        CHECK(c.start(ttra, g_tmp.c_str(), 0, env, "no-such-session", &err));
        while (h.gone.empty() && time(0) < deadline)
            run_until(c, &never, 1);
        CHECK(!h.gone.empty() && !h.ready);
    }

    kill(server, SIGTERM);
    waitpid(server, 0, 0);
    {
        Buf cmd;
        cmd.appendf("rm -rf '%s'", g_tmp.c_str());
        if (system(cmd.c_str()) != 0)
            failures++;
    }
    printf("ta acp: %d checks, %d failed\n", checks, failures);
    return failures ? 1 : 0;
}
