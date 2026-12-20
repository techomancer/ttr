/*
 * ta tests: JSON, HTTP over a transport that replays bytes, and the chat
 * stream against a recording of a real server (LM Studio 0.4, a tool
 * call with thinking before it). Usage: ta_test [-d DATADIR]
 */
#include "../agent.h"
#include "../json.h"
#include "../provider.h"
#include "../render.h"
#include "../settings.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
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

/* ---- JSON ---------------------------------------------------------------- */

static json::Value* parse_z(const char* z, Buf* err = 0)
{
    return json::parse(z, strlen(z), err);
}

static void test_json()
{
    Buf err, out;
    json::Value* v;

    /* A buffer set from its own text. */
    out.set("hello world");
    out.set(out.c_str() + 6);
    CHECK(out.equals("world"));
    out.set(out.c_str());
    CHECK(out.equals("world"));
    out.clear();

    v = parse_z(" {\"a\": [1, 2.5, -3e2, true, false, null], \"b\": {\"c\": \"x\"}, \"\": 7} ");
    CHECK(v != 0);
    CHECK(json::count(json::member(v, "a")) == 6);
    CHECK(json::integer(json::item(json::member(v, "a"), 0)) == 1);
    CHECK(json::item(json::member(v, "a"), 1)->number == 2.5);
    CHECK(json::integer(json::item(json::member(v, "a"), 2)) == -300);
    CHECK(json::truth(json::item(json::member(v, "a"), 3)));
    CHECK(json::item(json::member(v, "a"), 5)->type == json::Value::T_NULL);
    CHECK(strcmp(json::text(json::member(json::member(v, "b"), "c")), "x") == 0);
    CHECK(json::integer(json::member(v, "")) == 7);
    /* Looking where there is nothing gives the defaults. */
    CHECK(json::member(json::member(v, "nope"), "c") == 0);
    CHECK(strcmp(json::text(json::member(v, "a"), "dflt"), "dflt") == 0);
    CHECK(json::integer(json::member(v, "b"), 42) == 42);
    CHECK(json::item(json::member(v, "a"), 6) == 0);
    v->write(&out);
    CHECK(out.equals("{\"a\":[1,2.5,-300,true,false,null],\"b\":{\"c\":\"x\"},\"\":7}"));
    delete v;

    /* Escapes, \u with and without a pair, a lone half. */
    v = parse_z("\"a\\n\\t\\\"\\\\\\/\\u00e9\\u20ac\\ud83d\\ude00\\ud83dx\\udc00\"");
    CHECK(v != 0);
    CHECK(v && v->string.equals("a\n\t\"\\/\xc3\xa9\xe2\x82\xac\xf0\x9f\x98\x80\xef\xbf\xbdx\xef\xbf\xbd"));
    delete v;

    /* A NUL inside a string keeps its place. */
    v = parse_z("\"a\\u0000b\"");
    CHECK(v && v->string.size() == 3 && v->string.c_str()[2] == 'b');
    delete v;

    /* Writing: control characters, bytes that are not UTF-8, no newline. */
    out.clear();
    json::quote(&out, "a\nb\x01\xff\xc3\xa9\x7f", 8);
    CHECK(out.equals("\"a\\nb\\u0001\xef\xbf\xbd\xc3\xa9\\u007f\""));
    CHECK(strchr(out.c_str(), '\n') == 0);

    /* What is not JSON. */
    CHECK(parse_z("", &err) == 0);
    CHECK(parse_z("{\"a\":1,}", &err) == 0);
    CHECK(parse_z("[1 2]", &err) == 0);
    CHECK(parse_z("\"abc", &err) == 0);
    CHECK(parse_z("tru", &err) == 0);
    CHECK(parse_z("1 2", &err) == 0);
    CHECK(parse_z("{\"a\" 1}", &err) == 0);
    CHECK(parse_z("\"\\x\"", &err) == 0);
    CHECK(parse_z("+1", &err) == 0);
    CHECK(!err.empty());

    /* Deep nesting is refused, not a crash. */
    {
        Buf deep;
        int i;
        for (i = 0; i < 100000; i++)
            deep.push('[');
        CHECK(json::parse(deep.c_str(), deep.size(), &err) == 0);
    }

    /* Building. */
    {
        json::Value o(json::Value::T_OBJECT);
        json::Value* a;
        o.put("name", "x\"y");
        o.put("n", 12L);
        o.put("ok", true);
        a = o.put("list", new json::Value(json::Value::T_ARRAY));
        a->add(json::new_number(1.5));
        a->add(new json::Value());
        out.clear();
        o.write(&out);
        CHECK(out.equals("{\"name\":\"x\\\"y\",\"n\":12,\"ok\":true,\"list\":[1.5,null]}"));
    }
}

/* ---- a transport that replays ------------------------------------------- */

class Replay : public Transport {
public:
    Buf in;         /* what the "server" answers */
    Buf sent;       /* what was written to it */
    size_t pos;
    size_t step;    /* at most this many bytes per read */
    long at_end;    /* what read() gives after the last byte */
    bool refuse;

    Replay() : pos(0), step(7), at_end(IO_EOF), refuse(false) {}
    virtual bool connect(const char*, int, Buf* err)
    {
        pos = 0;
        sent.clear();
        if (refuse && err)
            err->set("refused");
        return !refuse;
    }
    virtual long read(char* buf, size_t n)
    {
        size_t have = in.size() - pos;
        if (!have)
            return at_end;
        if (have > n)
            have = n;
        if (have > step)
            have = step;
        memcpy(buf, in.c_str() + pos, have);
        pos += have;
        return (long)have;
    }
    virtual bool write(const char* buf, size_t n)
    {
        sent.append(buf, n);
        return true;
    }
    virtual void close() {}
};

/* body as a chunked response, in chunks of 'chunk' bytes. */
static void chunked(Buf* out, const char* body, size_t n, size_t chunk)
{
    size_t i = 0;
    out->append("HTTP/1.1 200 OK\r\nContent-Type: text/event-stream\r\n"
                "Transfer-Encoding: chunked\r\n\r\n");
    while (i < n) {
        size_t len = n - i < chunk ? n - i : chunk;
        out->appendf("%lx\r\n", (unsigned long)len);
        out->append(body + i, len);
        out->append("\r\n");
        i += len;
    }
    out->append("0\r\n\r\n");
}

static void test_http()
{
    Url url;
    Buf err, body, line;

    CHECK(url.parse("http://192.168.86.3:1234/v1", &err));
    CHECK(url.host.equals("192.168.86.3") && url.port == 1234 && url.path.equals("/v1"));
    CHECK(url.parse("localhost:8000/v1/", &err));
    CHECK(url.host.equals("localhost") && url.port == 8000 && url.path.equals("/v1"));
    CHECK(url.parse("http://box", &err));
    CHECK(url.host.equals("box") && url.port == 80 && url.path.empty());
    CHECK(!url.parse("https://api.example.com/v1", &err));
    CHECK(strstr(err.c_str(), "TLS") != 0);
    CHECK(!url.parse("http://:80/", &err));

    url.parse("http://box:8000/v1", &err);

    /* A body with a length; the request as it goes out. */
    {
        Replay r;
        Http h(&r);
        r.in.set("HTTP/1.1 200 OK\r\ncontent-length: 11\r\n\r\nhello worldEXTRA");
        CHECK(h.request("POST", url, "/x", "X-A: b\r\n", "{}", 2));
        CHECK(h.status() == 200);
        CHECK(h.read_all(&body) && body.equals("hello world"));
        CHECK(strncmp(r.sent.c_str(), "POST /v1/x HTTP/1.1\r\n", 21) == 0);
        CHECK(strstr(r.sent.c_str(), "Host: box:8000\r\n") != 0);
        CHECK(strstr(r.sent.c_str(), "Content-Length: 2\r\n") != 0);
        CHECK(strstr(r.sent.c_str(), "X-A: b\r\n\r\n{}") != 0);
    }
    /* Chunks, cut at every size against reads of every size. */
    {
        const char* text = "one\ntwo\r\n\nthe fourth line is longer than any chunk\nlast";
        size_t chunk, step;
        for (chunk = 1; chunk <= 9; chunk += 2) {
            for (step = 1; step <= 40; step += 13) {
                Replay r;
                Http h(&r);
                r.step = step;
                chunked(&r.in, text, strlen(text), chunk);
                CHECK(h.request("GET", url, "/y", 0, 0, 0));
                CHECK(h.read_line(&line) && line.equals("one"));
                CHECK(h.read_line(&line) && line.equals("two"));
                CHECK(h.read_line(&line) && line.empty());
                CHECK(h.read_line(&line) && line.equals("the fourth line is longer than any chunk"));
                CHECK(h.read_line(&line) && line.equals("last"));
                CHECK(!h.read_line(&line));
                CHECK(!h.failed());
            }
        }
    }
    /* No length: until the connection closes. */
    {
        Replay r;
        Http h(&r);
        r.in.set("HTTP/1.0 404 Not Found\r\n\r\nnothing here");
        body.clear();
        CHECK(h.request("GET", url, "/z", 0, 0, 0));
        CHECK(h.status() == 404);
        CHECK(h.read_all(&body) && body.equals("nothing here"));
    }
    /* Cut short, interrupted, refused. */
    {
        Replay r;
        Http h(&r);
        r.in.set("HTTP/1.1 200 OK\r\nContent-Length: 50\r\n\r\nshort");
        body.clear();
        CHECK(h.request("GET", url, "/z", 0, 0, 0));
        CHECK(!h.read_all(&body));
        CHECK(h.failed() && !h.interrupted());
    }
    {
        Replay r;
        Http h(&r);
        r.in.set("HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nabc");
        r.at_end = IO_INTERRUPTED;
        CHECK(h.request("GET", url, "/z", 0, 0, 0));
        CHECK(!h.read_line(&line));
        CHECK(h.interrupted());
    }
    {
        Replay r;
        Http h(&r);
        r.refuse = true;
        CHECK(!h.request("GET", url, "/z", 0, 0, 0));
        CHECK(strcmp(h.error(), "refused") == 0);
    }
    {
        Replay r;
        Http h(&r);
        r.in.set("SSH-2.0-OpenSSH\r\n");
        CHECK(!h.request("GET", url, "/z", 0, 0, 0));
    }
}

