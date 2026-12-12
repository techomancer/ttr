/*
 * ttrcode's build (ttrcode/DESIGN.md section 4.4): F7 runs the build
 * command through /bin/sh in a process group of its own, its output and
 * errors on one pipe read by the event loop, into the Build pane's list.
 * Lines that name a place in a file (GCC's and Clang's "file:line:col:",
 * MIPSpro's "File = f, Line = n", Python's 'File "f", line n') are
 * links; F4 and Shift+F4 go from one error or warning to the next.
 * Ctrl+Break stops the build: SIGTERM to the group, SIGKILL after two
 * seconds.
 */
#include "app.h"

#include "../../ta/tools.h"

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#include <Xm/List.h>

namespace ttrcode {

namespace {

double now_seconds()
{
    struct timeval tv;
    gettimeofday(&tv, 0);
    return (double)tv.tv_sec + (double)tv.tv_usec / 1e6;
}

void input_cb(XtPointer data, int*, XtInputId*);
void reap_cb(XtPointer data, XtIntervalId*);
void kill_cb(XtPointer data, XtIntervalId*);

void list_cb(Widget, XtPointer data, XtPointer call)
{
    XmListCallbackStruct* cb = (XmListCallbackStruct*)call;
    ((App*)data)->goto_build_line(cb->item_position - 1);
}

bool is_file(const char* path)
{
    struct stat st;
    return stat(path, &st) == 0 && S_ISREG(st.st_mode);
}

/* path, from dir if it is relative; *out absolute, if it is a file. */
bool place_path(const char* dir, const char* path, size_t n, ttr::Str* out)
{
    char full[2048];
    if (n == 0 || n > 1500)
        return false;
    if (path[0] == '/')
        snprintf(full, sizeof(full), "%.*s", (int)n, path);
    else
        snprintf(full, sizeof(full), "%s/%.*s", dir, (int)n, path);
    if (!is_file(full))
        return false;
    *out = full;
    return true;
}

bool starts(const char* s, const char* word)
{
    return strncmp(s, word, strlen(word)) == 0;
}

int severity_of(const char* msg)
{
    if (starts(msg, "error") || starts(msg, "fatal error") || starts(msg, "Error"))
        return BUILD_ERROR;
    if (starts(msg, "warning") || starts(msg, "Warning"))
        return BUILD_WARNING;
    if (starts(msg, "note") || starts(msg, "remark"))
        return BUILD_NOTE;
    return BUILD_ERROR;         /* a linker's "x.c:12: undefined reference", say */
}

/* GCC, Clang, ld, grep -n and most others: "path:line:" or
 * "path:line:col:", the path one that exists. */
bool parse_colon(const char* s, const char* dir, BuildLine* b)
{
    const char* p = s;
    while (*p == ' ')
        p++;
    for (const char* c = strchr(p, ':'); c; c = strchr(c + 1, ':')) {
        if (c[1] < '0' || c[1] > '9')
            continue;
        char* end;
        long line = strtol(c + 1, &end, 10);
        if (*end != ':' && *end != ',')
            continue;
        if (!place_path(dir, p, (size_t)(c - p), &b->path))
            continue;
        b->line = line;
        const char* m = end + 1;
        if (*end == ':' && *m >= '0' && *m <= '9') {
            long col = strtol(m, &end, 10);
            if (*end == ':') {
                b->col = (int)col;
                m = end + 1;
            }
        }
        while (*m == ' ')
            m++;
        b->message = m;
        b->severity = severity_of(m);
        return true;
    }
    return false;
}

/* MIPSpro: "cc-1020 CC: ERROR File = add.c, Line = 3"; the words are on
 * the lines after. */
bool parse_mipspro(const char* s, const char* dir, BuildLine* b)
{
    const char* f = strstr(s, "File = ");
    const char* l = f ? strstr(f, ", Line = ") : 0;
    if (!f || !l)
        return false;
    if (!place_path(dir, f + 7, (size_t)(l - (f + 7)), &b->path))
        return false;
    b->line = atol(l + 9);
    b->severity = strstr(s, "ERROR") ? BUILD_ERROR
                  : strstr(s, "WARNING") ? BUILD_WARNING
                                         : BUILD_NOTE;
    return true;
}

/* Python: '  File "x.py", line 12, in f'. */
bool parse_python(const char* s, const char* dir, BuildLine* b)
{
    const char* f = strstr(s, "File \"");
    const char* q = f ? strchr(f + 6, '"') : 0;
    if (!q || strncmp(q, "\", line ", 8) != 0)
        return false;
    if (!place_path(dir, f + 6, (size_t)(q - (f + 6)), &b->path))
        return false;
    b->line = atol(q + 8);
    b->severity = BUILD_ERROR;
    return true;
}

/* make's "make[1]: Entering directory '/x'": the directory, or "". */
bool make_dir(const char* s, const char* what, ttr::Str* out)
{
    const char* m = strstr(s, what);
    if (!m || !starts(s, "make") || !strchr(s, ':'))
        return false;
    const char* q = m + strlen(what);
    if (*q != '\'' && *q != '`')
        return false;
    q++;
    const char* e = strchr(q, '\'');
    if (!e)
        return false;
    char d[2048];
    snprintf(d, sizeof(d), "%.*s", (int)(e - q), q);
    *out = d;
    return true;
}

} /* namespace */

/* ---- the pane ---- */

Widget App::build_build_pane(Widget parent)
{
    Arg args[6];
    Cardinal n = 0;
    XtSetArg(args[n], XmNselectionPolicy, XmBROWSE_SELECT); n++;
    XtSetArg(args[n], XmNscrollBarDisplayPolicy, XmAS_NEEDED); n++;
    XtSetArg(args[n], XmNlistSizePolicy, XmCONSTANT); n++;
    build_list_ = XmCreateScrolledList(parent, (char*)"build", args, n);
    XtAddCallback(build_list_, XmNdefaultActionCallback, list_cb, (XtPointer)this);
    XtManageChild(build_list_);
    build_show_lines(0);
    if (cur_build_ >= 0 && cur_build_ < build_lines_.size())
        XmListSelectPos(build_list_, cur_build_ + 1, False);
    return XtParent(build_list_);
}

void App::drop_build_pane()
{
    build_list_ = 0;
}

/* Lines from 'from' on into the list, at its end. */
void App::build_show_lines(int from)
{
    if (!build_list_ || from >= build_lines_.size())
        return;
    int n = build_lines_.size() - from;
    XmString* items = (XmString*)XtMalloc(sizeof(XmString) * (Cardinal)n);
    for (int i = 0; i < n; i++)
        items[i] = XmStringCreateLocalized((char*)build_lines_[from + i]->text.c_str());
    XmListAddItemsUnselected(build_list_, items, n, 0);
    for (int i = 0; i < n; i++)
        XmStringFree(items[i]);
    XtFree((char*)items);
    /* The end in view while it runs, unless F4 has gone somewhere. */
    if (cur_build_ < 0)
        XmListSetBottomPos(build_list_, 0);
}

/* ---- running ---- */

bool App::build_save_all(ttr::Str* why)
{
    for (int i = 0; i < docs_.size(); i++) {
        Doc* d = docs_[i];
        if (d->path.empty() || !d->text.modified())
            continue;
        int e = write_file(d, d->path.c_str());
        if (e) {
            char m[2200];
            snprintf(m, sizeof(m), "Cannot save %s: %s", d->path.c_str(), strerror(e));
            *why = m;
            return false;
        }
        d->text.mark_saved();
        update_tab(d);
    }
    return true;
}

bool App::build_start(ttr::Str* why)
{
    if (build_pid_ > 0) {
        *why = "A build is running (Ctrl+Break stops it).";
        return false;
    }
    if (build_save_ && !build_save_all(why))
        return false;
    const char* cmd = build_command_.empty() ? "make" : build_command_.c_str();
    const char* dir = build_dir_.empty() ? root_.c_str() : build_dir_.c_str();
    int fds[2];
    if (pipe(fds) != 0) {
        *why = strerror(errno);
        return false;
    }
    int pid = (int)fork();
    if (pid < 0) {
        *why = strerror(errno);
        close(fds[0]);
        close(fds[1]);
        return false;
    }
    if (pid == 0) {
        /* The child: a group of its own, so that stopping reaches make's
         * children too; no input; output and errors on the pipe. */
        setpgid(0, 0);
        int nul = open("/dev/null", O_RDONLY);
        if (nul >= 0)
            dup2(nul, 0);
        dup2(fds[1], 1);
        dup2(fds[1], 2);
        for (int fd = 3; fd < 256; fd++)
            close(fd);
        if (chdir(dir) != 0) {
            fprintf(stderr, "ttrcode: cannot go to %s: %s\n", dir, strerror(errno));
            _exit(127);
        }
        execl("/bin/sh", "sh", "-c", cmd, (char*)0);
        _exit(127);
    }
    setpgid(pid, pid);
    close(fds[1]);
    fcntl(fds[0], F_SETFL, fcntl(fds[0], F_GETFL) | O_NONBLOCK);
    fcntl(fds[0], F_SETFD, FD_CLOEXEC);

    for (int i = 0; i < build_lines_.size(); i++)
        delete build_lines_[i];
    build_lines_.clear();
    if (build_list_)
        XmListDeleteAllItems(build_list_);
    build_dirs_.clear();
    build_dirs_.push_back(ttr::Str(dir));
    build_partial_.clear();
    build_errors_ = build_warnings_ = 0;
    cur_build_ = -1;
    build_pending_msg_ = -1;
    build_stopping_ = false;
    build_ran_ = true;
    build_status_ = 0;
    build_pid_ = pid;
    build_fd_ = fds[0];
    build_started_ = now_seconds();
    build_note_ = "Building...";
    f4_build_ = true;
    build_input_ = XtAppAddInput(XtWidgetToApplicationContext(top_), build_fd_,
                                 (XtPointer)XtInputReadMask, input_cb, this);
    char head[2200];
    snprintf(head, sizeof(head), "%s   (in %s)\n", cmd, dir);
    build_add(head, strlen(head));
    if (fullscreen_)
        set_fullscreen(false);
    docks_->show(pane_build_);
    update_ui();
    return true;
}

void App::build_stop()
{
    if (build_pid_ <= 0 || build_stopping_)
        return;
    build_stopping_ = true;
    kill(-build_pid_, SIGTERM);
    build_timer_ = XtAppAddTimeOut(XtWidgetToApplicationContext(top_), 2000, kill_cb, this);
}

/* What the pipe brings: whole lines go to the list. */
void App::build_add(const char* s, size_t n)
{
    build_partial_.append(s, n);
    int first = build_lines_.size();
    const char* t = build_partial_.c_str();
    size_t len = build_partial_.size(), at = 0;
    for (;;) {
        const char* nl = (const char*)memchr(t + at, '\n', len - at);
        if (!nl)
            break;
        size_t ln = (size_t)(nl - (t + at));
        if (ln > 0 && t[at + ln - 1] == '\r')
            ln--;
        ttr::Str raw;
        {
            char* c = (char*)malloc(ln + 1);
            memcpy(c, t + at, ln);
            c[ln] = 0;
            raw = c;
            free(c);
        }
        at = (size_t)(nl - t) + 1;
        BuildLine* b = new BuildLine();
        ta::Buf l1;
        latin1_text(raw.c_str(), strlen(raw.c_str()), &l1);
        /* Tabs as spaces: XmList shows them as boxes. */
        ta::Buf shown;
        for (size_t k = 0; k < l1.size(); k++) {
            if (l1.c_str()[k] == '\t')
                shown.append("        ", 8 - shown.size() % 8);
            else
                shown.push(l1.c_str()[k]);
        }
        b->text = shown.c_str();
        const char* dir = build_dirs_.size() ? build_dirs_[build_dirs_.size() - 1].c_str() : ".";
        ttr::Str md;
        if (make_dir(raw.c_str(), "Entering directory ", &md)) {
            build_dirs_.push_back(md);
        } else if (make_dir(raw.c_str(), "Leaving directory ", &md)) {
            if (build_dirs_.size() > 1)
                build_dirs_.remove_at(build_dirs_.size() - 1);
        } else if (build_pending_msg_ >= 0 && raw.c_str()[0]) {
            /* MIPSpro's words for the place above. */
            const char* w = raw.c_str();
            while (*w == ' ')
                w++;
            if (*w && build_pending_msg_ < build_lines_.size())
                build_lines_[build_pending_msg_]->message = w;
            build_pending_msg_ = -1;
        } else if (parse_mipspro(raw.c_str(), dir, b)) {
            build_pending_msg_ = build_lines_.size();
        } else if (!parse_python(raw.c_str(), dir, b)) {
            parse_colon(raw.c_str(), dir, b);
        }
        if (b->severity == BUILD_ERROR)
            build_errors_++;
        else if (b->severity == BUILD_WARNING)
            build_warnings_++;
        build_lines_.push_back(b);
    }
    if (at > 0) {
        ta::Buf rest;
        rest.append(t + at, len - at);
        build_partial_ = rest;
    }
    build_show_lines(first);
}

void App::build_finished(int status)
{
    if (build_timer_) {
        XtRemoveTimeOut(build_timer_);
        build_timer_ = 0;
    }
    if (!build_partial_.empty()) {
        build_add("\n", 1);
    }
    build_pid_ = 0;
    build_status_ = status;
    build_seconds_ = now_seconds() - build_started_;
    char m[300], e[80];
    if (build_stopping_)
        snprintf(e, sizeof(e), "stopped");
    else if (WIFEXITED(status))
        snprintf(e, sizeof(e), WEXITSTATUS(status) ? "failed (exit status %d)" : "done",
                 WEXITSTATUS(status));
    else
        snprintf(e, sizeof(e), "ended by signal %d", WIFSIGNALED(status) ? WTERMSIG(status) : 0);
    snprintf(m, sizeof(m), "Build %s: %d error%s, %d warning%s (%.1f s)", e, build_errors_,
             build_errors_ == 1 ? "" : "s", build_warnings_, build_warnings_ == 1 ? "" : "s",
             build_seconds_);
    BuildLine* b = new BuildLine();
    b->text = m;
    build_lines_.push_back(b);
    build_show_lines(build_lines_.size() - 1);
    build_note_ = m;
    update_ui();
    if (build_errors_ > 0 && !build_stopping_ && !build_tool_token_)
        XBell(XtDisplay(top_), 0);
    build_tool_done();
}

/* The agent's build tool: a build, and its result when it ends. A
 * build already running is waited for and then started again, so the
 * result is of the files as the agent left them. */
bool App::host_tool(long token, const char* name, const ta::json::Value* args, const char*)
{
    if (strcmp(name, "build") != 0)
        return debug_tool(token, name, args);
    if (build_tool_token_) {
        const char* m = "Another build for the agent is running.";
        agent_->tool_result(token, true, m, strlen(m));
        return true;
    }
    build_tool_token_ = token;
    build_tool_again_ = build_pid_ > 0;
    if (!build_tool_again_) {
        ttr::Str why;
        if (!build_start(&why)) {
            build_tool_token_ = 0;
            agent_->tool_result(token, true, why.c_str(), strlen(why.c_str()));
        }
    }
    return true;
}

void App::build_tool_done()
{
    if (!build_tool_token_)
        return;
    long token = build_tool_token_;
    ttr::Str s;
    if (build_tool_again_ && !build_stopping_) {
        build_tool_again_ = false;
        if (build_start(&s))
            return;
        build_tool_token_ = 0;
        if (agent_)
            agent_->tool_result(token, true, s.c_str(), strlen(s.c_str()));
        return;
    }
    build_tool_token_ = 0;
    build_tool_again_ = false;
    build_summary(&s);
    bool ok = !build_stopping_ && WIFEXITED(build_status_) && WEXITSTATUS(build_status_) == 0;
    if (agent_)
        agent_->tool_result(token, !ok, s.c_str(), strlen(s.c_str()));
}

/* The output, read as it comes. */
void App::build_readable()
{
    char buf[8192];
    for (;;) {
        long n = (long)read(build_fd_, buf, sizeof(buf));
        if (n > 0) {
            build_add(buf, (size_t)n);
            continue;
        }
        if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR))
            return;
        break;
    }
    /* The end of the output: the process ends now or soon. */
    XtRemoveInput(build_input_);
    build_input_ = 0;
    close(build_fd_);
    build_fd_ = -1;
    build_reap(false);
}

