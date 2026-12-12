#include "session.h"

#include "json.h"

#include <dirent.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

namespace ta {

Session::Session() : f_(0) {}

Session::~Session() { close(); }

void Session::close()
{
    if (f_)
        fclose(f_);
    f_ = 0;
}

static bool make_dirs(const char* dir)
{
    Buf d(dir);
    size_t i;
    for (i = 1; i <= d.size(); i++) {
        if (d.c_str()[i] != '/' && d.c_str()[i] != 0)
            continue;
        d.data()[i] = 0;
        if (mkdir(d.c_str(), 0700) != 0 && errno != EEXIST)
            return false;
        if (i < d.size())
            d.data()[i] = '/';
    }
    return true;
}

static void set_id(Buf* id, const char* path)
{
    const char* slash = strrchr(path, '/');
    const char* dot;
    id->set(slash ? slash + 1 : path);
    dot = strrchr(id->c_str(), '.');
    if (dot)
        id->truncate((size_t)(dot - id->c_str()));
}

bool Session::create(const char* dir, const char* cwd, Buf* err)
{
    time_t now = time(0);
    struct tm* tm = localtime(&now);
    char stamp[32];
    Buf line;
    close();
    if (!make_dirs(dir)) {
        err->clear();
        err->appendf("%s: %s", dir, strerror(errno));
        return false;
    }
    strftime(stamp, sizeof(stamp), "%Y%m%d-%H%M%S", tm);
    path_.clear();
    path_.appendf("%s/%s-%ld.jsonl", dir, stamp, (long)getpid());
    f_ = fopen(path_.c_str(), "a");
    if (!f_) {
        err->clear();
        err->appendf("%s: %s", path_.c_str(), strerror(errno));
        return false;
    }
    /* Conversations are the user's own. */
    chmod(path_.c_str(), 0600);
    set_id(&id_, path_.c_str());
    line.append("{\"type\":\"session\",\"cwd\":");
    json::quote(&line, cwd);
    line.appendf(",\"created\":%ld}", (long)now);
    write_line(line);
    return true;
}

void Session::write_line(const Buf& line)
{
    if (!f_)
        return;
    fwrite(line.c_str(), 1, line.size(), f_);
    fputc('\n', f_);
    fflush(f_);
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

void Session::append(const Message& m)
{
    Buf line;
    int i;
    line.appendf("{\"type\":\"message\",\"role\":\"%s\",\"content\":", role_name(m.role));
    json::quote(&line, m.content.c_str(), m.content.size());
    if (!m.thinking.empty()) {
        line.append(",\"thinking\":");
        json::quote(&line, m.thinking.c_str(), m.thinking.size());
    }
    if (m.role == ROLE_TOOL) {
        line.append(",\"tool_call_id\":");
        json::quote(&line, m.tool_call_id.c_str());
    }
    if (m.call_count() > 0) {
        line.append(",\"tool_calls\":[");
        for (i = 0; i < m.call_count(); i++) {
            const ToolCall& c = m.call(i);
            if (i)
                line.push(',');
            line.append("{\"id\":");
            json::quote(&line, c.id.c_str());
            line.append(",\"name\":");
            json::quote(&line, c.name.c_str());
            line.append(",\"arguments\":");
            json::quote(&line, c.args.c_str(), c.args.size());
            line.push('}');
        }
        line.push(']');
    }
    line.push('}');
    write_line(line);
}

void Session::append_compaction(const char* summary)
{
    Buf line;
    line.append("{\"type\":\"compaction\",\"summary\":");
    json::quote(&line, summary);
    line.push('}');
    write_line(line);
}

Message* summary_message(const char* summary)
{
    Message* m = new Message(ROLE_USER);
    m->content.append("[The conversation so far was too long to keep and has been replaced "
                      "by this summary of it.]\n\n");
    m->content.append(summary);
    return m;
}

/* One line of f of any length, without its line end. */
static bool read_line(FILE* f, Buf* line)
{
    char tmp[4096];
    line->clear();
    while (fgets(tmp, sizeof(tmp), f)) {
        size_t n = strlen(tmp);
        if (n && tmp[n - 1] == '\n') {
            line->append(tmp, n - 1);
            return true;
        }
        line->append(tmp, n);
    }
    return !line->empty();
}

bool Session::load(const char* path, Transcript* t, Buf* cwd, Buf* err)
{
    FILE* f = fopen(path, "r");
    Buf line;
    close();
    if (!f) {
        err->clear();
        err->appendf("%s: %s", path, strerror(errno));
        return false;
    }
    t->clear();
    while (read_line(f, &line)) {
        json::Value* v = json::parse(line.c_str(), line.size(), 0);
        const char* type = json::text(json::member(v, "type"));
        if (strcmp(type, "session") == 0) {
            cwd->set(json::text(json::member(v, "cwd")));
        } else if (strcmp(type, "compaction") == 0) {
            /* The system prompt stays; the rest is the summary. */
            Message* keep = 0;
            if (t->size() && t->at(0).role == ROLE_SYSTEM) {
                keep = new Message(ROLE_SYSTEM);
                keep->content = t->at(0).content;
            }
            t->clear();
            if (keep)
                t->add(keep);
            t->add(summary_message(json::text(json::member(v, "summary"))));
        } else if (strcmp(type, "message") == 0) {
            const char* role = json::text(json::member(v, "role"));
            const json::Value* content = json::member(v, "content");
            const json::Value* thinking = json::member(v, "thinking");
            const json::Value* calls = json::member(v, "tool_calls");
            Message* m = new Message(strcmp(role, "system") == 0 ? ROLE_SYSTEM
                                     : strcmp(role, "assistant") == 0 ? ROLE_ASSISTANT
                                     : strcmp(role, "tool") == 0 ? ROLE_TOOL : ROLE_USER);
            int i;
            if (json::is_string(content))
                m->content.append(content->string.c_str(), content->string.size());
            if (json::is_string(thinking))
                m->thinking.append(thinking->string.c_str(), thinking->string.size());
            m->tool_call_id.set(json::text(json::member(v, "tool_call_id")));
            for (i = 0; i < json::count(calls); i++) {
                const json::Value* c = json::item(calls, i);
                ToolCall* tc = m->add_call();
                tc->id.set(json::text(json::member(c, "id")));
                tc->name.set(json::text(json::member(c, "name")));
                tc->args.set(json::text(json::member(c, "arguments")));
            }
            t->add(m);
        }
        /* A line that is not ours, or cut short by a crash, is skipped. */
        delete v;
    }
    fclose(f);

    /* An assistant message whose calls were never answered (the program
     * ended in between) cannot be sent to a model: drop the tail back to
     * the last point where every call has its result. */
    {
        int n = t->size();
        int i, good = n;
        for (i = 0; i < n; i++) {
            const Message& m = t->at(i);
            if (m.role == ROLE_ASSISTANT && m.call_count() > 0) {
                int k, have = 0;
                for (k = i + 1; k < n && t->at(k).role == ROLE_TOOL; k++)
                    have++;
                if (have < m.call_count()) {
                    good = i;
                    break;
                }
            }
        }
        t->truncate(good);
    }

    path_.set(path);
    set_id(&id_, path);
    f_ = fopen(path, "a");
    if (!f_) {
        err->clear();
        err->appendf("%s: %s", path, strerror(errno));
        return false;
    }
    return true;
}

bool Session::latest(const char* dir, const char* cwd, Buf* path)
{
    DIR* d = opendir(dir);
    struct dirent* e;
    Buf best;
    if (!d)
        return false;
    while ((e = readdir(d)) != 0) {
        size_t n = strlen(e->d_name);
        Buf full, line;
        FILE* f;
        json::Value* v;
        if (n < 7 || strcmp(e->d_name + n - 6, ".jsonl") != 0)
            continue;
        /* Names begin with the time, so the greatest is the newest. */
        if (!best.empty() && strcmp(e->d_name, best.c_str()) <= 0)
            continue;
        full.appendf("%s/%s", dir, e->d_name);
        f = fopen(full.c_str(), "r");
        if (!f)
            continue;
        read_line(f, &line);
        fclose(f);
        v = json::parse(line.c_str(), line.size(), 0);
        if (strcmp(json::text(json::member(v, "cwd")), cwd) == 0)
            best.set(e->d_name);
        delete v;
    }
    closedir(d);
    if (best.empty())
        return false;
    path->clear();
    path->appendf("%s/%s", dir, best.c_str());
    return true;
}

} /* namespace ta */