/* ---- the provider -------------------------------------------------------- */

class Collect : public Sink {
public:
    Buf said, thought, started;
    virtual void text(const char* s, size_t n) { said.append(s, n); }
    virtual void thinking(const char* s, size_t n) { thought.append(s, n); }
    virtual void tool_call_started(int i, const char* name)
    {
        started.appendf("%d:%s;", i, name);
    }
};

static bool read_file(const char* dir, const char* name, Buf* out)
{
    char path[1024];
    char tmp[4096];
    size_t n;
    FILE* f;
    sprintf(path, "%.900s/%.100s", dir, name);
    f = fopen(path, "rb");
    if (!f) {
        fprintf(stderr, "cannot read %s\n", path);
        return false;
    }
    while ((n = fread(tmp, 1, sizeof(tmp), f)) > 0)
        out->append(tmp, n);
    fclose(f);
    return true;
}

static const ToolDef k_read_tool = {
    "read", "Read a file",
    "{\"type\":\"object\",\"properties\":{\"path\":{\"type\":\"string\"}},\"required\":[\"path\"]}"
};

static void test_provider(const char* dir)
{
    Buf rec;

    /* The recording, as the server sent it, through HTTP in chunks. */
    CHECK(read_file(dir, "chat-tool.txt", &rec));
    {
        Replay r;
        OpenAIProvider p(&r, "http://box:1234/v1", "qwen3.5-4b", "sekrit");
        Transcript t;
        Collect c;
        Reply reply;
        json::Value* args;
        json::Value* req;
        const char* body;

        r.step = 100;
        chunked(&r.in, rec.c_str(), rec.size(), 333);
        t.add(ROLE_SYSTEM, "You are a coding agent.");
        t.add(ROLE_USER, "Read /etc/hostname.");
        CHECK(p.chat(t, &k_read_tool, 1, &c, &reply));
        CHECK(reply.finish == FINISH_TOOLS);
        CHECK(reply.message.call_count() == 1);
        CHECK(reply.message.call(0).name.equals("read"));
        CHECK(!reply.message.call(0).id.empty());
        args = json::parse(reply.message.call(0).args.c_str(),
                           reply.message.call(0).args.size(), 0);
        CHECK(strcmp(json::text(json::member(args, "path")), "/etc/hostname") == 0);
        delete args;
        CHECK(c.started.equals("0:read;"));
        CHECK(strncmp(c.thought.c_str(), "The user wants me to read", 25) == 0);
        CHECK(c.thought.size() == reply.message.thinking.size());
        CHECK(c.said.size() == reply.message.content.size());
        CHECK(reply.prompt_tokens == 295 && reply.completion_tokens == 75);

        /* What went out. */
        CHECK(strncmp(r.sent.c_str(), "POST /v1/chat/completions HTTP/1.1\r\n", 36) == 0);
        CHECK(strstr(r.sent.c_str(), "Authorization: Bearer sekrit\r\n") != 0);
        body = strstr(r.sent.c_str(), "\r\n\r\n");
        CHECK(body != 0);
        req = body ? json::parse(body + 4, strlen(body + 4), 0) : 0;
        CHECK(req != 0);
        CHECK(strcmp(json::text(json::member(req, "model")), "qwen3.5-4b") == 0);
        CHECK(json::truth(json::member(req, "stream")));
        CHECK(json::count(json::member(req, "messages")) == 2);
        CHECK(strcmp(json::text(json::member(json::member(json::item(json::member(req, "tools"), 0),
                                                           "function"), "name")), "read") == 0);
        delete req;
    }

    /* The next request carries the call and its result as the API has
     * them, and the thinking, for the template to keep or drop. */
    {
        Replay r;
        OpenAIProvider p(&r, "http://box:1234/v1", "", "");
        Transcript t;
        Message* m;
        ToolCall* tc;
        Buf out;
        json::Value* req;
        const json::Value* msgs;

        t.add(ROLE_USER, "Read it.");
        m = t.add(new Message(ROLE_ASSISTANT));
        m->thinking.set("private");
        tc = m->add_call();
        tc->id.set("c1");
        tc->name.set("read");
        tc->args.set("{\"path\":\"/a \\\"b\\\"\"}");
        m = t.add(ROLE_TOOL, "line 1\nline 2\n");
        m->tool_call_id.set("c1");
        p.build_request(t, 0, 0, &out);
        CHECK(strchr(out.c_str(), '\n') == 0);
        req = json::parse(out.c_str(), out.size(), 0);
        CHECK(strcmp(json::text(json::member(json::item(json::member(req, "messages"), 1),
                                             "reasoning_content")), "private") == 0);
        CHECK(json::member(req, "temperature") == 0 && json::member(req, "top_k") == 0 &&
              json::member(req, "reasoning_effort") == 0);
        delete req;
        {
            ChatOptions o;
            o.send_thinking = false;
            o.has_temperature = true;
            o.temperature = 0.7;
            o.has_top_k = true;
            o.top_k = 20;
            o.has_min_p = true;
            o.min_p = 0.005;
            o.reasoning_effort.set("low");
            p.set_options(o);
        }
        out.clear();
        p.build_request(t, 0, 0, &out);
        CHECK(strstr(out.c_str(), "private") == 0);
        CHECK(strstr(out.c_str(), "\"temperature\":0.7,") != 0);
        CHECK(strstr(out.c_str(), "\"top_k\":20,") != 0);
        CHECK(strstr(out.c_str(), "\"min_p\":0.005,") != 0);
        CHECK(strstr(out.c_str(), "\"top_p\"") == 0);
        req = json::parse(out.c_str(), out.size(), 0);
        CHECK(req != 0);
        CHECK(json::member(req, "model") == 0);
        CHECK(json::member(req, "tools") == 0);
        msgs = json::member(req, "messages");
        CHECK(json::count(msgs) == 3);
        CHECK(json::member(json::item(msgs, 1), "content")->type == json::Value::T_NULL);
        CHECK(strcmp(json::text(json::member(json::member(json::item(json::member(
                         json::item(msgs, 1), "tool_calls"), 0), "function"), "arguments")),
                     "{\"path\":\"/a \\\"b\\\"\"}") == 0);
        CHECK(strcmp(json::text(json::member(json::item(msgs, 2), "role")), "tool") == 0);
        CHECK(strcmp(json::text(json::member(json::item(msgs, 2), "tool_call_id")), "c1") == 0);
        CHECK(strcmp(json::text(json::member(json::item(msgs, 2), "content")), "line 1\nline 2\n") == 0);
        delete req;
    }

    /* Thinking and text in parts, as some servers send them: arrays,
     * {"type":"text"} parts, Mistral's "thinking" parts in content. */
    {
        Collect c;
        Reply reply;
        ChatStream s(&c, &reply);
        const char* a = "{\"choices\":[{\"delta\":{\"reasoning_content\":"
                        "[{\"type\":\"text\",\"text\":\"Hm\"},\", so\"]}}]}";
        const char* b = "{\"choices\":[{\"delta\":{\"content\":[{\"type\":\"thinking\","
                        "\"thinking\":[{\"type\":\"text\",\"text\":\" yes.\"}]},"
                        "{\"type\":\"text\",\"text\":\"Done\"}]}}]}";
        const char* d = "{\"choices\":[{\"delta\":{\"reasoning_content\":null,"
                        "\"reasoning\":\"!\",\"content\":\".\"},\"finish_reason\":\"stop\"}]}";
        CHECK(s.event(a, strlen(a)));
        CHECK(s.event(b, strlen(b)));
        CHECK(s.event(d, strlen(d)));
        s.end();
        CHECK(c.thought.equals("Hm, so yes.!"));
        CHECK(c.said.equals("Done."));
        CHECK(reply.message.thinking.equals("Hm, so yes.!"));
        CHECK(reply.message.content.equals("Done."));
    }

    /* Plain text; two calls at once; "stop" after a call; no usage. */
    {
        Collect c;
        Reply reply;
        ChatStream s(&c, &reply);
        const char* a = "{\"choices\":[{\"delta\":{\"role\":\"assistant\",\"content\":\"Hel\"}}]}";
        const char* b = " {\"choices\":[{\"delta\":{\"content\":\"lo \\u00e9\"},\"finish_reason\":\"stop\"}]}";
        CHECK(s.event(a, strlen(a)));
        CHECK(s.event(b, strlen(b)));
        CHECK(!s.event(" [DONE]", 7));
        s.end();
        CHECK(reply.finish == FINISH_STOP);
        CHECK(c.said.equals("Hello \xc3\xa9"));
        CHECK(reply.prompt_tokens == -1);
    }
    {
        Reply reply;
        ChatStream s(0, &reply);
        const char* a = "{\"choices\":[{\"delta\":{\"tool_calls\":["
                        "{\"index\":0,\"id\":\"a\",\"function\":{\"name\":\"read\",\"arguments\":\"\"}},"
                        "{\"index\":1,\"id\":\"b\",\"function\":{\"name\":\"list\",\"arguments\":\"{\\\"p\"}}]}}]}";
        const char* b = "{\"choices\":[{\"delta\":{\"tool_calls\":["
                        "{\"index\":1,\"function\":{\"arguments\":\"\\\":1}\"}}]},\"finish_reason\":\"stop\"}]}";
        CHECK(s.event(a, strlen(a)));
        CHECK(s.event(b, strlen(b)));
        s.end();
        CHECK(reply.finish == FINISH_TOOLS);
        CHECK(reply.message.call_count() == 2);
        CHECK(reply.message.call(0).name.equals("read") && reply.message.call(0).args.equals("{}"));
        CHECK(reply.message.call(1).name.equals("list") && reply.message.call(1).args.equals("{\"p\":1}"));
    }
    {
        Reply reply;
        ChatStream s(0, &reply);
        const char* a = "{\"choices\":[{\"delta\":{\"content\":\"cut\"},\"finish_reason\":\"length\"}]}";
        CHECK(s.event(a, strlen(a)));
        s.end();
        CHECK(reply.finish == FINISH_LENGTH);
    }
    /* Errors: in the stream, as a status, as nothing at all. */
    {
        Reply reply;
        ChatStream s(0, &reply);
        const char* a = "{\"error\":{\"message\":\"model not loaded\"}}";
        CHECK(!s.event(a, strlen(a)));
        s.end();
        CHECK(reply.finish == FINISH_ERROR && reply.error.equals("model not loaded"));
    }
    {
        Replay r;
        OpenAIProvider p(&r, "http://box:1234/v1", "m", "");
        Transcript t;
        Reply reply;
        r.in.set("HTTP/1.1 400 Bad Request\r\nContent-Length: 30\r\n\r\n{\"error\":\"no such model: m\"}  ");
        t.add(ROLE_USER, "hi");
        CHECK(!p.chat(t, 0, 0, 0, &reply));
        CHECK(reply.finish == FINISH_ERROR);
        CHECK(reply.error.equals("HTTP 400: no such model: m"));
    }
    {
        Replay r;
        OpenAIProvider p(&r, "http://box:1234/v1", "m", "");
        Transcript t;
        Reply reply;
        chunked(&r.in, "", 0, 10);
        t.add(ROLE_USER, "hi");
        CHECK(!p.chat(t, 0, 0, 0, &reply));
        CHECK(reply.finish == FINISH_ERROR && !reply.error.empty());
    }
    {
        Replay r;
        OpenAIProvider p(&r, "http://box:1234/v1", "m", "");
        Transcript t;
        Reply reply;
        r.in.set("HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n");
        r.at_end = IO_INTERRUPTED;
        t.add(ROLE_USER, "hi");
        CHECK(!p.chat(t, 0, 0, 0, &reply));
        CHECK(reply.finish == FINISH_INTERRUPTED);
    }
    {
        Replay r;
        OpenAIProvider p(&r, "https://box/v1", "m", "");
        Transcript t;
        Reply reply;
        t.add(ROLE_USER, "hi");
        CHECK(!p.chat(t, 0, 0, 0, &reply));
        CHECK(strstr(reply.error.c_str(), "TLS") != 0);
    }

    /* The model list, and the context size the two ways servers say it. */
    {
        Replay r;
        OpenAIProvider p(&r, "http://box:1234/v1", "b", "");
        Buf out, err;
        r.in.set("HTTP/1.1 200 OK\r\n\r\n{\"data\":[{\"id\":\"a\"},{\"id\":\"b\"}],\"object\":\"list\"}");
        CHECK(p.models(&out, &err));
        CHECK(out.equals("a\nb\n"));
        CHECK(strncmp(r.sent.c_str(), "GET /v1/models HTTP/1.1\r\n", 25) == 0);

        r.in.set("HTTP/1.1 200 OK\r\n\r\n{\"default_generation_settings\":{\"n_ctx\":65536}}");
        CHECK(p.context_size() == 65536);
        CHECK(strncmp(r.sent.c_str(), "GET /props HTTP/1.1\r\n", 21) == 0);

        /* LM Studio answers /props with 200 and an error; the replay
         * gives the same bytes to the second request, which finds
         * nothing in them either. */
        r.in.set("HTTP/1.1 200 OK\r\n\r\n{\"error\":\"Unexpected endpoint or method. (GET /props)\"}");
        CHECK(p.context_size() == 0);
        r.in.set("HTTP/1.1 200 OK\r\n\r\n{\"data\":[{\"id\":\"a\",\"loaded_context_length\":4096},"
                 "{\"id\":\"b\",\"max_context_length\":262144,\"loaded_context_length\":8192}]}");
        CHECK(p.context_size() == 8192);
    }
}


