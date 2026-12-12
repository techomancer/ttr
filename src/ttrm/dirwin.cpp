#include "dirwin.h"
#include "look.h"

#include "../../tf/ops.h"
#include "../../tf/tf.h"
#include "../../th/motif.h"
#include "../../th/scheme.h"
#include "../../tv/diff.h"
#include "../../tw/grid_widget.h"
#include "../../tx/appicon.h"
#include "../core/settings.h"

/* data/icons/ttrm.svg, made into a header by the Makefile. */
#include "icon_ttrm.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>
#include <X11/keysym.h>
#include <Xm/Form.h>
#include <Xm/Label.h>
#include <Xm/MessageB.h>
#include <Xm/Protocols.h>
#include <Xm/ScrollBar.h>
#include <Xm/ToggleB.h>

namespace ttrm {

namespace {

enum {
    D_OPEN = 1000,
    D_RECOMPARE,
    D_CANCEL,
    D_QUIT,
    D_COPY_RIGHT,
    D_COPY_LEFT,
    D_DELETE_LEFT,
    D_DELETE_RIGHT,
    D_NEXT_DIFF,
    D_PREV_DIFF,
    D_EXPAND_ALL,
    D_COLLAPSE_ALL,
    D_DIFFS_ONLY,
    D_SHOW_SAME,
    D_SHOW_DIFFERS,
    D_SHOW_LEFT,
    D_SHOW_RIGHT,
    D_QUICK,
    D_CONTENT,
    D_TEXT,
    D_SPACE_NONE,
    D_SPACE_TRAILING,
    D_SPACE_CHANGE,
    D_SPACE_ALL,
    D_IGNORE_CASE,
    D_IGNORE_BLANK,
    D_LINKS,
    D_SORT_CASE,
    D_EXCLUDE,
    D_SETTINGS,
    D_ABOUT
};

/* Column widths in cells, each with its separator and a space; the
 * name gets the rest. */
const int k_size_w = 16;
const int k_date_w = 18;
const int k_status_w = 24;
const int k_min_name = 16;
const int k_indent = 2;
/* Two clicks this close (ms) on one row are a double click. */
const unsigned long k_double_click = 400;
/* How often the rows follow the comparison while it runs. */
const unsigned long k_tick_ms = 100;

double now_s()
{
    struct timeval tv;
    gettimeofday(&tv, 0);
    return tv.tv_sec + tv.tv_usec / 1e6;
}

tw::CellStyle style(uint32_t fg, uint32_t bg)
{
    tw::CellStyle s;
    s.fg = fg;
    s.bg = bg;
    s.deco = fg;
    s.flags = 0;
    return s;
}

/* The next code point of UTF-8 text (bad bytes as themselves). */
uint32_t next_cp(const char** p)
{
    const unsigned char* s = (const unsigned char*)*p;
    uint32_t c = *s;
    int n = c < 0x80 ? 0 : (c & 0xe0) == 0xc0 ? 1 : (c & 0xf0) == 0xe0 ? 2 : (c & 0xf8) == 0xf0 ? 3 : 0;
    if (n) {
        uint32_t v = c & (0x3f >> n);
        for (int i = 1; i <= n; i++) {
            if ((s[i] & 0xc0) != 0x80) {
                n = 0;
                v = c;
                break;
            }
            v = (v << 6) | (s[i] & 0x3f);
        }
        c = v;
    }
    *p = (const char*)(s + 1 + n);
    return c;
}

int cp_count(const char* s)
{
    int n = 0;
    while (*s) {
        next_cp(&s);
        n++;
    }
    return n;
}

/* 1234567 as "1,234,567". */
void grouped(uint64_t v, char* out, size_t cap)
{
    char digits[32];
    int n = 0;
    do {
        digits[n++] = (char)('0' + (int)(v % 10));
        v /= 10;
    } while (v && n < 30);
    size_t o = 0;
    for (int i = n - 1; i >= 0 && o + 2 < cap; i--) {
        out[o++] = digits[i];
        if (i > 0 && i % 3 == 0)
            out[o++] = ',';
    }
    out[o] = 0;
}

void grouped_l(long v, char* out, size_t cap)
{
    grouped((uint64_t)(v < 0 ? 0 : v), out, cap);
}

void dir_input_cb(Widget w, XtPointer, XtPointer call)
{
    DirWin* d = (DirWin*)Win::of(w);
    if (d)
        d->key((TwGridCallbackStruct*)call);
}

void dir_pointer_cb(Widget w, XtPointer, XtPointer call)
{
    DirWin* d = (DirWin*)Win::of(w);
    if (d)
        d->pointer((TwGridCallbackStruct*)call);
}

void dir_resize_cb(Widget w, XtPointer, XtPointer call)
{
    DirWin* d = (DirWin*)Win::of(w);
    TwGridCallbackStruct* cb = (TwGridCallbackStruct*)call;
    if (d)
        d->resized(cb->cols, cb->rows);
}

void dir_focus_cb(Widget w, XtPointer, XtPointer call)
{
    DirWin* d = (DirWin*)Win::of(w);
    if (d)
        d->focused(((TwGridCallbackStruct*)call)->reason == TW_CR_FOCUS_IN);
}

void dir_scroll_cb(Widget w, XtPointer, XtPointer call)
{
    DirWin* d = (DirWin*)Win::of(w);
    if (d)
        d->scrolled(((XmScrollBarCallbackStruct*)call)->value);
}

void dir_close_cb(Widget w, XtPointer, XtPointer)
{
    DirWin* d = (DirWin*)Win::of(w);
    if (d)
        d->command(D_QUIT);
}

void dir_pipe_cb(XtPointer d, int*, XtInputId*)
{
    ((DirWin*)d)->message();
}

void dir_tick_cb(XtPointer d, XtIntervalId*)
{
    ((DirWin*)d)->tick();
}

void dir_reap_cb(XtPointer d, XtIntervalId*)
{
    ((DirWin*)d)->reap();
}

void flag_cb(Widget, XtPointer data, XtPointer)
{
    *(int*)data = 1;
}

} /* namespace */

DirWin::DirWin(Widget top, const AppOptions& o, const DirOptions& d, const DirViewOptions& v)
    : Win(top), form_(0), bar_(0), grid_(0), scroll_(0), status_(0), t_case_(0),
      t_blank_(0), t_links_(0), t_sort_(0), opt_(o), dopt_(d), vopt_(v), dc_(0), input_(0),
      tick_(0), structure_(true), changed_(true), rows_(0), depth_(0), nrows_(0),
      cap_rows_(0), sel_(-1), top_(0), cols_(80), grid_rows_(24), dirty_(true),
      focused_(false), last_click_(0), last_click_row_(-1), reopen_(0), nreopen_(0),
      opened_(0), nopened_(0), cap_opened_(0), dying_(0), ndying_(0)
{
    pipe_[0] = pipe_[1] = -1;
    if (pipe(pipe_) == 0) {
        fcntl(pipe_[0], F_SETFD, FD_CLOEXEC);
        fcntl(pipe_[1], F_SETFD, FD_CLOEXEC);
        fcntl(pipe_[0], F_SETFL, O_NONBLOCK);
        input_ = XtAppAddInput(XtWidgetToApplicationContext(shell_), pipe_[0],
                               (XtPointer)XtInputReadMask, dir_pipe_cb, (XtPointer)this);
    }
    build();
    apply_colors();
    Atom wm_delete = XInternAtom(XtDisplay(shell_), "WM_DELETE_WINDOW", False);
    XmAddWMProtocolCallback(shell_, wm_delete, dir_close_cb, 0);
    XtVaSetValues(shell_, XmNdeleteResponse, XmDO_NOTHING, (char*)0);
}

DirWin::~DirWin()
{
    delete dc_;
    free(rows_);
    free(depth_);
    delete[] reopen_;
    delete[] opened_;
    free(dying_);
}

/* ---- building ---- */

void DirWin::build()
{
    form_ = XtVaCreateManagedWidget("form", xmFormWidgetClass, shell_, (char*)0);
    make_menus();
    status_ = XtVaCreateManagedWidget("status", xmLabelWidgetClass, form_,
                                      XmNalignment, XmALIGNMENT_BEGINNING,
                                      XmNleftAttachment, XmATTACH_FORM,
                                      XmNrightAttachment, XmATTACH_FORM,
                                      XmNbottomAttachment, XmATTACH_FORM, (char*)0);
    set_label(status_, " ");
    XtVaSetValues(form_, XmNfractionBase, 1000, (char*)0);
    for (int s = 0; s < 2; s++) {
        hdr_[s] = XtVaCreateManagedWidget(s == 0 ? "leftHeader" : "rightHeader",
                                          xmLabelWidgetClass, form_,
                                          XmNalignment, XmALIGNMENT_BEGINNING,
                                          XmNtopAttachment, XmATTACH_WIDGET, XmNtopWidget, bar_,
                                          (char*)0);
        set_label(hdr_[s], " ");
    }
    XtVaSetValues(hdr_[0], XmNleftAttachment, XmATTACH_FORM,
                  XmNrightAttachment, XmATTACH_POSITION, XmNrightPosition, 500, (char*)0);
    XtVaSetValues(hdr_[1], XmNleftAttachment, XmATTACH_POSITION, XmNleftPosition, 500,
                  XmNrightAttachment, XmATTACH_FORM, (char*)0);
    scroll_ = XtVaCreateManagedWidget("scrollBar", xmScrollBarWidgetClass, form_,
                                      XmNorientation, XmVERTICAL,
                                      XmNtraversalOn, False,
                                      XmNtopAttachment, XmATTACH_WIDGET, XmNtopWidget, hdr_[0],
                                      XmNbottomAttachment, XmATTACH_WIDGET,
                                      XmNbottomWidget, status_,
                                      XmNrightAttachment, XmATTACH_FORM,
                                      XmNminimum, 0, XmNmaximum, 1, XmNsliderSize, 1, (char*)0);
    XtAddCallback(scroll_, XmNvalueChangedCallback, dir_scroll_cb, 0);
    XtAddCallback(scroll_, XmNdragCallback, dir_scroll_cb, 0);
    Arg args[20];
    Cardinal n = 0;
    XtSetArg(args[n], TwNfont, look().grid_font()); n++;
    if (opt_.fallback_fonts) {
        XtSetArg(args[n], TwNfallbackFonts, opt_.fallback_fonts); n++;
    }
    XtSetArg(args[n], TwNsource, (tw::Source*)this); n++;
    if (opt_.renderer && *opt_.renderer) {
        XtSetArg(args[n], TwNrenderer, opt_.renderer); n++;
    }
    XtSetArg(args[n], TwNtextRendering, look().text_rendering.c_str()); n++;
    XtSetArg(args[n], TwNcolumns, 130); n++;
    XtSetArg(args[n], TwNrows, 36); n++;
    XtSetArg(args[n], XmNtopAttachment, XmATTACH_WIDGET); n++;
    XtSetArg(args[n], XmNtopWidget, hdr_[0]); n++;
    XtSetArg(args[n], XmNbottomAttachment, XmATTACH_WIDGET); n++;
    XtSetArg(args[n], XmNbottomWidget, status_); n++;
    XtSetArg(args[n], XmNleftAttachment, XmATTACH_FORM); n++;
    XtSetArg(args[n], XmNrightAttachment, XmATTACH_WIDGET); n++;
    XtSetArg(args[n], XmNrightWidget, scroll_); n++;
    grid_ = TwCreateGrid(form_, "list", args, n);
    XtAddCallback(grid_, TwNinputCallback, dir_input_cb, 0);
    XtAddCallback(grid_, TwNpointerCallback, dir_pointer_cb, 0);
    XtAddCallback(grid_, TwNresizeCallback, dir_resize_cb, 0);
    XtAddCallback(grid_, TwNfocusCallback, dir_focus_cb, 0);
    XtManageChild(grid_);
    XtVaSetValues(form_, XmNinitialFocus, grid_, (char*)0);
}

void DirWin::make_menus()
{
    static const char* const titles[] = { "File", "Edit", "View", "Options", "Help" };
    Widget menus[5];
    bar_ = menu_bar(form_, titles, "FEVOH", 5, menus);
    Widget m = menus[0];
    menu_item(m, "Open", 'O', "Enter", D_OPEN);
    separator(m);
    menu_item(m, "Compare Again", 'A', "F5", D_RECOMPARE);
    menu_item(m, "Stop Comparing", 't', "Esc", D_CANCEL);
    separator(m);
    menu_item(m, "Exit", 'x', "Ctrl+Q", D_QUIT);
    m = menus[1];
    menu_item(m, "Copy to Right", 'R', "Alt+Right", D_COPY_RIGHT);
    menu_item(m, "Copy to Left", 'L', "Alt+Left", D_COPY_LEFT);
    separator(m);
    menu_item(m, "Delete Left...", 'D', 0, D_DELETE_LEFT);
    menu_item(m, "Delete Right...", 'e', 0, D_DELETE_RIGHT);
    m = menus[2];
    menu_item(m, "Next Difference", 'N', "Alt+Down", D_NEXT_DIFF);
    menu_item(m, "Previous Difference", 'P', "Alt+Up", D_PREV_DIFF);
    separator(m);
    menu_item(m, "Expand All", 'E', "*", D_EXPAND_ALL);
    menu_item(m, "Collapse All", 'C', 0, D_COLLAPSE_ALL);
    separator(m);
    menu_item(m, "Differences Only", 'D', "Ctrl+D", D_DIFFS_ONLY);
    t_show_[ST_SAME] = toggle_item(m, "Show Identical", 'I', false, D_SHOW_SAME);
    t_show_[ST_DIFFERS] = toggle_item(m, "Show Different", 'f', false, D_SHOW_DIFFERS);
    t_show_[ST_LEFT] = toggle_item(m, "Show Left Only", 'L', false, D_SHOW_LEFT);
    t_show_[ST_RIGHT] = toggle_item(m, "Show Right Only", 'R', false, D_SHOW_RIGHT);
    m = menus[3];
    t_method_[DM_QUICK] = toggle_item(m, "Compare Size and Date", 'S', true, D_QUICK);
    t_method_[DM_CONTENT] = toggle_item(m, "Compare Contents", 'C', true, D_CONTENT);
    t_method_[DM_TEXT] = toggle_item(m, "Compare as Text", 'T', true, D_TEXT);
    separator(m);
    t_sp_[0] = toggle_item(m, "Text: Compare All White Space", 'A', true, D_SPACE_NONE);
    t_sp_[1] = toggle_item(m, "Text: Ignore Trailing White Space", 'r', true, D_SPACE_TRAILING);
    t_sp_[2] = toggle_item(m, "Text: Ignore White Space Changes", 'W', true, D_SPACE_CHANGE);
    t_sp_[3] = toggle_item(m, "Text: Ignore All White Space", 'g', true, D_SPACE_ALL);
    t_case_ = toggle_item(m, "Text: Ignore Case", 'I', false, D_IGNORE_CASE);
    t_blank_ = toggle_item(m, "Text: Ignore Blank Lines", 'B', false, D_IGNORE_BLANK);
    separator(m);
    t_links_ = toggle_item(m, "Follow Symbolic Links", 'F', false, D_LINKS);
    t_sort_ = toggle_item(m, "Sort Names Ignoring Case", 'N', false, D_SORT_CASE);
    menu_item(m, "Exclude...", 'E', 0, D_EXCLUDE);
    separator(m);
    menu_item(m, "Settings...", 'e', 0, D_SETTINGS);
    m = menus[4];
    menu_item(m, "About ttrm", 'A', 0, D_ABOUT);
    sync_toggles();
}

void DirWin::sync_toggles()
{
    static const int shown[4] = { ST_SAME, ST_DIFFERS, ST_LEFT, ST_RIGHT };
    for (int i = 0; i < 4; i++)
        XmToggleButtonSetState(t_show_[shown[i]], vopt_.show[shown[i]], False);
    for (int i = 0; i < 3; i++)
        XmToggleButtonSetState(t_method_[i], dopt_.method == i, False);
    unsigned f = dopt_.flags;
    int sp = f & tv::IGNORE_ALL_SPACE ? 3 : f & tv::IGNORE_SPACE_CHANGE ? 2
           : f & tv::IGNORE_TRAILING_SPACE ? 1 : 0;
    for (int i = 0; i < 4; i++)
        XmToggleButtonSetState(t_sp_[i], i == sp, False);
    XmToggleButtonSetState(t_case_, (f & tv::IGNORE_CASE) != 0, False);
    XmToggleButtonSetState(t_blank_, (f & tv::IGNORE_BLANK_LINES) != 0, False);
    XmToggleButtonSetState(t_links_, dopt_.follow_links, False);
    XmToggleButtonSetState(t_sort_, dopt_.ignore_case, False);
}

void DirWin::apply_colors()
{
    th::Scheme sc;
    const char* name = look().scheme.c_str();
    th::find_scheme(*name ? name : "Light", &sc);
    colors_[C_TEXT] = sc.get(th::SC_FOREGROUND);
    colors_[C_TEXT_BG] = sc.get(th::SC_BACKGROUND);
    colors_[C_SEL] = sc.get(th::SC_SELECTION_FG);
    colors_[C_SEL_BG] = sc.get(th::SC_SELECTION_BG);
    colors_[C_HEAD] = sc.get(th::SC_GUTTER_FG);
    colors_[C_HEAD_BG] = sc.get(th::SC_GUTTER_BG);
    colors_[C_LINES] = sc.dark ? 0x505050 : 0xa0a0a0;
    colors_[C_DIM] = sc.dark ? 0x808080 : 0x909090;
    colors_[C_INACTIVE_BG] = sc.dark ? 0x404858 : 0xc4c8d0;   /* selected, no focus */
    /* The file view's colours for its kinds of difference. */
    tg::EditColors ec;
    tg::DiffColors dc;
    pane_colors(sc, &ec, &dc);
    colors_[C_CHANGED_BG] = dc.changed;
    colors_[C_ADDED_BG] = dc.added;
    colors_[C_REMOVED_BG] = dc.removed;
    colors_[C_ERROR] = sc.dark ? 0xff6060 : 0xc00000;
    damage();
}

/* Options > Settings: the font, the colours or the theme. */
void DirWin::look_changed()
{
    XtVaSetValues(grid_, TwNfont, look().grid_font(), TwNtextRendering,
                  look().text_rendering.c_str(), (char*)0);
    apply_colors();
}

void DirWin::realized()
{
    XmProcessTraversal(grid_, XmTRAVERSE_CURRENT);
}

/* ---- comparing ---- */

void DirWin::compare(const char* left, const char* right)
{
    root_[0] = left;
    root_[1] = right;
    char h[4200];
    snprintf(h, sizeof(h), " %.4000s", left);
    set_label(hdr_[0], h);
    snprintf(h, sizeof(h), " %.4000s", right);
    set_label(hdr_[1], h);
    start();
}

/* A new comparison of the two roots. What was open and selected stays
 * so, as the directories come in again. */
void DirWin::start()
{
    if (dc_) {
        int n = 0;
        for (int i = 1; i < dc_->nodes(); i++)
            if ((dc_->node(i).flags & (NF_OPEN | NF_DEAD)) == NF_OPEN)
                n++;
        delete[] reopen_;
        reopen_ = n ? new ttr::Str[n] : 0;
        nreopen_ = 0;
        for (int i = 1; i < dc_->nodes() && nreopen_ < n; i++)
            if ((dc_->node(i).flags & (NF_OPEN | NF_DEAD)) == NF_OPEN)
                reopen_[nreopen_++] = dc_->rel(i);
        int s = selected_node();
        reselect_ = s > 0 ? dc_->rel(s) : ttr::Str("");
        delete dc_;
        dc_ = 0;
    }
    if (pipe_[0] >= 0) {
        char buf[256];
        while (read(pipe_[0], buf, sizeof(buf)) > 0) {
        }
    }
    dc_ = new DirCompare(root_[0].c_str(), root_[1].c_str(), dopt_);
    if (!dc_->start(pipe_[1]))
        tell(shell_, "ttrm could not start its threads to compare the directories.");
    nrows_ = 0;
    sel_ = -1;
    top_ = 0;
    structure_ = changed_ = true;
    tick();
}

void DirWin::message()
{
    char buf[256];
    while (read(pipe_[0], buf, sizeof(buf)) > 0) {
    }
    if (!dc_)
        return;
    bool s = false;
    if (dc_->drain(&s)) {
        changed_ = true;
        if (s)
            structure_ = true;
        schedule_tick();
    }
}

void DirWin::schedule_tick()
{
    if (!tick_)
        tick_ = XtAppAddTimeOut(XtWidgetToApplicationContext(shell_), k_tick_ms, dir_tick_cb,
                                (XtPointer)this);
}

/* The rows follow the comparison, ten times a second at most. */
void DirWin::tick()
{
    tick_ = 0;
    if (!dc_)
        return;
    if (structure_ && nreopen_) {
        for (int i = 0; i < nreopen_;) {
            int n = dc_->find(reopen_[i].c_str());
            if (n >= 0) {
                dc_->set_open(n, true);
                reopen_[i] = reopen_[--nreopen_];
            } else {
                i++;
            }
        }
    }
    /* Statuses decide which rows are shown, unless all are. */
    bool all = vopt_.show[ST_SAME] && vopt_.show[ST_DIFFERS] && vopt_.show[ST_LEFT] &&
               vopt_.show[ST_RIGHT];
    if (structure_ || (changed_ && !all))
        rebuild();
    if (!reselect_.empty()) {
        int n = dc_->find(reselect_.c_str());
        if (n >= 0) {
            select_node(n);
            reselect_ = "";
        }
    }
    structure_ = changed_ = false;
    update_status();
    urge_visible();
    damage();
}

/* The rows shown: the open directories' entries, depth first, without
 * those the filters hide. */
void DirWin::rebuild()
{
    int keep = selected_node();
    int old = sel_;
    nrows_ = 0;
    if (dc_->node(0).flags & NF_READ)
        walk(0, 0);
    sel_ = -1;
    for (int r = 0; r < nrows_ && keep > 0; r++)
        if (rows_[r] == keep) {
            sel_ = r;
            break;
        }
    /* Its row went (hidden, deleted): the one now in its place. */
    if (sel_ < 0 && nrows_)
        sel_ = old < 0 ? 0 : old < nrows_ ? old : nrows_ - 1;
    int vis = visible_rows();
    if (top_ > nrows_ - vis)
        top_ = nrows_ - vis;
    if (top_ < 0)
        top_ = 0;
    update_scrollbar();
}

static bool shown(const DirCompare& dc, const DirViewOptions& v, int i)
{
    int st = dc.status(i);
    if (st == ST_PENDING || st == ST_ERROR)
        return true;
    if (st == ST_DIFFERS && dc.is_dir(i))
        return v.show[ST_DIFFERS] || v.show[ST_LEFT] || v.show[ST_RIGHT];
    return v.show[st];
}

void DirWin::walk(int node, int depth)
{
    const Node& n = dc_->node(node);
    if (n.first < 0)
        return;
    int first = n.first, count = n.count;
    for (int c = first; c < first + count; c++) {
        const Node& k = dc_->node(c);
        if (k.flags & NF_DEAD)
            continue;
        if (!shown(*dc_, vopt_, c))
            continue;
        add_row(c, depth);
        if ((k.flags & NF_OPEN) && dc_->is_dir(c))
            walk(c, depth + 1 > 255 ? 255 : depth + 1);
    }
}

void DirWin::add_row(int node, int depth)
{
    if (nrows_ == cap_rows_) {
        int cap = cap_rows_ ? cap_rows_ * 2 : 1024;
        int* r = (int*)realloc(rows_, (size_t)cap * sizeof(int));
        if (!r)
            return;
        rows_ = r;
        unsigned char* d = (unsigned char*)realloc(depth_, (size_t)cap);
        if (!d)
            return;
        depth_ = d;
        cap_rows_ = cap;
    }
    rows_[nrows_] = node;
    depth_[nrows_] = (unsigned char)depth;
    nrows_++;
}

void DirWin::update_status()
{
    char m[600], a[32], b[32], c[32], d[32], e[32];
    long files = 0;
    for (int i = 0; i < ST_COUNT; i++)
        files += dc_->count(i);
    long pending = dc_->count(ST_PENDING);
    grouped_l(files, a, sizeof(a));
    if (dc_->outstanding() > 0) {
        grouped_l(dc_->dirs_read(), b, sizeof(b));
        grouped_l(files - pending, c, sizeof(c));
        snprintf(m, sizeof(m), " Comparing: %s folders read, %s of %s files compared...", b, c, a);
    } else {
        grouped_l(dc_->count(ST_DIFFERS), b, sizeof(b));
        grouped_l(dc_->count(ST_LEFT), c, sizeof(c));
        grouped_l(dc_->count(ST_RIGHT), d, sizeof(d));
        grouped_l(dc_->count(ST_ERROR), e, sizeof(e));
        static const char* const how[3] = { "size and date", "contents", "text" };
        int k = snprintf(m, sizeof(m), " %s%s files: %s differ, %s left only, %s right only",
                         dc_->cancelled() ? "Stopped. " : "", a, b, c, d);
        if (dc_->count(ST_ERROR) && k > 0 && k < (int)sizeof(m))
            k += snprintf(m + k, sizeof(m) - (size_t)k, ", %s errors", e);
        if (pending && k > 0 && k < (int)sizeof(m)) {
            grouped_l(pending, e, sizeof(e));
            k += snprintf(m + k, sizeof(m) - (size_t)k, ", %s not compared", e);
        }
        if (k > 0 && k < (int)sizeof(m))
            snprintf(m + k, sizeof(m) - (size_t)k, ".  By %s%s", how[dopt_.method % 3],
                     dc_->seconds() > 0 ? "," : ".");
        k = (int)strlen(m);
        if (dc_->seconds() > 0 && k < (int)sizeof(m))
            snprintf(m + k, sizeof(m) - (size_t)k, " %.2f s.", dc_->seconds());
    }
    set_label(status_, m);
}

/* The files on screen are compared before the others. */
void DirWin::urge_visible()
{
    int vis = visible_rows();
    for (int r = top_; r < top_ + vis && r < nrows_; r++)
        if (!dc_->is_dir(rows_[r]) && dc_->status(rows_[r]) == ST_PENDING)
            dc_->urge(rows_[r]);
}

/* ---- the rows ---- */

void DirWin::damage()
{
    dirty_ = true;
    if (grid_)
        TwGridDamage(grid_);
}

int DirWin::visible_rows() const
{
    int v = grid_rows_ - 1;
    return v > 0 ? v : 1;
}

int DirWin::row_at(int y) const
{
    int r = y - 1;
    if (r < 0)
        return -1;
    r += top_;
    return r < nrows_ ? r : -1;
}

int DirWin::column_x(int c) const
{
    static const int w[6] = { 0, k_size_w, k_date_w, k_size_w, k_date_w, k_status_w };
    int name = cols_ - (2 * k_size_w + 2 * k_date_w + k_status_w);
    if (name < k_min_name)
        name = k_min_name;
    if (c == 0)
        return 0;
    int x = name;
    for (int i = 1; i < c; i++)
        x += w[i];
    return x;
}

int DirWin::selected_node() const
{
    return sel_ >= 0 && sel_ < nrows_ ? rows_[sel_] : -1;
}

void DirWin::update_scrollbar()
{
    if (!scroll_)
        return;
    int vis = visible_rows();
    int max = nrows_ > vis ? nrows_ : vis;
    if (max < 1)
        max = 1;
    int v = top_ > max - vis ? max - vis : top_;
    if (v < 0)
        v = 0;
    XtVaSetValues(scroll_, XmNmaximum, max, XmNsliderSize, vis, XmNvalue, v,
                  XmNpageIncrement, vis > 1 ? vis - 1 : 1, (char*)0);
}

void DirWin::make_visible(int r)
{
    int vis = visible_rows();
    if (r < top_)
        top_ = r;
    else if (r >= top_ + vis)
        top_ = r - vis + 1;
    if (top_ < 0)
        top_ = 0;
    update_scrollbar();
}

void DirWin::select_row(int r)
{
    if (r < 0 || r >= nrows_)
        return;
    sel_ = r;
    make_visible(r);
    urge_visible();
    damage();
}

/* Select a node, opening the directories above it. */
void DirWin::select_node(int node)
{
    bool opened = false;
    for (int p = dc_->node(node).parent; p > 0; p = dc_->node(p).parent)
        if (!(dc_->node(p).flags & NF_OPEN)) {
            dc_->set_open(p, true);
            opened = true;
        }
    if (opened)
        rebuild();
    for (int r = 0; r < nrows_; r++)
        if (rows_[r] == node) {
            select_row(r);
            return;
        }
}

void DirWin::toggle(int r)
{
    if (r < 0 || r >= nrows_ || !dc_->is_dir(rows_[r]))
        return;
    int n = rows_[r];
    dc_->set_open(n, !(dc_->node(n).flags & NF_OPEN));
    sel_ = r;
    rebuild();
    urge_visible();
    damage();
}

void DirWin::open_all(int node, bool on)
{
    const Node& n = dc_->node(node);
    if (node > 0 && dc_->is_dir(node))
        dc_->set_open(node, on);
    if (n.first < 0)
        return;
    int first = n.first, count = n.count;
    for (int c = first; c < first + count; c++)
        if (dc_->is_dir(c) && !(dc_->node(c).flags & NF_DEAD))
            open_all(c, on);
}

void DirWin::activate(int r)
{
    if (r < 0 || r >= nrows_)
        return;
    if (dc_->is_dir(rows_[r]))
        toggle(r);
    else
        open_pair(rows_[r]);
}

/* ---- going from difference to difference ---- */

/* A row that is a difference in itself: a file that differs or is on
 * one side, a directory on one side, or one that is a file on the other. */
bool DirWin::is_difference(int i) const
{
    int st = dc_->status(i);
    if (st == ST_SAME || st == ST_PENDING)
        return false;
    if (!dc_->is_dir(i))
        return true;
    const Node& n = dc_->node(i);
    return st != ST_DIFFERS || (n.flags & NF_MISMATCH);
}

/* The node after i, depth first; the inside of a difference that is a
 * whole directory is skipped. */
int DirWin::next_node(int i) const
{
    const Node& n = dc_->node(i);
    if ((i == 0 || !is_difference(i)) && n.first >= 0)
        for (int c = n.first; c < n.first + n.count; c++)
            if (!(dc_->node(c).flags & NF_DEAD))
                return c;
    while (i > 0) {
        int p = dc_->node(i).parent;
        const Node& pn = dc_->node(p);
        for (int c = i + 1; c < pn.first + pn.count; c++)
            if (!(dc_->node(c).flags & NF_DEAD))
                return c;
        i = p;
    }
    return -1;
}

int DirWin::prev_node(int i) const
{
    if (i <= 0)
        return -1;
    int p = dc_->node(i).parent;
    const Node& pn = dc_->node(p);
    int c = -1;
    for (int k = i - 1; k >= pn.first; k--)
        if (!(dc_->node(k).flags & NF_DEAD)) {
            c = k;
            break;
        }
    if (c < 0)
        return p > 0 ? p : -1;
    /* Down to its last entry. */
    for (;;) {
        const Node& n = dc_->node(c);
        if (is_difference(c) || n.first < 0)
            return c;
        int last = -1;
        for (int k = n.first + n.count - 1; k >= n.first; k--)
            if (!(dc_->node(k).flags & NF_DEAD)) {
                last = k;
                break;
            }
        if (last < 0)
            return c;
        c = last;
    }
}

void DirWin::go_difference(bool forward)
{
    int i = selected_node();
    if (i < 0)
        i = 0;
    for (;;) {
        i = forward ? next_node(i) : prev_node(i);
        if (i < 0)
            return;
        if (is_difference(i) && shown(*dc_, vopt_, i))
            break;
    }
    select_node(i);
}

/* ---- file windows ---- */

void DirWin::open_pair(int node)
{
    const Node& n = dc_->node(node);
    for (int s = 0; s < 2; s++)
        if (n.side[s].kind == EK_OTHER) {
            tell(shell_, "That is not a file that can be shown.");
            return;
        }
    ttr::Str rel = dc_->rel(node);
    for (int i = 0; i < nopened_; i++)
        if (strcmp(opened_[i].rel.c_str(), rel.c_str()) == 0) {
            XMapRaised(XtDisplay(opened_[i].shell), XtWindow(opened_[i].shell));
            return;
        }
    ttr::Str l = dc_->path(0, node), r = dc_->path(1, node);
    char title[600];
    snprintf(title, sizeof(title), "%.500s - ttrm", rel.c_str());
    Widget sh = XtVaAppCreateShell("ttrm", "TTRm", applicationShellWidgetClass, XtDisplay(shell_),
                                   XmNtitle, title, XmNiconName, "ttrm", (char*)0);
    App* a = new App(sh, opt_);
    a->set_host(this);
    fit_screen(sh);
    XtRealizeWidget(sh);
    tx::set_app_icon(sh, k_icon_ttrm);
    a->realized();
    a->compare(l.c_str(), r.c_str());
    if (nopened_ == cap_opened_) {
        int cap = cap_opened_ ? cap_opened_ * 2 : 8;
        Opened* v = new Opened[cap];
        for (int i = 0; i < nopened_; i++)
            v[i] = opened_[i];
        delete[] opened_;
        opened_ = v;
        cap_opened_ = cap;
    }
    opened_[nopened_].app = a;
    opened_[nopened_].shell = sh;
    opened_[nopened_].rel = rel;
    nopened_++;
}

void DirWin::file_saved(App* a, int side)
{
    (void)side;
    for (int i = 0; i < nopened_; i++)
        if (opened_[i].app == a) {
            int n = dc_ ? dc_->find(opened_[i].rel.c_str()) : -1;
            if (n > 0) {
                dc_->refresh(n);
                structure_ = true;
                schedule_tick();
            }
            return;
        }
}

/* Its window goes after this event (the App is still on the stack). */
void DirWin::file_closed(App* a)
{
    for (int i = 0; i < nopened_; i++)
        if (opened_[i].app == a) {
            opened_[i] = opened_[--nopened_];
            break;
        }
    App** v = (App**)realloc(dying_, (size_t)(ndying_ + 1) * sizeof(App*));
    if (!v)
        return;
    dying_ = v;
    dying_[ndying_++] = a;
    XtAppAddTimeOut(XtWidgetToApplicationContext(shell_), 0, dir_reap_cb, (XtPointer)this);
}

void DirWin::reap()
{
    while (ndying_ > 0) {
        App* a = dying_[--ndying_];
        Widget sh = a->shell();
        delete a;
        XtDestroyWidget(sh);
    }
}

/* ---- copy and delete ---- */

/* A tf job, step by step, with a dialog that shows how far it is and
 * can stop it. False if it was stopped. */
bool DirWin::run_job(tf::Job& job, const char* verb)
{
    Widget dlg = XmCreateWorkingDialog(shell_, (char*)"progress", 0, 0);
    XtVaSetValues(XtParent(dlg), XmNtitle, "ttrm", (char*)0);
    XtVaSetValues(dlg, XmNdialogStyle, XmDIALOG_FULL_APPLICATION_MODAL, (char*)0);
    XtUnmanageChild(XtNameToWidget(dlg, "OK"));
    XtUnmanageChild(XtNameToWidget(dlg, "Help"));
    XmString stop = XmStringCreateLocalized((char*)"Stop");
    XtVaSetValues(dlg, XmNcancelLabelString, stop, (char*)0);
    XmStringFree(stop);
    int cancel = 0;
    XtAddCallback(dlg, XmNcancelCallback, flag_cb, (XtPointer)&cancel);
    char m[700];
    snprintf(m, sizeof(m), "%s...", verb);
    XmString s = XmStringGenerate((XtPointer)m, 0, XmCHARSET_TEXT, 0);
    XtVaSetValues(dlg, XmNmessageString, s, (char*)0);
    XmStringFree(s);
    XtManageChild(dlg);
    XtAppContext ctx = XtWidgetToApplicationContext(shell_);
    double shown_at = 0;
    bool ok = true;
    for (;;) {
        tf::Job::State st = job.step(40);
        if (st == tf::Job::WORKING) {
            while (XtAppPending(ctx))
                XtAppProcessEvent(ctx, XtIMAll);
            if (cancel) {
                job.answer(tf::ANS_ABORT);
                ok = false;
                break;
            }
            double t = now_s();
            if (t - shown_at > 0.2) {
                shown_at = t;
                char a[32], b[32];
                grouped(job.bytes_done(), a, sizeof(a));
                grouped(job.bytes_total(), b, sizeof(b));
                const char* src = job.source();
                if (job.counting())
                    snprintf(m, sizeof(m), "%s...\n\n%d files found", verb, job.files_total());
                else
                    snprintf(m, sizeof(m), "%s %d of %d files, %s of %s bytes\n\n%.400s", verb,
                             job.files_done(), job.files_total(), a, b, src ? src : "");
                s = XmStringGenerate((XtPointer)m, 0, XmCHARSET_TEXT, 0);
                XtVaSetValues(dlg, XmNmessageString, s, (char*)0);
                XmStringFree(s);
            }
            continue;
        }
        if (st == tf::Job::ASK_OVERWRITE) {
            job.answer(tf::ANS_YES);
            continue;
        }
        if (st == tf::Job::ASK_ERROR) {
            const char* p = job.error() && job.target() && *job.target() ? job.target()
                                                                          : job.source();
            snprintf(m, sizeof(m), "Could not %s %.500s:\n%s", job.what() ? job.what() : "use",
                     p ? p : "", strerror(job.error()));
            int a = ask(shell_, m, "Retry", "Skip", "Stop");
            job.answer(a == 0 ? tf::ANS_RETRY : a == 1 ? tf::ANS_SKIP : tf::ANS_ABORT);
            if (a == 2)
                ok = false;
            continue;
        }
        break;
    }
    XtDestroyWidget(XtParent(dlg));
    return ok && job.state() == tf::Job::DONE;
}

void DirWin::copy_to(int to)
{
    int n = selected_node();
    if (n <= 0 || !dc_)
        return;
    int from = 1 - to;
    const Node& nd = dc_->node(n);
    ttr::Str src = dc_->path(from, n), dst = dc_->path(to, n);
    char m[4400];
    if (nd.side[from].kind == EK_NONE) {
        snprintf(m, sizeof(m), "%.2000s\n\nis only on the %s.", dc_->rel(n).c_str(),
                 to == 0 ? "left" : "right");
        tell(shell_, m);
        return;
    }
    if (nd.flags & NF_MISMATCH) {
        snprintf(m, sizeof(m), "%.2000s\n\nis a file on one side and a folder on the other.\n"
                 "Delete one of them first.", dc_->rel(n).c_str());
        tell(shell_, m);
        return;
    }
    bool dir = nd.side[from].kind == EK_DIR;
    bool exists = nd.side[to].kind != EK_NONE;
    snprintf(m, sizeof(m), "Copy %.2000s\n\nto %.2000s?%s", src.c_str(), dst.c_str(),
             !exists ? "" : dir ? "\n\nIts files replace those of the same name there."
                                : "\n\nIt replaces the file there.");
    if (ask(shell_, m, "Copy", 0, "Cancel") != 0)
        return;
    /* The folders above it that the other side lacks are made first. */
    int chain[256];
    int k = 0;
    for (int p = dc_->node(n).parent; p >= 0 && k < 256; p = dc_->node(p).parent)
        chain[k++] = p;
    int look = n;
    for (int j = k - 1; j >= 0; j--) {
        int p = chain[j];
        if (dc_->node(p).side[to].kind != EK_NONE)
            continue;
        ttr::Str dp = dc_->path(to, p);
        if (mkdir(dp.c_str(), 0777) != 0 && errno != EEXIST) {
            snprintf(m, sizeof(m), "Could not make the folder %.2000s:\n%s", dp.c_str(),
                     strerror(errno));
            tell(shell_, m);
            return;
        }
        if (look == n)
            look = p;
    }
    tf::Job job(tf::OP_COPY, tf::local_fs(), tf::local_fs());
    job.preserve_attrs = true;
    job.add(src.c_str());
    job.set_target(dst.c_str(), false);
    job.set_overwrite_all(true);
    run_job(job, "Copying");
    dc_->refresh(look);
    structure_ = true;
    schedule_tick();
}

void DirWin::remove_side(int side)
{
    int n = selected_node();
    if (n <= 0 || !dc_)
        return;
    const Node& nd = dc_->node(n);
    char m[2400];
    if (nd.side[side].kind == EK_NONE) {
        snprintf(m, sizeof(m), "%.2000s\n\nis not on the %s.", dc_->rel(n).c_str(),
                 side == 0 ? "left" : "right");
        tell(shell_, m);
        return;
    }
    ttr::Str p = dc_->path(side, n);
    snprintf(m, sizeof(m), "Delete %.2000s%s?", p.c_str(),
             nd.side[side].kind == EK_DIR ? "\nand everything in it" : "");
    if (ask(shell_, m, "Delete", 0, "Cancel") != 0)
        return;
    tf::Job job(tf::OP_DELETE, tf::local_fs(), tf::local_fs());
    job.add(p.c_str());
    run_job(job, "Deleting");
    dc_->refresh(n);
    structure_ = true;
    schedule_tick();
}

/* ---- input ---- */

void DirWin::key(TwGridCallbackStruct* cb)
{
    KeySym ks = cb->keysym;
    bool ctrl = (cb->state & ControlMask) != 0;
    bool alt = (cb->state & Mod1Mask) != 0;
    if (alt) {
        switch (ks) {
        case XK_Right: case XK_KP_Right: command(D_COPY_RIGHT); return;
        case XK_Left: case XK_KP_Left: command(D_COPY_LEFT); return;
        case XK_Down: case XK_KP_Down: command(D_NEXT_DIFF); return;
        case XK_Up: case XK_KP_Up: command(D_PREV_DIFF); return;
        default: return;
        }
    }
    if (ctrl) {
        switch (ks) {
        case XK_q: case XK_Q: command(D_QUIT); return;
        case XK_d: case XK_D: command(D_DIFFS_ONLY); return;
        default: return;
        }
    }
    switch (ks) {
    case XK_F5: command(D_RECOMPARE); return;
    case XK_Escape: command(D_CANCEL); return;
    case XK_asterisk: case XK_KP_Multiply: command(D_EXPAND_ALL); return;
    default: break;
    }
    if (!nrows_)
        return;
    int vis = visible_rows();
    int s = sel_ < 0 ? 0 : sel_;
    switch (ks) {
    case XK_Up: case XK_KP_Up: select_row(s > 0 ? s - 1 : 0); return;
    case XK_Down: case XK_KP_Down: select_row(s + 1 < nrows_ ? s + 1 : nrows_ - 1); return;
    case XK_Prior: case XK_KP_Prior: select_row(s - vis > 0 ? s - vis : 0); return;
    case XK_Next: case XK_KP_Next: select_row(s + vis < nrows_ ? s + vis : nrows_ - 1); return;
    case XK_Home: case XK_KP_Home: select_row(0); return;
    case XK_End: case XK_KP_End: select_row(nrows_ - 1); return;
    case XK_Left: case XK_KP_Left: case XK_minus: case XK_KP_Subtract: {
        int n = rows_[s];
        if (dc_->is_dir(n) && (dc_->node(n).flags & NF_OPEN)) {
            toggle(s);
        } else if (ks == XK_Left || ks == XK_KP_Left) {
            for (int i = s - 1; i >= 0; i--)
                if (depth_[i] < depth_[s]) {
                    select_row(i);
                    break;
                }
        }
        return;
    }
    case XK_Right: case XK_KP_Right: case XK_plus: case XK_KP_Add: {
        int n = rows_[s];
        if (dc_->is_dir(n) && !(dc_->node(n).flags & NF_OPEN))
            toggle(s);
        else if ((ks == XK_Right || ks == XK_KP_Right) && s + 1 < nrows_ && depth_[s + 1] > depth_[s])
            select_row(s + 1);
        return;
    }
    case XK_Return: case XK_KP_Enter:
        activate(s);
        return;
    default:
        return;
    }
}

void DirWin::pointer(TwGridCallbackStruct* cb)
{
    if (cb->reason == TW_CR_BUTTON_PRESS && (cb->button == 4 || cb->button == 5)) {
        int max = nrows_ - visible_rows();
        top_ += cb->button == 4 ? -3 : 3;
        if (top_ > max)
            top_ = max;
        if (top_ < 0)
            top_ = 0;
        update_scrollbar();
        urge_visible();
        damage();
        return;
    }
    if (cb->reason != TW_CR_BUTTON_PRESS || cb->button != 1)
        return;
    XmProcessTraversal(grid_, XmTRAVERSE_CURRENT);
    int r = row_at(cb->row);
    if (r < 0)
        return;
    Time t = cb->event ? cb->event->xbutton.time : 0;
    bool dbl = r == last_click_row_ && t - last_click_ < k_double_click;
    last_click_ = t;
    last_click_row_ = dbl ? -1 : r;
    select_row(r);
    int ex = depth_[r] * k_indent;
    if (dc_->is_dir(rows_[r]) && cb->col >= ex && cb->col <= ex + 1) {
        toggle(r);
        return;
    }
    if (dbl)
        activate(r);
}

void DirWin::resized(int cols, int rows)
{
    cols_ = cols > 0 ? cols : 1;
    grid_rows_ = rows > 0 ? rows : 1;
    if (top_ > 0 && top_ + visible_rows() > nrows_) {
        top_ = nrows_ - visible_rows();
        if (top_ < 0)
            top_ = 0;
    }
    if (sel_ >= 0)
        make_visible(sel_);
    else
        update_scrollbar();
    if (dc_)
        urge_visible();
    damage();
}

void DirWin::focused(bool in)
{
    focused_ = in;
    damage();
}

void DirWin::scrolled(int value)
{
    top_ = value;
    if (dc_)
        urge_visible();
    damage();
}

/* ---- drawing ---- */

bool DirWin::row_dirty(int y, int* lo, int* hi) const
{
    (void)y;
    if (!dirty_)
        return false;
    *lo = 0;
    *hi = cols_ - 1;
    return true;
}

tw::Cursor DirWin::cursor() const
{
    tw::Cursor c;
    c.x = 0;
    c.y = 0;
    c.visible = false;
    c.blink = false;
    c.wide = false;
    c.shape = tw::CURSOR_BAR;
    return c;
}

void DirWin::status_text(int node, char* out, size_t cap) const
{
    const Node& n = dc_->node(node);
    int st = dc_->status(node);
    switch (st) {
    case ST_PENDING:
        snprintf(out, cap, "%s", dc_->cancelled() ? "not compared" : "comparing...");
        break;
    case ST_SAME:
        snprintf(out, cap, "same");
        break;
    case ST_DIFFERS:
        if (n.side[0].kind != n.side[1].kind) {
            /* Not the same kind of thing: say what each is. */
            static const char* const kinds[] = { "-", "file", "folder", "link", "special" };
            snprintf(out, cap, "%s, %s", kinds[n.side[0].kind % 5], kinds[n.side[1].kind % 5]);
        } else
            snprintf(out, cap, "differs");
        break;
    case ST_LEFT:
        snprintf(out, cap, "left only");
        break;
    case ST_RIGHT:
        snprintf(out, cap, "right only");
        break;
    default: {
        int e = n.side[0].err ? n.side[0].err : n.side[1].err;
        snprintf(out, cap, "%s", e ? strerror(e) : "error");
        break;
    }
    }
}

/* A cell's text; *fg its colour, if not the row's. */
void DirWin::row_text(int node, int col, char* out, size_t cap, uint32_t* fg) const
{
    const Node& n = dc_->node(node);
    out[0] = 0;
    *fg = 0;
    if (col == 0) {
        snprintf(out, cap, "%s%s", dc_->name(node), dc_->is_dir(node) ? "/" : "");
        return;
    }
    if (col == 5) {
        status_text(node, out, cap);
        if (dc_->status(node) == ST_ERROR)
            *fg = colors_[C_ERROR];
        return;
    }
    const SideInfo& s = n.side[col <= 2 ? 0 : 1];
    if (s.kind == EK_NONE || s.kind == EK_DIR)
        return;
    if (col == 1 || col == 3) {
        if (s.kind == EK_LINK)
            snprintf(out, cap, "link");
        else if (s.kind == EK_OTHER)
            snprintf(out, cap, "special");
        else
            grouped(s.size, out, cap);
        return;
    }
    time_t t = (time_t)s.mtime;
    struct tm* tm = localtime(&t);
    if (tm)
        strftime(out, cap, "%Y-%m-%d %H:%M", tm);
}

void DirWin::cells(int y, int lo, int hi, tw::CellData* out) const
{
    int n = hi - lo + 1;
    if (n <= 0)
        return;
    tw::CellData* line = (tw::CellData*)calloc((size_t)cols_, sizeof(tw::CellData));
    if (!line)
        return;
    bool header = y == 0;
    int r = header ? -1 : row_at(y);
    int node = r >= 0 ? rows_[r] : -1;
    bool sel = r >= 0 && r == sel_;
    tw::CellStyle base = header ? style(colors_[C_HEAD], colors_[C_HEAD_BG])
                                : style(colors_[C_TEXT], colors_[C_TEXT_BG]);
    if (node >= 0 && dc_) {
        switch (dc_->status(node)) {
        case ST_DIFFERS: base.bg = colors_[C_CHANGED_BG]; break;
        case ST_LEFT: base.bg = colors_[C_REMOVED_BG]; break;
        case ST_RIGHT: base.bg = colors_[C_ADDED_BG]; break;
        case ST_ERROR: base.bg = colors_[C_REMOVED_BG]; break;
        case ST_PENDING: base.fg = colors_[C_DIM]; break;
        default: break;
        }
    }
    if (sel) {
        base = focused_ ? style(colors_[C_SEL], colors_[C_SEL_BG])
                        : style(colors_[C_TEXT], colors_[C_INACTIVE_BG]);
    }
    for (int x = 0; x < cols_; x++) {
        line[x].cp = ' ';
        line[x].width = 1;
        line[x].style = base;
    }
    static const char* const titles[6] = { "Name", "Left size", "Left date", "Right size",
                                           "Right date", "Status" };
    for (int c = 0; c < 6 && (header || node >= 0); c++) {
        int start = column_x(c);
        int end = c + 1 < 6 ? column_x(c + 1) : cols_;
        if (start >= cols_)
            break;
        if (end > cols_)
            end = cols_;
        if (c > 0) {
            line[start].style.flags |= tw::S_LEFT_LINE;
            line[start].style.deco = colors_[C_LINES];
        }
        char text[512];
        uint32_t fg = 0;
        int at = start + 1;
        if (header) {
            snprintf(text, sizeof(text), "%s", titles[c]);
        } else {
            row_text(node, c, text, sizeof(text), &fg);
            if (c == 0) {
                at = start + depth_[r] * k_indent;
                if (dc_->is_dir(node) && at < end) {
                    line[at].cp = dc_->node(node).flags & NF_OPEN ? '-' : '+';
                    if (!sel)
                        line[at].style.fg = colors_[C_DIM];
                }
                at += k_indent;
            }
        }
        /* Sizes stand to the right. */
        if (!header && (c == 1 || c == 3)) {
            int w = cp_count(text);
            if (end - 1 - w > at)
                at = end - 1 - w;
        }
        const char* p = text;
        while (*p && at < end - (c + 1 < 6 ? 1 : 0)) {
            uint32_t cp = next_cp(&p);
            line[at].cp = cp < 32 ? '?' : cp;
            if (fg && !sel)
                line[at].style.fg = fg;
            at++;
        }
    }
    for (int x = 0; x < n; x++)
        out[x] = lo + x < cols_ ? line[lo + x] : line[cols_ - 1];
    free(line);
}

/* ---- commands ---- */

void DirWin::set_method(int m)
{
    dopt_.method = m;
    sync_toggles();
    save_settings();
    start();
}

void DirWin::set_flags(unsigned clear, unsigned set)
{
    dopt_.flags = (dopt_.flags & ~clear) | set;
    opt_.compare.flags = dopt_.flags;
    sync_toggles();
    save_settings();
    if (dopt_.method == DM_TEXT)
        start();
}

void DirWin::command(int cmd)
{
    const unsigned space = tv::IGNORE_TRAILING_SPACE | tv::IGNORE_SPACE_CHANGE | tv::IGNORE_ALL_SPACE;
    switch (cmd) {
    case D_OPEN:
        activate(sel_);
        break;
    case D_RECOMPARE:
        start();
        break;
    case D_CANCEL:
        if (dc_ && dc_->outstanding() > 0) {
            dc_->cancel();
            changed_ = true;
            tick();
        }
        break;
    case D_QUIT:
        if (in_dialog())
            break;
        for (int i = 0; i < nopened_; i++)
            if (!opened_[i].app->ask_saves())
                return;
        exit(0);
        break;
    case D_COPY_RIGHT:
        copy_to(1);
        break;
    case D_COPY_LEFT:
        copy_to(0);
        break;
    case D_DELETE_LEFT:
        remove_side(0);
        break;
    case D_DELETE_RIGHT:
        remove_side(1);
        break;
    case D_NEXT_DIFF:
        go_difference(true);
        break;
    case D_PREV_DIFF:
        go_difference(false);
        break;
    case D_EXPAND_ALL:
    case D_COLLAPSE_ALL:
        if (dc_) {
            open_all(0, cmd == D_EXPAND_ALL);
            rebuild();
            urge_visible();
            damage();
        }
        break;
    case D_DIFFS_ONLY:
        vopt_.show[ST_SAME] = !vopt_.show[ST_SAME];
        if (!vopt_.show[ST_SAME])
            vopt_.show[ST_DIFFERS] = vopt_.show[ST_LEFT] = vopt_.show[ST_RIGHT] = true;
        sync_toggles();
        save_settings();
        if (dc_) {
            rebuild();
            damage();
        }
        break;
    case D_SHOW_SAME:
    case D_SHOW_DIFFERS:
    case D_SHOW_LEFT:
    case D_SHOW_RIGHT: {
        int st = cmd == D_SHOW_SAME ? ST_SAME : cmd == D_SHOW_DIFFERS ? ST_DIFFERS
               : cmd == D_SHOW_LEFT ? ST_LEFT : ST_RIGHT;
        vopt_.show[st] = XmToggleButtonGetState(t_show_[st]) != 0;
        save_settings();
        if (dc_) {
            rebuild();
            damage();
        }
        break;
    }
    case D_QUICK: set_method(DM_QUICK); break;
    case D_CONTENT: set_method(DM_CONTENT); break;
    case D_TEXT: set_method(DM_TEXT); break;
    case D_SPACE_NONE: set_flags(space, 0); break;
    case D_SPACE_TRAILING: set_flags(space, tv::IGNORE_TRAILING_SPACE); break;
    case D_SPACE_CHANGE: set_flags(space, tv::IGNORE_SPACE_CHANGE); break;
    case D_SPACE_ALL: set_flags(space, tv::IGNORE_ALL_SPACE); break;
    case D_IGNORE_CASE:
        set_flags(tv::IGNORE_CASE, XmToggleButtonGetState(t_case_) ? tv::IGNORE_CASE : 0);
        break;
    case D_IGNORE_BLANK:
        set_flags(tv::IGNORE_BLANK_LINES,
                  XmToggleButtonGetState(t_blank_) ? tv::IGNORE_BLANK_LINES : 0);
        break;
    case D_LINKS:
        dopt_.follow_links = XmToggleButtonGetState(t_links_) != 0;
        save_settings();
        start();
        break;
    case D_SORT_CASE:
        dopt_.ignore_case = XmToggleButtonGetState(t_sort_) != 0;
        save_settings();
        start();
        break;
    case D_EXCLUDE: {
        ttr::Str s;
        if (ask_text(shell_, "Exclude", "Leave out names that match (shell patterns, separated by "
                     "spaces):", dopt_.exclude.c_str(), &s)) {
            dopt_.exclude = s;
            save_settings();
            start();
        }
        break;
    }
    case D_SETTINGS:
        settings_dialog(shell_);
        break;
    case D_ABOUT: {
        Widget d = XmCreateInformationDialog(shell_, (char*)"about", 0, 0);
        XmString t = XmStringGenerate((XtPointer) "ttrm, the ttr compare tool\n\n"
                                      "Compares two directories, or two files side by side, "
                                      "and merges them.",
                                      0, XmCHARSET_TEXT, 0);
        XmString title = XmStringCreateLocalized((char*)"About ttrm");
        XtVaSetValues(d, XmNmessageString, t, XmNdialogTitle, title, (char*)0);
        XmStringFree(t);
        XmStringFree(title);
        XtUnmanageChild(XtNameToWidget(d, "Cancel"));
        XtUnmanageChild(XtNameToWidget(d, "Help"));
        XtManageChild(d);
        break;
    }
    default:
        break;
    }
}

/* ---- settings ---- */

void DirWin::save_settings()
{
    save_dir_settings(dopt_, vopt_);
}

void save_dir_settings(const DirOptions& d, const DirViewOptions& v)
{
    static const char* const header[] = {
        "# ttrm's settings, written by ttrm. Each line is name: value, as an",
        "# X resource of class TTRm would be.", 0
    };
    static const char* const methods[3] = { "quick", "content", "text" };
    ttr::SettingsFile f;
    ttr::Str path = settings_path();
    f.load(path.c_str());
    f.set_header(header);
    unsigned fl = d.flags;
    f.set("dirMethod", methods[d.method % 3]);
    f.set("followLinks", d.follow_links ? "true" : "false");
    f.set("sortIgnoreCase", d.ignore_case ? "true" : "false");
    f.set("exclude", d.exclude.c_str());
    f.set("showIdentical", v.show[ST_SAME] ? "true" : "false");
    f.set("showDifferent", v.show[ST_DIFFERS] ? "true" : "false");
    f.set("showLeftOnly", v.show[ST_LEFT] ? "true" : "false");
    f.set("showRightOnly", v.show[ST_RIGHT] ? "true" : "false");
    f.set("ignoreSpace", fl & tv::IGNORE_ALL_SPACE ? "all"
                         : fl & tv::IGNORE_SPACE_CHANGE ? "change"
                         : fl & tv::IGNORE_TRAILING_SPACE ? "trailing" : "none");
    f.set("ignoreCase", fl & tv::IGNORE_CASE ? "true" : "false");
    f.set("ignoreBlankLines", fl & tv::IGNORE_BLANK_LINES ? "true" : "false");
    f.save(path.c_str());
}

} /* namespace ttrm */