void App::build_reap(bool from_timer)
{
    if (from_timer)
        build_timer_ = 0;
    int st = 0;
    int r = (int)waitpid(build_pid_, &st, WNOHANG);
    if (r == build_pid_ || (r < 0 && errno == ECHILD)) {
        build_finished(r == build_pid_ ? st : 0);
        return;
    }
    build_timer_ = XtAppAddTimeOut(XtWidgetToApplicationContext(top_), 50, reap_cb, this);
}

void App::build_kill_late()
{
    build_timer_ = 0;
    if (build_pid_ > 0) {
        kill(-build_pid_, SIGKILL);
        if (build_fd_ < 0) {
            if (build_timer_)
                XtRemoveTimeOut(build_timer_);
            build_timer_ = 0;
            build_reap(false);
        }
    }
}

/* ---- going to the errors ---- */

void App::goto_build_line(int i)
{
    if (i < 0 || i >= build_lines_.size())
        return;
    BuildLine* b = build_lines_[i];
    if (b->path.empty())
        return;
    cur_build_ = i;
    f4_build_ = true;
    open_file(b->path.c_str());
    Doc* d = doc();
    if (d && strcmp(d->path.c_str(), b->path.c_str()) == 0) {
        long line = b->line > 0 ? b->line - 1 : 0;
        d->view.goto_line(line + 1);
        if (b->col > 0)
            d->view.set_cursor(d->text.clamp(te::Pos(line, (size_t)(b->col - 1))), false);
        after_edit(true);
    }
    if (build_list_) {
        XmListSelectPos(build_list_, i + 1, False);
        int top = 0, visible = 0;
        XtVaGetValues(build_list_, XmNtopItemPosition, &top, XmNvisibleItemCount, &visible,
                      (char*)0);
        if (i + 1 < top || i + 1 >= top + visible)
            XmListSetPos(build_list_, i + 1 > 2 ? i - 1 : 1);
    }
    ta::Buf note;
    latin1_text(b->message.c_str(), strlen(b->message.c_str()), &note);
    build_note_ = note.c_str();
    update_ui();
    XmProcessTraversal(grid_, XmTRAVERSE_CURRENT);
}