/* ---- tools --------------------------------------------------------------- */

static Buf g_tmp;       /* a directory of our own, emptied at the end */

static void put_file(const char* name, const char* text)
{
    Buf path;
    FILE* f;
    path.appendf("%s/%s", g_tmp.c_str(), name);
    f = fopen(path.c_str(), "wb");
    if (f) {
        fwrite(text, 1, strlen(text), f);
        fclose(f);
    }
}

static bool get_file(const char* name, Buf* out)
{
    return read_file(g_tmp.c_str(), name, out);
}

/* Prepare and, if that went well, execute: the result, and whether both
 * did. */
static bool call(Registry& r, ToolCtx& c, const char* tool, const char* args_json, Buf* result,
                 Prepared* keep = 0)
{
    json::Value* args = parse_z(args_json);
    Prepared local;
    Prepared* p = keep ? keep : &local;
    Tool* t = r.find(tool);
    bool ok = false;
    result->clear();
    if (t && args) {
        t->prepare(args, c, p);
        if (p->failed)
            *result = p->error;
        else
            ok = t->execute(args, c, *p, result);
    }
    delete args;
    return ok;
}

static void test_paths()
{
    Buf out;
    resolve_path("/a/b", "c/d.txt", &out);
    CHECK(out.equals("/a/b/c/d.txt"));
    resolve_path("/a/b", "./c/../d//e/", &out);
    CHECK(out.equals("/a/b/d/e"));
    resolve_path("/a/b", "../../../x", &out);
    CHECK(out.equals("/x"));
    resolve_path("/a/b", "/etc/passwd", &out);
    CHECK(out.equals("/etc/passwd"));
    resolve_path("/a/b", "..", &out);
    CHECK(out.equals("/a"));
    resolve_path("/a", "..", &out);
    CHECK(out.equals("/"));
    CHECK(path_under("/a/b/c", "/a/b"));
    CHECK(path_under("/a/b", "/a/b"));
    CHECK(!path_under("/a/bc", "/a/b"));
    CHECK(!path_under("/a", "/a/b"));
    CHECK(path_under("/anything", "/"));
    CHECK(strcmp(relative_to("/a/b/c/d", "/a/b"), "c/d") == 0);
    CHECK(strcmp(relative_to("/a/b", "/a/b"), ".") == 0);
    CHECK(strcmp(relative_to("/x/y", "/a/b"), "/x/y") == 0);
}

