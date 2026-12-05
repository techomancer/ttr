/*
 * The Effects menu (ttrp/DESIGN.md section 10): the built-in effects and
 * the external ones, their dialog with its preview in the picture, the
 * external programs run beside the window, Filter Through Command, and
 * the editor of effect files.
 *
 * The preview is the effect applied as an undo step; a change of a
 * value undoes it (if it is still the top step) and applies again.
 * External programs run as children of /bin/sh with pipes watched by
 * XtAppAddInput, so the window keeps answering; while one runs for the
 * picture, the rest of the window waits, and Esc stops it.
 */
#include "app.h"
#include "commands.h"
#include "extfx.h"

#include "../../tx/textfield.h"
#include "../core/settings.h"

#include <Xm/DrawingA.h>
#include <Xm/Form.h>
#include <Xm/Label.h>
#include <Xm/List.h>
#include <Xm/MessageB.h>
#include <Xm/PushB.h>
#include <Xm/RowColumn.h>
#include <Xm/Scale.h>
#include <Xm/Text.h>
#include <Xm/ToggleB.h>

#include <ctype.h>
#include <dirent.h>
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

namespace ttrp {

namespace {

const int k_max_ext = 56;
const int k_items = 100;
const int k_ext_base = 1000;    /* which: built-in i, or k_ext_base + external j */
const int k_command = 2000;     /* which: Filter Through Command */

const char* const k_new_effect =
    "# A ttrp effect (README.md, Effects). The region goes to the command's\n"
    "# standard input as PAM; it writes the result on its standard output.\n"
    "name: My Effect\n"
    "command: magick pam:- -modulate 100,$SAT pam:-\n"
    "needs: magick\n"
    "param: SAT int 0 200 100 Saturation\n";

void effects_dir(char* out, size_t len)
{
    const char* xdg = getenv("XDG_CONFIG_HOME");
    const char* home = getenv("HOME");
    if (xdg && *xdg)
        snprintf(out, len, "%s/ttrp/effects", xdg);
    else
        snprintf(out, len, "%s/.config/ttrp/effects", home ? home : ".");
}

void nonblock(int fd)
{
    fcntl(fd, F_SETFL, fcntl(fd, F_GETFL, 0) | O_NONBLOCK);
    fcntl(fd, F_SETFD, FD_CLOEXEC);
}

double now_secs()
{
    struct timeval t;
    gettimeofday(&t, 0);
    return (double)(t.tv_sec % 1000000) + t.tv_usec / 1e6;
}

/* "1.2 MB", "300 KB", "12 bytes". */
void size_text(size_t n, char* out)
{
    if (n >= 1048576)
        sprintf(out, "%.1f MB", n / 1048576.0);
    else if (n >= 1024)
        sprintf(out, "%lu KB", (unsigned long)(n / 1024));
    else
        sprintf(out, "%lu bytes", (unsigned long)n);
}

/* The last line of a program's error output, for a message. */
void last_line(const char* s, char* out, size_t len)
{
    size_t n = strlen(s);
    while (n && (s[n - 1] == '\n' || s[n - 1] == '\r' || s[n - 1] == ' '))
        n--;
    size_t b = n;
    while (b && s[b - 1] != '\n')
        b--;
    if (n - b >= len)
        b = n - (len - 1);
    memcpy(out, s + b, n - b);
    out[n - b] = 0;
}

} /* namespace */

/* A program running for an effect. */
struct FxProc {
    pid_t pid;
    int in_fd, out_fd, err_fd;
    XtInputId in_id, out_id, err_id;
    unsigned char* data;            /* the PAM written to it */
    size_t len, sent;
    unsigned char* out;             /* what it wrote */
    size_t out_len, out_cap;
    char err[4096];
    size_t err_len;
    XtIntervalId poll;
    int status;
    bool reaped;
};

struct FxState {
    ttr::Vector<ExtEffect*> ext;
    char scan_errs[2048];
    char user_dir[1100];
    const char* sys_dir;
    MenuItem items[k_items];
    char labels[k_items][80];
    FxValues last_builtin[64];
    bool have_builtin[64];
    FxValues last_ext[k_max_ext];
    bool have_ext[k_max_ext];
    FxValues cmd_v;
    bool have_cmd;
    int dither;                     /* mapping RGBA back to a palette (ti::Dither) */
    int last;                       /* the last effect applied (which), -1 none */
    FxValues last_v;
    char repeat_label[96];
    char command[2048];             /* Filter Through Command's */
    ExtEffect cmd_fx;

    /* The dialog. */
    Widget dlg, status;
    Widget ctl[k_fx_params];
    Widget dither_box, preview_tb;
    int dlg_which;
    bool previewing;                /* a preview step is in the picture */
    Picture* preview_pic;
    unsigned preview_step;
    FxValues preview_v;

    /* The program running, and its run. */
    bool running, run_preview;
    int run_which;
    FxValues run_v;
    FxRun* run;
    Picture* run_pic;
    FxProc proc;

    /* The progress dialog: a bar and Stop. Built-in effects fill it as
     * they go (and the window's events are handled meanwhile); for a
     * program it shows the picture sent, then a block that moves each
     * time data comes back. It shows after 0.3 s. */
    Widget prog, prog_bar;
    GC prog_gc;
    bool in_builtin;            /* a built-in effect is at work */
    bool prog_external, prog_shown, prog_stop;
    double prog_t0, prog_drawn, prog_done;
    char prog_title[80];
    char prog_text[300];        /* the words shown, and when */
    double prog_text_t;
    size_t prog_sent, prog_total, prog_recv;
    int prog_moves;             /* data events: the block's place */
    XtIntervalId prog_timer;
    XtIntervalId dlg_timer;     /* the preview made again */
    int pending_done;           /* a dialog button pressed during a preview, or -1 */
    bool restart;               /* a value changed during a preview */

    /* The effect files' editor. */
    Widget edit, edit_list, edit_text, edit_msg, edit_ask;
    ttr::Vector<char*> files;       /* paths, in the list's order */
    int edit_sel;

