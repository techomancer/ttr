#include "tools.h"

#include "../tv/diff.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <fnmatch.h>
#include <poll.h>
#include <regex.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

namespace ta {

namespace {

/* What a tool gives back is read by a model with a bounded context. */
const size_t k_max_file = 4 * 1024 * 1024;     /* a file read whole */
const long k_read_lines = 2000;                /* read: lines without a limit given */
const size_t k_read_bytes = 100 * 1024;        /* read: bytes in one result */
const size_t k_line_bytes = 2000;              /* read: one line */
const int k_list_max = 1000;
const int k_search_max = 200;
const size_t k_search_line = 300;
const size_t k_run_keep = 20 * 1024;           /* run: kept from each end */

} /* namespace */

/* ---- paths --------------------------------------------------------------- */

void resolve_path(const char* cwd, const char* path, Buf* out)
{
    Buf full;
    const char* p;
    out->clear();
    if (path[0] != '/') {
        full.append(cwd);
        full.push('/');
    }
    full.append(path);
    p = full.c_str();
    while (*p) {
        const char* e;
        size_t len;
        while (*p == '/')
            p++;
        e = p + strcspn(p, "/");
        len = (size_t)(e - p);
        if (len == 0)
            break;
        if (len == 2 && p[0] == '.' && p[1] == '.') {
            /* Up: drop the last part, if there is one. */
            size_t n = out->size();
            while (n > 0 && out->c_str()[n - 1] != '/')
                n--;
            out->truncate(n > 0 ? n - 1 : 0);
        } else if (!(len == 1 && p[0] == '.')) {
            out->push('/');
            out->append(p, len);
        }
        p = e;
    }
    if (out->empty())
        out->push('/');
}

bool path_under(const char* path, const char* dir)
{
    size_t n = strlen(dir);
    if (n == 1 && dir[0] == '/')
        return true;
    return strncmp(path, dir, n) == 0 && (path[n] == 0 || path[n] == '/');
}

const char* relative_to(const char* path, const char* dir)
{
    size_t n = strlen(dir);
    if (n > 1 && strncmp(path, dir, n) == 0) {
        if (path[n] == 0)
            return ".";
        if (path[n] == '/')
            return path + n + 1;
    }
    return path;
}

/* ---- the local environment ---------------------------------------------- */

bool LocalEnv::read_file(const char* path, Buf* out, Buf* err)
{
    struct stat st;
    char tmp[8192];
    size_t n;
    FILE* f;
    out->clear();
    if (stat(path, &st) == 0 && S_ISDIR(st.st_mode)) {
        err->set("it is a directory");
        return false;
    }
    f = fopen(path, "rb");
    if (!f) {
        err->set(strerror(errno));
        return false;
    }
    while ((n = fread(tmp, 1, sizeof(tmp), f)) > 0) {
        out->append(tmp, n);
        if (out->size() > k_max_file) {
            fclose(f);
            err->set("the file is larger than 4 MB");
            return false;
        }
    }
    fclose(f);
    return true;
}

/* The directories above path. */
static bool make_parents(const char* path, Buf* err)
{
    Buf dir(path);
    size_t i;
    for (i = 1; i < dir.size(); i++) {
        if (dir.c_str()[i] != '/')
            continue;
        dir.data()[i] = 0;
        if (mkdir(dir.c_str(), 0777) != 0 && errno != EEXIST) {
            err->clear();
            err->appendf("%s: %s", dir.c_str(), strerror(errno));
            return false;
        }
        dir.data()[i] = '/';
    }
    return true;
}

bool LocalEnv::write_file(const char* path, const char* s, size_t n, Buf* err)
{
    /* A new file beside the old one, renamed over it: a full disk never
     * leaves half a file. The old one's mode is kept. */
    Buf tmp;
    struct stat st;
    bool had = stat(path, &st) == 0;
    bool ok;
    FILE* f;
    if (had && S_ISDIR(st.st_mode)) {
        err->set("it is a directory");
        return false;
    }
    if (!had && !make_parents(path, err))
        return false;
    tmp.appendf("%s.ttra%ld", path, (long)getpid());
    f = fopen(tmp.c_str(), "wb");
    if (!f) {
        err->set(strerror(errno));
        return false;
    }
    {
        bool wrote = !n || fwrite(s, 1, n, f) == n;
        bool closed = fclose(f) == 0;
        ok = wrote && closed;
    }
    if (!ok) {
        err->set(strerror(errno));
        unlink(tmp.c_str());
        return false;
    }
    if (had)
        chmod(tmp.c_str(), st.st_mode & 07777);
    if (rename(tmp.c_str(), path) != 0) {
        err->set(strerror(errno));
        unlink(tmp.c_str());
        return false;
    }
    return true;
}

void LocalEnv::run(const char* command, const char* cwd, int timeout_s, RunResult* r)
{
    int fds[2];
    pid_t pid;
    Buf head, tail;
    size_t total = 0;
    time_t deadline = time(0) + (timeout_s > 0 ? timeout_s : 120);
    int status = 0;
    bool open_ = true;

    if (pipe(fds) != 0) {
        r->error.set(strerror(errno));
        return;
    }
    pid = fork();
    if (pid < 0) {
        r->error.set(strerror(errno));
        close(fds[0]);
        close(fds[1]);
        return;
    }
    if (pid == 0) {
        /* A group of its own, so that stopping it stops what it started;
         * no terminal to read from. */
        int devnull = open("/dev/null", O_RDONLY);
        setpgid(0, 0);
        if (devnull >= 0)
            dup2(devnull, 0);
        dup2(fds[1], 1);
        dup2(fds[1], 2);
        close(fds[0]);
        close(fds[1]);
        signal(SIGINT, SIG_DFL);
        signal(SIGPIPE, SIG_DFL);
        if (cwd && chdir(cwd) != 0)
            _exit(126);
        execl("/bin/sh", "sh", "-c", command, (char*)0);
        _exit(127);
    }
    setpgid(pid, pid);
    close(fds[1]);
    r->started = true;

    while (open_) {
        struct pollfd p[2];
        int np = 1, rc;
        long left = (long)(deadline - time(0));
        char buf[4096];
        long n;
        if (left <= 0) {
            r->timed_out = true;
            break;
        }
        p[0].fd = fds[0];
        p[0].events = POLLIN;
        p[0].revents = 0;
        if (interrupter && interrupter->fd() >= 0) {
            p[1].fd = interrupter->fd();
            p[1].events = POLLIN;
            p[1].revents = 0;
            np = 2;
        }
        rc = poll(p, np, left > 1 ? 1000 : (int)(left * 1000));
        if (rc < 0 && errno != EINTR)
            break;
        if (rc <= 0)
            continue;
        if (np == 2 && p[1].revents) {
            if (interrupter->fired()) {
                r->interrupted = true;
                break;
            }
            if (!p[0].revents)
                continue;
        }
        n = (long)read(fds[0], buf, sizeof(buf));
        if (n < 0 && (errno == EINTR || errno == EAGAIN))
            continue;
        if (n <= 0) {
            open_ = false;
            break;
        }
        if (on_output)
            on_output(on_output_arg, buf, (size_t)n);
        /* The start and the end are kept; errors are at the end. */
        total += (size_t)n;
        if (head.size() < k_run_keep) {
            size_t take = k_run_keep - head.size();
            if (take > (size_t)n)
                take = (size_t)n;
            head.append(buf, take);
            tail.append(buf + take, (size_t)n - take);
        } else {
            tail.append(buf, (size_t)n);
        }
        if (tail.size() > 2 * k_run_keep)
            tail.erase_front(tail.size() - k_run_keep);
    }
    close(fds[0]);

    if (r->timed_out || r->interrupted) {
        /* Ask, then insist. */
        int i;
        kill(-pid, SIGTERM);
        for (i = 0; i < 20 && waitpid(pid, &status, WNOHANG) == 0; i++)
            usleep(50000);
        if (i == 20) {
            kill(-pid, SIGKILL);
            waitpid(pid, &status, 0);
        }
    } else {
        while (waitpid(pid, &status, 0) < 0 && errno == EINTR)
            ;
    }
    if (WIFEXITED(status)) {
        r->exited = true;
        r->code = WEXITSTATUS(status);
    } else if (WIFSIGNALED(status)) {
        r->code = WTERMSIG(status);
    }

    r->output.append(head.c_str(), head.size());
    if (tail.size() > k_run_keep) {
        size_t cut = tail.size() - k_run_keep;
        r->output.appendf("\n[... %lu bytes left out ...]\n",
                          (unsigned long)(total - head.size() - k_run_keep));
        r->output.append(tail.c_str() + cut, k_run_keep);
    } else {
        r->output.append(tail.c_str(), tail.size());
    }
}

/* ---- arguments ----------------------------------------------------------- */

namespace {

/* The string argument 'name'; if it is required and missing, p fails. */
const char* arg_text(const json::Value* args, const char* name, Prepared* p, bool required)
{
    const json::Value* v = json::member(args, name);
    if (json::is_string(v))
        return v->string.c_str();
    if (required && !p->failed) {
        p->failed = true;
        p->error.clear();
        p->error.appendf("the argument \"%s\" (a string) is missing", name);
    }
    return 0;
}

long arg_int(const json::Value* args, const char* name, long dflt)
{
    const json::Value* v = json::member(args, name);
    if (v && v->type == json::Value::T_NUMBER)
        return (long)v->number;
    /* Small models send numbers as strings. */
    if (json::is_string(v) && v->string.size())
        return atol(v->string.c_str());
    return dflt;
}

/* The argument "path", resolved, into p->path and p->outside. */
bool arg_path(const json::Value* args, ToolCtx& c, Prepared* p, bool required)
{
    const char* path = arg_text(args, "path", p, required);
    if (!path || !*path) {
        if (required) {
            if (!p->failed) {
                p->failed = true;
                p->error.set("the argument \"path\" is empty");
            }
            return false;
        }
        path = ".";
    }
    resolve_path(c.cwd.c_str(), path, &p->path);
    p->outside = !path_under(p->path.c_str(), c.cwd.c_str());
    return true;
}

bool is_binary(const Buf& b)
{
    size_t n = b.size() < 8192 ? b.size() : 8192;
    return n && memchr(b.c_str(), 0, n) != 0;
}

long count_lines(const char* s, size_t n)
{
    long lines = 0;
    size_t i;
    for (i = 0; i < n; i++)
        if (s[i] == '\n')
            lines++;
    if (n && s[n - 1] != '\n')
        lines++;
    return lines;
}

/* text with each line after 'mark', for a person: at most max lines. */
void marked_lines(Buf* out, char mark, const char* s, size_t n, int max)
{
    size_t i = 0;
    int shown = 0;
    long total = count_lines(s, n);
    while (i < n && shown < max) {
        const char* nl = (const char*)memchr(s + i, '\n', n - i);
        size_t len = nl ? (size_t)(nl - (s + i)) : n - i;
        out->push(mark);
        out->push(' ');
        out->append(s + i, len);
        out->push('\n');
        i += len + 1;
        shown++;
    }
    if (total > shown)
        out->appendf("%c ... %ld more lines\n", mark, total - shown);
}

/* What an edit changes, as a unified diff: "--- path", "+++ path", and
 * the changed lines with two around them, at most max of them. */
void diff_preview(Buf* out, const char* path, const Buf& before, const Buf& after, long max)
{
    tv::UnifiedOptions o;
    size_t n = 0;
    o.old_name = path;
    o.new_name = path;
    o.context = 2;
    o.max_lines = max;
    char* u = tv::unified(before.c_str(), before.size(), after.c_str(), after.size(), o, &n);
    out->append(u, n);
    free(u);
}

/* ---- read ---------------------------------------------------------------- */

class ReadTool : public Tool {
public:
    virtual const char* name() const { return "read"; }
    virtual const char* description() const
    {
        return "Read a text file. Returns its lines, each after its line number and a tab. "
               "Without offset and limit, up to 2000 lines from the start; use them to read "
               "more of a long file.";
    }
    virtual const char* parameters() const
    {
        return "{\"type\":\"object\",\"properties\":{"
               "\"path\":{\"type\":\"string\",\"description\":\"The file, absolute or relative to the working directory\"},"
               "\"offset\":{\"type\":\"integer\",\"description\":\"The first line to read, from 1\"},"
               "\"limit\":{\"type\":\"integer\",\"description\":\"How many lines to read\"}},"
               "\"required\":[\"path\"]}";
    }
    virtual ToolKind kind() const { return KIND_READ; }
    virtual void prepare(const json::Value* args, ToolCtx& c, Prepared* p)
    {
        if (!arg_path(args, c, p, true))
            return;
        p->line = arg_int(args, "offset", 0);
        p->title.appendf("Read %s", relative_to(p->path.c_str(), c.cwd.c_str()));
    }
    virtual bool execute(const json::Value* args, ToolCtx& c, const Prepared& p, Buf* result)
    {
        Buf text, err;
        long first = arg_int(args, "offset", 1);
        long limit = arg_int(args, "limit", k_read_lines);
        long line = 1, last = 0;
        size_t i = 0, n;
        size_t cap = c.result_bytes && c.result_bytes < k_read_bytes ? c.result_bytes
                                                                     : k_read_bytes;
        bool more = false;
        if (!c.env->read_file(p.path.c_str(), &text, &err)) {
            result->appendf("Cannot read %s: %s", p.path.c_str(), err.c_str());
            return false;
        }
        if (is_binary(text)) {
            result->appendf("%s is not a text file.", p.path.c_str());
            return false;
        }
        if (first < 1)
            first = 1;
        if (limit < 1)
            limit = k_read_lines;
        n = text.size();
        while (i < n) {
            const char* s = text.c_str() + i;
            const char* nl = (const char*)memchr(s, '\n', n - i);
            size_t len = nl ? (size_t)(nl - s) : n - i;
            if (line >= first) {
                if (line - first >= limit || result->size() > cap) {
                    more = true;
                    break;
                }
                result->appendf("%ld\t", line);
                if (len > k_line_bytes) {
                    result->append(s, k_line_bytes);
                    result->appendf(" [... %lu more bytes in this line]",
                                    (unsigned long)(len - k_line_bytes));
                } else {
                    result->append(s, len);
                }
                result->push('\n');
                last = line;
            }
            i += len + 1;
            line++;
        }
        if (text.empty())
            result->set("(the file is empty)");
        else if (last == 0)
            result->appendf("(the file has %ld lines; nothing at line %ld)",
                            count_lines(text.c_str(), n), first);
        else if (more)
            result->appendf("(%ld lines in the file; read on with offset %ld)",
                            count_lines(text.c_str(), n), last + 1);
        return true;
    }
};

/* ---- list ---------------------------------------------------------------- */

int compare_names(const void* a, const void* b)
{
    return strcmp(*(const char* const*)a, *(const char* const*)b);
}

/* The names in dir, sorted, directories with a slash after them. The
 * caller frees each and the array. */
char** read_dir(const char* dir, int* count, Buf* err)
{
    DIR* d = opendir(dir);
    struct dirent* e;
    char** names = 0;
    int n = 0, cap = 0;
    if (!d) {
        err->set(strerror(errno));
        return 0;
    }
    while ((e = readdir(d)) != 0) {
        Buf full;
        struct stat st;
        size_t len;
        char* copy;
        if (strcmp(e->d_name, ".") == 0 || strcmp(e->d_name, "..") == 0)
            continue;
        full.appendf("%s/%s", dir, e->d_name);
        len = strlen(e->d_name);
        copy = (char*)malloc(len + 2);
        if (!copy)
            abort();
        memcpy(copy, e->d_name, len + 1);
        if (stat(full.c_str(), &st) == 0 && S_ISDIR(st.st_mode)) {
            copy[len] = '/';
            copy[len + 1] = 0;
        }
        if (n == cap) {
            cap = cap ? cap * 2 : 64;
            names = (char**)realloc(names, (size_t)cap * sizeof(char*));
            if (!names)
                abort();
        }
        names[n++] = copy;
    }
    closedir(d);
    if (n)
        qsort(names, (size_t)n, sizeof(char*), compare_names);
    *count = n;
    if (!names) {
        names = (char**)malloc(sizeof(char*));
        if (!names)
            abort();
    }
    return names;
}

void free_names(char** names, int n)
{
    int i;
    for (i = 0; i < n; i++)
        free(names[i]);
    free(names);
}

class ListTool : public Tool {
public:
    virtual const char* name() const { return "list"; }
    virtual const char* description() const
    {
        return "List a directory: one name per line, sorted, directories with a / after "
               "their name.";
    }
    virtual const char* parameters() const
    {
        return "{\"type\":\"object\",\"properties\":{"
               "\"path\":{\"type\":\"string\",\"description\":\"The directory; default: the working directory\"}}}";
    }
    virtual ToolKind kind() const { return KIND_READ; }
    virtual void prepare(const json::Value* args, ToolCtx& c, Prepared* p)
    {
        arg_path(args, c, p, false);
        p->title.appendf("List %s", relative_to(p->path.c_str(), c.cwd.c_str()));
    }
    virtual bool execute(const json::Value*, ToolCtx&, const Prepared& p, Buf* result)
    {
        Buf err;
        int n = 0, i;
        char** names = read_dir(p.path.c_str(), &n, &err);
        if (!names) {
            result->appendf("Cannot list %s: %s", p.path.c_str(), err.c_str());
            return false;
        }
        for (i = 0; i < n && i < k_list_max; i++) {
            result->append(names[i]);
            result->push('\n');
        }
        if (n > k_list_max)
            result->appendf("(%d more names not shown)\n", n - k_list_max);
        if (n == 0)
            result->set("(the directory is empty)");
        free_names(names, n);
        return true;
    }
};

/* ---- search -------------------------------------------------------------- */

struct SearchState {
    regex_t re;
    const char* glob;       /* null: every file */
    const char* root;
    Buf* out;
    int matches;
    int files;
    bool full;
};

void search_file(SearchState* s, const char* path, const char* name)
{
    Buf text, err;
    LocalEnv env;
    size_t i = 0, n;
    long line = 1;
    bool counted = false;
    if (s->glob && fnmatch(s->glob, name, 0) != 0)
        return;
    if (!env.read_file(path, &text, &err) || is_binary(text))
        return;
    n = text.size();
    while (i < n && !s->full) {
        char* p = text.data() + i;
        char* nl = (char*)memchr(p, '\n', n - i);
        size_t len = nl ? (size_t)(nl - p) : n - i;
        char saved = p[len];
        /* regexec wants a C string: end the line where it ends. */
        p[len] = 0;
        if (regexec(&s->re, p, 0, 0, 0) == 0) {
            if (s->matches >= k_search_max) {
                s->full = true;
            } else {
                s->out->appendf("%s:%ld: ", relative_to(path, s->root), line);
                s->out->append(p, len > k_search_line ? k_search_line : len);
                if (len > k_search_line)
                    s->out->append(" [...]");
                s->out->push('\n');
                s->matches++;
                if (!counted)
                    s->files++;
                counted = true;
            }
        }
        p[len] = saved;
        i += len + 1;
        line++;
    }
}

void search_dir(SearchState* s, const char* dir, int depth)
{
    Buf err;
    int n = 0, i;
    char** names;
    if (depth > 40 || s->full)
        return;
    names = read_dir(dir, &n, &err);
    if (!names)
        return;
    for (i = 0; i < n && !s->full; i++) {
        Buf full;
        size_t len = strlen(names[i]);
        /* Hidden names (.git among them) are not source. */
        if (names[i][0] == '.')
            continue;
        if (names[i][len - 1] == '/') {
            struct stat st;
            names[i][len - 1] = 0;
            full.appendf("%s/%s", dir, names[i]);
            /* A link to a directory could lead back here. */
            if (lstat(full.c_str(), &st) == 0 && S_ISDIR(st.st_mode))
                search_dir(s, full.c_str(), depth + 1);
        } else {
            full.appendf("%s/%s", dir, names[i]);
            search_file(s, full.c_str(), names[i]);
        }
    }
    free_names(names, n);
}

class SearchTool : public Tool {
public:
    virtual const char* name() const { return "search"; }
    virtual const char* description() const
    {
        return "Search files for a regular expression (POSIX extended, as egrep). Searches "
               "one file, or every text file under a directory; hidden files and "
               "directories are skipped. Returns matching lines as file:line: text, at most "
               "200.";
    }
    virtual const char* parameters() const
    {
        return "{\"type\":\"object\",\"properties\":{"
               "\"pattern\":{\"type\":\"string\",\"description\":\"The regular expression\"},"
               "\"path\":{\"type\":\"string\",\"description\":\"A file or a directory; default: the working directory\"},"
               "\"files\":{\"type\":\"string\",\"description\":\"Only files whose name matches this shell pattern, such as *.cpp\"},"
               "\"ignore_case\":{\"type\":\"boolean\"}},"
               "\"required\":[\"pattern\"]}";
    }
    virtual ToolKind kind() const { return KIND_SEARCH; }
    virtual void prepare(const json::Value* args, ToolCtx& c, Prepared* p)
    {
        const char* pattern = arg_text(args, "pattern", p, true);
        arg_path(args, c, p, false);
        if (p->failed)
            return;
        p->title.appendf("Search %s for %s", relative_to(p->path.c_str(), c.cwd.c_str()),
                         pattern);
    }
    virtual bool execute(const json::Value* args, ToolCtx& c, const Prepared& p, Buf* result)
    {
        SearchState s;
        struct stat st;
        const char* pattern = json::text(json::member(args, "pattern"));
        const char* glob = json::text(json::member(args, "files"), 0);
        int flags = REG_EXTENDED | REG_NOSUB;
        int rc;
        if (json::truth(json::member(args, "ignore_case")))
            flags |= REG_ICASE;
        rc = regcomp(&s.re, pattern, flags);
        if (rc != 0) {
            char msg[200];
            regerror(rc, &s.re, msg, sizeof(msg));
            result->appendf("Bad regular expression: %s", msg);
            return false;
        }
        s.glob = glob && *glob ? glob : 0;
        s.root = c.cwd.c_str();
        s.out = result;
        s.matches = s.files = 0;
        s.full = false;
        if (stat(p.path.c_str(), &st) != 0) {
            result->appendf("Cannot search %s: %s", p.path.c_str(), strerror(errno));
            regfree(&s.re);
            return false;
        }
        if (S_ISDIR(st.st_mode)) {
            search_dir(&s, p.path.c_str(), 0);
        } else {
            const char* slash = strrchr(p.path.c_str(), '/');
            s.glob = 0;
            search_file(&s, p.path.c_str(), slash ? slash + 1 : p.path.c_str());
        }
        regfree(&s.re);
        if (s.matches == 0)
            result->set("(no matches)");
        else if (s.full)
            result->appendf("(more matches than the %d shown; narrow the search)\n",
                            k_search_max);
        return true;
    }
};

/* ---- edit ---------------------------------------------------------------- */

class EditTool : public Tool {
public:
    virtual const char* name() const { return "edit"; }
    virtual const char* description() const
    {
        return "Change a file by replacing one piece of its text. old_text must be in the "
               "file exactly once, character for character, spaces and line ends included: "
               "give enough lines around the change to make it so. Read the file first.";
    }
    virtual const char* parameters() const
    {
        return "{\"type\":\"object\",\"properties\":{"
               "\"path\":{\"type\":\"string\",\"description\":\"The file\"},"
               "\"old_text\":{\"type\":\"string\",\"description\":\"The text to replace\"},"
               "\"new_text\":{\"type\":\"string\",\"description\":\"What replaces it\"}},"
               "\"required\":[\"path\",\"old_text\",\"new_text\"]}";
    }
    virtual ToolKind kind() const { return KIND_EDIT; }
    virtual void prepare(const json::Value* args, ToolCtx& c, Prepared* p)
    {
        const json::Value* ov = json::member(args, "old_text");
        const json::Value* nv = json::member(args, "new_text");
        Buf err;
        const char* text;
        const char* at;
        const char* again;
        size_t off;
        arg_text(args, "old_text", p, true);
        arg_text(args, "new_text", p, true);
        if (!arg_path(args, c, p, true) || p->failed)
            return;
        p->title.appendf("Edit %s", relative_to(p->path.c_str(), c.cwd.c_str()));
        if (ov->string.empty()) {
            p->failed = true;
            p->error.set("old_text is empty. To make a new file, use write.");
            return;
        }
        if (ov->string.size() == nv->string.size() &&
            memcmp(ov->string.c_str(), nv->string.c_str(), nv->string.size()) == 0) {
            p->failed = true;
            p->error.set("old_text and new_text are the same: nothing would change.");
            return;
        }
        if (!c.env->read_file(p->path.c_str(), &p->old_text, &err)) {
            p->failed = true;
            p->error.appendf("Cannot read %s: %s", p->path.c_str(), err.c_str());
            return;
        }
        if (is_binary(p->old_text)) {
            p->failed = true;
            p->error.appendf("%s is not a text file.", p->path.c_str());
            return;
        }
        text = p->old_text.c_str();
        at = strstr(text, ov->string.c_str());
        if (!at) {
            p->failed = true;
            p->error.appendf("old_text is not in %s. It must match the file exactly, with "
                             "its spaces, tabs and line ends; read the file again and copy "
                             "the lines from it.", p->path.c_str());
            return;
        }
        again = strstr(at + 1, ov->string.c_str());
        if (again) {
            int count = 2;
            while ((again = strstr(again + 1, ov->string.c_str())) != 0)
                count++;
            p->failed = true;
            p->error.appendf("old_text is in %s %d times. Add lines before or after it "
                             "until it is there once.", p->path.c_str(), count);
            return;
        }
        off = (size_t)(at - text);
        p->new_text.append(text, off);
        p->new_text.append(nv->string.c_str(), nv->string.size());
        p->new_text.append(at + ov->string.size(), p->old_text.size() - off - ov->string.size());
        p->has_diff = true;
        p->line = count_lines(text, off) + (off && text[off - 1] != '\n' ? 0 : 1);
        diff_preview(&p->preview, relative_to(p->path.c_str(), c.cwd.c_str()), p->old_text,
                     p->new_text, 40);
    }
    virtual bool execute(const json::Value*, ToolCtx& c, const Prepared& p, Buf* result)
    {
        Buf err;
        if (!c.env->write_file(p.path.c_str(), p.new_text.c_str(), p.new_text.size(), &err)) {
            result->appendf("Cannot write %s: %s", p.path.c_str(), err.c_str());
            return false;
        }
        result->appendf("Edited %s at line %ld.", p.path.c_str(), p.line);
        return true;
    }
};

/* ---- write --------------------------------------------------------------- */

class WriteTool : public Tool {
public:
    virtual const char* name() const { return "write"; }
    virtual const char* description() const
    {
        return "Write a whole file: a new one, or all of an existing one replaced. "
               "Directories above it are made if they are missing. To change part of a "
               "file, use edit.";
    }
    virtual const char* parameters() const
    {
        return "{\"type\":\"object\",\"properties\":{"
               "\"path\":{\"type\":\"string\",\"description\":\"The file\"},"
               "\"content\":{\"type\":\"string\",\"description\":\"All of its text\"}},"
               "\"required\":[\"path\",\"content\"]}";
    }
    virtual ToolKind kind() const { return KIND_EDIT; }
    virtual void prepare(const json::Value* args, ToolCtx& c, Prepared* p)
    {
        const json::Value* cv = json::member(args, "content");
        Buf err;
        struct stat st;
        long lines;
        arg_text(args, "content", p, true);
        if (!arg_path(args, c, p, true) || p->failed)
            return;
        p->is_new = !c.env->read_file(p->path.c_str(), &p->old_text, &err);
        if (p->is_new && stat(p->path.c_str(), &st) == 0) {
            /* There, but not readable as a file. */
            p->failed = true;
            p->error.appendf("Cannot write %s: %s", p->path.c_str(), err.c_str());
            return;
        }
        p->new_text.append(cv->string.c_str(), cv->string.size());
        p->has_diff = true;
        p->title.appendf("%s %s", p->is_new ? "Create" : "Replace",
                         relative_to(p->path.c_str(), c.cwd.c_str()));
        lines = count_lines(cv->string.c_str(), cv->string.size());
        if (!p->is_new) {
            /* Replaced: what changes in it. */
            diff_preview(&p->preview, relative_to(p->path.c_str(), c.cwd.c_str()), p->old_text,
                         p->new_text, 40);
            return;
        }
        p->preview.appendf("@@ %s: a new file, %ld line%s @@\n",
                           relative_to(p->path.c_str(), c.cwd.c_str()), lines,
                           lines == 1 ? "" : "s");
        marked_lines(&p->preview, '+', cv->string.c_str(), cv->string.size(), 20);
    }
    virtual bool execute(const json::Value*, ToolCtx& c, const Prepared& p, Buf* result)
    {
        Buf err;
        if (!c.env->write_file(p.path.c_str(), p.new_text.c_str(), p.new_text.size(), &err)) {
            result->appendf("Cannot write %s: %s", p.path.c_str(), err.c_str());
            return false;
        }
        result->appendf("Wrote %s (%ld lines).", p.path.c_str(),
                        count_lines(p.new_text.c_str(), p.new_text.size()));
        return true;
    }
};

/* ---- run ----------------------------------------------------------------- */

class RunTool : public Tool {
public:
    virtual const char* name() const { return "run"; }
    virtual const char* description() const
    {
        return "Run a command line with /bin/sh in the working directory and return its "
               "exit status and its output (stdout and stderr together). It has no "
               "terminal and no input: do not run programs that ask questions or draw a "
               "screen. It is stopped after the time limit.";
    }
    virtual const char* parameters() const
    {
        return "{\"type\":\"object\",\"properties\":{"
               "\"command\":{\"type\":\"string\",\"description\":\"The command line\"},"
               "\"timeout\":{\"type\":\"integer\",\"description\":\"Seconds it may run; default 120\"}},"
               "\"required\":[\"command\"]}";
    }
    virtual ToolKind kind() const { return KIND_EXECUTE; }
    virtual void prepare(const json::Value* args, ToolCtx& c, Prepared* p)
    {
        const char* cmd = arg_text(args, "command", p, true);
        if (p->failed)
            return;
        if (!*cmd) {
            p->failed = true;
            p->error.set("the command is empty");
            return;
        }
        p->command.set(cmd);
        p->path = c.cwd;
        p->title.appendf("Run %s", cmd);
        p->preview.appendf("$ %s\n", cmd);
    }
    virtual bool execute(const json::Value* args, ToolCtx& c, const Prepared& p, Buf* result)
    {
        RunResult r;
        long timeout = arg_int(args, "timeout", c.command_timeout);
        if (timeout < 1 || timeout > 3600)
            timeout = c.command_timeout;
        c.env->run(p.command.c_str(), c.cwd.c_str(), (int)timeout, &r);
        if (!r.started) {
            result->appendf("Cannot run it: %s", r.error.c_str());
            return false;
        }
        if (r.interrupted)
            result->append("The user stopped the command.\n");
        else if (r.timed_out)
            result->appendf("Stopped after %ld seconds, the time limit.\n", timeout);
        else if (r.exited)
            result->appendf("Exit status %d.\n", r.code);
        else
            result->appendf("Ended by signal %d.\n", r.code);
        if (r.output.size()) {
            /* Output is bytes; what goes to the model must be text. */
            size_t n = strlen(r.output.c_str());
            if (c.result_bytes && n > c.result_bytes) {
                /* The start and the end; errors are at the end. */
                size_t keep = c.result_bytes / 2;
                result->append(r.output.c_str(), keep);
                result->appendf("\n[... %lu bytes left out ...]\n", (unsigned long)(n - 2 * keep));
                result->append(r.output.c_str() + n - keep, keep);
            } else {
                result->append(r.output.c_str(), n);
            }
        } else {
            result->append("(no output)");
        }
        return true;
    }
};

} /* namespace */

/* ---- the registry -------------------------------------------------------- */

Registry::~Registry()
{
    int i;
    for (i = 0; i < tools_.size(); i++)
        delete (Tool*)tools_.at(i);
    delete[] defs_;
}

void Registry::add(Tool* t)
{
    tools_.add(t);
    delete[] defs_;
    defs_ = 0;
}

Tool* Registry::find(const char* name) const
{
    int i;
    for (i = 0; i < tools_.size(); i++)
        if (strcmp(at(i)->name(), name) == 0)
            return at(i);
    return 0;
}

const ToolDef* Registry::defs()
{
    int i;
    if (!defs_ && tools_.size()) {
        defs_ = new ToolDef[tools_.size()];
        for (i = 0; i < tools_.size(); i++) {
            defs_[i].name = at(i)->name();
            defs_[i].description = at(i)->description();
            defs_[i].parameters = at(i)->parameters();
        }
    }
    return defs_;
}

void add_standard_tools(Registry* r)
{
    r->add(new ReadTool());
    r->add(new ListTool());
    r->add(new SearchTool());
    r->add(new EditTool());
    r->add(new WriteTool());
    r->add(new RunTool());
}

} /* namespace ta */