static void test_tools()
{
    Registry r;
    LocalEnv env;
    ToolCtx c;
    Buf out, file;
    Prepared p;

    add_standard_tools(&r);
    CHECK(r.size() == 6);
    CHECK(r.find("edit") != 0 && r.find("nope") == 0);
    {
        /* Every schema is JSON, and the definitions line up. */
        int i;
        const ToolDef* d = r.defs();
        for (i = 0; i < r.size(); i++) {
            json::Value* v = parse_z(d[i].parameters);
            CHECK(v != 0 && strcmp(json::text(json::member(v, "type")), "object") == 0);
            CHECK(strcmp(d[i].name, r.at(i)->name()) == 0);
            delete v;
        }
    }
    c.env = &env;
    c.cwd = g_tmp;
    c.command_timeout = 20;

    /* read */
    put_file("a.txt", "one\ntwo\nthree\nfour\n");
    CHECK(call(r, c, "read", "{\"path\":\"a.txt\"}", &out));
    CHECK(out.equals("1\tone\n2\ttwo\n3\tthree\n4\tfour\n"));
    CHECK(call(r, c, "read", "{\"path\":\"a.txt\",\"offset\":2,\"limit\":2}", &out));
    CHECK(strncmp(out.c_str(), "2\ttwo\n3\tthree\n(4 lines in the file; read on with offset 4)", 57) == 0);
    CHECK(call(r, c, "read", "{\"path\":\"a.txt\",\"offset\":\"3\"}", &out));
    CHECK(out.equals("3\tthree\n4\tfour\n"));
    CHECK(call(r, c, "read", "{\"path\":\"a.txt\",\"offset\":9}", &out));
    CHECK(strstr(out.c_str(), "4 lines") != 0);
    CHECK(!call(r, c, "read", "{\"path\":\"missing.txt\"}", &out));
    CHECK(strstr(out.c_str(), "Cannot read") != 0);
    CHECK(!call(r, c, "read", "{}", &out));
    CHECK(strstr(out.c_str(), "\"path\"") != 0);
    CHECK(!call(r, c, "read", "{\"path\":\".\"}", &out));
    put_file("bin.dat", "x");
    {
        Buf path;
        FILE* f;
        path.appendf("%s/bin.dat", g_tmp.c_str());
        f = fopen(path.c_str(), "wb");
        fwrite("a\0b", 1, 3, f);
        fclose(f);
    }
    CHECK(!call(r, c, "read", "{\"path\":\"bin.dat\"}", &out));
    CHECK(strstr(out.c_str(), "not a text file") != 0);
    put_file("empty.txt", "");
    CHECK(call(r, c, "read", "{\"path\":\"empty.txt\"}", &out));
    CHECK(strstr(out.c_str(), "empty") != 0);
    /* Where a path is. */
    {
        json::Value* a = parse_z("{\"path\":\"/etc/hostname\"}");
        Prepared q;
        r.find("read")->prepare(a, c, &q);
        CHECK(q.outside && q.path.equals("/etc/hostname"));
        delete a;
        a = parse_z("{\"path\":\"sub/../a.txt\"}");
        {
            Prepared q2;
            r.find("read")->prepare(a, c, &q2);
            CHECK(!q2.outside && q2.title.equals("Read a.txt"));
        }
        delete a;
    }

    /* write, list */
    CHECK(call(r, c, "write", "{\"path\":\"sub/deep/new.txt\",\"content\":\"hello\\nworld\\n\"}", &out, &p));
    CHECK(p.is_new && p.has_diff && p.title.equals("Create sub/deep/new.txt"));
    CHECK(get_file("sub/deep/new.txt", &file) && file.equals("hello\nworld\n"));
    {
        Prepared q;
        CHECK(call(r, c, "write", "{\"path\":\"sub/deep/new.txt\",\"content\":\"again\\n\"}", &out, &q));
        CHECK(!q.is_new && q.old_text.equals("hello\nworld\n") && q.title.equals("Replace sub/deep/new.txt"));
        /* What changes, not the whole new text. */
        CHECK(strstr(q.preview.c_str(), "@@ -1,2 +1 @@\n-hello\n-world\n+again\n") != 0);
    }
    CHECK(!call(r, c, "write", "{\"path\":\"sub\",\"content\":\"x\"}", &out));
    CHECK(!call(r, c, "write", "{\"path\":\"x.txt\"}", &out));
    CHECK(call(r, c, "list", "{}", &out));
    CHECK(out.equals("a.txt\nbin.dat\nempty.txt\nsub/\n"));
    CHECK(call(r, c, "list", "{\"path\":\"sub/deep\"}", &out));
    CHECK(out.equals("new.txt\n"));
    CHECK(!call(r, c, "list", "{\"path\":\"nowhere\"}", &out));

    /* edit */
    put_file("e.c", "int a;\nint b;\n\tint c;\nint a2;\n");
    {
        Prepared q;
        CHECK(call(r, c, "edit", "{\"path\":\"e.c\",\"old_text\":\"\\tint c;\\n\",\"new_text\":\"\\tlong c;\\n\\tlong d;\\n\"}", &out, &q));
        CHECK(q.line == 3 && q.has_diff && !q.is_new);
        CHECK(q.old_text.equals("int a;\nint b;\n\tint c;\nint a2;\n"));
        CHECK(q.new_text.equals("int a;\nint b;\n\tlong c;\n\tlong d;\nint a2;\n"));
        CHECK(strstr(q.preview.c_str(), "--- e.c\n+++ e.c\n@@ -1,4 +1,5 @@\n int a;\n int b;\n"
                                        "-\tint c;\n+\tlong c;\n+\tlong d;\n int a2;\n") != 0 ||
              (printf("%s", q.preview.c_str()), false));
        CHECK(strstr(out.c_str(), "line 3") != 0);
    }
    file.clear();
    CHECK(get_file("e.c", &file) && file.equals("int a;\nint b;\n\tlong c;\n\tlong d;\nint a2;\n"));
    {
        /* In the middle of a line. */
        Prepared q;
        CHECK(call(r, c, "edit", "{\"path\":\"e.c\",\"old_text\":\"b;\",\"new_text\":\"bee;\"}", &out, &q));
        CHECK(q.line == 2);
    }
    CHECK(!call(r, c, "edit", "{\"path\":\"e.c\",\"old_text\":\"int a\",\"new_text\":\"x\"}", &out));
    CHECK(strstr(out.c_str(), "2 times") != 0);
    CHECK(!call(r, c, "edit", "{\"path\":\"e.c\",\"old_text\":\"nothing like it\",\"new_text\":\"x\"}", &out));
    CHECK(strstr(out.c_str(), "is not in") != 0);
    CHECK(!call(r, c, "edit", "{\"path\":\"e.c\",\"old_text\":\"\",\"new_text\":\"x\"}", &out));
    CHECK(!call(r, c, "edit", "{\"path\":\"e.c\",\"old_text\":\"int\",\"new_text\":\"int\"}", &out));
    CHECK(!call(r, c, "edit", "{\"path\":\"none.c\",\"old_text\":\"a\",\"new_text\":\"b\"}", &out));
    CHECK(!call(r, c, "edit", "{\"path\":\"e.c\",\"old_text\":\"a\"}", &out));
    file.clear();
    CHECK(get_file("e.c", &file) && file.equals("int a;\nint bee;\n\tlong c;\n\tlong d;\nint a2;\n"));
    /* The file's mode survives. */
    {
        Buf path;
        struct stat st;
        path.appendf("%s/e.c", g_tmp.c_str());
        chmod(path.c_str(), 0755);
        CHECK(call(r, c, "edit", "{\"path\":\"e.c\",\"old_text\":\"bee\",\"new_text\":\"b\"}", &out));
        CHECK(stat(path.c_str(), &st) == 0 && (st.st_mode & 0777) == 0755);
    }

    /* search */
    put_file("sub/x.cpp", "alpha\nBeta gamma\nint a;\n");
    put_file("sub/.hidden", "alpha\n");
    CHECK(call(r, c, "search", "{\"pattern\":\"int +a\"}", &out));
    CHECK(out.equals("e.c:1: int a;\ne.c:5: int a2;\nsub/x.cpp:3: int a;\n"));
    CHECK(call(r, c, "search", "{\"pattern\":\"alpha|beta\",\"ignore_case\":true,\"files\":\"*.cpp\"}", &out));
    CHECK(out.equals("sub/x.cpp:1: alpha\nsub/x.cpp:2: Beta gamma\n"));
    CHECK(call(r, c, "search", "{\"pattern\":\"alpha\",\"path\":\"sub/x.cpp\"}", &out));
    CHECK(out.equals("sub/x.cpp:1: alpha\n"));
    CHECK(call(r, c, "search", "{\"pattern\":\"zzzz\"}", &out));
    CHECK(out.equals("(no matches)"));
    CHECK(!call(r, c, "search", "{\"pattern\":\"a(\"}", &out));
    CHECK(strstr(out.c_str(), "Bad regular expression") != 0);
    CHECK(!call(r, c, "search", "{\"pattern\":\"a\",\"path\":\"nowhere\"}", &out));

    /* run */
    CHECK(call(r, c, "run", "{\"command\":\"echo out; echo err >&2; pwd; exit 3\"}", &out, &p));
    CHECK(strncmp(out.c_str(), "Exit status 3.\nout\nerr\n", 23) == 0);
    CHECK(strstr(out.c_str(), g_tmp.c_str()) != 0);
    CHECK(call(r, c, "run", "{\"command\":\"true\"}", &out));
    CHECK(out.equals("Exit status 0.\n(no output)"));
    CHECK(call(r, c, "run", "{\"command\":\"kill -9 $$\"}", &out));
    CHECK(strncmp(out.c_str(), "Ended by signal 9.", 18) == 0);
    CHECK(call(r, c, "run", "{\"command\":\"cat\"}", &out));     /* no input: ends at once */
    CHECK(strncmp(out.c_str(), "Exit status 0.", 14) == 0);
    CHECK(call(r, c, "run", "{\"command\":\"echo start; sleep 30; echo never\",\"timeout\":1}", &out));
    CHECK(strncmp(out.c_str(), "Stopped after 1 seconds", 23) == 0);
    CHECK(strstr(out.c_str(), "start") != 0 && strstr(out.c_str(), "never") == 0);
    CHECK(!call(r, c, "run", "{\"command\":\"\"}", &out));
    /* Much output: both ends kept, the middle named. */
    {
        Buf big;
        int i;
        for (i = 0; i < 4000; i++)
            big.appendf("line-of-output-%d\n", i);
        put_file("big.txt", big.c_str());
    }
    CHECK(call(r, c, "run", "{\"command\":\"echo FIRST; cat big.txt; echo LAST\"}", &out));
    CHECK(strstr(out.c_str(), "FIRST") != 0 && strstr(out.c_str(), "LAST") != 0);
    CHECK(strstr(out.c_str(), "bytes left out") != 0);
    CHECK(out.size() < 50000);
    /* Interrupted from outside. */
    {
        int fds[2];
        CHECK(pipe(fds) == 0);
        CHECK(write(fds[1], "x", 1) == 1);
        FdInterrupter stop(fds[0]);
        env.interrupter = &stop;
        CHECK(call(r, c, "run", "{\"command\":\"sleep 30\"}", &out));
        CHECK(strncmp(out.c_str(), "The user stopped", 16) == 0);
        env.interrupter = 0;
        close(fds[0]);
        close(fds[1]);
    }
}

