#include "merge.h"

#include "rediff.h"
#include "../../te/diff.h"
#include "../../te/file.h"
#include "../../th/motif.h"
#include "../../tv/merge.h"
#include "../core/scale.h"
#include "../core/settings.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <X11/Xatom.h>
#include <X11/keysym.h>
#include <Xm/DrawingA.h>
#include <Xm/Form.h>
#include <Xm/Label.h>
#include <Xm/MessageB.h>
#include <Xm/Protocols.h>
#include <Xm/RowColumn.h>
#include <Xm/ScrollBar.h>
#include <Xm/ToggleB.h>

namespace ttrm {

namespace {

/* Colours of the overview bar and the strips. */
enum {
    K_NONE = 0,
    K_CHANGED,
    K_ADDED,
    K_REMOVED,
    K_IGNORED,
    K_CURRENT,
    K_OUTLINE,
    K_VIEW,
    K_ARROW,
    K_CONFLICT
};

const size_t k_long_line = 65536;
const long k_rediff_budget = 40000;
/* The others' panes, and the G_* bit of each pane. */
const int k_others[3] = { P_LEFT, P_RIGHT, P_BASE };
const unsigned k_bit[P_COUNT] = { G_LEFT, 0, G_RIGHT, G_BASE };
const char* const k_pane_name[P_COUNT] = { "left", "merged", "right", "base" };
const char* const k_pane_title[P_COUNT] = { "Left", "Merged", "Right", "Base" };

/* The strips: strip k lies between these panes, and its other pane. */
const int k_strip_pane[2][2] = { { P_LEFT, P_MERGED }, { P_MERGED, P_RIGHT } };
const int k_strip_other[2] = { P_LEFT, P_RIGHT };

bool final_eol(const te::Document& d)
{
    long n = d.lines();
    return n == 0 || d.length(n - 1) == 0;
}

/* A document's compared lines as tv lines (malloc'd). */
tv::Line* lines_of(const te::Document& d, long* n)
{
    *n = compared_lines(d);
    tv::Line* l = (tv::Line*)malloc((size_t)(*n + 1) * sizeof(tv::Line));
    if (!l)
        return 0;
    for (long i = 0; i < *n; i++) {
        l[i].s = d.line(i);
        l[i].n = d.length(i);
    }
    return l;
}

/* A growing text. */
struct Buf {
    char* s;
    size_t n, cap;
    bool bad;
    Buf() : s(0), n(0), cap(0), bad(false) {}
    ~Buf() { free(s); }
    void append(const char* p, size_t k)
    {
        if (bad)
            return;
        if (n + k + 1 > cap) {
            size_t c = cap ? cap * 2 : 4096;
            while (c < n + k + 1)
                c *= 2;
            char* q = (char*)realloc(s, c);
            if (!q) {
                bad = true;
                return;
            }
            s = q;
            cap = c;
        }
        memcpy(s + n, p, k);
        n += k;
        s[n] = 0;
    }
    /* The text, now the caller's (null if memory ran out). */
    char* take()
    {
        char* t = bad ? 0 : s;
        if (!bad && !t)
            t = (char*)calloc(1, 1);
        if (bad)
            free(s);
        s = 0;
        n = cap = 0;
        return t;
    }
};

/* ---- trampolines ---- */

MergeWin* win_of(Widget w)
{
    return (MergeWin*)Win::of(w);
}

#define MW(w) \
    MergeWin* a = win_of(w); \
    if (!a) \
        return

void input_cb(Widget w, XtPointer pane, XtPointer call)
{
    MW(w);
    a->key((int)(long)pane, (TwGridCallbackStruct*)call);
}

void pointer_cb(Widget w, XtPointer pane, XtPointer call)
{
    MW(w);
    a->pointer((int)(long)pane, (TwGridCallbackStruct*)call);
}

void resize_cb(Widget w, XtPointer pane, XtPointer call)
{
    MW(w);
    a->resized((int)(long)pane, (TwGridCallbackStruct*)call);
}

void focus_cb(Widget w, XtPointer pane, XtPointer call)
{
    MW(w);
    a->focused((int)(long)pane, ((TwGridCallbackStruct*)call)->reason == TW_CR_FOCUS_IN);
}

void scroll_cb(Widget w, XtPointer, XtPointer call)
{
    MW(w);
    a->scrolled(((XmScrollBarCallbackStruct*)call)->value);
}

void close_cb(Widget w, XtPointer, XtPointer)
{
    MW(w);
    a->command(CMD_QUIT);
}

Boolean convert_sel(Widget w, Atom* sel, Atom* target, Atom* type, XtPointer* value,
                    unsigned long* length, int* format)
{
    MergeWin* a = win_of(w);
    return a ? a->convert(*sel, *target, type, value, length, format) : False;
}

void lose_sel(Widget w, Atom* sel)
{
    MW(w);
    a->lost(*sel);
}

void got_paste_cb(Widget w, XtPointer, Atom* sel, Atom* type, XtPointer value,
                  unsigned long* length, int* format)
{
    MergeWin* a = win_of(w);
    if (a)
        a->got_paste(w, *sel, *type, value, *length, *format, false);
    else
        XtFree((char*)value);
}

void got_paste_string_cb(Widget w, XtPointer, Atom* sel, Atom* type, XtPointer value,
                         unsigned long* length, int* format)
{
    MergeWin* a = win_of(w);
    if (a)
        a->got_paste(w, *sel, *type, value, *length, *format, true);
    else
        XtFree((char*)value);
}

void overview_cb(Widget w, XtPointer, XtPointer call)
{
    MW(w);
    XmDrawingAreaCallbackStruct* cb = (XmDrawingAreaCallbackStruct*)call;
    if (cb->reason == XmCR_EXPOSE) {
        if (!cb->event || cb->event->xexpose.count == 0)
            a->draw_overview();
    } else if (cb->reason == XmCR_INPUT && cb->event && cb->event->type == ButtonPress) {
        a->overview_click(cb->event->xbutton.y);
    }
}

void overview_motion(Widget w, XtPointer, XEvent* ev, Boolean*)
{
    MW(w);
    if (ev->type == MotionNotify && (ev->xmotion.state & Button1Mask))
        a->overview_click(ev->xmotion.y);
}

void strip_cb(Widget w, XtPointer k, XtPointer call)
{
    MW(w);
    XmDrawingAreaCallbackStruct* cb = (XmDrawingAreaCallbackStruct*)call;
    if (cb->reason == XmCR_EXPOSE) {
        if (!cb->event || cb->event->xexpose.count == 0)
            a->draw_strip((int)(long)k);
    } else if (cb->reason == XmCR_INPUT && cb->event && cb->event->type == ButtonPress &&
               cb->event->xbutton.button == Button1) {
        a->strip_click((int)(long)k, cb->event->xbutton.x, cb->event->xbutton.y,
                       (cb->event->xbutton.state & ShiftMask) != 0);
    }
}

/* The pointer over a strip: the button it is on is lit. */
void strip_motion(Widget w, XtPointer k, XEvent* ev, Boolean*)
{
    MW(w);
    if (ev->type == MotionNotify)
        a->strip_pointer((int)(long)k, ev->xmotion.x, ev->xmotion.y, true);
    else if (ev->type == EnterNotify || ev->type == LeaveNotify)
        a->strip_pointer((int)(long)k, ev->xcrossing.x, ev->xcrossing.y,
                         ev->type == EnterNotify);
}

#undef MW

} /* namespace */

/* ---- MergeRows ---- */

long MergeRows::rows() const
{
    return w_->map().rows();
}

void MergeRows::row(long r, tg::RowInfo* out) const
{
    w_->row_info(pane_, r, out);
}

long MergeRows::row_of(long line) const
{
    return w_->map().row_of(pane_, line);
}

/* ---- the window ---- */

MergeWin::MergeWin(Widget top, const AppOptions& o, bool auto_merge, bool show_base)
    : Win(top), top_(top), form_(0), bar_(0), over_(0), scroll_(0), status_(0), t_numbers_(0),
      t_space_(0), t_case_(0), t_myers_(0), t_hist_(0), t_base_(0), t_auto_(0), opt_(o),
      auto_merge_(auto_merge), overwrite_(false), show_base_(show_base), git_(false), conflict_(0),
      cap_conflict_(0), nconflicts_(0), first_conflicts_(0), saved_(false), clean_(false),
      row_top_(0), focus_(P_MERGED), cur_group_(-1), selecting_(false),
      in_scroll_update_(false), edit_version_(0), cell_w_(8), cell_h_(16), clipboard_(0),
      clipboard_len_(0), over_kind_(0), over_h_(0), over_valid_(false), gc_(0),
      hover_strip_(0), hover_group_(-1)
{
    /* Blank lines are lines here: the merge must see every line. */
    opt_.compare.flags &= ~(unsigned)tv::IGNORE_BLANK_LINES;
    for (int p = 0; p < P_COUNT; p++) {
        hdr_[p] = grid_[p] = 0;
        doc_[p] = new te::Document;
        view_[p] = 0;
        syn_[p] = 0;
        err_[p] = 0;
        rows_[p].set(this, p);
    }
    for (int p = 0; p < P_COUNT; p++) {
        if (p != P_MERGED) {
            dl_[p].set(LEFT, doc_[p]);
            dl_[p].set(RIGHT, doc_[P_MERGED]);
        }
        new_view(p);
        src_[p].set_rows(&rows_[p]);
        src_[p].set_line_numbers(opt_.line_numbers);
        src_[p].set_cursor_visible(p == P_MERGED);
    }
    strip_[0] = strip_[1] = 0;
    for (int i = 0; i < 4; i++)
        t_sp_[i] = 0;
    for (int i = 0; i < k_spans; i++) {
        spans_[i].key = -1;
        spans_[i].n = spans_[i].cap = 0;
        spans_[i].s = 0;
    }
    Display* dpy = XtDisplay(top_);
    atoms_.init(dpy);
    build();
    apply_colors();
    Atom wm_delete = XInternAtom(dpy, "WM_DELETE_WINDOW", False);
    XmAddWMProtocolCallback(top_, wm_delete, close_cb, 0);
    XtVaSetValues(top_, XmNdeleteResponse, XmDO_NOTHING, (char*)0);
}

MergeWin::~MergeWin()
{
    if (gc_)
        XFreeGC(XtDisplay(top_), gc_);
    for (int p = 0; p < P_COUNT; p++) {
        if (grid_[p]) {
            TwGridSetSource(grid_[p], 0);
            XtRemoveAllCallbacks(grid_[p], TwNinputCallback);
            XtRemoveAllCallbacks(grid_[p], TwNpointerCallback);
            XtRemoveAllCallbacks(grid_[p], TwNresizeCallback);
            XtRemoveAllCallbacks(grid_[p], TwNfocusCallback);
        }
    }
    for (int p = 0; p < P_COUNT; p++) {
        delete syn_[p];
        delete view_[p];
        delete doc_[p];
    }
    for (int i = 0; i < k_spans; i++)
        free(spans_[i].s);
    free(conflict_);
    free(over_kind_);
    free(clipboard_);
}

void MergeWin::build()
{
    form_ = XtVaCreateManagedWidget("form", xmFormWidgetClass, top_, XmNfractionBase, 1000,
                                    (char*)0);
    make_menus();
    status_ = XtVaCreateManagedWidget("status", xmLabelWidgetClass, form_,
                                      XmNalignment, XmALIGNMENT_BEGINNING,
                                      XmNleftAttachment, XmATTACH_FORM,
                                      XmNrightAttachment, XmATTACH_FORM,
                                      XmNbottomAttachment, XmATTACH_FORM, (char*)0);
    set_label(status_, " ");
    for (int p = 0; p < P_COUNT; p++) {
        char name[40];
        sprintf(name, "%sHeader", k_pane_name[p]);
        hdr_[p] = XtVaCreateWidget(name, xmLabelWidgetClass, form_,
                                   XmNalignment, XmALIGNMENT_BEGINNING,
                                   XmNtopAttachment, XmATTACH_WIDGET, XmNtopWidget, bar_,
                                   (char*)0);
        set_label(hdr_[p], " ");
    }
    scroll_ = XtVaCreateManagedWidget("scrollBar", xmScrollBarWidgetClass, form_,
                                      XmNorientation, XmVERTICAL,
                                      XmNtraversalOn, False,
                                      XmNtopAttachment, XmATTACH_WIDGET, XmNtopWidget, hdr_[0],
                                      XmNbottomAttachment, XmATTACH_WIDGET,
                                      XmNbottomWidget, status_,
                                      XmNrightAttachment, XmATTACH_FORM,
                                      XmNminimum, 0, XmNmaximum, 1, XmNsliderSize, 1, (char*)0);
    XtAddCallback(scroll_, XmNvalueChangedCallback, scroll_cb, 0);
    XtAddCallback(scroll_, XmNdragCallback, scroll_cb, 0);
    over_ = XtVaCreateManagedWidget("overview", xmDrawingAreaWidgetClass, form_,
                                    XmNwidth, overview_width(),
                                    XmNtraversalOn, False,
                                    XmNtopAttachment, XmATTACH_WIDGET, XmNtopWidget, hdr_[0],
                                    XmNbottomAttachment, XmATTACH_WIDGET,
                                    XmNbottomWidget, status_,
                                    XmNleftAttachment, XmATTACH_FORM, (char*)0);
    XtAddCallback(over_, XmNexposeCallback, overview_cb, 0);
    XtAddCallback(over_, XmNinputCallback, overview_cb, 0);
    XtAddEventHandler(over_, ButtonMotionMask, False, overview_motion, 0);
    for (int k = 0; k < 2; k++) {
        strip_[k] = XtVaCreateManagedWidget(k == 0 ? "leftStrip" : "rightStrip",
                                            xmDrawingAreaWidgetClass, form_,
                                            XmNwidth, strip_width(cell_h_),
                                            XmNtraversalOn, False,
                                            XmNtopAttachment, XmATTACH_WIDGET, XmNtopWidget, hdr_[0],
                                            XmNbottomAttachment, XmATTACH_WIDGET,
                                            XmNbottomWidget, status_,
                                            XmNleftAttachment, XmATTACH_POSITION,
                                            XmNleftOffset, -(strip_width(cell_h_) / 2), (char*)0);
        XtAddCallback(strip_[k], XmNexposeCallback, strip_cb, (XtPointer)(long)k);
        XtAddCallback(strip_[k], XmNinputCallback, strip_cb, (XtPointer)(long)k);
        XtAddEventHandler(strip_[k], PointerMotionMask | EnterWindowMask | LeaveWindowMask,
                          False, strip_motion, (XtPointer)(long)k);
    }
    for (int p = 0; p < P_COUNT; p++) {
        Arg args[16];
        Cardinal n = 0;
        XtSetArg(args[n], TwNfont, look().grid_font()); n++;
        if (opt_.fallback_fonts) {
            XtSetArg(args[n], TwNfallbackFonts, opt_.fallback_fonts); n++;
        }
        XtSetArg(args[n], TwNsource, (tw::Source*)&src_[p]); n++;
        if (opt_.renderer && *opt_.renderer) {
            XtSetArg(args[n], TwNrenderer, opt_.renderer); n++;
        }
        XtSetArg(args[n], TwNtextRendering, look().text_rendering.c_str()); n++;
        XtSetArg(args[n], TwNcolumns, 44); n++;
        XtSetArg(args[n], TwNrows, 36); n++;
        XtSetArg(args[n], XmNtopAttachment, XmATTACH_WIDGET); n++;
        XtSetArg(args[n], XmNtopWidget, hdr_[0]); n++;
        XtSetArg(args[n], XmNbottomAttachment, XmATTACH_WIDGET); n++;
        XtSetArg(args[n], XmNbottomWidget, status_); n++;
        XtSetArg(args[n], TwNpointerShape, TwTextPointer(XtDisplay(form_))); n++;
        grid_[p] = TwCreateGrid(form_, (char*)k_pane_name[p], args, n);
        XtAddCallback(grid_[p], TwNinputCallback, input_cb, (XtPointer)(long)p);
        XtAddCallback(grid_[p], TwNpointerCallback, pointer_cb, (XtPointer)(long)p);
        XtAddCallback(grid_[p], TwNresizeCallback, resize_cb, (XtPointer)(long)p);
        XtAddCallback(grid_[p], TwNfocusCallback, focus_cb, (XtPointer)(long)p);
    }
    TwGridGetCellSize(grid_[P_MERGED], &cell_w_, &cell_h_);
    layout();
    XtVaSetValues(form_, XmNinitialFocus, grid_[P_MERGED], (char*)0);
}

/* Where the panes go: thirds, or quarters with the base on the right. */
void MergeWin::layout()
{
    int s0 = show_base_ ? 250 : 333, s1 = show_base_ ? 500 : 667, b = 750;
    const int width = strip_width(cell_h_), half = width / 2;
    for (int k = 0; k < 2; k++)
        XtVaSetValues(strip_[k], XmNwidth, (Dimension)width, XmNleftOffset, -half, (char*)0);
    XtVaSetValues(strip_[0], XmNleftPosition, s0, (char*)0);
    XtVaSetValues(strip_[1], XmNleftPosition, s1, (char*)0);
    XtVaSetValues(hdr_[P_LEFT], XmNleftAttachment, XmATTACH_FORM, XmNleftOffset, overview_width(),
                  XmNrightAttachment, XmATTACH_POSITION, XmNrightPosition, s0, (char*)0);
    XtVaSetValues(hdr_[P_MERGED], XmNleftAttachment, XmATTACH_POSITION, XmNleftPosition, s0,
                  XmNleftOffset, half, XmNrightAttachment, XmATTACH_POSITION,
                  XmNrightPosition, s1, (char*)0);
    XtVaSetValues(hdr_[P_RIGHT], XmNleftAttachment, XmATTACH_POSITION, XmNleftPosition, s1,
                  XmNleftOffset, half, (char*)0);
    XtVaSetValues(grid_[P_LEFT], XmNleftAttachment, XmATTACH_WIDGET, XmNleftWidget, over_,
                  XmNrightAttachment, XmATTACH_WIDGET, XmNrightWidget, strip_[0], (char*)0);
    XtVaSetValues(grid_[P_MERGED], XmNleftAttachment, XmATTACH_WIDGET, XmNleftWidget, strip_[0],
                  XmNrightAttachment, XmATTACH_WIDGET, XmNrightWidget, strip_[1], (char*)0);
    XtVaSetValues(grid_[P_RIGHT], XmNleftAttachment, XmATTACH_WIDGET, XmNleftWidget, strip_[1],
                  (char*)0);
    if (show_base_) {
        XtVaSetValues(hdr_[P_RIGHT], XmNrightAttachment, XmATTACH_POSITION, XmNrightPosition, b,
                      (char*)0);
        XtVaSetValues(grid_[P_RIGHT], XmNrightAttachment, XmATTACH_POSITION, XmNrightPosition, b,
                      (char*)0);
        XtVaSetValues(hdr_[P_BASE], XmNleftAttachment, XmATTACH_POSITION, XmNleftPosition, b,
                      XmNleftOffset, 6, XmNrightAttachment, XmATTACH_FORM, (char*)0);
        XtVaSetValues(grid_[P_BASE], XmNleftAttachment, XmATTACH_POSITION, XmNleftPosition, b,
                      XmNleftOffset, 6, XmNrightAttachment, XmATTACH_WIDGET,
                      XmNrightWidget, scroll_, (char*)0);
        XtManageChild(hdr_[P_BASE]);
        XtManageChild(grid_[P_BASE]);
    } else {
        XtUnmanageChild(hdr_[P_BASE]);
        XtUnmanageChild(grid_[P_BASE]);
        XtVaSetValues(hdr_[P_RIGHT], XmNrightAttachment, XmATTACH_FORM, (char*)0);
        XtVaSetValues(grid_[P_RIGHT], XmNrightAttachment, XmATTACH_WIDGET,
                      XmNrightWidget, scroll_, (char*)0);
    }
    for (int p = 0; p < P_BASE; p++) {
        XtManageChild(hdr_[p]);
        XtManageChild(grid_[p]);
    }
}

void MergeWin::make_menus()
{
    static const char* const titles[] = { "File", "Edit", "View", "Merge", "Options", "Help" };
    Widget menus[6];
    bar_ = menu_bar(form_, titles, "FEVMOH", 6, menus);
    Widget m = menus[0];
    menu_item(m, "Save Merged", 'S', "Ctrl+S", CMD_SAVE);
    separator(m);
    menu_item(m, "Merge Again", 'A', "F5", CMD_RECOMPARE);
    separator(m);
    menu_item(m, "Exit", 'x', "Ctrl+Q", CMD_QUIT);
    m = menus[1];
    menu_item(m, "Undo", 'U', "Ctrl+Z", CMD_UNDO);
    menu_item(m, "Redo", 'R', "Ctrl+Y", CMD_REDO);
    separator(m);
    menu_item(m, "Cut", 't', "Ctrl+X", CMD_CUT);
    menu_item(m, "Copy", 'C', "Ctrl+C", CMD_COPY);
    menu_item(m, "Paste", 'P', "Ctrl+V", CMD_PASTE);
    separator(m);
    menu_item(m, "Select All", 'A', "Ctrl+A", CMD_SELECT_ALL);
    separator(m);
    menu_item(m, "Find...", 'F', "Ctrl+F", CMD_FIND);
    menu_item(m, "Find Next", 'N', "F3", CMD_FIND_NEXT);
    menu_item(m, "Find Previous", 'v', "Shift+F3", CMD_FIND_PREV);
    menu_item(m, "Go to Line...", 'G', "Ctrl+G", CMD_GOTO);
    m = menus[2];
    t_base_ = toggle_item(m, "Base", 'B', false, M_SHOW_BASE);
    separator(m);
    t_numbers_ = toggle_item(m, "Line Numbers", 'L', false, CMD_LINE_NUMBERS);
    t_space_ = toggle_item(m, "White Space", 'W', false, CMD_WHITESPACE);
    m = menus[3];
    menu_item(m, "Next Conflict", 'C', "Alt+PgDn", M_NEXT_CONFLICT);
    menu_item(m, "Previous Conflict", 'o', "Alt+PgUp", M_PREV_CONFLICT);
    separator(m);
    menu_item(m, "Next Difference", 'N', "Alt+Down", CMD_NEXT_DIFF);
    menu_item(m, "Previous Difference", 'P', "Alt+Up", CMD_PREV_DIFF);
    menu_item(m, "First Difference", 'F', "Alt+Home", CMD_FIRST_DIFF);
    menu_item(m, "Last Difference", 'L', "Alt+End", CMD_LAST_DIFF);
    separator(m);
    menu_item(m, "Take Left", 'e', "Alt+Right", M_TAKE_LEFT);
    menu_item(m, "Take Right", 'R', "Alt+Left", M_TAKE_RIGHT);
    menu_item(m, "Take Left Then Right", 'T', "Alt+]", M_TAKE_LEFT_RIGHT);
    menu_item(m, "Take Right Then Left", 'h', "Alt+[", M_TAKE_RIGHT_LEFT);
    m = menus[4];
    t_auto_ = toggle_item(m, "Merge Non-Conflicting Changes", 'M', false, M_AUTO_MERGE);
    separator(m);
    t_sp_[0] = toggle_item(m, "Compare All White Space", 'C', true, CMD_SPACE_NONE);
    t_sp_[1] = toggle_item(m, "Ignore Trailing White Space", 'T', true, CMD_SPACE_TRAILING);
    t_sp_[2] = toggle_item(m, "Ignore White Space Changes", 'W', true, CMD_SPACE_CHANGE);
    t_sp_[3] = toggle_item(m, "Ignore All White Space", 'A', true, CMD_SPACE_ALL);
    separator(m);
    t_case_ = toggle_item(m, "Ignore Case", 'I', false, CMD_IGNORE_CASE);
    separator(m);
    t_myers_ = toggle_item(m, "Shortest Diff (Myers)", 'S', true, CMD_MYERS);
    t_hist_ = toggle_item(m, "Histogram Diff", 'H', true, CMD_HISTOGRAM);
    separator(m);
    menu_item(m, "Settings...", 'e', 0, CMD_SETTINGS);
    m = menus[5];
    menu_item(m, "About ttrm", 'A', 0, CMD_ABOUT);
    sync_toggles();
}

void MergeWin::sync_toggles()
{
    unsigned f = opt_.compare.flags;
    XmToggleButtonSetState(t_numbers_, opt_.line_numbers, False);
    XmToggleButtonSetState(t_space_, opt_.show_whitespace, False);
    XmToggleButtonSetState(t_base_, show_base_, False);
    XmToggleButtonSetState(t_auto_, auto_merge_, False);
    int sp = f & tv::IGNORE_ALL_SPACE ? 3 : f & tv::IGNORE_SPACE_CHANGE ? 2
           : f & tv::IGNORE_TRAILING_SPACE ? 1 : 0;
    for (int i = 0; i < 4; i++)
        XmToggleButtonSetState(t_sp_[i], i == sp, False);
    XmToggleButtonSetState(t_case_, (f & tv::IGNORE_CASE) != 0, False);
    XmToggleButtonSetState(t_myers_, opt_.compare.algorithm == tv::MYERS, False);
    XmToggleButtonSetState(t_hist_, opt_.compare.algorithm == tv::HISTOGRAM, False);
}

void MergeWin::apply_colors()
{
    const char* name = look().scheme.c_str();
    th::find_scheme(*name ? name : "Light", &scheme_);
    tg::EditColors c;
    tg::DiffColors d;
    pane_colors(scheme_, &c, &d);
    tg::EditLook el;
    el.ruler = 0;
    el.highlight_line = false;
    for (int p = 0; p < P_COUNT; p++) {
        src_[p].set_colors(c);
        src_[p].set_diff_colors(d);
        src_[p].set_look(el);
    }
    BarColors b = bar_colors();
    th::Color strong[10] = { 0xc0c0c0, b.changed, b.added, b.removed, 0xb0b0b0,
                             0xe08000, 0x404040, 0x202020, 0x101010, b.conflict };
    for (int i = 0; i < 10; i++)
        px_[i] = th::pixel(form_, strong[i]);
    Pixel bg;
    XtVaGetValues(form_, XmNbackground, &bg, (char*)0);
    px_[K_NONE] = bg;
    spx_.init(form_);
}

/* Options > Settings: the font, the colours or the theme. */
void MergeWin::look_changed()
{
    for (int p = 0; p < P_COUNT; p++)
        XtVaSetValues(grid_[p], TwNfont, look().grid_font(), TwNtextRendering,
                      look().text_rendering.c_str(), (char*)0);
    TwGridGetCellSize(grid_[P_MERGED], &cell_w_, &cell_h_);
    layout();
    apply_colors();
    over_valid_ = false;
    for (int p = 0; p < P_COUNT; p++) {
        src_[p].redraw_all();
        TwGridDamage(grid_[p]);
    }
    update_scrollbar();
    draw_overview();
    for (int k = 0; k < 2; k++)
        draw_strip(k);
}

void MergeWin::realized()
{
    gc_ = XCreateGC(XtDisplay(form_), XtWindow(form_), 0, 0);
    XmProcessTraversal(grid_[P_MERGED], XmTRAVERSE_CURRENT);
}

Time MergeWin::now() const
{
    return XtLastTimestampProcessed(XtDisplay(form_));
}

void MergeWin::new_view(int pane)
{
    te::Pos keep;
    int left = 0;
    if (view_[pane]) {
        keep = view_[pane]->cursor();
        left = view_[pane]->left();
    }
    delete syn_[pane];
    syn_[pane] = 0;
    delete view_[pane];
    te::Document& d = *doc_[pane];
    view_[pane] = new te::View(d);
    view_[pane]->tab_width = opt_.tab_width;
    view_[pane]->show_whitespace = opt_.show_whitespace;
    view_[pane]->overwrite = overwrite_;
    /* The merged text is coloured as the base's file name says. */
    const char* name = path_[pane == P_MERGED ? P_BASE : pane].c_str();
    if (d.lines() > 0) {
        te::Language l = te::language_for(name, d.line(0), d.length(0));
        if (l == te::LANG_NONE && pane == P_MERGED)
            l = te::language_for(path_[P_MERGED].c_str(), d.line(0), d.length(0));
        if (l != te::LANG_NONE) {
            syn_[pane] = new te::Syntax(d);
            syn_[pane]->set_language(l);
            view_[pane]->set_syntax(syn_[pane]);
        }
    }
    src_[pane].set_view(view_[pane]);
    view_[pane]->set_cursor(d.clamp(keep), false);
    view_[pane]->set_left(left);
}

/* ---- merging ---- */

void MergeWin::merge(const char* left, const char* base, const char* right, const char* output,
                     bool git)
{
    path_[P_LEFT] = left;
    path_[P_BASE] = base;
    path_[P_RIGHT] = right;
    path_[P_MERGED] = output;
    git_ = git;
    load();
    if (map_.groups() > 0)
        go_group(step_group(-1, true, nconflicts_ > 0));
    update_headers();
    update_all();
}

void MergeWin::set_labels(const char* left, const char* base, const char* right)
{
    label_[P_LEFT] = left;
    label_[P_BASE] = base;
    label_[P_RIGHT] = right;
}

/* Read the three files and make the merged text afresh. False if a
 * file could not be read (shown empty, with the error). */
bool MergeWin::load()
{
    bool ok = true;
    for (int i = 0; i < 3; i++) {
        int p = k_others[i];
        te::Document* d = new te::Document;
        int e = te::load_file(*d, path_[p].c_str(), 0);
        /* A missing base is an empty one (git passes none when both
         * sides added the file). */
        if (e == ENOENT && p == P_BASE)
            e = 0;
        err_[p] = e;
        if (e)
            ok = false;
        dl_[p].set(LEFT, d);
        delete syn_[p];
        syn_[p] = 0;
        delete view_[p];
        view_[p] = 0;
        delete doc_[p];
        doc_[p] = d;
    }
    /* The merged text: the base, with what changed on one side only (or
     * the same way on both) applied, unless that is turned off. */
    long nb, nl, nr;
    tv::Line* lb = lines_of(*doc_[P_BASE], &nb);
    tv::Line* ll = lines_of(*doc_[P_LEFT], &nl);
    tv::Line* lr = lines_of(*doc_[P_RIGHT], &nr);
    tv::Merge3 m3;
    m3.set_algorithm(opt_.compare.algorithm);
    char* text = 0;
    size_t len = 0;
    if (lb && ll && lr && m3.compare(lb, nb, ll, nl, lr, nr, opt_.compare.flags))
        text = tv::merge_text(m3.chunks(), auto_merge_ ? m3.count() : 0, lb, nb, ll, lr,
                              tv::MARK_BASE, 0, &len);
    first_conflicts_ = m3.conflicts();
    free(lb);
    free(ll);
    free(lr);
    te::Document* md = new te::Document;
    if (text) {
        /* The line end at the end, as the base has it. */
        if (!final_eol(*doc_[P_BASE]) && len > 0 && text[len - 1] == '\n')
            len--;
        md->set_text(text, len);
        free(text);
    } else {
        ok = false;
        tell(top_, "There is not enough memory to merge the files.");
    }
    md->set_crlf(doc_[P_BASE]->crlf());
    md->set_encoding(doc_[P_BASE]->encoding());
    delete syn_[P_MERGED];
    syn_[P_MERGED] = 0;
    delete view_[P_MERGED];
    view_[P_MERGED] = 0;
    delete doc_[P_MERGED];
    doc_[P_MERGED] = md;
    for (int i = 0; i < 3; i++)
        dl_[k_others[i]].set(RIGHT, md);
    for (int p = 0; p < P_COUNT; p++)
        new_view(p);
    saved_ = clean_ = false;
    disk_ = stamp_of(path_[P_MERGED].c_str());
    cur_group_ = -1;
    row_top_ = 0;
    rebuild();
    return ok;
}

/* Merge Again: the files read again, the merged text made afresh. */
void MergeWin::start_over()
{
    if (doc_[P_MERGED]->can_undo() &&
        ask(top_, "Start the merge over?\n\nYour changes to the merged text would be lost.",
            "Merge Again", 0, "Cancel") != 0)
        return;
    load();
    if (map_.groups() > 0)
        go_group(step_group(-1, true, nconflicts_ > 0));
    update_headers();
    update_all();
}

/* An other compared with the merged text, whole. */
bool MergeWin::full_map(int pane)
{
    long na, nb;
    tv::Line* a = lines_of(*doc_[pane], &na);
    tv::Line* b = lines_of(*doc_[P_MERGED], &nb);
    bool ok = false;
    if (a && b) {
        tv::Diff d;
        d.set_algorithm(opt_.compare.algorithm);
        d.compare_lines(a, na, b, nb, opt_.compare.flags);
        ok = rm_[pane].build(d.hunks(), d.count(), 0, a, na, b, nb);
    }
    if (!ok)
        rm_[pane].plain(na, nb);
    free(a);
    free(b);
    return ok;
}

/* Every comparison again, and the rows. */
void MergeWin::rebuild()
{
    for (int i = 0; i < 3; i++)
        full_map(k_others[i]);
    invalidate();
    const RowMap* m[P_COUNT] = { &rm_[P_LEFT], 0, &rm_[P_RIGHT], &rm_[P_BASE] };
    if (!map_.build(m))
        tell(top_, "There is not enough memory to show the merge.");
    classify();
}

void MergeWin::invalidate()
{
    for (int i = 0; i < k_spans; i++)
        spans_[i].key = -1;
    over_valid_ = false;
}

/* Which groups are conflicts: both sides changed there, differently,
 * and the merged text is still the base's. */
void MergeWin::classify()
{
    long n = map_.groups();
    nconflicts_ = 0;
    if (n > cap_conflict_) {
        unsigned char* p = (unsigned char*)realloc(conflict_, (size_t)n);
        if (!p) {
            cap_conflict_ = 0;
            free(conflict_);
            conflict_ = 0;
            return;
        }
        conflict_ = p;
        cap_conflict_ = n;
    }
    const te::Document& l = *doc_[P_LEFT];
    const te::Document& r = *doc_[P_RIGHT];
    for (long g = 0; g < n; g++) {
        unsigned f = map_.group_flags(g);
        bool c = (f & G_LEFT) && (f & G_RIGHT) && !(f & G_BASE);
        if (c) {
            long l0, ln, r0, rn;
            map_.group_lines(g, P_LEFT, &l0, &ln);
            map_.group_lines(g, P_RIGHT, &r0, &rn);
            bool same = ln == rn;
            for (long i = 0; same && i < ln; i++)
                same = l.length(l0 + i) == r.length(r0 + i) &&
                       memcmp(l.line(l0 + i), r.line(r0 + i), l.length(l0 + i)) == 0;
            c = !same;
        }
        conflict_[g] = c ? 1 : 0;
        if (c)
            nconflicts_++;
    }
}

/* ---- editing the merged text ---- */

void MergeWin::before_edit()
{
    edit_version_ = doc_[P_MERGED]->version();
}

void MergeWin::after_edit()
{
    if (doc_[P_MERGED]->version() != edit_version_)
        edited();
    follow(P_MERGED);
    update_headers();
    update_all();
}

/* The merged text changed: each comparison again around the change
 * (E8), and the rows. */
void MergeWin::edited()
{
    invalidate();
    te::Document& d = *doc_[P_MERGED];
    long first, tail;
    if (!d.take_edits(&first, &tail))
        return;
    long nm = compared_lines(d);
    long n_old = rm_[P_LEFT].lines(RIGHT);
    long hidden = d.lines() - nm;
    long ct = tail > 0 ? tail - hidden : 0;
    if (ct < 0)
        ct = 0;
    if (first > n_old)
        first = n_old;
    if (first > nm)
        first = nm;
    if (ct > n_old - first)
        ct = n_old - first;
    if (ct > nm - first)
        ct = nm - first;
    Edit e;
    e.side = RIGHT;
    e.first = first;
    e.old_end = n_old - ct;
    e.new_end = nm - ct;
    for (int i = 0; i < 3; i++) {
        int p = k_others[i];
        tv::Hunk* h;
        unsigned char* ign;
        long nh;
        bool failed;
        Reuse reuse;
        bool exact = rediff(rm_[p], e, dl_[p], opt_.compare, k_rediff_budget, &h, &ign, &nh,
                            &failed, &reuse);
        long na = compared_lines(*doc_[p]);
        if (!failed && exact && spare_.build(h, nh, ign, &dl_[p], na, nm, &reuse))
            rm_[p].swap(spare_);
        else
            full_map(p);
        free(h);
        free(ign);
    }
    const RowMap* m[P_COUNT] = { &rm_[P_LEFT], 0, &rm_[P_RIGHT], &rm_[P_BASE] };
    if (!map_.build(m))
        tell(top_, "There is not enough memory to show the merge.");
    classify();
    long r = map_.row_of(P_MERGED, view_[P_MERGED]->cursor().line);
    cur_group_ = r >= 0 ? map_.group_at(r) : -1;
}

/* Group g's lines of 'from' (and then the other side's) replace its
 * merged lines, as one undo step. */
void MergeWin::take(long g, int from, bool then_other)
{
    if (g < 0 || g >= map_.groups())
        return;
    int other = from == P_LEFT ? P_RIGHT : P_LEFT;
    long m0, mn, x0, xn, y0, yn;
    map_.group_lines(g, P_MERGED, &m0, &mn);
    map_.group_lines(g, from, &x0, &xn);
    map_.group_lines(g, other, &y0, &yn);
    te::Document& d = *doc_[P_MERGED];
    before_edit();
    d.break_merge();
    d.begin_group();
    te::replace_lines(d, m0, mn, *doc_[from], x0, xn);
    if (then_other)
        te::replace_lines(d, m0 + xn, 0, *doc_[other], y0, yn);
    d.end_group();
    d.break_merge();
    view_[P_MERGED]->set_cursor(te::Pos(m0, 0), false);
    after_edit();
}

/* ---- rows ---- */

void MergeWin::row_info(int pane, long r, tg::RowInfo* out)
{
    out->line = map_.line(pane, r);
    out->kind = tg::ROW_PLAIN;
    out->current = false;
    out->nspans = 0;
    out->spans = 0;
    long g = map_.group_at(r);
    if (g < 0)
        return;
    out->current = g == cur_group_;
    if (out->line < 0) {
        out->kind = tg::ROW_FILLER;
        return;
    }
    if (conflict_ && conflict_[g]) {
        out->kind = tg::ROW_CONFLICT;
        return;
    }
    unsigned f = map_.flags(r);
    if (pane == P_MERGED) {
        if (f & (G_LEFT | G_RIGHT))
            out->kind = tg::ROW_CHANGED;
        return;
    }
    if (!(f & k_bit[pane]))
        return;
    long ml = map_.line(P_MERGED, r);
    if (ml < 0) {
        out->kind = tg::ROW_ADDED;
        return;
    }
    out->kind = tg::ROW_CHANGED;
    /* What differs from the merged line, for the rows on screen. */
    long key = r * P_COUNT + pane;
    Spans& sp = spans_[key % k_spans];
    if (sp.key != key) {
        sp.key = key;
        sp.n = 0;
        const te::Document& a = *doc_[pane];
        const te::Document& b = *doc_[P_MERGED];
        long la = out->line;
        size_t an = a.length(la), bn = b.length(ml);
        if (an <= k_long_line && bn <= k_long_line) {
            linediff_.compare(a.line(la), an, b.line(ml), bn, opt_.compare.flags);
            long n = linediff_.whole() ? (an > 0 ? 1 : 0) : linediff_.count_a();
            if (n > sp.cap) {
                tv::Span* q = (tv::Span*)realloc(sp.s, (size_t)n * sizeof(tv::Span));
                if (q) {
                    sp.s = q;
                    sp.cap = n;
                }
            }
            if (n <= sp.cap) {
                if (linediff_.whole()) {
                    if (n) {
                        sp.s[0].at = 0;
                        sp.s[0].n = an;
                    }
                } else {
                    for (long i = 0; i < n; i++)
                        sp.s[i] = linediff_.a(i);
                }
                sp.n = n;
            }
        }
    }
    out->nspans = sp.n;
    out->spans = sp.s;
}

long MergeWin::page() const
{
    long p = src_[P_MERGED].rows();
    return p > 0 ? p : 1;
}

void MergeWin::set_top(long top)
{
    long max = map_.rows() - 1;
    if (top > max)
        top = max;
    if (top < 0)
        top = 0;
    row_top_ = top;
    for (int p = 0; p < P_COUNT; p++)
        src_[p].set_top(top);
}

void MergeWin::follow(int pane)
{
    te::View& v = *view_[pane];
    v.follow();
    long r = map_.row_of(pane, v.cursor().line);
    if (r >= 0) {
        if (r < row_top_)
            set_top(r);
        else if (r >= row_top_ + page())
            set_top(r - page() + 1);
    }
    for (int p = 0; p < P_COUNT; p++)
        if (p != pane)
            view_[p]->set_left(v.left());
    if (r >= 0) {
        long g = map_.group_at(r);
        if (g >= 0)
            cur_group_ = g;
    }
}

void MergeWin::cursor_to_row(int pane, long row)
{
    long line = -1;
    for (long r = row; r < map_.rows() && line < 0; r++)
        line = map_.line(pane, r);
    for (long r = row; r >= 0 && line < 0; r--)
        line = map_.line(pane, r);
    if (line < 0)
        line = 0;
    view_[pane]->set_cursor(te::Pos(line, 0), false);
}

void MergeWin::go_group(long g)
{
    if (g < 0 || g >= map_.groups())
        return;
    cur_group_ = g;
    long r = map_.group_row(g);
    long n = map_.group_rows(g);
    long top = r - page() / 3;
    if (n > page() - page() / 3)
        top = r - 1;
    set_top(top);
    for (int p = 0; p < P_COUNT; p++) {
        cursor_to_row(p, r);
        view_[p]->set_left(0);
    }
    update_all();
}

/* The group of the merged pane's cursor, or the current one. */
long MergeWin::group_here() const
{
    if (cur_group_ >= 0)
        return cur_group_;
    long r = map_.row_of(focus_, view_[focus_]->cursor().line);
    return r >= 0 ? map_.group_at(r) : -1;
}

/* The next or previous group (or conflict) from group g; from the
 * cursor when g is -1. -1 when there is none. */
long MergeWin::step_group(long g, bool forward, bool conflicts_only) const
{
    long n = map_.groups();
    long k;
    if (g >= 0) {
        k = forward ? g + 1 : g - 1;
    } else {
        long r = map_.row_of(focus_, view_[focus_]->cursor().line);
        if (r < 0)
            r = 0;
        k = map_.group_from(r);
        if (!forward)
            k--;
        else if (k < n && map_.group_row(k) <= r && view_[focus_]->cursor().line > 0)
            k++;
    }
    while (k >= 0 && k < n && conflicts_only && !(conflict_ && conflict_[k]))
        k += forward ? 1 : -1;
    return k >= 0 && k < n ? k : -1;
}

void MergeWin::update_all()
{
    for (int p = 0; p < P_COUNT; p++)
        if (grid_[p] && XtIsManaged(grid_[p]))
            TwGridDamage(grid_[p]);
    update_scrollbar();
    update_status();
    for (int k = 0; k < 2; k++)
        if (strip_[k] && XtIsRealized(strip_[k]))
            draw_strip(k);
    if (over_ && XtIsRealized(over_))
        draw_overview();
}

void MergeWin::update_scrollbar()
{
    long rows = map_.rows();
    int pg = (int)page();
    int max = (int)rows + pg - 1;
    if (max < 1)
        max = 1;
    int value = (int)row_top_;
    if (value > max - pg)
        value = max - pg;
    if (value < 0)
        value = 0;
    in_scroll_update_ = true;
    XtVaSetValues(scroll_, XmNmaximum, max, XmNsliderSize, pg < max ? pg : max, XmNvalue, value,
                  XmNpageIncrement, pg > 1 ? pg - 1 : 1, (char*)0);
    in_scroll_update_ = false;
}

void MergeWin::update_headers()
{
    for (int p = 0; p < P_COUNT; p++) {
        char b[2300];
        const te::Document& d = *doc_[p];
        const char* note = "";
        if (p == P_MERGED)
            note = d.modified() ? " [modified]" : !saved_ ? " [not saved]" : "";
        /* The note first: long paths are cut off at the right. */
        snprintf(b, sizeof(b), " %s%s%s: %.2000s", k_pane_title[p], note,
                 err_[p] ? "  (could not be read)" : "", path_[p].c_str());
        if (strcmp(hdr_text_[p].c_str(), b) != 0) {
            hdr_text_[p] = b;
            set_label(hdr_[p], b);
        }
    }
}

void MergeWin::update_status()
{
    char b[700];
    b[0] = 0;
    for (int p = 0; p < P_COUNT && !b[0]; p++)
        if (err_[p])
            snprintf(b, sizeof(b), " %.400s: %s", path_[p].c_str(), strerror(err_[p]));
    if (!b[0]) {
        long n = map_.groups();
        char where[120];
        where[0] = 0;
        if (cur_group_ >= 0 && cur_group_ < n) {
            long k = 0;
            bool c = conflict_ && conflict_[cur_group_];
            for (long g = 0; g <= cur_group_; g++)
                if (!c || conflict_[g])
                    k++;
            snprintf(where, sizeof(where), "%s %ld of %ld,", c ? "Conflict" : "Difference", k,
                     c ? nconflicts_ : n);
        }
        if (nconflicts_ > 0)
            snprintf(b, sizeof(b), " %s %ld conflict%s left, %ld difference%s     "
                     "Alt+Right takes the left, Alt+Left the right",
                     where, nconflicts_, nconflicts_ == 1 ? "" : "s", n, n == 1 ? "" : "s");
        else if (n > 0)
            snprintf(b, sizeof(b), " %s no conflicts left, %ld difference%s%s", where, n,
                     n == 1 ? "" : "s", first_conflicts_ > 0 ? "" : " (none conflicted)");
        else
            snprintf(b, sizeof(b), " The three files are the same");
    }
    if (overwrite_) {
        size_t n = strlen(b);
        snprintf(b + n, sizeof(b) - n, "%sOVR", n ? "     " : " ");
    }
    set_label(status_, b);
}

/* ---- the overview bar and the strips ---- */

void MergeWin::overview_build()
{
    Dimension h = 0;
    XtVaGetValues(over_, XmNheight, &h, (char*)0);
    if (over_valid_ && (int)h == over_h_)
        return;
    free(over_kind_);
    over_h_ = h;
    over_kind_ = (unsigned char*)calloc((size_t)(h > 0 ? h : 1), 1);
    over_valid_ = true;
    long rows = map_.rows();
    if (!over_kind_ || rows <= 0 || h < 4)
        return;
    int usable = h - 4;
    for (long g = 0; g < map_.groups(); g++) {
        int k = conflict_ && conflict_[g] ? K_CONFLICT : K_CHANGED;
        long r = map_.group_row(g), n = map_.group_rows(g);
        int y0 = (int)((double)r * usable / rows);
        int y1 = (int)((double)(r + n) * usable / rows);
        if (y1 <= y0)
            y1 = y0 + 1;
        for (int y = y0; y < y1 && y < usable; y++)
            if (over_kind_[y] != K_CONFLICT)
                over_kind_[y] = (unsigned char)k;
    }
}

void MergeWin::draw_overview()
{
    if (!gc_ || !XtIsRealized(over_))
        return;
    overview_build();
    Display* dpy = XtDisplay(over_);
    Window w = XtWindow(over_);
    Dimension width = 0;
    XtVaGetValues(over_, XmNwidth, &width, (char*)0);
    XSetForeground(dpy, gc_, px_[K_NONE]);
    XFillRectangle(dpy, w, gc_, 0, 0, width, (unsigned)over_h_);
    int usable = over_h_ - 4;
    if (usable <= 0 || !over_kind_)
        return;
    for (int y = 0; y < usable;) {
        int k = over_kind_[y];
        int e = y + 1;
        while (e < usable && over_kind_[e] == k)
            e++;
        if (k != K_NONE) {
            XSetForeground(dpy, gc_, px_[k]);
            XFillRectangle(dpy, w, gc_, 2, y + 2, width > 4 ? width - 4 : 1, (unsigned)(e - y));
        }
        y = e;
    }
    long rows = map_.rows();
    if (rows > 0) {
        int y0 = (int)((double)row_top_ * usable / rows);
        int y1 = (int)((double)(row_top_ + page()) * usable / rows);
        if (y1 > usable)
            y1 = usable;
        if (y1 < y0 + 2)
            y1 = y0 + 2;
        XSetForeground(dpy, gc_, px_[K_VIEW]);
        XDrawRectangle(dpy, w, gc_, 0, y0 + 1, width > 1 ? width - 1 : 1, (unsigned)(y1 - y0 + 1));
    }
}

void MergeWin::overview_click(int y)
{
    long rows = map_.rows();
    int usable = over_h_ - 4;
    if (rows <= 0 || usable <= 0)
        return;
    long r = (long)((double)(y - 2) * rows / usable);
    set_top(r - page() / 2);
    long g = map_.group_at(r);
    if (g >= 0) {
        cur_group_ = g;
        for (int p = 0; p < P_COUNT; p++)
            cursor_to_row(p, map_.group_row(g));
    } else {
        for (int p = 0; p < P_COUNT; p++)
            cursor_to_row(p, row_top_ + page() / 3);
    }
    update_all();
}

/* Where group g is on strip k: each of its two panes' lines, from the
 * first row with a line to the last; none: a line at the group's top. */
void MergeWin::band(int k, long g, long first, int y[2][2]) const
{
    const int margin = 2;
    long r0 = map_.group_row(g), n = map_.group_rows(g);
    for (int s = 0; s < 2; s++) {
        int pane = k_strip_pane[k][s];
        long a = -1, b = -1;
        for (long r = r0; r < r0 + n; r++)
            if (map_.line(pane, r) >= 0) {
                if (a < 0)
                    a = r;
                b = r;
            }
        if (a < 0) {
            y[s][0] = y[s][1] = margin + (int)(r0 - first) * cell_h_;
        } else {
            y[s][0] = margin + (int)(a - first) * cell_h_;
            y[s][1] = margin + (int)(b + 1 - first) * cell_h_;
        }
    }
}

void MergeWin::draw_strip(int k)
{
    if (!gc_ || !XtIsRealized(strip_[k]))
        return;
    Display* dpy = XtDisplay(strip_[k]);
    Window w = XtWindow(strip_[k]);
    Dimension width = 0, height = 0;
    XtVaGetValues(strip_[k], XmNwidth, &width, XmNheight, &height, (char*)0);
    XSetForeground(dpy, gc_, px_[K_NONE]);
    XFillRectangle(dpy, w, gc_, 0, 0, width, height);
    unsigned bit = k_bit[k_strip_other[k]];
    long first = row_top_, last = row_top_ + page();
    for (long g = map_.group_from(first); g < map_.groups() && map_.group_row(g) < last; g++) {
        if (!(map_.group_flags(g) & bit))
            continue;
        int y[2][2];
        band(k, g, first, y);
        XPoint p[4];
        p[0].x = 0;
        p[0].y = (short)y[0][0];
        p[1].x = (short)width;
        p[1].y = (short)y[1][0];
        p[2].x = (short)width;
        p[2].y = (short)y[1][1];
        p[3].x = 0;
        p[3].y = (short)y[0][1];
        bool c = conflict_ && conflict_[g];
        XSetForeground(dpy, gc_, px_[c ? K_CONFLICT : K_CHANGED]);
        XFillPolygon(dpy, w, gc_, p, 4, Convex, CoordModeOrigin);
        XSetForeground(dpy, gc_, px_[g == cur_group_ ? K_CURRENT : K_OUTLINE]);
        XSetLineAttributes(dpy, gc_, g == cur_group_ ? 2 : 1, LineSolid, CapButt, JoinMiter);
        XDrawLine(dpy, w, gc_, p[0].x, p[0].y, p[1].x, p[1].y);
        XDrawLine(dpy, w, gc_, p[3].x, p[3].y, p[2].x, p[2].y);
        XSetLineAttributes(dpy, gc_, 1, LineSolid, CapButt, JoinMiter);
        /* The take button: on the other's side, pointing at the merged
         * text. */
        int bs = strip_button_size(cell_h_), gap = ttr::scaled(3);
        int s = k == 0 ? 0 : 1;
        int bx = k == 0 ? gap : (int)width - gap - bs;
        int by = y[s][0] + (cell_h_ - bs) / 2;
        draw_strip_button(dpy, w, gc_, spx_, bx, by, bs, k == 0 ? SB_RIGHT : SB_LEFT,
                          k == hover_strip_ && g == hover_group_);
    }
}

/* The group whose take button is at x, y on strip k, or -1. */
long MergeWin::strip_hit(int k, int x, int y) const
{
    Dimension width = 0;
    XtVaGetValues(strip_[k], XmNwidth, &width, (char*)0);
    int bs = strip_button_size(cell_h_), gap = ttr::scaled(3), slack = 2;
    int bx = k == 0 ? gap : (int)width - gap - bs;
    if (x < bx - slack || x >= bx + bs + slack)
        return -1;
    unsigned bit = k_bit[k_strip_other[k]];
    long first = row_top_, last = row_top_ + page();
    int s = k == 0 ? 0 : 1;
    for (long g = map_.group_from(first); g < map_.groups() && map_.group_row(g) < last; g++) {
        if (!(map_.group_flags(g) & bit))
            continue;
        int b[2][2];
        band(k, g, first, b);
        int by = b[s][0] + (cell_h_ - bs) / 2;
        if (y >= by - slack && y < by + bs + slack)
            return g;
    }
    return -1;
}

void MergeWin::strip_pointer(int k, int x, int y, bool inside)
{
    long g = inside ? strip_hit(k, x, y) : -1;
    if (g == hover_group_ && (g < 0 || k == hover_strip_))
        return;
    int old = hover_strip_;
    hover_strip_ = k;
    hover_group_ = g;
    draw_strip(old);
    if (old != k)
        draw_strip(k);
}

/* An arrow clicked: that side's lines replace the merged ones; with
 * Shift, the other side's follow them. */
void MergeWin::strip_click(int k, int x, int y, bool shift)
{
    long g = strip_hit(k, x, y);
    if (g < 0)
        return;
    cur_group_ = g;
    take(g, k_strip_other[k], shift);
}

/* ---- saving ---- */

/* The merged text with each conflict left between markers, in git's
 * diff3 style. */
char* MergeWin::marked_text(size_t* n) const
{
    const te::Document& m = *doc_[P_MERGED];
    long nm = compared_lines(m);
    Buf out;
    long at = 0;
    for (long g = 0; g <= map_.groups(); g++) {
        long m0 = nm, mn = 0;
        bool c = g < map_.groups() && conflict_ && conflict_[g];
        if (g < map_.groups()) {
            if (!c)
                continue;
            map_.group_lines(g, P_MERGED, &m0, &mn);
        }
        for (long i = at; i < m0; i++) {
            out.append(m.line(i), m.length(i));
            if (i + 1 < nm || final_eol(m))
                out.append("\n", 1);
        }
        at = m0 + mn;
        if (!c)
            break;
        static const char* const mark[4] = { "<<<<<<< ", "||||||| ", "=======", ">>>>>>> " };
        static const int part[3] = { P_LEFT, P_MERGED, P_RIGHT };
        for (int k = 0; k < 4; k++) {
            out.append(mark[k], strlen(mark[k]));
            if (k != 2) {
                int pane = k == 0 ? P_LEFT : k == 1 ? P_BASE : P_RIGHT;
                const char* l = label_[pane].empty() ? path_[pane].c_str() : label_[pane].c_str();
                out.append(l, strlen(l));
            }
            out.append("\n", 1);
            if (k == 3)
                break;
            const te::Document& d = *doc_[part[k == 2 ? 2 : k]];
            long first, count;
            map_.group_lines(g, part[k == 2 ? 2 : k], &first, &count);
            for (long i = first; i < first + count; i++) {
                out.append(d.line(i), d.length(i));
                out.append("\n", 1);
            }
        }
    }
    *n = out.n;
    return out.take();
}

bool MergeWin::save()
{
    te::Document& d = *doc_[P_MERGED];
    const char* path = path_[P_MERGED].c_str();
    if (nconflicts_ > 0) {
        char m[300];
        snprintf(m, sizeof(m),
                 "%ld conflict%s left.\n\nSave the merged text with conflict markers for %s?",
                 nconflicts_, nconflicts_ == 1 ? " is" : "s are", nconflicts_ == 1 ? "it" : "them");
        if (ask(top_, m, "Save with Markers", 0, "Cancel") != 0)
            return false;
    }
    Stamp now = stamp_of(path);
    if (saved_ && disk_.exists && now != disk_) {
        char m[2300];
        snprintf(m, sizeof(m),
                 "%.2000s\n\nwas changed by another program since ttrm saved it.\nSave over it?",
                 path);
        if (ask(top_, m, "Save", 0, "Cancel") != 0)
            return false;
    }
    int e;
    if (nconflicts_ > 0) {
        size_t n;
        char* t = marked_text(&n);
        if (!t) {
            e = ENOMEM;
        } else {
            te::Document out;
            out.adopt_text(t, n);
            out.set_crlf(d.crlf());
            out.set_encoding(d.encoding());
            e = te::save_file(out, path, 0);
        }
    } else {
        e = te::save_file(d, path, 0);
    }
    if (e) {
        char m[2300];
        snprintf(m, sizeof(m), "Could not save %.2000s:\n%s", path, strerror(e));
        tell(top_, m);
        return false;
    }
    d.mark_saved();
    saved_ = true;
    clean_ = nconflicts_ == 0;
    disk_ = stamp_of(path);
    update_headers();
    update_status();
    return true;
}

bool MergeWin::ask_saves()
{
    if (saved_ && !doc_[P_MERGED]->modified())
        return true;
    char m[2300];
    snprintf(m, sizeof(m), "Save the merged text to %.2000s?", path_[P_MERGED].c_str());
    int a = ask(top_, m, "Save", "Discard", "Cancel");
    if (a == 0)
        return save();
    return a == 1;
}

/* ---- find, go to line ---- */

void MergeWin::find(bool forward)
{
    if (find_text_.empty())
        return;
    te::View& v = *view_[focus_];
    bool wrapped = false;
    if (!v.find(find_text_.c_str(), forward, false, &wrapped)) {
        XBell(XtDisplay(form_), 0);
        char m[600];
        snprintf(m, sizeof(m), " Not found: %.500s", find_text_.c_str());
        set_label(status_, m);
        return;
    }
    clamp_cursor(focus_);
    follow(focus_);
    update_all();
    if (wrapped)
        set_label(status_, forward ? " Found from the start again" : " Found from the end again");
}

void MergeWin::goto_line()
{
    ttr::Str s;
    char cur[32], label[60];
    sprintf(cur, "%ld", view_[focus_]->cursor().line + 1);
    sprintf(label, "Line of the %s file:", k_pane_name[focus_]);
    if (!ask_text(top_, "Go to Line", label, cur, &s))
        return;
    long line = atol(s.c_str());
    long n = compared_lines(*doc_[focus_]);
    if (line < 1 || n == 0)
        return;
    if (line > n)
        line = n;
    view_[focus_]->set_cursor(te::Pos(line - 1, 0), false);
    long r = map_.row_of(focus_, line - 1);
    if (r >= 0)
        set_top(r - page() / 3);
    follow(focus_);
    update_all();
}

/* ---- the clipboard ---- */

void MergeWin::own_clipboard(Time t)
{
    if (!XtOwnSelection(grid_[P_MERGED], atoms_.clipboard, t, convert_sel, lose_sel, 0)) {
        free(clipboard_);
        clipboard_ = 0;
        clipboard_len_ = 0;
    }
}

Boolean MergeWin::convert(Atom sel, Atom target, Atom* type, XtPointer* value,
                          unsigned long* length, int* format)
{
    if (sel != atoms_.clipboard)
        return False;
    return convert_text(atoms_, clipboard_, clipboard_len_, target, type, value, length, format);
}

void MergeWin::lost(Atom sel)
{
    if (sel == atoms_.clipboard) {
        free(clipboard_);
        clipboard_ = 0;
        clipboard_len_ = 0;
    }
}

void MergeWin::request_paste(Atom sel, Time t)
{
    XtGetSelectionValue(grid_[P_MERGED], sel, atoms_.utf8, got_paste_cb, 0, t);
}

void MergeWin::got_paste(Widget w, Atom sel, Atom type, XtPointer value, unsigned long length,
                         int format, bool second_try)
{
    if (value && format == 8 && type == atoms_.utf8 && !second_try) {
        before_edit();
        view_[P_MERGED]->paste((const char*)value, (size_t)length);
        after_edit();
    } else if (value && format == 8 && (type == XA_STRING || type == atoms_.text)) {
        size_t o;
        char* u = latin1_to_utf8((const char*)value, length, &o);
        if (u) {
            before_edit();
            view_[P_MERGED]->paste(u, o);
            after_edit();
        }
        free(u);
    } else if (!second_try) {
        XtGetSelectionValue(w, sel, XA_STRING, got_paste_string_cb, 0, now());
    }
    if (value)
        XtFree((char*)value);
}

/* ---- input ---- */

void MergeWin::clamp_cursor(int pane)
{
    te::View& v = *view_[pane];
    const te::Document& d = *doc_[pane];
    long n = compared_lines(d);
    if (n > 0 && v.cursor().line >= n)
        v.set_cursor(te::Pos(n - 1, d.length(n - 1)), v.has_selection());
}

te::Pos MergeWin::pos_at(int pane, int col, int row) const
{
    long r = row_top_ + row;
    long line = map_.line(pane, r);
    const te::Document& d = *doc_[pane];
    if (line < 0) {
        for (long k = r + 1; k < map_.rows() && line < 0; k++)
            line = map_.line(pane, k);
        if (line >= 0)
            return te::Pos(line, 0);
        long n = compared_lines(d);
        return n > 0 ? te::Pos(n - 1, d.length(n - 1)) : te::Pos(0, 0);
    }
    int x = col - src_[pane].gutter() + view_[pane]->left();
    if (x < 0)
        x = 0;
    return view_[pane]->pos_at(line, x);
}

void MergeWin::after_move()
{
    clamp_cursor(focus_);
    follow(focus_);
    update_all();
}

void MergeWin::key(int pane, TwGridCallbackStruct* cb)
{
    KeySym ks = cb->keysym;
    unsigned state = cb->state;
    bool ctrl = (state & ControlMask) != 0, shift = (state & ShiftMask) != 0;
    bool alt = (state & Mod1Mask) != 0;
    focus_ = pane;
    te::View& v = *view_[pane];
    bool editable = pane == P_MERGED;
    if (alt) {
        switch (ks) {
        case XK_Down: case XK_KP_Down:
            command(ctrl ? (int)M_NEXT_CONFLICT : (int)CMD_NEXT_DIFF);
            return;
        case XK_Up: case XK_KP_Up:
            command(ctrl ? (int)M_PREV_CONFLICT : (int)CMD_PREV_DIFF);
            return;
        case XK_Next: case XK_KP_Next: command(M_NEXT_CONFLICT); return;
        case XK_Prior: case XK_KP_Prior: command(M_PREV_CONFLICT); return;
        case XK_Home: case XK_KP_Home: command(CMD_FIRST_DIFF); return;
        case XK_End: case XK_KP_End: command(CMD_LAST_DIFF); return;
        case XK_Right: case XK_KP_Right: command(M_TAKE_LEFT); return;
        case XK_Left: case XK_KP_Left: command(M_TAKE_RIGHT); return;
        case XK_bracketright: command(M_TAKE_LEFT_RIGHT); return;
        case XK_bracketleft: command(M_TAKE_RIGHT_LEFT); return;
        case XK_BackSpace: command(CMD_UNDO); return;
        default: return;
        }
    }
    if (ks == XK_F5 && !ctrl) {
        command(CMD_RECOMPARE);
        return;
    }
    if (ks == XK_F3 && !ctrl) {
        command(shift ? CMD_FIND_PREV : CMD_FIND_NEXT);
        return;
    }
    if (ks == XK_Escape) {
        v.clear_selection();
        update_all();
        return;
    }
    if (ks == XK_F6 || (ctrl && (ks == XK_Tab || ks == XK_ISO_Left_Tab))) {
        /* The panes in the order they are shown. */
        static const int order[P_COUNT] = { P_LEFT, P_MERGED, P_RIGHT, P_BASE };
        int n = show_base_ ? 4 : 3, i = 0;
        while (order[i] != pane)
            i++;
        bool back = shift || ks == XK_ISO_Left_Tab;
        int next = order[(i + (back ? n - 1 : 1)) % n];
        XmProcessTraversal(grid_[next], XmTRAVERSE_CURRENT);
        return;
    }
    if (ctrl) {
        switch (ks) {
        case XK_q: case XK_Q: command(CMD_QUIT); return;
        case XK_s: case XK_S: command(CMD_SAVE); return;
        case XK_z: case XK_Z: command(shift ? CMD_REDO : CMD_UNDO); return;
        case XK_y: case XK_Y: command(CMD_REDO); return;
        case XK_c: case XK_C: case XK_Insert: case XK_KP_Insert: command(CMD_COPY); return;
        case XK_x: case XK_X: command(CMD_CUT); return;
        case XK_v: case XK_V: command(CMD_PASTE); return;
        case XK_a: case XK_A: command(CMD_SELECT_ALL); return;
        case XK_f: case XK_F: command(CMD_FIND); return;
        case XK_g: case XK_G: command(CMD_GOTO); return;
        case XK_Home: case XK_KP_Home: v.move(te::MOVE_DOC_START, shift); after_move(); return;
        case XK_End: case XK_KP_End: v.move(te::MOVE_DOC_END, shift); after_move(); return;
        case XK_Left: case XK_KP_Left: v.move(te::MOVE_WORD_LEFT, shift); after_move(); return;
        case XK_Right: case XK_KP_Right: v.move(te::MOVE_WORD_RIGHT, shift); after_move(); return;
        case XK_Up: case XK_KP_Up: set_top(row_top_ - 1); update_all(); return;
        case XK_Down: case XK_KP_Down: set_top(row_top_ + 1); update_all(); return;
        case XK_BackSpace:
        case XK_Delete: case XK_KP_Delete:
            if (!editable)
                return;
            before_edit();
            if (!v.has_selection())
                v.move(ks == XK_BackSpace ? te::MOVE_WORD_LEFT : te::MOVE_WORD_RIGHT, true);
            if (ks == XK_BackSpace)
                v.backspace();
            else
                v.del();
            after_edit();
            return;
        default:
            return;
        }
    }
    te::Move m;
    switch (ks) {
    case XK_Left: case XK_KP_Left: m = te::MOVE_LEFT; break;
    case XK_Right: case XK_KP_Right: m = te::MOVE_RIGHT; break;
    case XK_Up: case XK_KP_Up: m = te::MOVE_UP; break;
    case XK_Down: case XK_KP_Down: m = te::MOVE_DOWN; break;
    case XK_Home: case XK_KP_Home: m = te::MOVE_HOME; break;
    case XK_End: case XK_KP_End: m = te::MOVE_END; break;
    case XK_Prior: case XK_KP_Prior:
    case XK_Next: case XK_KP_Next: {
        bool up = ks == XK_Prior || ks == XK_KP_Prior;
        long r = map_.row_of(pane, v.cursor().line);
        long d = page() > 1 ? page() - 1 : 1;
        set_top(row_top_ + (up ? -d : d));
        if (r >= 0) {
            te::Pos anchor = v.anchor();
            long to = up ? r - d : r + d;
            cursor_to_row(pane, to < 0 ? 0 : to >= map_.rows() ? map_.rows() - 1 : to);
            if (shift)
                v.set_anchor(anchor);
        }
        after_move();
        return;
    }
    case XK_Insert: case XK_KP_Insert:
        if (shift) {
            command(CMD_PASTE);
        } else if (!alt) {
            overwrite_ = !overwrite_;
            for (int p = 0; p < P_COUNT; p++) {
                if (view_[p])
                    view_[p]->overwrite = overwrite_;
                src_[p].redraw_all();
                TwGridDamage(grid_[p]);
            }
            update_status();
        }
        return;
    default:
        if (!editable) {
            if (cb->text_len > 0 || ks == XK_Return || ks == XK_BackSpace || ks == XK_Delete)
                XBell(XtDisplay(form_), 0);
            return;
        }
        before_edit();
        switch (ks) {
        case XK_Return: case XK_KP_Enter:
            v.newline();
            break;
        case XK_Tab: case XK_ISO_Left_Tab:
            v.tab(shift || ks == XK_ISO_Left_Tab);
            break;
        case XK_BackSpace:
            v.backspace();
            break;
        case XK_Delete: case XK_KP_Delete:
            if (shift) {
                command(CMD_CUT);
                return;
            }
            v.del();
            break;
        default: {
            if (cb->text_len <= 0)
                return;
            char t[256];
            int n = key_text(cb->text, cb->text_len, t, sizeof(t));
            if (n <= 0 || (unsigned char)t[0] < 0x20 || t[0] == 0x7f)
                return;
            v.type(t, (size_t)n);
            break;
        }
        }
        after_edit();
        return;
    }
    v.move(m, shift);
    after_move();
}

void MergeWin::pointer(int pane, TwGridCallbackStruct* cb)
{
    te::View& v = *view_[pane];
    if (cb->reason == TW_CR_BUTTON_PRESS) {
        switch (cb->button) {
        case 1:
            XmProcessTraversal(grid_[pane], XmTRAVERSE_CURRENT);
            focus_ = pane;
            v.set_cursor(pos_at(pane, cb->col, cb->row), (cb->state & ShiftMask) != 0);
            selecting_ = true;
            follow(pane);
            update_all();
            break;
        case 2:
            if (pane != P_MERGED)
                break;
            XmProcessTraversal(grid_[pane], XmTRAVERSE_CURRENT);
            focus_ = pane;
            v.set_cursor(pos_at(pane, cb->col, cb->row), false);
            request_paste(XA_PRIMARY, cb->event ? cb->event->xbutton.time : now());
            break;
        case 4: case 5:
            if (cb->state & ShiftMask) {
                int l = v.left() + (cb->button == 4 ? -8 : 8);
                for (int p = 0; p < P_COUNT; p++)
                    view_[p]->set_left(l);
            } else {
                set_top(row_top_ + (cb->button == 4 ? -3 : 3));
            }
            update_all();
            break;
        default:
            break;
        }
        return;
    }
    if (cb->reason == TW_CR_MOTION && selecting_ && (cb->state & Button1Mask)) {
        int row = cb->row < 0 ? 0 : cb->row >= page() ? (int)page() - 1 : cb->row;
        v.set_cursor(pos_at(pane, cb->col, row), true);
        update_all();
        return;
    }
    if (cb->reason == TW_CR_BUTTON_RELEASE && cb->button == 1)
        selecting_ = false;
}

void MergeWin::resized(int pane, TwGridCallbackStruct* cb)
{
    src_[pane].set_size(cb->cols, cb->rows);
    TwGridGetCellSize(grid_[pane], &cell_w_, &cell_h_);
    over_valid_ = false;
    TwGridDamage(grid_[pane]);
    update_scrollbar();
    for (int k = 0; k < 2; k++)
        if (XtIsRealized(strip_[k]))
            draw_strip(k);
}

void MergeWin::focused(int pane, bool in)
{
    if (!in)
        return;
    focus_ = pane;
    for (int p = 0; p < P_COUNT; p++) {
        src_[p].set_cursor_visible(p == pane);
        if (XtIsManaged(grid_[p]))
            TwGridDamage(grid_[p]);
    }
}

void MergeWin::scrolled(int value)
{
    if (in_scroll_update_)
        return;
    set_top(value);
    for (int p = 0; p < P_COUNT; p++)
        if (XtIsManaged(grid_[p]))
            TwGridDamage(grid_[p]);
    draw_strip(0);
    draw_strip(1);
    draw_overview();
}

/* ---- commands ---- */

void MergeWin::set_flags(unsigned clear, unsigned set)
{
    opt_.compare.flags = (opt_.compare.flags & ~clear) | set;
    sync_toggles();
    save_settings();
    rebuild();
    long r = map_.row_of(P_MERGED, view_[P_MERGED]->cursor().line);
    cur_group_ = r >= 0 ? map_.group_at(r) : -1;
    update_all();
}

void MergeWin::command(int cmd)
{
    const unsigned space = tv::IGNORE_TRAILING_SPACE | tv::IGNORE_SPACE_CHANGE | tv::IGNORE_ALL_SPACE;
    te::View& v = *view_[focus_];
    switch (cmd) {
    case CMD_RECOMPARE:
        start_over();
        break;
    case CMD_SAVE:
        save();
        break;
    case CMD_QUIT:
        if (!ask_saves())
            break;
        /* As git's mergetool: 0 only when the merged file was saved with
         * no conflicts left. */
        exit(git_ && !clean_ ? 1 : 0);
        break;
    case CMD_UNDO:
    case CMD_REDO: {
        te::View& mv = *view_[P_MERGED];
        if (!(cmd == CMD_REDO ? mv.redo() : mv.undo()))
            break;
        edited();
        focus_ = P_MERGED;
        follow(P_MERGED);
        update_headers();
        update_all();
        break;
    }
    case CMD_CUT:
        if (v.has_selection() && focus_ == P_MERGED) {
            free(clipboard_);
            before_edit();
            clipboard_ = v.cut(&clipboard_len_);
            own_clipboard(now());
            after_edit();
        }
        break;
    case CMD_COPY:
        if (v.has_selection()) {
            free(clipboard_);
            clipboard_ = v.copy(&clipboard_len_);
            own_clipboard(now());
        }
        break;
    case CMD_PASTE:
        if (focus_ == P_MERGED)
            request_paste(atoms_.clipboard, now());
        break;
    case CMD_SELECT_ALL:
        v.select_all();
        clamp_cursor(focus_);
        update_all();
        break;
    case CMD_FIND: {
        ttr::Str init = find_text_;
        if (v.has_selection()) {
            te::Pos a, b;
            v.selection(&a, &b);
            if (a.line == b.line) {
                size_t n;
                char* t = v.copy(&n);
                if (t)
                    init = t;
                free(t);
            }
        }
        ttr::Str s;
        if (ask_text(top_, "Find", "Find:", init.c_str(), &s) && !s.empty()) {
            find_text_ = s;
            find(true);
        }
        break;
    }
    case CMD_FIND_NEXT:
    case CMD_FIND_PREV:
        if (find_text_.empty())
            command(CMD_FIND);
        else
            find(cmd == CMD_FIND_NEXT);
        break;
    case CMD_GOTO:
        goto_line();
        break;
    case CMD_NEXT_DIFF:
    case CMD_PREV_DIFF:
    case M_NEXT_CONFLICT:
    case M_PREV_CONFLICT: {
        bool fwd = cmd == CMD_NEXT_DIFF || cmd == M_NEXT_CONFLICT;
        bool conf = cmd == M_NEXT_CONFLICT || cmd == M_PREV_CONFLICT;
        long g = step_group(cur_group_, fwd, conf);
        if (g >= 0)
            go_group(g);
        else
            XBell(XtDisplay(form_), 0);
        break;
    }
    case CMD_FIRST_DIFF:
        go_group(map_.groups() > 0 ? 0 : -1);
        break;
    case CMD_LAST_DIFF:
        go_group(map_.groups() - 1);
        break;
    case M_TAKE_LEFT:
    case M_TAKE_RIGHT:
    case M_TAKE_LEFT_RIGHT:
    case M_TAKE_RIGHT_LEFT: {
        long g = group_here();
        int from = cmd == M_TAKE_LEFT || cmd == M_TAKE_LEFT_RIGHT ? P_LEFT : P_RIGHT;
        take(g, from, cmd == M_TAKE_LEFT_RIGHT || cmd == M_TAKE_RIGHT_LEFT);
        break;
    }
    case M_SHOW_BASE:
        show_base_ = XmToggleButtonGetState(t_base_) != 0;
        if (!show_base_ && focus_ == P_BASE)
            XmProcessTraversal(grid_[P_MERGED], XmTRAVERSE_CURRENT);
        layout();
        save_settings();
        update_all();
        break;
    case M_AUTO_MERGE:
        auto_merge_ = XmToggleButtonGetState(t_auto_) != 0;
        save_settings();
        start_over();
        break;
    case CMD_LINE_NUMBERS:
        opt_.line_numbers = XmToggleButtonGetState(t_numbers_) != 0;
        for (int p = 0; p < P_COUNT; p++)
            src_[p].set_line_numbers(opt_.line_numbers);
        save_settings();
        update_all();
        break;
    case CMD_WHITESPACE:
        opt_.show_whitespace = XmToggleButtonGetState(t_space_) != 0;
        for (int p = 0; p < P_COUNT; p++) {
            view_[p]->show_whitespace = opt_.show_whitespace;
            src_[p].redraw_all();
        }
        save_settings();
        update_all();
        break;
    case CMD_SPACE_NONE: set_flags(space, 0); break;
    case CMD_SPACE_TRAILING: set_flags(space, tv::IGNORE_TRAILING_SPACE); break;
    case CMD_SPACE_CHANGE: set_flags(space, tv::IGNORE_SPACE_CHANGE); break;
    case CMD_SPACE_ALL: set_flags(space, tv::IGNORE_ALL_SPACE); break;
    case CMD_IGNORE_CASE:
        set_flags(tv::IGNORE_CASE, XmToggleButtonGetState(t_case_) ? tv::IGNORE_CASE : 0);
        break;
    case CMD_MYERS:
    case CMD_HISTOGRAM:
        opt_.compare.algorithm = cmd == CMD_MYERS ? tv::MYERS : tv::HISTOGRAM;
        set_flags(0, 0);
        break;
    case CMD_SETTINGS:
        settings_dialog(top_);
        break;
    case CMD_ABOUT:
        tell(top_, "ttrm, the ttr compare tool\n\n"
                   "Merges two files changed from a common base: the left and right\n"
                   "sides around the merged text, which is saved.");
        break;
    default:
        break;
    }
}

void MergeWin::save_settings()
{
    static const char* const header[] = {
        "# ttrm's settings, written by ttrm. Each line is name: value, as an",
        "# X resource of class TTRm would be.", 0
    };
    ttr::SettingsFile f;
    ttr::Str path = settings_path();
    f.load(path.c_str());
    f.set_header(header);
    unsigned fl = opt_.compare.flags;
    f.set("algorithm", opt_.compare.algorithm == tv::HISTOGRAM ? "histogram" : "myers");
    f.set("ignoreSpace", fl & tv::IGNORE_ALL_SPACE ? "all"
                         : fl & tv::IGNORE_SPACE_CHANGE ? "change"
                         : fl & tv::IGNORE_TRAILING_SPACE ? "trailing" : "none");
    f.set("ignoreCase", fl & tv::IGNORE_CASE ? "true" : "false");
    f.set("lineNumbers", opt_.line_numbers ? "true" : "false");
    f.set("showWhitespace", opt_.show_whitespace ? "true" : "false");
    f.set("autoMerge", auto_merge_ ? "true" : "false");
    f.set("showBase", show_base_ ? "true" : "false");
    f.save(path.c_str());
}

} /* namespace ttrm */
