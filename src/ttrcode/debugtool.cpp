/*
 * The agent's debugger tools (ta/DESIGN.md section 7): `debug` runs the
 * program of Debug > Settings as the user's F5, F10, F11 and Shift+F11
 * do, in the same windows, and answers where it stopped: why, the call
 * stack, the variables of the frame shown, and what the program wrote
 * to the Program pane meanwhile. `debug_eval` evaluates an expression at
 * that stop, as QuickWatch does.
 *
 * td runs the program inside debug_idle's event loop, so a run is not
 * started from the protocol's read callback. Nor from a timeout: Xt
 * destroys widgets at once outside an event and only at its end inside
 * one, and the debugging layout's changes are written for the second
 * (F5 is a key press). So ttrcode sends itself a ClientMessage and runs
 * the command from its handler. A run that does not stop within its time
 * is interrupted, and so is one the user stops with the Agent pane's
 * Stop.
 */
#include "app.h"

#include "../../ta/tools.h"
#include "../../td/info.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <X11/Xlib.h>

namespace ttrcode {

namespace {

enum { DA_START, DA_CONTINUE, DA_STEP, DA_STEP_INTO, DA_STEP_OUT, DA_STOP, DA_COUNT };

const char* const k_actions[DA_COUNT] = { "start", "continue", "step", "step_into", "step_out",
                                          "stop" };

const int k_frames = 16;        /* stack frames in the answer */
const int k_vars = 40;          /* variables */
const int k_children = 32;      /* members or elements of debug_eval's value */
const int k_out_lines = 40;     /* the program's output: its last lines */
const size_t k_out_bytes = 4000;
const size_t k_value_bytes = 300;

Atom g_run_atom;

void run_handler(Widget, XtPointer data, XEvent* ev, Boolean*)
{
    if (ev->type == ClientMessage && ev->xclient.message_type == g_run_atom)
        ((App*)data)->debug_tool_run();
}

void timeout_cb(XtPointer data, XtIntervalId*)
{
    ((App*)data)->debug_tool_timeout();
}

/* A value as text, cut to a line's worth. */
void put_value(td::Session* s, const td::Value& v, ta::Buf* out)
{
    if (!v.ok()) {
        out->appendf("<%s>", v.error.empty() ? "no value" : v.error.c_str());
        return;
    }
    ttr::Str t = s->format(v);
    size_t n = strlen(t.c_str());
    if (n > k_value_bytes) {
        n = k_value_bytes;
        while (n > 0 && ((unsigned char)t.c_str()[n] & 0xc0) == 0x80)
            n--;
        out->append(t.c_str(), n);
        out->append("...");
    } else {
        out->append(t.c_str(), n);
    }
}

} /* namespace */

void App::add_debug_tools()
{
    if (!g_run_atom) {
        g_run_atom = XInternAtom(XtDisplay(top_), "_TTRCODE_DEBUG_TOOL", False);
        XtAddEventHandler(top_, NoEventMask, True, run_handler, this);
    }
    agent_->add_tool(
        "debug",
        "Runs the program under the IDE's debugger, as the user's F5, F10, F11 and "
        "Shift+F11 do, and returns where it stopped: why (a breakpoint, a signal such as "
        "SIGSEGV, or that it exited), the call stack, the arguments and local variables of "
        "the frame shown, and what the program printed. action: \"start\" runs it from the "
        "beginning (ending a debugging session there is), \"continue\" runs on to the next "
        "breakpoint, \"step\" runs the current line (over calls), \"step_into\" into a "
        "call, \"step_out\" to the caller, \"stop\" ends debugging. breakpoints are added "
        "before it runs, each \"file:line\" or a function name; the user's breakpoints "
        "count too. program and arguments, when given, replace Debug > Settings' (the "
        "program relative to the workspace). A run that has not stopped after timeout "
        "seconds (default 20) is interrupted where it is. Build first: it runs the program "
        "as it is on disk.",
        "{\"type\":\"object\",\"properties\":{"
        "\"action\":{\"type\":\"string\",\"enum\":[\"start\",\"continue\",\"step\","
        "\"step_into\",\"step_out\",\"stop\"]},"
        "\"breakpoints\":{\"type\":\"array\",\"items\":{\"type\":\"string\"},"
        "\"description\":\"file:line or a function name\"},"
        "\"program\":{\"type\":\"string\"},"
        "\"arguments\":{\"type\":\"string\",\"description\":\"separated by spaces\"},"
        "\"timeout\":{\"type\":\"integer\",\"description\":\"seconds\"}},"
        "\"required\":[\"action\"]}",
        "execute");
    agent_->add_tool(
        "debug_eval",
        "Evaluates a C expression where the program stopped under the debugger (after the "
        "debug tool): a variable, a member, an element, *p, arithmetic, casts, sizeof, "
        "registers as $pc. Answers its value and type, and a struct's members or an "
        "array's elements. frame is the call stack's number (#0 the innermost; default: "
        "the frame shown).",
        "{\"type\":\"object\",\"properties\":{"
        "\"expression\":{\"type\":\"string\"},"
        "\"frame\":{\"type\":\"integer\"}},"
        "\"required\":[\"expression\"]}",
        "read");
}

bool App::debug_tool(long token, const char* name, const ta::json::Value* args)
{
    namespace js = ta::json;
    if (!strcmp(name, "debug_eval")) {
        ta::Buf out;
        bool ok = debug_tool_eval(js::text(js::member(args, "expression")),
                                  js::integer(js::member(args, "frame"), -1), &out);
        agent_->tool_result(token, !ok, out.c_str(), out.size());
        return true;
    }
    if (strcmp(name, "debug") != 0)
        return false;
    const char* why = 0;
    const char* a = js::text(js::member(args, "action"));
    int action;
    for (action = 0; action < DA_COUNT; action++)
        if (!strcmp(a, k_actions[action]))
            break;
    const char* prog = js::text(js::member(args, "program"));
    if (dbg_tool_token_)
        why = "The debugger is already running a command for the agent.";
    else if (action == DA_COUNT)
        why = "action must be start, continue, step, step_into, step_out or stop.";
    else if (dbg_ && dbg_->busy())
        why = "The program is running (the user started it): it has not stopped.";
    else if (dbg_ && dbg_->is_core() && action != DA_START && action != DA_STOP)
        why = "A core file is open: it does not run. \"start\" runs the program.";
    else if (action != DA_STOP && !*prog && dbg_program_.empty())
        why = "No program to debug: give program (Debug > Settings has none).";
    if (why) {
        agent_->tool_result(token, true, why, strlen(why));
        return true;
    }
    if (*prog) {
        /* Not a source file (a small model's first guess): what the build
         * makes. Relative ones are in the workspace. */
        char p[4200];
        if (prog[0] == '/')
            snprintf(p, sizeof(p), "%s", prog);
        else
            snprintf(p, sizeof(p), "%s/%s", root_.c_str(), prog);
        struct stat st;
        if (stat(p, &st) != 0 || !S_ISREG(st.st_mode) || access(p, X_OK) != 0) {
            ta::Buf m;
            m.appendf("%s is not a program: give the executable the build makes (build "
                      "first if there is none).", prog);
            agent_->tool_result(token, true, m.c_str(), m.size());
            return true;
        }
    }
    if (*prog || js::member(args, "arguments")) {
        if (*prog && !strchr(prog, '/')) {
            /* In the workspace, not in PATH (debug_start's rule). */
            char p[4200];
            snprintf(p, sizeof(p), "./%s", prog);
            dbg_program_ = p;
        } else if (*prog) {
            dbg_program_ = prog;
        }
        dbg_args_ = js::text(js::member(args, "arguments"));
        save_settings();
    }
    dbg_tool_action_ = action;
    dbg_tool_bps_.clear();
    const js::Value* bps = js::member(args, "breakpoints");
    int i;
    for (i = 0; i < js::count(bps); i++) {
        const char* b = js::text(js::item(bps, i));
        if (*b)
            dbg_tool_bps_.push_back(ttr::Str(b));
    }
    long t = js::integer(js::member(args, "timeout"), 20);
    dbg_tool_seconds_ = t < 1 ? 1 : t > 600 ? 600 : (int)t;
    dbg_tool_token_ = token;
    dbg_tool_cancelled_ = false;
    XEvent ev;
    memset(&ev, 0, sizeof(ev));
    ev.xclient.type = ClientMessage;
    ev.xclient.display = XtDisplay(top_);
    ev.xclient.window = XtWindow(top_);
    ev.xclient.message_type = g_run_atom;
    ev.xclient.format = 32;
    XSendEvent(XtDisplay(top_), XtWindow(top_), False, NoEventMask, &ev);
    XFlush(XtDisplay(top_));
    return true;
}

/* "main.c:12" relative to the workspace is the file there; td compares
 * whole paths. */
ttr::Str App::debug_tool_spec(const char* spec) const
{
    const char* colon = strrchr(spec, ':');
    if (!colon || colon == spec || colon[1] < '0' || colon[1] > '9' || spec[0] == '/')
        return ttr::Str(spec);
    char p[4200], real[4096];
    snprintf(p, sizeof(p), "%s/%.*s", root_.c_str(), (int)(colon - spec), spec);
    if (!realpath(p, real))
        return ttr::Str(spec);
    snprintf(p, sizeof(p), "%s%s", real, colon);
    return ttr::Str(p);
}

/* The agent's breakpoints, into the session there is. */
void App::debug_tool_add_bps()
{
    int i;
    for (i = 0; i < dbg_tool_bps_.size(); i++) {
        ttr::Str spec = debug_tool_spec(dbg_tool_bps_[i].c_str()), err;
        bool pending = false;
        if (!dbg_->add_breakpoint(spec.c_str(), &err, &pending)) {
            char m[1200];
            snprintf(m, sizeof(m), "Breakpoint %.500s: %.500s", dbg_tool_bps_[i].c_str(),
                     err.c_str());
            dbg_tool_notes_.push_back(ttr::Str(m));
        }
    }
    dbg_tool_bps_.clear();
}

void App::debug_tool_run()
{
    long token = dbg_tool_token_;
    if (!token || !agent_)
        return;
    ta::Buf out;
    dbg_tool_notes_.clear();
    dbg_start_err_ = "";
    if (dbg_tool_cancelled_) {
        out.set("Stopped by the user before it ran.");
    } else if (dbg_tool_action_ == DA_STOP) {
        if (dbg_)
            debug_command(CMD_DEBUG_STOP);
        out.set(dbg_msg_.empty() ? "Not debugging." : dbg_msg_.c_str());
    } else {
        /* Where the program's output starts. */
        dbg_out_mark_ = 0;
        if (prog_term_) {
            tl::Terminal& tm = prog_term_->terminal();
            dbg_out_mark_ = tm.grid().active_top() + (uint64_t)tm.cursor().y;
        }
        int cmd = CMD_DEBUG_GO;
        switch (dbg_tool_action_) {
        case DA_START: cmd = dbg_ ? CMD_DEBUG_RESTART : CMD_DEBUG_GO; break;
        case DA_STEP: cmd = CMD_DEBUG_STEP_OVER; break;
        case DA_STEP_INTO: cmd = CMD_DEBUG_STEP_INTO; break;
        case DA_STEP_OUT: cmd = CMD_DEBUG_STEP_OUT; break;
        default: break;
        }
        /* A session that goes on takes them now; a new one in
         * debug_start. */
        if (dbg_ && dbg_tool_action_ != DA_START)
            debug_tool_add_bps();
        dbg_tool_timed_out_ = false;
        dbg_tool_running_ = true;
        XtIntervalId timer = XtAppAddTimeOut(XtWidgetToApplicationContext(top_),
                                             (unsigned long)dbg_tool_seconds_ * 1000,
                                             timeout_cb, this);
        debug_command(cmd);
        dbg_tool_running_ = false;
        if (!dbg_tool_timed_out_)
            XtRemoveTimeOut(timer);
        debug_tool_report(&out);
    }
    /* A new conversation since: the answer goes nowhere. */
    if (dbg_tool_token_ != token || !agent_)
        return;
    dbg_tool_token_ = 0;
    bool failed = !dbg_start_err_.empty();
    agent_->tool_result(token, failed, out.c_str(), out.size());
}

void App::debug_tool_timeout()
{
    dbg_tool_timed_out_ = true;
    if (dbg_tool_running_ && dbg_tool_token_ && dbg_ && dbg_->busy())
        dbg_->interrupt();
}

/* The Agent pane's Stop. */
void App::debug_tool_cancel()
{
    if (!dbg_tool_token_)
        return;
    dbg_tool_cancelled_ = true;
    if (dbg_tool_running_ && dbg_ && dbg_->busy())
        dbg_->interrupt();
}

void App::debug_tool_report(ta::Buf* out)
{
    if (!dbg_start_err_.empty()) {
        out->appendf("Cannot debug: %s\n", dbg_start_err_.c_str());
        return;
    }
    if (dbg_tool_cancelled_)
        out->append("Interrupted: the user stopped it.\n");
    else if (dbg_tool_timed_out_ && dbg_)
        out->appendf("Interrupted after %d s: it had not stopped (waiting for input, or in a "
                     "loop?).\n", dbg_tool_seconds_);
    out->appendf("%s\n", dbg_msg_.empty() ? "Stopped." : dbg_msg_.c_str());
    int i;
    for (i = 0; i < dbg_tool_notes_.size(); i++)
        out->appendf("%s\n", dbg_tool_notes_[i].c_str());
    if (dbg_ && frames_.size()) {
        out->append("\nCall stack:\n");
        for (i = 0; i < frames_.size() && i < k_frames; i++) {
            const td::Frame& f = frames_[i];
            if (f.has_place && f.place.file)
                out->appendf("  #%d %s (%s:%d)", i, f.func ? f.func : "??",
                             ta::relative_to(f.place.file, root_.c_str()), f.place.line);
            else
                out->appendf("  #%d %s", i, td::format_place(f).c_str());
            out->append(i == cur_frame_ && cur_frame_ > 0 ? "   <- shown\n" : "\n");
        }
        if (frames_.size() > k_frames)
            out->appendf("  ... %d more\n", frames_.size() - k_frames);
        const td::Frame& f = frames_[cur_frame_];
        ttr::Vector<td::Value> vals;
        dbg_->locals(f, &vals);
        out->appendf("\nVariables of #%d %s:\n", cur_frame_, f.func ? f.func : "??");
        if (vals.empty())
            out->append("  (none known here)\n");
        for (i = 0; i < vals.size() && i < k_vars; i++) {
            ttr::Str type = td::type_name(vals[i].type);
            out->appendf("  %s %s = ", type.c_str(), vals[i].name.c_str());
            put_value(dbg_, vals[i], out);
            out->push('\n');
        }
        if (vals.size() > k_vars)
            out->appendf("  ... %d more\n", vals.size() - k_vars);
    }
    /* What it wrote meanwhile: the Program pane from the mark. */
    if (prog_term_) {
        tl::Terminal& tm = prog_term_->terminal();
        const tl::Grid& g = tm.grid();
        uint64_t from = dbg_out_mark_ < g.base() ? g.base() : dbg_out_mark_;
        uint64_t to = g.active_top() + (uint64_t)tm.rows() - 1;
        tl::Buffer b;
        if (tm.cols() > 0 && tm.rows() > 0 && from <= to)
            tm.text(from, 0, to, tm.cols() - 1, b);
        const char* s = b.c_str();
        size_t n = b.size();
        while (n > 0 && (s[n - 1] == '\n' || s[n - 1] == ' '))
            n--;
        /* Its last lines. */
        size_t start = n;
        int lines = 0;
        while (start > 0 && lines < k_out_lines && n - start < k_out_bytes) {
            start--;
            if (s[start] == '\n')
                lines++;
        }
        if (start > 0 && s[start] == '\n')
            start++;
        while (start < n && ((unsigned char)s[start] & 0xc0) == 0x80)
            start++;
        if (n > 0) {
            out->append(start > 0 ? "\nThe program's output ends:\n" : "\nThe program's output:\n");
            out->append(s + start, n - start);
            out->push('\n');
        } else {
            out->append("\nThe program wrote nothing.\n");
        }
    }
}

bool App::debug_tool_eval(const char* expr, long frame, ta::Buf* out)
{
    if (!dbg_) {
        out->set("Not debugging: the debug tool starts the program.");
        return false;
    }
    if (dbg_->busy()) {
        out->set("The program is running: it has not stopped.");
        return false;
    }
    if (!*expr) {
        out->set("No expression.");
        return false;
    }
    int fi = frame < 0 ? cur_frame_ : (int)frame;
    if (fi >= frames_.size()) {
        out->appendf("There is no frame #%d: the stack has %d.", fi, frames_.size());
        return false;
    }
    td::Value v = dbg_->evaluate(frames_[fi], expr);
    if (!v.ok()) {
        out->appendf("%s: %s", expr, v.error.empty() ? "no value" : v.error.c_str());
        return false;
    }
    ttr::Str type = td::type_name(v.type);
    out->appendf("%s = ", expr);
    put_value(dbg_, v, out);
    out->appendf("   (%s)\n", type.c_str());
    if (dbg_->has_children(v)) {
        ttr::Vector<td::Value> kids;
        dbg_->children(v, &kids, k_children + 1);
        int i;
        for (i = 0; i < kids.size() && i < k_children; i++) {
            ttr::Str t = td::type_name(kids[i].type);
            out->appendf("  %s %s = ", t.c_str(), kids[i].name.c_str());
            put_value(dbg_, kids[i], out);
            out->push('\n');
        }
        if (kids.size() > k_children)
            out->append("  ...\n");
    }
    return true;
}

} /* namespace ttrcode */