/* ---- sessions ------------------------------------------------------------ */

static void test_session()
{
    Buf dir, err, path, cwd;
    Session s;
    Transcript t;
    ToolCall* tc;

    dir.appendf("%s/sessions/deep", g_tmp.c_str());
    CHECK(!Session::latest(dir.c_str(), "/proj", &path));
    CHECK(s.create(dir.c_str(), "/proj", &err));
    CHECK(strlen(s.id()) > 10);
    {
        Message sys(ROLE_SYSTEM);
        Message user(ROLE_USER);
        Message a(ROLE_ASSISTANT);
        Message tool(ROLE_TOOL);
        Message a2(ROLE_ASSISTANT);
        sys.content.set("SYS");
        user.content.set("do \"it\"\nnow \xc3\xa9");
        a.thinking.set("hm");
        tc = a.add_call();
        tc->id.set("c1");
        tc->name.set("read");
        tc->args.set("{\"path\":\"a\"}");
        tool.tool_call_id.set("c1");
        tool.content.set("1\tone\n");
        a2.content.set("done");
        s.append(sys);
        s.append(user);
        s.append(a);
        s.append(tool);
        s.append(a2);
    }
    path.set(s.path());
    s.close();

    CHECK(s.load(path.c_str(), &t, &cwd, &err));
    CHECK(cwd.equals("/proj"));
    CHECK(t.size() == 5);
    CHECK(t.at(0).role == ROLE_SYSTEM && t.at(0).content.equals("SYS"));
    CHECK(t.at(1).content.equals("do \"it\"\nnow \xc3\xa9"));
    CHECK(t.at(2).role == ROLE_ASSISTANT && t.at(2).call_count() == 1 && t.at(2).thinking.equals("hm"));
    CHECK(t.at(2).call(0).id.equals("c1") && t.at(2).call(0).args.equals("{\"path\":\"a\"}"));
    CHECK(t.at(3).role == ROLE_TOOL && t.at(3).tool_call_id.equals("c1"));
    CHECK(t.at(4).content.equals("done"));

    /* Going on: a compaction, a message, then a call nobody answered
     * and half a line, as a crash leaves them. */
    s.append_compaction("SUMMARY");
    {
        Message u(ROLE_USER);
        Message a(ROLE_ASSISTANT);
        u.content.set("next");
        a.add_call()->id.set("c9");
        s.append(u);
        s.append(a);
    }
    s.close();
    {
        FILE* f = fopen(path.c_str(), "a");
        fputs("{\"type\":\"message\",\"role\":\"us", f);
        fclose(f);
    }
    CHECK(s.load(path.c_str(), &t, &cwd, &err));
    CHECK(t.size() == 3);
    CHECK(t.at(0).role == ROLE_SYSTEM && t.at(0).content.equals("SYS"));
    CHECK(t.at(1).role == ROLE_USER && strstr(t.at(1).content.c_str(), "SUMMARY") != 0);
    CHECK(t.at(2).content.equals("next"));
    s.close();

    /* The newest of a directory, by where it was made. */
    {
        Buf found, other;
        FILE* f;
        other.appendf("%s/99990101-000000-1.jsonl", dir.c_str());
        f = fopen(other.c_str(), "w");
        fputs("{\"type\":\"session\",\"cwd\":\"/elsewhere\"}\n", f);
        fclose(f);
        CHECK(Session::latest(dir.c_str(), "/proj", &found) && found.equals(path.c_str()));
        CHECK(Session::latest(dir.c_str(), "/elsewhere", &found) && found.equals(other.c_str()));
        CHECK(!Session::latest(dir.c_str(), "/nobody", &found));
    }
    CHECK(!s.load("/nonexistent/x.jsonl", &t, &cwd, &err));
}

static void test_settings()
{
    Settings s;
    CHECK(s.mode.equals("ask") && s.command_timeout == 120 && s.context_size == 0);
    s.parse("# ttra\nendpoint: http://box:1234/v1  \r\nmodel:qwen\napiKey: k:e:y\n"
            "mode: auto\ncontextSize: 65536\ncommandTimeout: 30\nunknown: x\nnonsense\n");
    CHECK(s.endpoint.equals("http://box:1234/v1"));
    CHECK(s.model.equals("qwen") && s.api_key.equals("k:e:y") && s.mode.equals("auto"));
    CHECK(s.context_size == 65536 && s.command_timeout == 30);

    /* Sampling for every model, and for one by name (which may have
     * dots); an empty value takes a setting back to the server's. */
    {
        Settings m;
        ChatOptions o;
        CHECK(!m.has_model_options());
        m.parse("temperature: 0.8\ntopP: 0.95\nreasoningEffort: high\n"
                "model.Qwen/qwen4-35b.topK: 20\nmodel.Qwen/qwen4-35b.temperature:\n"
                "model.gemma-4.1-e4b.sendThinking: no\n");
        CHECK(m.has_model_options());
        m.options_for("other", &o);
        CHECK(o.has_temperature && o.temperature == 0.8 && o.has_top_p && o.top_p == 0.95);
        CHECK(!o.has_top_k && o.reasoning_effort.equals("high") && o.send_thinking);
        m.options_for("qwen/QWEN4-35B", &o);
        CHECK(!o.has_temperature && o.has_top_k && o.top_k == 20 && o.has_top_p);
        m.options_for("gemma-4.1-e4b", &o);
        CHECK(!o.send_thinking && o.has_temperature);
    }
}