    FxState()
        : sys_dir(0), have_cmd(false), dither(ti::DITHER_NONE), last(-1), dlg(0), status(0), dither_box(0),
          preview_tb(0), dlg_which(-1), previewing(false), preview_pic(0), preview_step(0),
          running(false), run_preview(false), run_which(-1), run(0), run_pic(0), prog(0),
          prog_bar(0), prog_gc(0), in_builtin(false), prog_external(false), prog_shown(false),
          prog_stop(false), prog_t0(0), prog_drawn(0), prog_done(0), prog_sent(0),
          prog_total(0), prog_recv(0), prog_moves(0), prog_timer(0), dlg_timer(0), pending_done(-1), restart(false), edit(0),
          edit_list(0), edit_text(0), edit_msg(0), edit_ask(0), edit_sel(-1)
    {
        scan_errs[0] = 0;
        user_dir[0] = 0;
        repeat_label[0] = 0;
        command[0] = 0;
        memset(have_builtin, 0, sizeof(have_builtin));
        memset(have_ext, 0, sizeof(have_ext));
        memset(&proc, 0, sizeof(proc));
        for (int k = 0; k < k_fx_params; k++)
            ctl[k] = 0;
        strcpy(cmd_fx.title, "Filter Through Command");
        prog_title[0] = 0;
        prog_text[0] = 0;
        prog_text_t = 0;
    }
};

namespace {

App* g_fx_app;

void fx_changed_cb(Widget, XtPointer client, XtPointer call)
{
    /* A radio box's toggles say so twice, off then on: only the on. */
    XmToggleButtonCallbackStruct* t = (XmToggleButtonCallbackStruct*)call;
    if (t && t->reason == XmCR_VALUE_CHANGED && client == (XtPointer)1 && !t->set)
        return;
    g_fx_app->fx_dialog_changed();
}

void fx_ok_cb(Widget, XtPointer client, XtPointer)
{
    ((App*)client)->fx_dialog_done(1);
}

void fx_cancel_cb(Widget, XtPointer client, XtPointer)
{
    ((App*)client)->fx_dialog_done(0);
}

void fx_defaults_cb(Widget, XtPointer client, XtPointer)
{
    ((App*)client)->fx_dialog_done(2);
}

void fx_input_cb(XtPointer client, int* fd, XtInputId*)
{
    ((App*)client)->fx_proc_input(*fd);
}

void fx_poll_cb(XtPointer client, XtIntervalId*)
{
    ((App*)client)->fx_proc_poll();
}

/* The built-in effects' progress: to App. */
class FxMeter : public FxProgress {
public:
    explicit FxMeter(App* a) : app_(a) {}
    bool step(double done) { return app_->fx_meter_step(done); }

private:
    App* app_;
};

void prog_stop_cb(Widget, XtPointer client, XtPointer)
{
    ((App*)client)->fx_meter_stop();
}

void prog_expose_cb(Widget, XtPointer client, XtPointer)
{
    ((App*)client)->fx_meter_draw();
}

void dlg_timer_cb(XtPointer client, XtIntervalId*)
{
    ((App*)client)->fx_dialog_apply();
}

void prog_timer_cb(XtPointer client, XtIntervalId*)
{
    ((App*)client)->fx_meter_tick();
}

void edit_cb(Widget, XtPointer client, XtPointer)
{
    g_fx_app->fx_edit_button((int)(long)client);
}

void edit_list_cb(Widget, XtPointer, XtPointer call)
{
    XmListCallbackStruct* cb = (XmListCallbackStruct*)call;
    g_fx_app->fx_edit_select(cb->item_position - 1);
}

void edit_ask_cb(Widget w, XtPointer, XtPointer call)
{
    XmAnyCallbackStruct* cb = (XmAnyCallbackStruct*)call;
    XtUnmanageChild(w);
    if (cb->reason == XmCR_OK)
        g_fx_app->fx_edit_button(10);
}

} /* namespace */

/* ---- the menu --------------------------------------------------------------------- */

void App::fx_init(const char* sys_dir)
{
    g_fx_app = this;
    fx_ = new FxState;
    fx_->sys_dir = sys_dir;
    effects_dir(fx_->user_dir, sizeof(fx_->user_dir));
    fx_scan();
}

void App::fx_free()
{
    if (!fx_)
        return;
    fx_stop();
    for (int i = 0; i < fx_->ext.size(); i++)
        delete fx_->ext[i];
    for (int i = 0; i < fx_->files.size(); i++)
        free(fx_->files[i]);
    delete fx_;
    fx_ = 0;
}

void App::fx_scan()
{
    for (int i = 0; i < fx_->ext.size(); i++)
        delete fx_->ext[i];
    fx_->ext.clear();
    const char* dirs[2] = { fx_->user_dir, fx_->sys_dir };
    ttr::Vector<ExtEffect*> all;
    ext_scan(dirs, 2, &all, fx_->scan_errs, sizeof(fx_->scan_errs));
    for (int i = 0; i < all.size(); i++) {
        if (all[i]->available && fx_->ext.size() < k_max_ext)
            fx_->ext.push_back(all[i]);
        else
            delete all[i];
    }
    memset(fx_->have_ext, 0, sizeof(fx_->have_ext));
    if (fx_->last >= k_ext_base && fx_->last < k_command)
        fx_->last = -1;
    fx_build_menu();
}

void App::fx_build_menu()
{
    MenuItem* it = fx_->items;
    int n = 0;
    MenuItem m;
#define ADD(K, L, MN, A, C)                                                                       \
    do {                                                                                        \
        m.kind = K, m.label = L, m.mnemonic = MN, m.accel = A, m.cmd = C;                      \
        if (n < k_items - 1)                                                                    \
            it[n++] = m;                                                                        \
    } while (0)
    ADD(MI_PUSH, "Repeat Last Effect", 'R', "Ctrl+F", C_FX_REPEAT);
    ADD(MI_SEP, 0, 0, 0, 0);
    for (int i = 0; i < fx_builtin_count(); i++) {
        const Effect* e = fx_builtin(i);
        if (!e) {
            ADD(MI_SEP, 0, 0, 0, 0);
            continue;
        }
        char* l = fx_->labels[n];
        snprintf(l, 80, "%s%s", e->name(), e->nparams() ? "..." : "");
        ADD(MI_PUSH, l, 0, 0, C_FX + i);
    }
    ADD(MI_SEP, 0, 0, 0, 0);
    ADD(MI_SUB, "External", 'x', 0, 0);
    for (int j = 0; j < fx_->ext.size(); j++) {
        char* l = fx_->labels[n];
        snprintf(l, 80, "%s%s", fx_->ext[j]->title, fx_->ext[j]->n ? "..." : "");
        ADD(MI_PUSH, l, 0, 0, C_FX_EXT + j);
    }
    if (!fx_->ext.size())
        ADD(MI_PUSH, "(None Found)", 0, 0, C_FX_NONE);
    ADD(MI_END, 0, 0, 0, 0);
    ADD(MI_PUSH, "Filter Through Command...", 'F', 0, C_FX_COMMAND);
    ADD(MI_PUSH, "Edit External Effects...", 'E', 0, C_FX_EDIT);
    ADD(MI_PUSH, "Reload External Effects", 'l', 0, C_FX_RELOAD);
#undef ADD
    m.kind = MI_END, m.label = 0, m.mnemonic = 0, m.accel = 0, m.cmd = 0;
    it[n] = m;
    /* Mnemonics: each item's first letter that no other item in its
     * menu has yet (the menu's own ones kept). */
    for (int pass = 0; pass < 2; pass++) {
        bool used[128];
        memset(used, 0, sizeof(used));
        int depth = 0;
        for (int i = 0; i < n; i++) {
            int d = depth;
            if (it[i].kind == MI_SUB)
                depth++;
            else if (it[i].kind == MI_END)
                depth--;
            if ((pass == 0) != (d == 0) || !it[i].label)
                continue;
            if (it[i].mnemonic)
                used[tolower((unsigned char)it[i].mnemonic) & 127] = true;
        }
        depth = 0;
        for (int i = 0; i < n; i++) {
            int d = depth;
            if (it[i].kind == MI_SUB)
                depth++;
            else if (it[i].kind == MI_END)
                depth--;
            if ((pass == 0) != (d == 0) || !it[i].label || it[i].mnemonic)
                continue;
            for (const char* c = it[i].label; *c; c++) {
                int lc = tolower((unsigned char)*c);
                if (((lc >= 'a' && lc <= 'z') || (lc >= '0' && lc <= '9')) && !used[lc]) {
                    used[lc] = true;
                    it[i].mnemonic = *c;
                    break;
                }
            }
        }
    }
}

const MenuItem* App::fx_menu() const
{
    return fx_->items;
}

const Effect* App::fx_effect(int which) const
{
    if (which == k_command)
        return &fx_->cmd_fx;
    if (which >= k_ext_base)
        return which - k_ext_base < fx_->ext.size() ? fx_->ext[which - k_ext_base] : 0;
    return fx_builtin(which);
}

FxValues* App::fx_values(int which)
{
    static FxValues none;
    const Effect* e = fx_effect(which);
    bool* have = 0;
    FxValues* v = &none;
    if (which == k_command) {
        have = &fx_->have_cmd;
        v = &fx_->cmd_v;
    } else if (which >= k_ext_base && which < k_command) {
        have = &fx_->have_ext[which - k_ext_base];
        v = &fx_->last_ext[which - k_ext_base];
    } else if (which >= 0 && which < 64) {
        have = &fx_->have_builtin[which];
        v = &fx_->last_builtin[which];
    }
    if (e && have && !*have) {
        fx_defaults(*e, v);
        *have = true;
    }
    return v;
}

bool App::fx_busy() const
{
    return fx_ && ((fx_->running && !fx_->run_preview) || fx_->in_builtin);
}

const char* App::fx_label(int c)
{
    if (c != C_FX_REPEAT || fx_->last < 0)
        return 0;
    const Effect* e = fx_effect(fx_->last);
    if (!e)
        return 0;
    snprintf(fx_->repeat_label, sizeof(fx_->repeat_label), "Repeat %s", e->name());
    return fx_->repeat_label;
}

bool App::fx_enabled(int c, bool* on)
{
    if (c == C_FX_NONE) {
        *on = false;
        return true;
    }
    if (c == C_FX_REPEAT) {
        *on = fx_->last >= 0 && fx_effect(fx_->last);
        return true;
    }
    if (c >= C_FX && c < C_FX + 64) {
        const Effect* e = fx_builtin(c - C_FX);
        *on = e && (!e->rgb_only() || docs_[doc_]->page().pic.mode() == MODE_RGB);
        return true;
    }
    return false;
}

bool App::fx_command(int c)
{
    int which;
    if (c >= C_FX && c < C_FX + 64)
        which = c - C_FX;
    else if (c >= C_FX_EXT && c < C_FX_EXT + k_max_ext)
        which = k_ext_base + (c - C_FX_EXT);
    else if (c == C_FX_REPEAT) {
        if (fx_->last < 0 || !fx_effect(fx_->last)) {
            message("No effect yet");
            return true;
        }
        fx_go(fx_->last, fx_->last_v, false);
        return true;
    } else if (c == C_FX_EDIT) {
        fx_edit();
        return true;
    } else if (c == C_FX_RELOAD) {
        fx_scan();
        char m[160];
        snprintf(m, sizeof(m), "%d external effects%s", fx_->ext.size(),
                 fx_->scan_errs[0] ? " (some files have errors: Edit External Effects)" : "");
        message(m);
        return true;
    } else if (c == C_FX_NONE) {
        return true;
    } else {
        return false;
    }
    const Effect* e = fx_effect(which);
    if (!e)
        return true;
    if (e->nparams())
        fx_dialog(which);
    else
        fx_go(which, *fx_values(which), false);
    return true;
}

/* Filter Through Command's prompt. */
void App::fx_filter(const char* text)
{
    while (*text == ' ')
        text++;
    if (!*text)
        return;
    snprintf(fx_->command, sizeof(fx_->command), "%s", text);
    ExtEffect& e = fx_->cmd_fx;
    e.n = 0;
    e.anchor_ = FXA_TOP_LEFT;
    strcpy(e.title, "Filter Through Command");
    snprintf(e.command, sizeof(e.command), "%s", text);
    FxValues v;
    fx_go(k_command, v, false);
}

const char* App::fx_last_command() const
{
    return fx_->command;
}

/* ---- applying -------------------------------------------------------------------- */

/* Effect which with values v: built-in ones at once, external ones when
 * their program is done. preview: a step the dialog may take back. */
void App::fx_go(int which, const FxValues& v, bool preview)
{
    const Effect* e = fx_effect(which);
    if (!e)
        return;
    settle();
    Doc* d = docs_[doc_];
    Page& pg = d->page();
    Picture& p = pg.pic;
    char err[300];
    if (e->rgb_only() && p.mode() != MODE_RGB) {
        snprintf(err, sizeof(err), "%s is for RGB pictures", e->name());
        fx_failed(err, preview);
        return;
    }
    if (p.cur()->locked) {
        fx_failed("The layer is locked", preview);
        return;
    }
    if (fx_->running) {
        fx_failed("An effect is running: Esc stops it", preview);
        return;
    }
    if (e->external()) {
        fx_start(which, v, preview);
        return;
    }
    Rect dirty;
    unsigned before = p.undo.top();
    FxMeter meter(this);
    fx_->in_builtin = true;
    fx_meter_begin(e->name(), false);
    bool ok = fx_apply(p, *e, v, st_, pg.has_sel ? &pg.sel : 0, fx_->dither, &dirty, err,
                       sizeof(err), &meter);
    fx_->in_builtin = false;
    fx_meter_end();
    if (!ok) {
        fx_failed(err, preview);
        return;
    }
    fx_applied(which, v, preview, p, before, dirty);
}

void App::fx_failed(const char* why, bool preview)
{
    if (preview && fx_->status) {
        XmString s = xms(why);
        XtVaSetValues(fx_->status, XmNlabelString, s, (char*)0);
        XmStringFree(s);
    } else {
        message(why);
    }
}

void App::fx_applied(int which, const FxValues& v, bool preview, Picture& p, unsigned before,
                     const Rect& dirty)
{
    const Effect* e = fx_effect(which);
    bool changed = p.undo.top() != before;
    if (changed) {
        canvas_->damage(dirty);
        tools_changed();
    }
    if (preview) {
        fx_->previewing = changed;
        fx_->preview_pic = &p;
        fx_->preview_step = p.undo.top();
        fx_->preview_v = v;
        fx_failed(changed ? "" : "No change", true);
    } else {
        fx_->last = which;
        fx_->last_v = v;
        message(changed ? (e ? e->name() : "") : "The effect changed nothing");
    }
    canvas_->flush();
}

/* The preview step taken back, if it is still the last one. */
void App::fx_unpreview()
{
    if (!fx_->previewing)
        return;
    fx_->previewing = false;
    Picture& p = *fx_->preview_pic;
    if (p.undo.top() != fx_->preview_step || &p != &docs_[doc_]->page().pic)
        return;
    bool all = false;
    Rect r = p.undo.undo(&all);
    docs_[doc_]->changes--;
    if (all)
        canvas_->redraw();
    else
        canvas_->damage(r);
    ui_view_->sheet_changed();
    update_title();
    update_menus();
    canvas_->flush();
}

/* ---- the dialog --------------------------------------------------------------------- */

void App::fx_dialog(int which)
{
    const Effect* e = fx_effect(which);
    if (!e)
        return;
    if (fx_->dlg) {
        XtDestroyWidget(XtParent(fx_->dlg));
        fx_->dlg = 0;
    }
    fx_->dlg_which = which;
    fx_->previewing = false;
    Picture& p = docs_[doc_]->page().pic;
    FxValues& v = *fx_values(which);
    Arg a[3];
    XtSetArg(a[0], XmNautoUnmanage, False);
    XtSetArg(a[1], XmNdialogStyle, XmDIALOG_FULL_APPLICATION_MODAL);
    Widget dlg = XmCreateTemplateDialog(top_, (char*)"effect", a, 2);
    fx_->dlg = dlg;
    char title[120];
    snprintf(title, sizeof(title), "ttrp: %s", e->name());
    XtVaSetValues(XtParent(dlg), XmNtitle, title, XmNdeleteResponse, XmDO_NOTHING, (char*)0);
    Widget rc = XtVaCreateManagedWidget("params", xmRowColumnWidgetClass, dlg, XmNorientation,
                                        XmVERTICAL, XmNspacing, 4, (char*)0);
    for (int k = 0; k < k_fx_params; k++)
        fx_->ctl[k] = 0;
    char buf[128];
    for (int k = 0; k < e->nparams() && k < k_fx_params; k++) {
        const FxParam* fp = e->param(k);
        Widget row = XtVaCreateManagedWidget("row", xmRowColumnWidgetClass, rc, XmNorientation,
                                             XmHORIZONTAL, XmNmarginHeight, 0, (char*)0);
        snprintf(buf, sizeof(buf), "%s:", fp->label);
        XmString ls = xms(fp->kind == FXP_TOGGLE ? "" : buf);
        XtVaCreateManagedWidget("label", xmLabelWidgetClass, row, XmNlabelString, ls,
                                XmNwidth, 150, XmNrecomputeSize, False, XmNalignment,
                                XmALIGNMENT_END, (char*)0);
        XmStringFree(ls);
        Widget c = 0;
        switch (fp->kind) {
        case FXP_INT:
        case FXP_NUMBER: {
            int s = fp->kind == FXP_NUMBER ? 100 : 1;
            int val = (int)(v.v[k] * s + (v.v[k] >= 0 ? 0.5 : -0.5));
            c = XtVaCreateManagedWidget("value", xmScaleWidgetClass, row, XmNorientation,
                                        XmHORIZONTAL, XmNminimum, (int)(fp->min * s),
                                        XmNmaximum, (int)(fp->max * s), XmNvalue, val,
                                        XmNshowValue, True, XmNdecimalPoints,
                                        fp->kind == FXP_NUMBER ? 2 : 0, XmNscaleWidth, 220,
                                        (char*)0);
            XtAddCallback(c, XmNvalueChangedCallback, fx_changed_cb, 0);
            break;
        }
        case FXP_TOGGLE: {
            XmString ts = xms(fp->label);
            c = XtVaCreateManagedWidget("toggle", xmToggleButtonWidgetClass, row,
                                        XmNlabelString, ts, XmNset, v.i(k) ? True : False,
                                        (char*)0);
            XmStringFree(ts);
            XtAddCallback(c, XmNvalueChangedCallback, fx_changed_cb, 0);
            break;
        }
        default: {
            Arg ra[1];
            XtSetArg(ra[0], XmNorientation, XmHORIZONTAL);
            c = XmCreateRadioBox(row, (char*)"choice", ra, 1);
            int nc = fp->kind == FXP_COLOUR ? 3 : fx_nchoices(fp->choices);
            for (int i = 0; i < nc; i++) {
                if (fp->kind == FXP_COLOUR)
                    strcpy(buf, i == FXC_FG ? "FG" : i == FXC_BG ? "BG" : "Clear");
                else
                    fx_choice(fp->choices, i, buf, sizeof(buf));
                XmString ts = xms(buf);
                Widget t = XtVaCreateManagedWidget("option", xmToggleButtonWidgetClass, c,
                                                   XmNlabelString, ts, XmNset,
                                                   v.i(k) == i ? True : False, (char*)0);
                XmStringFree(ts);
                XtAddCallback(t, XmNvalueChangedCallback, fx_changed_cb, (XtPointer)1);
            }
            XtManageChild(c);
        }
        }
        fx_->ctl[k] = c;
    }
    fx_->dither_box = 0;
    if (p.mode() == MODE_INDEXED && !e->indexed()) {
        Widget row = XtVaCreateManagedWidget("row", xmRowColumnWidgetClass, rc, XmNorientation,
                                             XmHORIZONTAL, XmNmarginHeight, 0, (char*)0);
        XmString ls = xms("To the palette:");
        XtVaCreateManagedWidget("label", xmLabelWidgetClass, row, XmNlabelString, ls,
                                XmNwidth, 150, XmNrecomputeSize, False, XmNalignment,
                                XmALIGNMENT_END, (char*)0);
        XmStringFree(ls);
        Arg ra[1];
        XtSetArg(ra[0], XmNorientation, XmHORIZONTAL);
        Widget c = XmCreateRadioBox(row, (char*)"dither", ra, 1);
        static const char* const k_d[3] = { "Nearest", "Ordered dither", "Floyd-Steinberg" };
        for (int i = 0; i < 3; i++) {
            XmString ts = xms(k_d[i]);
            Widget t = XtVaCreateManagedWidget("option", xmToggleButtonWidgetClass, c,
                                               XmNlabelString, ts, XmNset,
                                               fx_->dither == i ? True : False, (char*)0);
            XmStringFree(ts);
            XtAddCallback(t, XmNvalueChangedCallback, fx_changed_cb, (XtPointer)1);
        }
        XtManageChild(c);
        fx_->dither_box = c;
    }
    XmString ps = xms(e->external() ? "Preview in the picture (runs the program)"
                                    : "Preview in the picture");
    fx_->preview_tb = XtVaCreateManagedWidget("preview", xmToggleButtonWidgetClass, rc,
                                              XmNlabelString, ps, XmNset,
                                              e->external() ? False : True, (char*)0);
    XmStringFree(ps);
    XtAddCallback(fx_->preview_tb, XmNvalueChangedCallback, fx_changed_cb, 0);
    XmString ss = xms(" ");
    fx_->status = XtVaCreateManagedWidget("status", xmLabelWidgetClass, rc, XmNlabelString, ss,
                                          XmNalignment, XmALIGNMENT_BEGINNING, (char*)0);
    XmStringFree(ss);
    static const char* const k_buttons[3] = { "OK", "Cancel", "Defaults" };
    static const XtCallbackProc k_cbs[3] = { fx_ok_cb, fx_cancel_cb, fx_defaults_cb };
    for (int i = 0; i < 3; i++) {
        Widget b = XtVaCreateManagedWidget(k_buttons[i], xmPushButtonWidgetClass, dlg, (char*)0);
        XtAddCallback(b, XmNactivateCallback, k_cbs[i], this);
        if (i == 0)
            XtVaSetValues(dlg, XmNdefaultButton, b, (char*)0);
        if (i == 1)
            XtVaSetValues(dlg, XmNcancelButton, b, (char*)0);
    }
    /* At the screen's top right, off the picture where it can be. */
    XtVaSetValues(dlg, XmNdefaultPosition, False, (char*)0);
    XtManageChild(dlg);
    Dimension dw = 0;
    XtVaGetValues(XtParent(dlg), XmNwidth, &dw, (char*)0);
    int sw = WidthOfScreen(XtScreen(top_));
    XtVaSetValues(XtParent(dlg), XmNx, sw - (int)dw - 24 > 0 ? sw - (int)dw - 24 : 0, XmNy, 48,
                  (char*)0);
    if (!e->external())
        fx_dialog_changed();
}

/* The values the dialog shows. */
void App::fx_dialog_values(FxValues* v)
{
    const Effect* e = fx_effect(fx_->dlg_which);
    *v = FxValues();
    if (!e)
        return;
    for (int k = 0; k < e->nparams() && k < k_fx_params; k++) {
        Widget c = fx_->ctl[k];
        const FxParam* fp = e->param(k);
        if (fp->kind == FXP_INT || fp->kind == FXP_NUMBER) {
            int val = 0;
            XmScaleGetValue(c, &val);
            v->v[k] = fp->kind == FXP_NUMBER ? val / 100.0 : val;
        } else if (fp->kind == FXP_TOGGLE) {
            v->v[k] = XmToggleButtonGetState(c) ? 1 : 0;
        } else {
            WidgetList kids;
            Cardinal n = 0;
            XtVaGetValues(c, XmNchildren, &kids, XmNnumChildren, &n, (char*)0);
            for (Cardinal i = 0; i < n; i++)
                if (XmToggleButtonGetState(kids[i]))
                    v->v[k] = i;
        }
    }
    if (fx_->dither_box) {
        WidgetList kids;
        Cardinal n = 0;
        XtVaGetValues(fx_->dither_box, XmNchildren, &kids, XmNnumChildren, &n, (char*)0);
        for (Cardinal i = 0; i < n; i++)
            if (XmToggleButtonGetState(kids[i]))
                fx_->dither = (int)i;
    }
}

static bool same_values(const FxValues& a, const FxValues& b)
{
    for (int k = 0; k < k_fx_params; k++)
        if (a.v[k] != b.v[k])
            return false;
    return true;
}

/* A value changed: the preview is made again a moment later, from a
 * timer, not inside the widget's callback (a scale's own button
 * handling must finish first). */
void App::fx_dialog_changed()
{
    if (fx_->dlg && fx_->in_builtin) {
        /* The preview being made is out of date: stopped, and made
         * again when it has stopped. */
        fx_->restart = true;
        fx_->prog_stop = true;
        return;
    }
    if (!fx_->dlg || fx_->dlg_timer)
        return;
    fx_->dlg_timer = XtAppAddTimeOut(XtWidgetToApplicationContext(top_), 20, dlg_timer_cb, this);
}

void App::fx_dialog_apply()
{
    fx_->dlg_timer = 0;
    if (!fx_->dlg || fx_->in_builtin)
        return;
    FxValues v;
    int dither_was = fx_->dither;
    fx_dialog_values(&v);
    *fx_values(fx_->dlg_which) = v;
    bool preview = XmToggleButtonGetState(fx_->preview_tb) != 0;
    if (fx_->previewing && preview && same_values(v, fx_->preview_v) &&
        dither_was == fx_->dither)
        return;
    fx_stop_preview_run();
    fx_unpreview();
    fx_failed(" ", true);
    if (preview)
        fx_go(fx_->dlg_which, v, true);
    if (fx_->pending_done >= 0) {
        int b = fx_->pending_done;
        fx_->pending_done = -1;
        fx_->restart = false;
        fx_dialog_done(b);
    }
    if (fx_->restart) {
        fx_->restart = false;
        fx_dialog_changed();
    }
}

/* button: 1 OK, 0 Cancel, 2 Defaults. */
void App::fx_dialog_done(int button)
{
    if (!fx_->dlg)
        return;
    if (fx_->in_builtin) {
        /* Pressed while the preview is being made: done after it (and
         * Cancel stops it). */
        fx_->pending_done = button;
        if (button == 0)
            fx_->prog_stop = true;
        return;
    }
    const Effect* e = fx_effect(fx_->dlg_which);
    if (button == 2) {
        if (!e)
            return;
        FxValues d;
        fx_defaults(*e, &d);
        for (int k = 0; k < e->nparams() && k < k_fx_params; k++) {
            const FxParam* fp = e->param(k);
            Widget c = fx_->ctl[k];
            if (fp->kind == FXP_INT || fp->kind == FXP_NUMBER) {
                int s = fp->kind == FXP_NUMBER ? 100 : 1;
                XmScaleSetValue(c, (int)(d.v[k] * s + (d.v[k] >= 0 ? 0.5 : -0.5)));
            } else if (fp->kind == FXP_TOGGLE) {
                XmToggleButtonSetState(c, d.i(k) ? True : False, False);
            } else {
                WidgetList kids;
                Cardinal n = 0;
                XtVaGetValues(c, XmNchildren, &kids, XmNnumChildren, &n, (char*)0);
                for (Cardinal i = 0; i < n; i++)
                    XmToggleButtonSetState(kids[i], (int)i == d.i(k) ? True : False, False);
            }
        }
        fx_dialog_changed();
        return;
    }
    if (fx_->dlg_timer) {
        XtRemoveTimeOut(fx_->dlg_timer);
        fx_->dlg_timer = 0;
    }
    FxValues v;
    fx_dialog_values(&v);
    int which = fx_->dlg_which;
    Widget dlg = fx_->dlg;
    fx_->dlg = 0;
    fx_->status = 0;
    XtUnmanageChild(dlg);
    XtDestroyWidget(XtParent(dlg));
    bool kept = button == 1 && fx_->previewing && same_values(v, fx_->preview_v) && !fx_->running;
    if (button == 1 && fx_->running && fx_->run_preview && same_values(v, fx_->run_v)) {
        /* The preview's program is still at it: its result is the
         * effect's, a step that stays. */
        fx_->run_preview = false;
        message("Running... (Esc stops it)");
        return;
    }
    fx_stop_preview_run();
    if (kept) {
        fx_->previewing = false;
        fx_->last = which;
        fx_->last_v = v;
        message(e ? e->name() : "");
        return;
    }
    fx_unpreview();
    if (button == 1)
        fx_go(which, v, false);
}

/* ---- external programs ---------------------------------------------------------------- */

void App::fx_start(int which, const FxValues& v, bool preview)
{
    const ExtEffect* e = (const ExtEffect*)fx_effect(which);
    Page& pg = docs_[doc_]->page();
    Picture& p = pg.pic;
    char err[300];
    FxRun* run = new FxRun;
    if (!run->begin(p, pg.has_sel ? &pg.sel : 0, st_.clip, 0, true, false, err, sizeof(err))) {
        delete run;
        fx_failed(err, preview);
        return;
    }
    FxEnv env;
    run->env(p, st_, v, &env);
    char envs[ExtEffect::k_env_max][ExtEffect::k_env_len];
    int nenv = e->environment(env, run->in.w, run->in.h, envs);
    FxProc& pr = fx_->proc;
    memset(&pr, 0, sizeof(pr));
    pr.in_fd = pr.out_fd = pr.err_fd = -1;
    if (!pam_encode(run->in, &pr.data, &pr.len)) {
        delete run;
        fx_failed("Out of memory", preview);
        return;
    }
    int pin[2], pout[2], perr[2];
    if (pipe(pin) < 0)
        pin[0] = pin[1] = -1;
    if (pipe(pout) < 0)
        pout[0] = pout[1] = -1;
    if (pipe(perr) < 0)
        perr[0] = perr[1] = -1;
    if (pin[0] < 0 || pout[0] < 0 || perr[0] < 0) {
        for (int i = 0; i < 2; i++) {
            if (pin[i] >= 0)
                close(pin[i]);
            if (pout[i] >= 0)
                close(pout[i]);
            if (perr[i] >= 0)
                close(perr[i]);
        }
        free(pr.data);
        delete run;
        fx_failed("Cannot make pipes", preview);
        return;
    }
    signal(SIGPIPE, SIG_IGN);
    pid_t pid = fork();
    if (pid == 0) {
        setpgid(0, 0);
        dup2(pin[0], 0);
        dup2(pout[1], 1);
        dup2(perr[1], 2);
        close(pin[0]), close(pin[1]), close(pout[0]), close(pout[1]);
        close(perr[0]), close(perr[1]);
        signal(SIGPIPE, SIG_DFL);
        for (int i = 0; i < nenv; i++)
            putenv(envs[i]);
        execl("/bin/sh", "sh", "-c", e->command, (char*)0);
        _exit(127);
    }
    close(pin[0]);
    close(pout[1]);
    close(perr[1]);
    if (pid < 0) {
        close(pin[1]), close(pout[0]), close(perr[0]);
        free(pr.data);
        delete run;
        fx_failed("Cannot start the program", preview);
        return;
    }
    setpgid(pid, pid);
    pr.pid = pid;
    pr.in_fd = pin[1];
    pr.out_fd = pout[0];
    pr.err_fd = perr[0];
    nonblock(pr.in_fd);
    nonblock(pr.out_fd);
    nonblock(pr.err_fd);
    XtAppContext app = XtWidgetToApplicationContext(top_);
    pr.in_id = XtAppAddInput(app, pr.in_fd, (XtPointer)XtInputWriteMask, fx_input_cb, this);
    pr.out_id = XtAppAddInput(app, pr.out_fd, (XtPointer)XtInputReadMask, fx_input_cb, this);
    pr.err_id = XtAppAddInput(app, pr.err_fd, (XtPointer)XtInputReadMask, fx_input_cb, this);
    fx_->running = true;
    fx_->run_preview = preview;
    fx_->run_which = which;
    fx_->run_v = v;
    fx_->run = run;
    fx_->run_pic = &p;
    fx_meter_begin(e->name(), true);
    fx_->prog_total = pr.len;
    char m[160];
    snprintf(m, sizeof(m), "Running %s...", e->name());
    if (preview)
        fx_failed(m, true);
    else
        message(m);
    canvas_->flush();
}

static void close_input(int* fd, XtInputId* id)
{
    if (*id)
        XtRemoveInput(*id);
    *id = 0;
    if (*fd >= 0)
        close(*fd);
    *fd = -1;
}

void App::fx_proc_input(int fd)
{
    FxProc& pr = fx_->proc;
    if (fd == pr.in_fd) {
        while (pr.sent < pr.len) {
            size_t n = pr.len - pr.sent;
            if (n > 65536)
                n = 65536;
            ssize_t w = write(fd, pr.data + pr.sent, n);
            if (w < 0 && errno == EINTR)
                continue;
            if (w < 0 && errno == EAGAIN)
                return;
            if (w <= 0) {
                /* It stopped reading: what it wrote is still its answer. */
                pr.sent = pr.len;
                break;
            }
            pr.sent += (size_t)w;
            fx_->prog_sent = pr.sent;
            fx_meter_data();
        }
        close_input(&pr.in_fd, &pr.in_id);
        free(pr.data);
        pr.data = 0;
        return;
    }
    bool out = fd == pr.out_fd;
    for (;;) {
        char buf[65536];
        ssize_t r = read(fd, buf, sizeof(buf));
        if (r < 0 && errno == EINTR)
            continue;
        if (r < 0 && errno == EAGAIN)
            return;
        if (r <= 0) {
            if (out)
                close_input(&pr.out_fd, &pr.out_id);
            else
                close_input(&pr.err_fd, &pr.err_id);
            break;
        }
        if (out) {
            if (pr.out_len + (size_t)r > pr.out_cap) {
                size_t cap = pr.out_cap ? pr.out_cap : 1 << 16;
                while (cap < pr.out_len + (size_t)r)
                    cap *= 2;
                unsigned char* nb = (unsigned char*)realloc(pr.out, cap);
                if (!nb) {
                    fx_stop();
                    message("Out of memory for the program's picture");
                    return;
                }
                pr.out = nb;
                pr.out_cap = cap;
            }
            memcpy(pr.out + pr.out_len, buf, (size_t)r);
            pr.out_len += (size_t)r;
            fx_->prog_recv = pr.out_len;
            fx_->prog_moves++;
            fx_meter_data();
        } else {
            /* The last 4 KB of what it says. */
            size_t n = (size_t)r;
            if (n >= sizeof(pr.err))
                n = sizeof(pr.err) - 1;
            if (pr.err_len + n >= sizeof(pr.err)) {
                size_t drop = pr.err_len + n - (sizeof(pr.err) - 1);
                memmove(pr.err, pr.err + drop, pr.err_len - drop);
                pr.err_len -= drop;
            }
            memcpy(pr.err + pr.err_len, buf + r - n, n);
            pr.err_len += n;
            pr.err[pr.err_len] = 0;
        }
    }
    if (pr.out_fd < 0 && pr.err_fd < 0)
        fx_proc_poll();
}

/* Both its outputs are closed: wait for it, then take its picture. */
void App::fx_proc_poll()
{
    FxProc& pr = fx_->proc;
    pr.poll = 0;
    if (!fx_->running)
        return;
    int st = 0;
    pid_t r = waitpid(pr.pid, &st, WNOHANG);
    if (r == 0) {
        pr.poll = XtAppAddTimeOut(XtWidgetToApplicationContext(top_), 50, fx_poll_cb, this);
        return;
    }
    close_input(&pr.in_fd, &pr.in_id);
    fx_->running = false;
    fx_meter_end();
    FxRun* run = fx_->run;
    fx_->run = 0;
    bool preview = fx_->run_preview;
    int which = fx_->run_which;
    const Effect* e = fx_effect(which);
    char err[400], line[200];
    FxImage out;
    bool ok = r == pr.pid && WIFEXITED(st) && WEXITSTATUS(st) == 0;
    if (!ok) {
        last_line(pr.err, line, sizeof(line));
        if (r == pr.pid && WIFEXITED(st) && WEXITSTATUS(st) == 127 && !line[0])
            snprintf(err, sizeof(err), "%s: the command was not found",
                     e ? e->name() : "Effect");
        else
            snprintf(err, sizeof(err), "%s failed%s%s", e ? e->name() : "Effect",
                     line[0] ? ": " : "", line[0] ? line : "");
    } else if (!ext_decode(pr.out, pr.out_len, &out, line, sizeof(line))) {
        ok = false;
        snprintf(err, sizeof(err), "%s: its output: %s", e ? e->name() : "Effect", line);
    }
    free(pr.out);
    free(pr.data);
    pr.out = pr.data = 0;
    Picture& p = *fx_->run_pic;
    if (!ok || &p != &docs_[doc_]->page().pic) {
        delete run;
        if (!ok) {
            if (preview)
                fx_failed(err, true);
            else
                error(err);
        }
        message("");
        return;
    }
    Rect dirty;
    unsigned before = p.undo.top();
    bool resized = out.w != run->in_rect.w || out.h != run->in_rect.h;
    if (!run->commit(p, out, resized, e ? e->anchor() : FXA_TOP_LEFT, fx_->dither,
                     e ? e->name() : "Effect", &dirty, err, sizeof(err))) {
        delete run;
        fx_failed(err, preview);
        return;
    }
    delete run;
    fx_applied(which, fx_->run_v, preview, p, before, dirty);
}

/* The program stopped, and forgotten. */
void App::fx_stop()
{
    if (fx_->in_builtin) {
        fx_->prog_stop = true;
        return;
    }
    if (!fx_->running)
        return;
    fx_meter_end();
    FxProc& pr = fx_->proc;
    kill(-pr.pid, SIGTERM);
    kill(pr.pid, SIGTERM);
    close_input(&pr.in_fd, &pr.in_id);
    close_input(&pr.out_fd, &pr.out_id);
    close_input(&pr.err_fd, &pr.err_id);
    if (pr.poll)
        XtRemoveTimeOut(pr.poll);
    pr.poll = 0;
    /* A moment to go, then SIGKILL: never a zombie left. */
    int st;
    for (int i = 0; i < 20 && waitpid(pr.pid, &st, WNOHANG) == 0; i++)
        usleep(10000);
    if (waitpid(pr.pid, &st, WNOHANG) == 0) {
        kill(-pr.pid, SIGKILL);
        kill(pr.pid, SIGKILL);
        waitpid(pr.pid, &st, 0);
    }
    free(pr.out);
    free(pr.data);
    pr.out = pr.data = 0;
    delete fx_->run;
    fx_->run = 0;
    fx_->running = false;
}

void App::fx_stop_preview_run()
{
    if (fx_->running && fx_->run_preview)
        fx_stop();
}

/* ---- the progress dialog ------------------------------------------------------------- */

void App::fx_meter_begin(const char* title, bool external)
{
    fx_->prog_external = external;
    fx_->prog_shown = false;
    fx_->prog_stop = false;
    fx_->prog_t0 = now_secs();
    fx_->prog_drawn = 0;
    fx_->prog_done = 0;
    fx_->prog_sent = fx_->prog_total = fx_->prog_recv = 0;
    fx_->prog_moves = 0;
    snprintf(fx_->prog_title, sizeof(fx_->prog_title), "%s", title);
    if (fx_->prog_timer)
        XtRemoveTimeOut(fx_->prog_timer);
    /* A program's run is watched by a timer (for the time it takes); a
     * built-in effect calls fx_meter_step as it goes. */
    fx_->prog_timer = external ? XtAppAddTimeOut(XtWidgetToApplicationContext(top_), 300,
                                                 prog_timer_cb, this)
                               : 0;
}

void App::fx_meter_show()
{
    if (!fx_->prog) {
        Arg a[2];
        XtSetArg(a[0], XmNautoUnmanage, False);
        XtSetArg(a[1], XmNdialogStyle, XmDIALOG_FULL_APPLICATION_MODAL);
        fx_->prog = XmCreateWorkingDialog(top_, (char*)"progress", a, 2);
        XtUnmanageChild(XtNameToWidget(fx_->prog, "OK"));
        XtUnmanageChild(XtNameToWidget(fx_->prog, "Help"));
        XmString st = xms("Stop");
        XtVaSetValues(fx_->prog, XmNcancelLabelString, st, (char*)0);
        XmStringFree(st);
        XtAddCallback(fx_->prog, XmNcancelCallback, prog_stop_cb, this);
        XtVaSetValues(XtParent(fx_->prog), XmNtitle, "ttrp: Effect", XmNdeleteResponse,
                      XmDO_NOTHING, (char*)0);
        fx_->prog_bar = XtVaCreateManagedWidget("bar", xmDrawingAreaWidgetClass, fx_->prog,
                                                XmNwidth, 360, XmNheight, 18,
                                                XmNresizePolicy, XmRESIZE_NONE, (char*)0);
        XtAddCallback(fx_->prog_bar, XmNexposeCallback, prog_expose_cb, this);
    }
    fx_->prog_shown = true;
    fx_->prog_drawn = 0;
    fx_->prog_text[0] = 0;
    fx_meter_text();
    XtManageChild(fx_->prog);
    XmUpdateDisplay(fx_->prog);
}

/* The words over the bar. */
void App::fx_meter_text()
{
    char m[300], a[32], b[32], c[32];
    int secs = (int)(now_secs() - fx_->prog_t0);
    if (!fx_->prog_external) {
        snprintf(m, sizeof(m), "%s: %d%%", fx_->prog_title, (int)(fx_->prog_done * 100));
    } else if (fx_->prog_sent < fx_->prog_total) {
        size_text(fx_->prog_sent, a);
        size_text(fx_->prog_total, b);
        snprintf(m, sizeof(m), "%s: sending the picture, %s of %s (%d s)", fx_->prog_title, a,
                 b, secs);
    } else {
        size_text(fx_->prog_recv, c);
        snprintf(m, sizeof(m), fx_->prog_recv ? "%s: receiving, %s so far (%d s)"
                                              : "%s: working, nothing back yet%s (%d s)",
                 fx_->prog_title, fx_->prog_recv ? c : "", secs);
    }
    if (strcmp(m, fx_->prog_text) == 0)
        return;
    double t = now_secs();
    if (t - fx_->prog_text_t < 0.2 && fx_->prog_text[0])
        return;
    fx_->prog_text_t = t;
    strcpy(fx_->prog_text, m);
    XmString s = xms(m);
    XtVaSetValues(fx_->prog, XmNmessageString, s, (char*)0);
    XmStringFree(s);
    XmUpdateDisplay(fx_->prog);
}

void App::fx_meter_draw()
{
    if (!fx_->prog_shown || !XtIsRealized(fx_->prog_bar))
        return;
    Display* dpy = XtDisplay(fx_->prog_bar);
    Window w = XtWindow(fx_->prog_bar);
    Dimension ww = 0, wh = 0;
    ::Pixel fg = 0, bg = 0;
    XtVaGetValues(fx_->prog_bar, XmNwidth, &ww, XmNheight, &wh, XmNforeground, &fg,
                  XmNbackground, &bg, (char*)0);
    if (!fx_->prog_gc)
        fx_->prog_gc = XCreateGC(dpy, w, 0, 0);
    GC gc = fx_->prog_gc;
    int iw = (int)ww - 4, ih = (int)wh - 4;
    XSetForeground(dpy, gc, bg);
    XFillRectangle(dpy, w, gc, 0, 0, ww, wh);
    XSetForeground(dpy, gc, fg);
    XDrawRectangle(dpy, w, gc, 0, 0, ww - 1, wh - 1);
    if (iw <= 0 || ih <= 0)
        return;
    if (!fx_->prog_external) {
        XFillRectangle(dpy, w, gc, 2, 2, (unsigned)(iw * fx_->prog_done), (unsigned)ih);
    } else if (fx_->prog_sent < fx_->prog_total || !fx_->prog_total) {
        double f = fx_->prog_total ? (double)fx_->prog_sent / fx_->prog_total : 0;
        XFillRectangle(dpy, w, gc, 2, 2, (unsigned)(iw * f), (unsigned)ih);
    } else {
        /* Data coming back: a block a fifth of the bar, a step on with
         * each read, back and forth. */
        int bw = iw / 5, room = iw - bw, steps = 16;
        int k = fx_->prog_moves % (2 * steps);
        int at = (k < steps ? k : 2 * steps - k) * room / steps;
        if (fx_->prog_recv)
            XFillRectangle(dpy, w, gc, 2 + at, 2, (unsigned)bw, (unsigned)ih);
        else
            XDrawRectangle(dpy, w, gc, 2, 2, (unsigned)(bw - 1), (unsigned)(ih - 1));
    }
    XFlush(dpy);
}

/* A built-in effect's step: shown after 0.3 s, then drawn and the
 * window's events handled every 50 ms. */
bool App::fx_meter_step(double done)
{
    fx_->prog_done = done < 0 ? 0 : done > 1 ? 1 : done;
    double t = now_secs();
    if (t - fx_->prog_drawn < 0.05)
        return !fx_->prog_stop;
    fx_->prog_drawn = t;
    /* The window's events, first of all the ones queued before: a
     * button's release must arrive before the dialog's grab, or a
     * scale clicked in the effect's dialog would go on repeating. While
     * the effect runs, fx_busy() keeps the rest from acting. */
    /* Not the timers: the effect may run from a scale's callback, whose
     * repeat timer would step it on and on. */
    XtAppContext app = XtWidgetToApplicationContext(top_);
    for (int i = 0; i < 200 && (XtAppPending(app) & XtIMXEvent); i++)
        XtAppProcessEvent(app, XtIMXEvent);
    if (!fx_->prog_shown && t - fx_->prog_t0 >= 0.3 && !fx_->prog_stop)
        fx_meter_show();
    if (fx_->prog_shown) {
        fx_meter_text();
        fx_meter_draw();
    }
    return !fx_->prog_stop;
}

/* A program's data moved: drawn again, at most every 50 ms. */
void App::fx_meter_data()
{
    double t = now_secs();
    if (!fx_->prog_shown || t - fx_->prog_drawn < 0.05)
        return;
    fx_->prog_drawn = t;
    fx_meter_text();
    fx_meter_draw();
}

/* A program's timer: the dialog after 0.3 s, the time every half second. */
void App::fx_meter_tick()
{
    fx_->prog_timer = 0;
    if (!fx_->running)
        return;
    if (!fx_->prog_shown)
        fx_meter_show();
    fx_meter_text();
    fx_meter_draw();
    fx_->prog_timer = XtAppAddTimeOut(XtWidgetToApplicationContext(top_), 500, prog_timer_cb,
                                      this);
}

void App::fx_meter_stop()
{
    if (fx_->in_builtin) {
        fx_->prog_stop = true;
        return;
    }
    bool preview = fx_->run_preview;
    fx_stop();
    if (preview)
        fx_failed("Stopped", true);
    else
        message("Stopped");
}

void App::fx_meter_end()
{
    if (fx_->prog_timer)
        XtRemoveTimeOut(fx_->prog_timer);
    fx_->prog_timer = 0;
    if (fx_->prog_shown && fx_->prog)
        XtUnmanageChild(fx_->prog);
    fx_->prog_shown = false;
}

/* ---- the effect files' editor ---------------------------------------------------------- */

void App::fx_edit()
{
    if (!fx_->edit) {
        Arg a[2];
        XtSetArg(a[0], XmNautoUnmanage, False);
        Widget dlg = XmCreateTemplateDialog(top_, (char*)"effects", a, 1);
        fx_->edit = dlg;
        XtVaSetValues(XtParent(dlg), XmNtitle, "ttrp: External Effects", (char*)0);
        Widget form = XtVaCreateManagedWidget("work", xmFormWidgetClass, dlg, (char*)0);
        Arg la[4];
        int n = 0;
        XtSetArg(la[n], XmNvisibleItemCount, 18), n++;
        XtSetArg(la[n], XmNselectionPolicy, XmBROWSE_SELECT), n++;
        XtSetArg(la[n], XmNwidth, 220), n++;
        fx_->edit_list = XmCreateScrolledList(form, (char*)"files", la, (Cardinal)n);
        XtVaSetValues(XtParent(fx_->edit_list), XmNtopAttachment, XmATTACH_FORM,
                      XmNleftAttachment, XmATTACH_FORM, XmNbottomAttachment, XmATTACH_FORM,
                      (char*)0);
        XtAddCallback(fx_->edit_list, XmNbrowseSelectionCallback, edit_list_cb, 0);
        XtManageChild(fx_->edit_list);
        XmString blank = xms(" ");
        fx_->edit_msg = XtVaCreateManagedWidget("message", xmLabelWidgetClass, form,
                                                XmNlabelString, blank, XmNrecomputeSize, False,
                                                XmNalignment, XmALIGNMENT_BEGINNING,
                                                XmNbottomAttachment, XmATTACH_FORM,
                                                XmNleftAttachment, XmATTACH_WIDGET,
                                                XmNleftWidget, XtParent(fx_->edit_list),
                                                XmNleftOffset, 8, XmNrightAttachment,
                                                XmATTACH_FORM, (char*)0);
        XmStringFree(blank);
        Arg ta[5];
        n = 0;
        XtSetArg(ta[n], XmNeditMode, XmMULTI_LINE_EDIT), n++;
        XtSetArg(ta[n], XmNrows, 18), n++;
        XtSetArg(ta[n], XmNcolumns, 64), n++;
        fx_->edit_text = XmCreateScrolledText(form, (char*)"text", ta, (Cardinal)n);
        XtVaSetValues(XtParent(fx_->edit_text), XmNtopAttachment, XmATTACH_FORM,
                      XmNleftAttachment, XmATTACH_WIDGET, XmNleftWidget,
                      XtParent(fx_->edit_list), XmNleftOffset, 8, XmNrightAttachment,
                      XmATTACH_FORM, XmNbottomAttachment, XmATTACH_WIDGET, XmNbottomWidget,
                      fx_->edit_msg, XmNbottomOffset, 4, (char*)0);
        XtManageChild(fx_->edit_text);
        static const char* const k_b[5] = { "New", "Save", "Delete", "Try", "Close" };
        for (int i = 0; i < 5; i++) {
            Widget b = XtVaCreateManagedWidget(k_b[i], xmPushButtonWidgetClass, dlg, (char*)0);
            XtAddCallback(b, XmNactivateCallback, edit_cb, (XtPointer)(long)i);
            if (i == 4)
                XtVaSetValues(dlg, XmNcancelButton, b, (char*)0);
        }
    }
    fx_edit_fill(0);
    XtManageChild(fx_->edit);
}

/* The message under the editor: paths in the home directory as ~. */
static void edit_message(Widget w, const char* text)
{
    char buf[1600];
    const char* home = getenv("HOME");
    size_t hn = home ? strlen(home) : 0;
    size_t o = 0;
    for (const char* t = text; *t && o + 2 < sizeof(buf);) {
        if (hn > 1 && strncmp(t, home, hn) == 0 && (t[hn] == '/' || !t[hn])) {
            buf[o++] = '~';
            t += hn;
        } else {
            buf[o++] = *t++;
        }
    }
    buf[o] = 0;
    XmString s = xms(buf);
    XtVaSetValues(w, XmNlabelString, s, (char*)0);
    XmStringFree(s);
}

/* The list: every effect file, the user's first; select keeps path. */
void App::fx_edit_fill(const char* select)
{
    for (int i = 0; i < fx_->files.size(); i++)
        free(fx_->files[i]);
    fx_->files.clear();
    XmListDeleteAllItems(fx_->edit_list);
    const char* dirs[2] = { fx_->user_dir, fx_->sys_dir };
    int pick = -1;
    for (int d = 0; d < 2; d++) {
        if (!dirs[d])
            continue;
        DIR* dir = opendir(dirs[d]);
        if (!dir)
            continue;
        ttr::Vector<char*> names;
        struct dirent* de;
        while ((de = readdir(dir)) != 0) {
            size_t len = strlen(de->d_name);
            if (len < 8 || de->d_name[0] == '.' || strcmp(de->d_name + len - 7, ".effect"))
                continue;
            char* s = (char*)malloc(len + 1);
            strcpy(s, de->d_name);
            int at = names.size();
            names.push_back(s);
            while (at > 0 && strcmp(names[at - 1], s) > 0) {
                names[at] = names[at - 1];
                at--;
            }
            names[at] = s;
        }
        closedir(dir);
        for (int i = 0; i < names.size(); i++) {
            char path[1400], item[200];
            snprintf(path, sizeof(path), "%s/%s", dirs[d], names[i]);
            snprintf(item, sizeof(item), "%s%s", names[i], d == 0 ? "" : "  (ttrp's)");
            free(names[i]);
            char* p = (char*)malloc(strlen(path) + 1);
            strcpy(p, path);
            fx_->files.push_back(p);
            XmString xs = xms(item);
            XmListAddItemUnselected(fx_->edit_list, xs, 0);
            XmStringFree(xs);
            if (select && strcmp(select, path) == 0)
                pick = fx_->files.size() - 1;
        }
    }
    if (pick < 0 && fx_->files.size() && !select)
        pick = 0;
    if (pick >= 0) {
        XmListSelectPos(fx_->edit_list, pick + 1, False);
        fx_edit_select(pick);
    } else {
        fx_->edit_sel = -1;
        if (!select)
            XmTextSetString(fx_->edit_text, (char*)k_new_effect);
        char m[1200];
        snprintf(m, sizeof(m), "No effect files yet: Save puts this one in %s", fx_->user_dir);
        edit_message(fx_->edit_msg, m);
    }
}

void App::fx_edit_select(int i)
{
    if (i < 0 || i >= fx_->files.size())
        return;
    fx_->edit_sel = i;
    FILE* f = fopen(fx_->files[i], "rb");
    char* text = (char*)calloc(65537, 1);
    if (f && text) {
        size_t n = fread(text, 1, 65536, f);
        text[n] = 0;
    }
    if (f)
        fclose(f);
    XmTextSetString(fx_->edit_text, text ? text : (char*)"");
    ExtEffect e;
    char err[200], m[1400];
    if (!text || !e.parse(text, err, sizeof(err)))
        snprintf(m, sizeof(m), "Not shown in the menu: %s", text ? err : "out of memory");
    else if (!e.available)
        snprintf(m, sizeof(m), "Not shown in the menu: %s is not installed", e.needs);
    else if (strncmp(fx_->files[i], fx_->user_dir, strlen(fx_->user_dir)) != 0)
        snprintf(m, sizeof(m), "Comes with ttrp: Save keeps your copy in %s", fx_->user_dir);
    else
        snprintf(m, sizeof(m), "%s", fx_->files[i]);
    free(text);
    edit_message(fx_->edit_msg, m);
}

/* New 0, Save 1, Delete 2, Try 3, Close 4; 10: Delete confirmed. */
void App::fx_edit_button(int b)
{
    if (b == 4) {
        XtUnmanageChild(fx_->edit);
        return;
    }
    if (b == 0) {
        fx_->edit_sel = -1;
        XmListDeselectAllItems(fx_->edit_list);
        XmTextSetString(fx_->edit_text, (char*)k_new_effect);
        edit_message(fx_->edit_msg, "A new effect: Save names its file after it");
        return;
    }
    const char* sel = fx_->edit_sel >= 0 ? fx_->files[fx_->edit_sel] : 0;
    bool mine = sel && strncmp(sel, fx_->user_dir, strlen(fx_->user_dir)) == 0;
    if (b == 2 || b == 10) {
        if (!mine) {
            edit_message(fx_->edit_msg, sel ? "That one comes with ttrp: it cannot be deleted"
                                            : "Not saved yet");
            return;
        }
        if (b == 2) {
            if (!fx_->edit_ask) {
                fx_->edit_ask = XmCreateQuestionDialog(fx_->edit, (char*)"ask", 0, 0);
                XtUnmanageChild(XtNameToWidget(fx_->edit_ask, "Help"));
                XtAddCallback(fx_->edit_ask, XmNokCallback, edit_ask_cb, 0);
                XtAddCallback(fx_->edit_ask, XmNcancelCallback, edit_ask_cb, 0);
                XtVaSetValues(XtParent(fx_->edit_ask), XmNtitle, "ttrp", (char*)0);
            }
            char m[1200];
            const char* slash = strrchr(sel, '/');
            snprintf(m, sizeof(m), "Delete %s?", slash ? slash + 1 : sel);
            XmString s = xms(m);
            XtVaSetValues(fx_->edit_ask, XmNmessageString, s, (char*)0);
            XmStringFree(s);
            XtManageChild(fx_->edit_ask);
            return;
        }
        if (unlink(sel) != 0) {
            edit_message(fx_->edit_msg, strerror(errno));
            return;
        }
        fx_scan();
        fx_edit_fill(0);
        return;
    }
    char* text = XmTextGetString(fx_->edit_text);
    ExtEffect e;
    char err[200];
    if (!e.parse(text, err, sizeof(err))) {
        char m[300];
        snprintf(m, sizeof(m), "Not saved: %s", err);
        edit_message(fx_->edit_msg, m);
        XtFree(text);
        return;
    }
    if (b == 3) {
        /* Try: run it on the picture as it is in the editor. */
        fx_->cmd_fx.parse(text, err, sizeof(err));
        XtFree(text);
        fx_->have_cmd = false;
        XtUnmanageChild(fx_->edit);
        if (fx_->cmd_fx.n)
            fx_dialog(k_command);
        else
            fx_go(k_command, *fx_values(k_command), false);
        return;
    }
    char path[1400];
    if (mine) {
        snprintf(path, sizeof(path), "%s", sel);
    } else if (sel) {
        const char* slash = strrchr(sel, '/');
        snprintf(path, sizeof(path), "%s/%s", fx_->user_dir, slash ? slash + 1 : sel);
    } else {
        /* A new one: its file after its name. */
        char base[80];
        int n = 0;
        for (const char* s = e.title; *s && n < 60; s++) {
            char c = *s;
            if (c >= 'A' && c <= 'Z')
                c = (char)(c - 'A' + 'a');
            if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'))
                base[n++] = c;
            else if (n && base[n - 1] != '-')
                base[n++] = '-';
        }
        while (n && base[n - 1] == '-')
            n--;
        base[n] = 0;
        if (!n)
            strcpy(base, "effect");
        struct stat st;
        snprintf(path, sizeof(path), "%s/%s.effect", fx_->user_dir, base);
        for (int k = 2; stat(path, &st) == 0 && k < 100; k++)
            snprintf(path, sizeof(path), "%s/%s-%d.effect", fx_->user_dir, base, k);
    }
    ttr::make_parent_dirs(path);
    size_t len = strlen(text);
    char err2[200];
    bool ok = write_file(path, (const unsigned char*)text, len, err2, sizeof(err2));
    XtFree(text);
    if (!ok) {
        edit_message(fx_->edit_msg, err2);
        return;
    }
    fx_scan();
    fx_edit_fill(path);
    char m[1500];
    snprintf(m, sizeof(m), "Saved %s%s", path,
             e.available ? "" : " (not in the menu: what it needs is not installed)");
    edit_message(fx_->edit_msg, m);
}

} /* namespace ttrp */