/* F4: the next error or warning (notes are passed over), round to the
 * start at the end. */
void App::build_next(bool forward)
{
    int n = build_lines_.size();
    for (int step = 1; step <= n; step++) {
        int i = forward ? cur_build_ + step : cur_build_ - step;
        i = ((i % n) + n) % n;
        const BuildLine* b = build_lines_[i];
        if (!b->path.empty() && (b->severity == BUILD_ERROR || b->severity == BUILD_WARNING)) {
            goto_build_line(i);
            return;
        }
    }
    XBell(XtDisplay(top_), 0);
}

/* For the agent: how the build ended, and its errors and warnings. */
/* The build for the agent: the command, how it ended, the errors and
 * warnings with their places (relative to the workspace), and, if it
 * failed with none of those, the end of its output. */
void App::build_summary(ttr::Str* out) const
{
    ta::Buf s;
    int n = build_lines_.size(), shown = 0, more = 0, i;
    const int most = 60;
    if (n == 0) {
        *out = "No build has run.";
        return;
    }
    s.appendf("%s\n", build_lines_[n - 1]->text.c_str());
    s.appendf("Command: %s   (in %s)\n",
              build_command_.empty() ? "make" : build_command_.c_str(),
              build_dir_.empty() ? root_.c_str() : build_dir_.c_str());
    for (i = 0; i < n; i++) {
        const BuildLine* b = build_lines_[i];
        if (b->path.empty() || b->severity == BUILD_TEXT)
            continue;
        if (shown == most) {
            more++;
            continue;
        }
        shown++;
        s.appendf("%s:%ld:", ta::relative_to(b->path.c_str(), root_.c_str()), b->line);
        if (b->col > 0)
            s.appendf("%d:", b->col);
        s.appendf(" %s\n", b->message.c_str());
    }
    if (more)
        s.appendf("... and %d more\n", more);
    if (shown == 0 && !(WIFEXITED(build_status_) && WEXITSTATUS(build_status_) == 0)) {
        /* The output's last lines, without the header and the result. */
        int from = n - 1 - 30 > 1 ? n - 1 - 30 : 1;
        s.append("The output ends:\n");
        for (i = from; i < n - 1; i++)
            s.appendf("%s\n", build_lines_[i]->text.c_str());
    }
    *out = s.c_str();
}

namespace {

void input_cb(XtPointer data, int*, XtInputId*)
{
    ((App*)data)->build_readable();
}

void reap_cb(XtPointer data, XtIntervalId*)
{
    ((App*)data)->build_reap(true);
}

void kill_cb(XtPointer data, XtIntervalId*)
{
    ((App*)data)->build_kill_late();
}

} /* namespace */

} /* namespace ttrcode */