/* ---- the agent ----------------------------------------------------------- */

/* A model that says what it is told to: one scripted reply per request. */
class Script : public Provider {
public:
    struct Step {
        const char* text;
        const char* tool;       /* null: no call */
        const char* args;
        const char* tool2;      /* a second call in the same reply */
        const char* args2;
        Finish finish;
        long tokens;
    };
    const Step* steps;
    int count, next;
    Buf seen;           /* the roles of each request's transcript */
    Buf last_request;
    int last_ntools;

    Script(const Step* s, int n) : steps(s), count(n), next(0), last_ntools(0) {}
    virtual bool chat(const Transcript& t, const ToolDef* tools, int ntools, Sink* sink, Reply* reply)
    {
        static const char letters[] = "SUAT";
        const Step* s;
        OpenAIProvider fmt(0, "http://x/v1", "", "");
        int i;
        for (i = 0; i < t.size(); i++)
            seen.push(letters[t.at(i).role]);
        seen.push(' ');
        last_request.clear();
        fmt.build_request(t, tools, ntools, &last_request);
        last_ntools = ntools;
        if (next >= count) {
            reply->finish = FINISH_ERROR;
            reply->error.set("script ran out");
            return false;
        }
        s = &steps[next++];
        reply->finish = s->finish;
        if (s->finish == FINISH_ERROR) {
            reply->error.set(s->text);
            return false;
        }
        if (s->finish == FINISH_INTERRUPTED)
            return false;
        reply->message.content.set(s->text);
        if (sink && *s->text)
            sink->text(s->text, strlen(s->text));
        if (s->tool) {
            ToolCall* c = reply->message.add_call();
            c->id.appendf("id%d", next);
            c->name.set(s->tool);
            c->args.set(s->args);
        }
        if (s->tool2) {
            ToolCall* c = reply->message.add_call();
            c->id.appendf("id%db", next);
            c->name.set(s->tool2);
            c->args.set(s->args2);
        }
        reply->prompt_tokens = s->tokens;
        reply->completion_tokens = 0;
        return true;
    }
    virtual bool models(Buf*, Buf*) { return false; }
    virtual long context_size() { return 0; }
};

class Host : public AgentHost {
public:
    Buf said, log, asked, notices;
    const Decision* answers;
    int nanswers, next;

    Host() : answers(0), nanswers(0), next(0) {}
    virtual void text(const char* s, size_t n) { said.append(s, n); }
    virtual void tool_started(const ToolCall& c, ToolKind, const Prepared&)
    {
        log.appendf("start:%s ", c.name.c_str());
    }
    virtual void tool_finished(const ToolCall& c, const Prepared&, bool ok, const Buf&)
    {
        log.appendf("%s:%s ", ok ? "ok" : "fail", c.name.c_str());
    }
    virtual Decision ask(const ToolCall&, ToolKind, const Prepared& p)
    {
        asked.appendf("%s|", p.title.c_str());
        return next < nanswers ? answers[next++] : REJECT;
    }
    virtual void notice(const char* s) { notices.appendf("%s|", s); }
};

#define STEP_TEXT(t) { t, 0, 0, 0, 0, FINISH_STOP, 100 }
#define STEP_CALL(tool, args) { "", tool, args, 0, 0, FINISH_TOOLS, 100 }

static void test_agent()
{
    Registry r;
    LocalEnv env;
    ToolCtx c;
    Buf err, file;

    add_standard_tools(&r);
    c.env = &env;
    c.cwd = g_tmp;
    put_file("AGENTS.md", "Always be kind.\n");
    put_file("g.txt", "green\n");

    /* A whole turn: look, change (asked, allowed for good), run (asked,
     * allowed once), answer. Then edits no longer ask; commands do. */
    {
        static const Script::Step steps[] = {
            STEP_CALL("read", "{\"path\":\"g.txt\"}"),
            STEP_CALL("edit", "{\"path\":\"g.txt\",\"old_text\":\"green\",\"new_text\":\"blue\"}"),
            STEP_CALL("run", "{\"command\":\"cat g.txt\"}"),
            STEP_TEXT("It is blue now."),
            STEP_CALL("edit", "{\"path\":\"g.txt\",\"old_text\":\"blue\",\"new_text\":\"red\"}"),
            STEP_CALL("run", "{\"command\":\"cat g.txt\"}"),
            STEP_TEXT("Red.")
        };
        static const Decision answers[] = { ALLOW_ALWAYS, ALLOW_ONCE, REJECT };
        Script p(steps, 7);
        Host h;
        Agent a(&p, &r, &c, &h);
        Session s;
        Buf dir, cwd;
        Transcript back;
        h.answers = answers;
        h.nanswers = 3;
        dir.appendf("%s/agent-sessions", g_tmp.c_str());
        CHECK(s.create(dir.c_str(), g_tmp.c_str(), &err));
        a.set_session(&s);
        a.start();
        CHECK(a.transcript().size() == 1);
        CHECK(strstr(a.transcript().at(0).content.c_str(), "Always be kind.") != 0);
        CHECK(strstr(a.transcript().at(0).content.c_str(), g_tmp.c_str()) != 0);

        CHECK(a.prompt("Make it blue.", &err) == STOP_END_TURN);
        CHECK(h.said.equals("It is blue now."));
        CHECK(h.log.equals("start:read ok:read start:edit ok:edit start:run ok:run "));
        CHECK(h.asked.equals("Edit g.txt|Run cat g.txt|"));
        CHECK(p.seen.equals("SU SUAT SUATAT SUATATAT "));
        CHECK(p.last_ntools == 6);
        CHECK(a.transcript().size() == 9);
        CHECK(strncmp(a.transcript().at(7).content.c_str(), "Exit status 0.\nblue", 19) == 0);
        CHECK(a.used() == 100);
        file.clear();
        CHECK(get_file("g.txt", &file) && file.equals("blue\n"));

        CHECK(a.prompt("Now red.", &err) == STOP_END_TURN);
        CHECK(h.asked.equals("Edit g.txt|Run cat g.txt|Run cat g.txt|"));
        CHECK(strstr(h.log.c_str(), "ok:edit fail:run ") != 0);
        CHECK(a.transcript().at(a.transcript().size() - 2).content.equals("The user refused this."));
        file.clear();
        CHECK(get_file("g.txt", &file) && file.equals("red\n"));

        /* What was saved is what was said. */
        s.close();
        CHECK(s.load(s.path(), &back, &cwd, &err));
        CHECK(back.size() == a.transcript().size());
        CHECK(back.at(back.size() - 1).content.equals("Red."));
        CHECK(cwd.equals(g_tmp.c_str()));
    }

    /* "Always" for a command is for its first word, and not for a
     * command line the shell would take apart. */
    {
        static const Script::Step steps[] = {
            STEP_CALL("run", "{\"command\":\"echo one\"}"),
            STEP_CALL("run", "{\"command\":\"echo two\"}"),
            STEP_CALL("run", "{\"command\":\"echo three; rm -rf nothing\"}"),
            STEP_CALL("run", "{\"command\":\"ls\"}"),
            STEP_TEXT("ok")
        };
        static const Decision answers[] = { ALLOW_ALWAYS, REJECT, REJECT };
        Script p(steps, 5);
        Host h;
        Agent a(&p, &r, &c, &h);
        h.answers = answers;
        h.nanswers = 3;
        CHECK(a.prompt("go", &err) == STOP_END_TURN);
        CHECK(h.asked.equals("Run echo one|Run echo three; rm -rf nothing|Run ls|"));
    }

    /* Modes. */
    {
        static const Script::Step steps[] = {
            STEP_CALL("write", "{\"path\":\"m.txt\",\"content\":\"x\"}"),
            STEP_CALL("run", "{\"command\":\"true\"}"),
            STEP_CALL("read", "{\"path\":\"/etc/hostname\"}"),
            STEP_CALL("write", "{\"path\":\"../outside-ta-test.txt\",\"content\":\"x\"}"),
            STEP_TEXT("ok")
        };
        Script p(steps, 5);
        Host h;
        Agent a(&p, &r, &c, &h);
        a.mode = MODE_AUTO;
        CHECK(a.prompt("go", &err) == STOP_END_TURN);
        /* Inside: nothing asked. Outside: asked even in auto. */
        CHECK(h.asked.equals("Read /etc/hostname|Create /tmp/outside-ta-test.txt|") ||
              strstr(h.asked.c_str(), "outside-ta-test.txt|") != 0);
        CHECK(strncmp(h.log.c_str(), "start:write ok:write start:run ok:run fail:read fail:write ", 58) == 0);
    }
    {
        static const Script::Step steps[] = {
            STEP_CALL("write", "{\"path\":\"ro.txt\",\"content\":\"x\"}"),
            STEP_CALL("run", "{\"command\":\"true\"}"),
            STEP_CALL("read", "{\"path\":\"g.txt\"}"),
            STEP_TEXT("ok")
        };
        Script p(steps, 4);
        Host h;
        Agent a(&p, &r, &c, &h);
        a.mode = MODE_READ;
        CHECK(a.prompt("go", &err) == STOP_END_TURN);
        /* Only the tools that look are offered: read, list, search. */
        CHECK(p.last_ntools == 3);
        CHECK(strstr(p.last_request.c_str(), "\"name\":\"run\",\"description\"") == 0);
        CHECK(strstr(p.last_request.c_str(), "\"name\":\"search\",\"description\"") != 0);
        CHECK(h.asked.empty());
        CHECK(h.log.equals("fail:write fail:run start:read ok:read "));
        {
            Buf ro;
            ro.appendf("%s/ro.txt", g_tmp.c_str());
            CHECK(access(ro.c_str(), F_OK) != 0);
        }
    }

    /* What a model gets wrong: a tool that is not, arguments that are
     * not JSON, arguments missing. Each is answered, and the turn goes
     * on. */
    {
        static const Script::Step steps[] = {
            STEP_CALL("grep", "{}"),
            STEP_CALL("read", "{\"path\":"),
            STEP_CALL("read", "[1]"),
            STEP_CALL("read", "{\"file\":\"g.txt\"}"),
            STEP_TEXT("sorry")
        };
        Script p(steps, 5);
        Host h;
        Agent a(&p, &r, &c, &h);
        CHECK(a.prompt("go", &err) == STOP_END_TURN);
        CHECK(strstr(a.transcript().at(3).content.c_str(), "no tool \"grep\"") != 0);
        CHECK(strstr(a.transcript().at(3).content.c_str(), "search") != 0);
        CHECK(strstr(a.transcript().at(5).content.c_str(), "not a JSON object") != 0);
        CHECK(strstr(a.transcript().at(7).content.c_str(), "not a JSON object") != 0);
        CHECK(strstr(a.transcript().at(9).content.c_str(), "\"path\"") != 0);
        CHECK(h.log.equals("fail:grep fail:read fail:read fail:read "));
    }

    /* Two calls in one reply, the turn cancelled at the first: both get
     * an answer, so the conversation can go on. */
    {
        static const Script::Step steps[] = {
            { "", "run", "{\"command\":\"true\"}", "read", "{\"path\":\"g.txt\"}", FINISH_TOOLS, 100 },
            STEP_TEXT("after")
        };
        static const Decision answers[] = { CANCEL_TURN };
        Script p(steps, 2);
        Host h;
        Agent a(&p, &r, &c, &h);
        h.answers = answers;
        h.nanswers = 1;
        CHECK(a.prompt("go", &err) == STOP_CANCELLED);
        CHECK(a.transcript().size() == 5);
        CHECK(a.transcript().at(3).role == ROLE_TOOL && a.transcript().at(3).tool_call_id.equals("id1"));
        CHECK(a.transcript().at(4).role == ROLE_TOOL && a.transcript().at(4).tool_call_id.equals("id1b"));
        CHECK(a.prompt("and now?", &err) == STOP_END_TURN);
        CHECK(p.seen.equals("SU SUATTU "));
    }

    /* The ways a turn ends otherwise. */
    {
        static const Script::Step steps[] = {
            { "boom", 0, 0, 0, 0, FINISH_ERROR, 0 },
            { "", 0, 0, 0, 0, FINISH_INTERRUPTED, 0 },
            { "cut sh", "read", "{\"pa", 0, 0, FINISH_LENGTH, 100 },
            STEP_TEXT("fine")
        };
        Script p(steps, 4);
        Host h;
        Agent a(&p, &r, &c, &h);
        json::Value* req;
        CHECK(a.prompt("one", &err) == STOP_ERROR && err.equals("boom"));
        CHECK(a.prompt("two", &err) == STOP_CANCELLED);
        CHECK(a.prompt("three", &err) == STOP_MAX_TOKENS);
        /* The half-made call was not kept. */
        CHECK(a.transcript().at(a.transcript().size() - 1).call_count() == 0);
        CHECK(a.prompt("four", &err) == STOP_END_TURN);
        /* The prompts without an answer went out as one user message. */
        CHECK(p.seen.equals("SU SUU SUUU SUUUAU "));
        req = json::parse(p.last_request.c_str(), p.last_request.size(), 0);
        CHECK(json::count(json::member(req, "messages")) == 4);
        CHECK(strcmp(json::text(json::member(json::item(json::member(req, "messages"), 1), "content")),
                     "one\n\ntwo\n\nthree") == 0);
        delete req;
    }
    {
        static const Script::Step steps[] = {
            STEP_CALL("list", "{}"), STEP_CALL("list", "{}"), STEP_CALL("list", "{}"), STEP_TEXT("x")
        };
        Script p(steps, 4);
        Host h;
        Agent a(&p, &r, &c, &h);
        a.max_requests = 3;
        CHECK(a.prompt("loop", &err) == STOP_MAX_REQUESTS);
        CHECK(a.transcript().at(a.transcript().size() - 1).role == ROLE_TOOL);
    }

    /* An answer that came as thinking only is shown as the answer. */
    {
        class Thinker : public Provider {
        public:
            virtual bool chat(const Transcript&, const ToolDef*, int, Sink*, Reply* reply)
            {
                reply->message.thinking.set("The answer is 4.");
                reply->finish = FINISH_STOP;
                return true;
            }
            virtual bool models(Buf*, Buf*) { return false; }
            virtual long context_size() { return 0; }
        } p;
        Host h;
        Agent a(&p, &r, &c, &h);
        CHECK(a.prompt("2+2?", &err) == STOP_END_TURN);
        CHECK(h.said.equals("The answer is 4."));
        CHECK(a.transcript().at(2).content.equals("The answer is 4."));
    }

    /* Compaction: when the conversation passes three quarters of the
     * context, the next request asks for a summary, which then is the
     * conversation. */
    {
        static const Script::Step steps[] = {
            { "", "list", "{}", 0, 0, FINISH_TOOLS, 800 },
            STEP_TEXT("THE SUMMARY"),
            { "done", 0, 0, 0, 0, FINISH_STOP, 300 },
            STEP_TEXT("again")
        };
        Script p(steps, 4);
        Host h;
        Agent a(&p, &r, &c, &h);
        a.context_size = 1000;
        CHECK(a.prompt("big job", &err) == STOP_END_TURN);
        CHECK(p.seen.equals("SU SUATU SU "));
        CHECK(h.notices.equals("Compacting the conversation...|"));
        CHECK(a.transcript().size() == 3);
        CHECK(strstr(a.transcript().at(1).content.c_str(), "THE SUMMARY") != 0);
        CHECK(a.transcript().at(2).content.equals("done"));
        CHECK(a.used() == 300);
        /* Nothing to compact in a conversation that has not begun. */
        {
            Script p2(steps, 0);
            Agent b(&p2, &r, &c, &h);
            b.start();
            CHECK(!b.compact(&err));
        }
    }

    /* A model that goes on working when asked for the summary: the
     * summary is asked for apart, the conversation as text and no
     * tools; and from then on straight away. */
    {
        static const Script::Step steps[] = {
            { "", "list", "{}", 0, 0, FINISH_TOOLS, 800 },
            STEP_CALL("read", "{\"path\":\"g.txt\"}"),
            STEP_TEXT("APART SUMMARY"),
            { "done", 0, 0, 0, 0, FINISH_STOP, 800 },
            STEP_TEXT("SECOND SUMMARY"),
            STEP_TEXT("again")
        };
        Script p(steps, 6);
        Host h;
        Agent a(&p, &r, &c, &h);
        a.context_size = 1000;
        CHECK(a.prompt("big job", &err) == STOP_END_TURN);
        CHECK(p.seen.equals("SU SUATU SU SU "));
        CHECK(strstr(a.transcript().at(1).content.c_str(), "APART SUMMARY") != 0);
        CHECK(a.prompt("more", &err) == STOP_END_TURN);
        CHECK(p.seen.equals("SU SUATU SU SU SU SUU "));
        CHECK(strstr(a.transcript().at(1).content.c_str(), "SECOND SUMMARY") != 0);
        CHECK(h.notices.equals("Compacting the conversation...|Compacting the conversation...|"));
    }

    /* Tool results are cut to an eighth of a small context. */
    {
        static const Script::Step steps[] = {
            /* awk: IRIX's sh has no $((...)). */
            STEP_CALL("run", "{\"command\":\"awk 'BEGIN { for (i = 0; i < 4000; i++) print \\\"line \\\" i }'\"}"),
            STEP_TEXT("ok")
        };
        Script p(steps, 2);
        Host h;
        Agent a(&p, &r, &c, &h);
        a.mode = MODE_AUTO;
        a.context_size = 32768;
        CHECK(a.prompt("go", &err) == STOP_END_TURN);
        CHECK(a.transcript().at(3).content.size() < 12288 + 200);
        CHECK(strstr(a.transcript().at(3).content.c_str(), "bytes left out") != 0);
        CHECK(strstr(a.transcript().at(3).content.c_str(), "line 3999") != 0);
    }

    /* Round in circles: the third time a call gets the same result, the
     * result says so, and again after; a different result, or a new
     * turn, starts the count again. */
    {
        static const Script::Step steps[] = {
            STEP_CALL("read", "{\"path\":\"g.txt\"}"),
            STEP_CALL("read", "{ \"path\" : \"g.txt\" }"),
            STEP_CALL("read", "{\"path\":\"g.txt\"}"),
            STEP_CALL("read", "{\"path\":\"g.txt\"}"),
            STEP_CALL("read", "{\"path\":\"nothing.txt\"}"),
            STEP_TEXT("stuck"),
            STEP_CALL("read", "{\"path\":\"g.txt\"}"),
            STEP_TEXT("fine")
        };
        Script p(steps, 8);
        Host h;
        Agent a(&p, &r, &c, &h);
        Transcript& t = a.transcript();
        CHECK(a.prompt("look", &err) == STOP_END_TURN);
        CHECK(strstr(t.at(3).content.c_str(), "times in this turn") == 0);
        CHECK(strstr(t.at(5).content.c_str(), "times in this turn") == 0);
        CHECK(strstr(t.at(7).content.c_str(), "result 3 times in this turn") != 0);
        CHECK(strstr(t.at(9).content.c_str(), "result 4 times in this turn") != 0);
        CHECK(strstr(t.at(11).content.c_str(), "times in this turn") == 0);
        CHECK(a.prompt("again", &err) == STOP_END_TURN);
        CHECK(strstr(t.at(t.size() - 2).content.c_str(), "times in this turn") == 0);
    }

    /* A tool call the server left in the text is not run, and the host
     * is told why. */
    {
        static const Script::Step steps[] = {
            STEP_TEXT("<tool_call>{\"name\":\"read\",\"arguments\":{\"path\":\"g.txt\"}}"
                      "</tool_call>"),
            STEP_TEXT("```json\n{\"name\": \"list\", \"arguments\": {}}\n```"),
            STEP_TEXT("I would use {\"name\": \"frobnicate\", \"arguments\": {}} if I could."),
            STEP_TEXT("Fine.")
        };
        Script p(steps, 4);
        Host h;
        Agent a(&p, &r, &c, &h);
        CHECK(a.prompt("one", &err) == STOP_END_TURN);
        CHECK(strstr(h.notices.c_str(), "tool-call parser") != 0);
        CHECK(h.log.empty());
        h.notices.clear();
        CHECK(a.prompt("two", &err) == STOP_END_TURN);
        CHECK(strstr(h.notices.c_str(), "tool-call parser") != 0);
        h.notices.clear();
        CHECK(a.prompt("three", &err) == STOP_END_TURN);
        CHECK(a.prompt("four", &err) == STOP_END_TURN);
        CHECK(h.notices.empty());
        {
            const char* j = "[{\"type\":\"function\",\"function\":{\"name\":\"run\","
                            "\"arguments\":\"{}\"}}]";
            CHECK(looks_like_tool_call(j, strlen(j), r));
            CHECK(!looks_like_tool_call("{\"a\": 1}", 8, r));
        }
        CHECK(looks_like_tool_call("[TOOL_CALLS]read[ARGS]{}", 24, r));
    }
}

/* ---- the renderer -------------------------------------------------------- */

class BufSink : public RenderSink {
public:
    Buf b;
    virtual void write(const char* s, size_t n) { b.append(s, n); }
};

static void feed_text(Renderer& r, const char* s, size_t step)
{
    size_t n = strlen(s), i;
    for (i = 0; i < n; i += step)
        r.text(s + i, n - i < step ? n - i : step);
}

static void test_render()
{
    {
        /* Plain text: what is shown, and where the blank lines are. The
         * answer comes in pieces that cut the marks in two. */
        BufSink out;
        RenderOptions o;
        ToolCallInfo read, edit, upd, run;
        o.color = false;
        Renderer r(&out, o);
        r.user("Fix it", 6);
        feed_text(r, "I will **read** `main.c`.\n", 3);
        read.id.set("c1");
        read.kind.set("read");
        read.title.set("Read main.c");
        read.status.set("in_progress");
        r.tool_call(read, false);
        edit.id.set("c2");
        edit.kind.set("edit");
        edit.title.set("Edit main.c");
        edit.status.set("pending");
        edit.has_diff = true;
        edit.old_text.set("int a;\n");
        edit.new_text.set("int b;\n");
        r.tool_call(edit, false);
        upd = edit;
        upd.title.clear();
        upd.status.set("completed");
        r.tool_call(upd, true);         /* the diff is not shown twice */
        run.id.set("c3");
        run.kind.set("execute");
        run.title.set("Run make");
        run.status.set("failed");
        run.text.set("Exit status 2.\nmore");
        r.tool_call(run, false);
        feed_text(r, "Done.\n# Title\n```c\nx **y**\n```\n* a *b\n", 1);
        r.turn_ended("cancelled", "");
        r.text("Again", 5);
        r.end_line();
        CHECK(out.b.equals("> Fix it\n\nI will read main.c.\n\n* Read main.c\n* Edit main.c\n"
                           "  @@ -1 +1 @@\n  -int a;\n  +int b;\n"
                           "* Run make\n  ! Exit status 2.\n\n"
                           "Done.\n# Title\n```c\nx **y**\n```\n* a *b\n[Stopped.]\n\nAgain\n") ||
              (fprintf(stderr, "render: [%s]\n", out.b.c_str()), false));
    }
    {
        /* Colours: bold and code without their marks; a style ends with
         * its line. */
        BufSink out;
        RenderOptions o;
        Renderer r(&out, o);
        feed_text(r, "a **b** `c`\n## H\n", 2);
        CHECK(out.b.equals("a \033[0;1mb\033[0m \033[0;36mc\033[0m\n\033[0;1m## H\033[0m\n") ||
              (fprintf(stderr, "render: [%s]\n", out.b.c_str()), false));
    }
    {
        /* For a terminal without a tty: CR LF. Thinking only if asked. */
        BufSink out;
        RenderOptions o;
        o.color = false;
        o.crlf = true;
        Renderer r(&out, o);
        r.thought("hmm", 3);
        r.text("x\ny\n", 4);
        r.options().thinking = true;
        r.thought("hmm", 3);
        r.notice("Compacted.");
        CHECK(out.b.equals("x\r\ny\r\nhmm\r\n[Compacted.]\r\n") ||
              (fprintf(stderr, "render: [%s]\n", out.b.c_str()), false));
    }
}

int main(int argc, char** argv)
{
    const char* dir = "ta/test/data";
    int i;
    for (i = 1; i + 1 < argc; i++)
        if (strcmp(argv[i], "-d") == 0)
            dir = argv[i + 1];
    test_json();
    test_http();
    test_provider(dir);
    {
        /* A directory of our own for the tools to work in. */
        Buf cmd;
        g_tmp.appendf("%s/ta-test.%ld", getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp", (long)getpid());
        if (mkdir(g_tmp.c_str(), 0700) != 0) {
            perror(g_tmp.c_str());
            return 1;
        }
        test_paths();
        test_tools();
        test_session();
        test_settings();
        test_agent();
        test_render();
        cmd.appendf("rm -rf '%s'", g_tmp.c_str());
        if (system(cmd.c_str()) != 0)
            failures++;
    }
    printf("ta: %d checks, %d failed\n", checks, failures);
    return failures ? 1 : 0;
}
