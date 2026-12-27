#include "app.h"

#include "rediff.h"
#include "ui.h"
#include "../../te/diff.h"
#include "../../te/file.h"
#include "../../th/motif.h"
#include "../../tx/textfield.h"
#include "../core/scale.h"
#include "../core/settings.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <X11/Xatom.h>
#include <X11/keysym.h>
#include <Xm/CascadeB.h>
#include <Xm/DrawingA.h>
#include <Xm/Form.h>
#include <Xm/Label.h>
#include <Xm/MessageB.h>
#include <Xm/Protocols.h>
#include <Xm/PushB.h>
#include <Xm/RowColumn.h>
#include <Xm/ScrollBar.h>
#include <Xm/SelectioB.h>
#include <Xm/TextF.h>
#include <Xm/Separator.h>
#include <Xm/ToggleB.h>

namespace ttrm {

namespace {

/* Kinds of difference, for the overview bar and the strip. */
enum {
    K_NONE = 0,
    K_CHANGED,
    K_ADDED,        /* only the right side has lines */
    K_REMOVED,      /* only the left side has lines */
    K_IGNORED,
    K_CURRENT,
    K_OUTLINE,
    K_VIEW,
    K_ARROW
};

/* Lines longer than this are not compared inside (ttrm/DESIGN.md 4.2). */
const size_t k_long_line = 65536;
/* An edit is compared again on the spot up to this many lines of both
 * sides; past it, in a worker (E8). */
const long k_rediff_budget = 40000;
/* How often the files are checked for changes by other programs. */
const unsigned long k_watch_ms = 2000;

int hunk_kind(const RowMap& m, long i)
{
    if (m.ignored(i))
        return K_IGNORED;
    const tv::Hunk& h = m.hunk(i);
    return h.an == 0 ? K_ADDED : h.bn == 0 ? K_REMOVED : K_CHANGED;
}

/* ---- trampolines ---- */

App* app_of(Widget w)
{
    return (App*)Win::of(w);
}

#define APP(w) \
    App* a = app_of(w); \
    if (!a) \
        return

void input_cb(Widget w, XtPointer side, XtPointer call)
{
    APP(w);
    a->key((int)(long)side, (TwGridCallbackStruct*)call);
}

void pointer_cb(Widget w, XtPointer side, XtPointer call)
{
    APP(w);
    a->pointer((int)(long)side, (TwGridCallbackStruct*)call);
}

void resize_cb(Widget w, XtPointer side, XtPointer call)
{
    APP(w);
    a->resized((int)(long)side, (TwGridCallbackStruct*)call);
}

void focus_cb(Widget w, XtPointer side, XtPointer call)
{
    APP(w);
    a->focused((int)(long)side, ((TwGridCallbackStruct*)call)->reason == TW_CR_FOCUS_IN);
}

void scroll_cb(Widget w, XtPointer, XtPointer call)
{
    APP(w);
    a->scrolled(((XmScrollBarCallbackStruct*)call)->value);
}

void pipe_cb(XtPointer app, int*, XtInputId*)
{
    ((App*)app)->message();
}

void watch_cb(XtPointer app, XtIntervalId*)
{
    ((App*)app)->watch();
}

void close_cb(Widget w, XtPointer, XtPointer)
{
    APP(w);
    a->command(CMD_QUIT);
}

Boolean convert_sel(Widget w, Atom* sel, Atom* target, Atom* type, XtPointer* value,
                    unsigned long* length, int* format)
{
    App* a = app_of(w);
    return a ? a->convert(*sel, *target, type, value, length, format) : False;
}

void lose_sel(Widget w, Atom* sel)
{
    APP(w);
    a->lost(*sel);
}

void got_paste_cb(Widget w, XtPointer, Atom* sel, Atom* type, XtPointer value,
                  unsigned long* length, int* format)
{
    App* a = app_of(w);
    if (a)
        a->got_paste(w, *sel, *type, value, *length, *format, false);
    else
        XtFree((char*)value);
}

void got_paste_string_cb(Widget w, XtPointer, Atom* sel, Atom* type, XtPointer value,
                         unsigned long* length, int* format)
{
    App* a = app_of(w);
    if (a)
        a->got_paste(w, *sel, *type, value, *length, *format, true);
    else
        XtFree((char*)value);
}

void overview_cb(Widget w, XtPointer, XtPointer call)
{
    APP(w);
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
    APP(w);
    if (ev->type == MotionNotify && (ev->xmotion.state & Button1Mask))
        a->overview_click(ev->xmotion.y);
}

void strip_cb(Widget w, XtPointer, XtPointer call)
{
    APP(w);
    XmDrawingAreaCallbackStruct* cb = (XmDrawingAreaCallbackStruct*)call;
    if (cb->reason == XmCR_EXPOSE) {
        if (!cb->event || cb->event->xexpose.count == 0)
            a->draw_strip();
    } else if (cb->reason == XmCR_INPUT && cb->event && cb->event->type == ButtonPress &&
               cb->event->xbutton.button == Button1) {
        a->strip_click(cb->event->xbutton.x, cb->event->xbutton.y,
                       (cb->event->xbutton.state & ShiftMask) != 0);
    }
}

/* The pointer over the strip: which button it is on, and Shift. */
void strip_motion(Widget w, XtPointer, XEvent* ev, Boolean*)
{
    APP(w);
    if (ev->type == MotionNotify)
        a->strip_pointer(ev->xmotion.x, ev->xmotion.y, ev->xmotion.state, true);
    else if (ev->type == EnterNotify)
        a->strip_pointer(ev->xcrossing.x, ev->xcrossing.y, ev->xcrossing.state, true);
    else if (ev->type == LeaveNotify)
        a->strip_pointer(ev->xcrossing.x, ev->xcrossing.y, ev->xcrossing.state, false);
}

/* Shift pressed or let go while a pane has the keyboard. */
void shift_keys(Widget w, XtPointer, XEvent* ev, Boolean*)
{
    APP(w);
    if (ev->type != KeyPress && ev->type != KeyRelease)
        return;
    KeySym ks = XLookupKeysym(&ev->xkey, 0);
    if (ks == XK_Shift_L || ks == XK_Shift_R)
        a->set_shift(ev->type == KeyPress);
}

#undef APP

/* A window closed while its comparisons still ran: their messages are
 * read here, and each job is freed when it ends; then the pipe goes. */
struct Reaper {
    int fd[2];
    XtInputId id;
    Job** jobs;
    int n;
};

void reaper_cb(XtPointer data, int*, XtInputId*)
{
    Reaper* r = (Reaper*)data;
    Message m;
    if (read(r->fd[0], &m, sizeof(m)) != (ssize_t)sizeof(m) || m.stage != STAGE_DONE)
        return;
    for (int i = 0; i < r->n; i++)
        if (r->jobs[i] == m.job) {
            delete m.job;
            r->jobs[i] = r->jobs[--r->n];
            break;
        }
    if (r->n == 0) {
        XtRemoveInput(r->id);
        close(r->fd[0]);
        close(r->fd[1]);
        free(r->jobs);
        delete r;
    }
}

/* The last line has its line end (or the document is empty). */
bool final_eol(const te::Document& d)
{
    long n = d.lines();
    return n == 0 || d.length(n - 1) == 0;
}

} /* namespace */

/* ---- PaneRows, DocLines ---- */

long PaneRows::rows() const
{
    return app_->map().rows();
}

void PaneRows::row(long r, tg::RowInfo* out) const
{
    app_->row_info(side_, r, out);
}

long PaneRows::row_of(long line) const
{
    return app_->map().row_of(side_, line);
}

void DocLines::get(int side, long from, long n, tv::Line* out) const
{
    const te::Document& d = *d_[side];
    for (long i = 0; i < n; i++) {
        out[i].s = d.line(from + i);
        out[i].n = d.length(from + i);
    }
}

/* ---- the window ---- */

App::App(Widget top, const AppOptions& o)
    : Win(top), top_(top), host_(0), input_(0), watch_(0), form_(0), bar_(0), over_(0), strip_(0), scroll_(0), status_(0), t_numbers_(0),
      t_space_(0), t_case_(0), t_blank_(0), t_myers_(0), t_hist_(0), opt_(o), map_(&plain_),
      next_(0), retired_(0), nretired_(0), cap_retired_(0), comparing_(false), overwrite_(false),
      cancelled_(false), binary_(false), same_(false), differ_at_(-1), exact_(true),
      seconds_(0), undo_(0), nundo_(0), cap_undo_(0), redo_(0), nredo_(0), cap_redo_(0),
      row_top_(0), focus_(0), cur_hunk_(-1), selecting_(false), in_scroll_update_(false),
      jump_first_(false), edit_version_(0), cell_w_(8),
      cell_h_(16), clipboard_(0), clipboard_len_(0), over_kind_(0), over_h_(0),
      over_valid_(false), gc_(0), shift_(false), hover_hunk_(-1), hover_side_(0)
{
    pipe_[0] = pipe_[1] = -1;
    for (int s = 0; s < 2; s++) {
        hdr_[s] = grid_[s] = 0;
        Side& sd = side_[s];
        sd.doc = new te::Document;
        sd.reader = 0;
        sd.err = 0;
        sd.read = false;
        sd.version = 0;
        lines_.set(s, sd.doc);
        view_[s] = 0;
        syn_[s] = 0;
        new_view(s);
        rows_[s].set(this, s);
        src_[s].set_rows(&rows_[s]);
        src_[s].set_line_numbers(opt_.line_numbers);
        src_[s].set_cursor_visible(s == 0);
    }
    for (int i = 0; i < 4; i++)
        t_sp_[i] = 0;
    for (int i = 0; i < k_spans; i++) {
        spans_[i].row = -1;
        for (int s = 0; s < 2; s++) {
            spans_[i].n[s] = spans_[i].cap[s] = 0;
            spans_[i].s[s] = 0;
        }
    }
    if (pipe(pipe_) == 0) {
        fcntl(pipe_[0], F_SETFD, FD_CLOEXEC);
        fcntl(pipe_[1], F_SETFD, FD_CLOEXEC);
        input_ = XtAppAddInput(XtWidgetToApplicationContext(top_), pipe_[0],
                               (XtPointer)XtInputReadMask, pipe_cb, (XtPointer)this);
    }
    Display* dpy = XtDisplay(top_);
    atoms_.init(dpy);
    build();
    apply_colors();
    Atom wm_delete = XInternAtom(dpy, "WM_DELETE_WINDOW", False);
    XmAddWMProtocolCallback(top_, wm_delete, close_cb, 0);
    XtVaSetValues(top_, XmNdeleteResponse, XmDO_NOTHING, (char*)0);
}

App::~App()
{
    if (watch_)
        XtRemoveTimeOut(watch_);
    if (gc_)
        XFreeGC(XtDisplay(top_), gc_);
    /* The panes draw from this; their widgets go a little later. */
    for (int s = 0; s < 2; s++) {
        if (grid_[s]) {
            TwGridSetSource(grid_[s], 0);
            XtRemoveAllCallbacks(grid_[s], TwNinputCallback);
            XtRemoveAllCallbacks(grid_[s], TwNpointerCallback);
            XtRemoveAllCallbacks(grid_[s], TwNresizeCallback);
            XtRemoveAllCallbacks(grid_[s], TwNfocusCallback);
        }
    }
    /* Comparisons still running end in a Reaper, which frees them. */
    if (next_) {
        next_->cancel();
        retire(next_);
        next_ = 0;
    }
    int running = 0;
    for (int i = 0; i < nretired_; i++)
        if (!retired_[i]->ended())
            retired_[running++] = retired_[i];
        else
            delete retired_[i];
    if (input_)
        XtRemoveInput(input_);
    if (running) {
        Reaper* r = new Reaper;
        r->fd[0] = pipe_[0];
        r->fd[1] = pipe_[1];
        r->jobs = retired_;
        r->n = running;
        retired_ = 0;
        r->id = XtAppAddInput(XtWidgetToApplicationContext(top_), pipe_[0],
                              (XtPointer)XtInputReadMask, reaper_cb, (XtPointer)r);
    } else if (pipe_[0] >= 0) {
        close(pipe_[0]);
        close(pipe_[1]);
    }
    for (int s = 0; s < 2; s++) {
        delete syn_[s];
        delete view_[s];
        /* A document a thread still reads goes with its job. */
        if (side_[s].reader && !side_[s].reader->ended())
            side_[s].reader->keep(side_[s].doc);
        else
            delete side_[s].doc;
    }
    for (int i = 0; i < k_spans; i++) {
        free(spans_[i].s[0]);
        free(spans_[i].s[1]);
    }
    free(over_kind_);
    free(retired_);
    free(undo_);
    free(redo_);
    free(clipboard_);
}

void App::build()
{
    form_ = XtVaCreateManagedWidget("form", xmFormWidgetClass, top_, (char*)0);
    make_menus();
    status_ = XtVaCreateManagedWidget("status", xmLabelWidgetClass, form_,
                                      XmNalignment, XmALIGNMENT_BEGINNING,
                                      XmNleftAttachment, XmATTACH_FORM,
                                      XmNrightAttachment, XmATTACH_FORM,
                                      XmNbottomAttachment, XmATTACH_FORM, (char*)0);
    set_label(status_, " ");
    XtVaSetValues(form_, XmNfractionBase, 1000, (char*)0);
    /* The headers: each side's path, over its pane. */
    for (int s = 0; s < 2; s++) {
        hdr_[s] = XtVaCreateManagedWidget(s == 0 ? "leftHeader" : "rightHeader",
                                          xmLabelWidgetClass, form_,
                                          XmNalignment, XmALIGNMENT_BEGINNING,
                                          XmNtopAttachment, XmATTACH_WIDGET, XmNtopWidget, bar_,
                                          (char*)0);
        set_label(hdr_[s], " ");
    }
    XtVaSetValues(hdr_[0], XmNleftAttachment, XmATTACH_FORM,
                  XmNleftOffset, overview_width(),
                  XmNrightAttachment, XmATTACH_POSITION, XmNrightPosition, 500, (char*)0);
    XtVaSetValues(hdr_[1], XmNleftAttachment, XmATTACH_POSITION, XmNleftPosition, 500,
                  XmNleftOffset, strip_width(cell_h_) / 2,
                  XmNrightAttachment, XmATTACH_FORM, (char*)0);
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
    strip_ = XtVaCreateManagedWidget("strip", xmDrawingAreaWidgetClass, form_,
                                     XmNwidth, strip_width(cell_h_),
                                     XmNtraversalOn, False,
                                     XmNtopAttachment, XmATTACH_WIDGET, XmNtopWidget, hdr_[0],
                                     XmNbottomAttachment, XmATTACH_WIDGET,
                                     XmNbottomWidget, status_,
                                     XmNleftAttachment, XmATTACH_POSITION,
                                     XmNleftPosition, 500,
                                     XmNleftOffset, -(strip_width(cell_h_) / 2), (char*)0);
    XtAddCallback(strip_, XmNexposeCallback, strip_cb, 0);
    XtAddCallback(strip_, XmNinputCallback, strip_cb, 0);
    XtAddEventHandler(strip_, PointerMotionMask | EnterWindowMask | LeaveWindowMask, False,
                      strip_motion, 0);
    for (int s = 0; s < 2; s++) {
        Arg args[24];
        Cardinal n = 0;
        XtSetArg(args[n], TwNfont, look().grid_font()); n++;
        if (opt_.fallback_fonts) {
            XtSetArg(args[n], TwNfallbackFonts, opt_.fallback_fonts); n++;
        }
        XtSetArg(args[n], TwNsource, (tw::Source*)&src_[s]); n++;
        if (opt_.renderer && *opt_.renderer) {
            XtSetArg(args[n], TwNrenderer, opt_.renderer); n++;
        }
        XtSetArg(args[n], TwNtextRendering, look().text_rendering.c_str()); n++;
        XtSetArg(args[n], TwNcolumns, 64); n++;
        XtSetArg(args[n], TwNrows, 36); n++;
        XtSetArg(args[n], XmNtopAttachment, XmATTACH_WIDGET); n++;
        XtSetArg(args[n], XmNtopWidget, hdr_[0]); n++;
        XtSetArg(args[n], XmNbottomAttachment, XmATTACH_WIDGET); n++;
        XtSetArg(args[n], XmNbottomWidget, status_); n++;
        if (s == 0) {
            XtSetArg(args[n], XmNleftAttachment, XmATTACH_WIDGET); n++;
            XtSetArg(args[n], XmNleftWidget, over_); n++;
            XtSetArg(args[n], XmNrightAttachment, XmATTACH_WIDGET); n++;
            XtSetArg(args[n], XmNrightWidget, strip_); n++;
        } else {
            XtSetArg(args[n], XmNleftAttachment, XmATTACH_WIDGET); n++;
            XtSetArg(args[n], XmNleftWidget, strip_); n++;
            XtSetArg(args[n], XmNrightAttachment, XmATTACH_WIDGET); n++;
            XtSetArg(args[n], XmNrightWidget, scroll_); n++;
        }
        XtSetArg(args[n], TwNpointerShape, TwTextPointer(XtDisplay(form_))); n++;
        grid_[s] = TwCreateGrid(form_, s == 0 ? "left" : "right", args, n);
        XtAddCallback(grid_[s], TwNinputCallback, input_cb, (XtPointer)(long)s);
        XtAddCallback(grid_[s], TwNpointerCallback, pointer_cb, (XtPointer)(long)s);
        XtAddCallback(grid_[s], TwNresizeCallback, resize_cb, (XtPointer)(long)s);
        XtAddCallback(grid_[s], TwNfocusCallback, focus_cb, (XtPointer)(long)s);
        XtAddEventHandler(grid_[s], KeyPressMask | KeyReleaseMask, False, shift_keys, 0);
        XtManageChild(grid_[s]);
    }
    TwGridGetCellSize(grid_[0], &cell_w_, &cell_h_);
    size_strip();
    XtVaSetValues(form_, XmNinitialFocus, grid_[0], (char*)0);
}

/* The strip as wide as its buttons need for the font. */
void App::size_strip()
{
    int w = strip_width(cell_h_);
    XtVaSetValues(strip_, XmNwidth, (Dimension)w, XmNleftOffset, -(w / 2), (char*)0);
    XtVaSetValues(hdr_[1], XmNleftOffset, w / 2, (char*)0);
}


void App::make_menus()
{
    Arg ba[4];
    Cardinal bn = 0;
    XtSetArg(ba[bn], XmNtopAttachment, XmATTACH_FORM); bn++;
    XtSetArg(ba[bn], XmNleftAttachment, XmATTACH_FORM); bn++;
    XtSetArg(ba[bn], XmNrightAttachment, XmATTACH_FORM); bn++;
    bar_ = XmCreateMenuBar(form_, (char*)"menuBar", ba, bn);
    XtManageChild(bar_);
    struct Title {
        const char* name;
        char mnemonic;
    };
    static const Title titles[] = {
        { "File", 'F' }, { "Edit", 'E' }, { "View", 'V' }, { "Merge", 'M' }, { "Options", 'O' },
        { "Help", 'H' }
    };
    Widget menus[6];
    for (int i = 0; i < 6; i++) {
        menus[i] = XmCreatePulldownMenu(bar_, (char*)titles[i].name, 0, 0);
        Widget c = XtVaCreateManagedWidget(titles[i].name, xmCascadeButtonWidgetClass, bar_,
                                           XmNsubMenuId, menus[i],
                                           XmNmnemonic, titles[i].mnemonic, (char*)0);
        if (i == 5)
            XtVaSetValues(bar_, XmNmenuHelpWidget, c, (char*)0);
    }
    Widget m = menus[0];
    menu_item(m, "Save", 'S', "Ctrl+S", CMD_SAVE);
    menu_item(m, "Save Left", 'L', 0, CMD_SAVE_LEFT);
    menu_item(m, "Save Right", 'R', 0, CMD_SAVE_RIGHT);
    separator(m);
    menu_item(m, "Compare Again", 'A', "F5", CMD_RECOMPARE);
    menu_item(m, "Stop Comparing", 't', "Esc", CMD_CANCEL);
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
    t_numbers_ = toggle_item(m, "Line Numbers", 'L', false, CMD_LINE_NUMBERS);
    t_space_ = toggle_item(m, "White Space", 'W', false, CMD_WHITESPACE);
    m = menus[3];
    menu_item(m, "Next Difference", 'N', "Alt+Down", CMD_NEXT_DIFF);
    menu_item(m, "Previous Difference", 'P', "Alt+Up", CMD_PREV_DIFF);
    menu_item(m, "First Difference", 'F', "Alt+Home", CMD_FIRST_DIFF);
    menu_item(m, "Last Difference", 'L', "Alt+End", CMD_LAST_DIFF);
    separator(m);
    menu_item(m, "Copy to Right", 'R', "Alt+Right", CMD_COPY_RIGHT);
    menu_item(m, "Copy to Left", 'e', "Alt+Left", CMD_COPY_LEFT);
    separator(m);
    menu_item(m, "Copy All to Right", 'g', 0, CMD_COPY_ALL_RIGHT);
    menu_item(m, "Copy All to Left", 't', 0, CMD_COPY_ALL_LEFT);
    separator(m);
    menu_item(m, "Delete Change on Left", 'D', "Alt+Shift+Left", CMD_DELETE_LEFT);
    menu_item(m, "Delete Change on Right", 'h', "Alt+Shift+Right", CMD_DELETE_RIGHT);
    m = menus[4];
    t_sp_[0] = toggle_item(m, "Compare All White Space", 'C', true, CMD_SPACE_NONE);
    t_sp_[1] = toggle_item(m, "Ignore Trailing White Space", 'T', true, CMD_SPACE_TRAILING);
    t_sp_[2] = toggle_item(m, "Ignore White Space Changes", 'W', true, CMD_SPACE_CHANGE);
    t_sp_[3] = toggle_item(m, "Ignore All White Space", 'A', true, CMD_SPACE_ALL);
    separator(m);
    t_case_ = toggle_item(m, "Ignore Case", 'I', false, CMD_IGNORE_CASE);
    t_blank_ = toggle_item(m, "Ignore Blank Lines", 'B', false, CMD_IGNORE_BLANK);
    separator(m);
    t_myers_ = toggle_item(m, "Shortest Diff (Myers)", 'S', true, CMD_MYERS);
    t_hist_ = toggle_item(m, "Histogram Diff", 'H', true, CMD_HISTOGRAM);
    separator(m);
    menu_item(m, "Settings...", 'e', 0, CMD_SETTINGS);
    m = menus[5];
    menu_item(m, "About ttrm", 'A', 0, CMD_ABOUT);
    sync_toggles();
}

void App::sync_toggles()
{
    unsigned f = opt_.compare.flags;
    XmToggleButtonSetState(t_numbers_, opt_.line_numbers, False);
    XmToggleButtonSetState(t_space_, opt_.show_whitespace, False);
    int sp = f & tv::IGNORE_ALL_SPACE ? 3 : f & tv::IGNORE_SPACE_CHANGE ? 2
           : f & tv::IGNORE_TRAILING_SPACE ? 1 : 0;
    for (int i = 0; i < 4; i++)
        XmToggleButtonSetState(t_sp_[i], i == sp, False);
    XmToggleButtonSetState(t_case_, (f & tv::IGNORE_CASE) != 0, False);
    XmToggleButtonSetState(t_blank_, (f & tv::IGNORE_BLANK_LINES) != 0, False);
    XmToggleButtonSetState(t_myers_, opt_.compare.algorithm == tv::MYERS, False);
    XmToggleButtonSetState(t_hist_, opt_.compare.algorithm == tv::HISTOGRAM, False);
}

void App::apply_colors()
{
    const char* name = look().scheme.c_str();
    th::find_scheme(*name ? name : "Light", &scheme_);
    tg::EditColors c;
    tg::DiffColors d;
    pane_colors(scheme_, &c, &d);
    tg::EditLook el;
    el.ruler = 0;
    el.highlight_line = false;
    for (int s = 0; s < 2; s++) {
        src_[s].set_colors(c);
        src_[s].set_diff_colors(d);
        src_[s].set_look(el);
    }
    /* Strong tones for the overview bar and the strip. */
    BarColors b = bar_colors();
    th::Color strong[9] = { 0xc0c0c0, b.changed, b.added, b.removed, 0xb0b0b0,
                            0xe08000, 0x404040, 0x202020, 0x101010 };
    for (int i = 0; i < 9; i++)
        px_[i] = th::pixel(form_, strong[i]);
    Pixel bg;
    XtVaGetValues(form_, XmNbackground, &bg, (char*)0);
    px_[K_NONE] = bg;
    spx_.init(form_);
}

/* Options > Settings: the font, the colours or the theme. */
void App::look_changed()
{
    for (int s = 0; s < 2; s++)
        XtVaSetValues(grid_[s], TwNfont, look().grid_font(), TwNtextRendering,
                      look().text_rendering.c_str(), (char*)0);
    TwGridGetCellSize(grid_[0], &cell_w_, &cell_h_);
    size_strip();
    apply_colors();
    over_valid_ = false;
    for (int s = 0; s < 2; s++) {
        src_[s].redraw_all();
        TwGridDamage(grid_[s]);
    }
    update_scrollbar();
    draw_overview();
    draw_strip();
}

void App::realized()
{
    gc_ = XCreateGC(XtDisplay(form_), XtWindow(form_), 0, 0);
    XmProcessTraversal(grid_[0], XmTRAVERSE_CURRENT);
    watch_ = XtAppAddTimeOut(XtWidgetToApplicationContext(top_), k_watch_ms, watch_cb,
                             (XtPointer)this);
}

Time App::now() const
{
    return XtLastTimestampProcessed(XtDisplay(form_));
}

/* ---- documents and views ---- */

/* A side shows another document. The old one is freed, or handed back
 * to the job whose thread still reads its text. */
void App::set_doc(int side, te::Document* d, Job* reader)
{
    Side& sd = side_[side];
    te::Document* old = sd.doc;
    sd.doc = d;
    lines_.set(side, d);
    new_view(side);
    if (old && old != d) {
        if (sd.reader && !sd.reader->ended())
            sd.reader->keep(old);
        else
            delete old;
    }
    sd.reader = reader;
}

void App::new_view(int side)
{
    te::Pos keep;
    int left = 0;
    if (view_[side]) {
        keep = view_[side]->cursor();
        left = view_[side]->left();
    }
    delete syn_[side];
    syn_[side] = 0;
    delete view_[side];
    te::Document& d = *side_[side].doc;
    view_[side] = new te::View(d);
    view_[side]->tab_width = opt_.tab_width;
    view_[side]->show_whitespace = opt_.show_whitespace;
    view_[side]->overwrite = overwrite_;
    if (!binary_ && d.lines() > 0) {
        te::Language l = te::language_for(side_[side].path.c_str(), d.line(0), d.length(0));
        if (l != te::LANG_NONE) {
            syn_[side] = new te::Syntax(d);
            syn_[side]->set_language(l);
            view_[side]->set_syntax(syn_[side]);
        }
    }
    src_[side].set_view(view_[side]);
    /* Compare Again keeps the place. */
    view_[side]->set_cursor(keep, false);
    view_[side]->set_left(left);
}

/* ---- comparing ---- */

void App::compare(const char* left, const char* right)
{
    side_[0].path = left;
    side_[1].path = right;
    jump_first_ = true;
    start(true, true);
}

/* A comparison in a worker: each side read from its file, or the text
 * as it is now. */
void App::start(bool load_left, bool load_right)
{
    if (next_) {
        /* A comparison still running is dropped. */
        next_->cancel();
        retire(next_);
        next_ = 0;
    }
    bool load[2] = { load_left, load_right };
    Job* j = new Job(opt_.compare);
    for (int s = 0; s < 2; s++) {
        bool ok;
        if (load[s]) {
            ok = j->load(s, side_[s].path.c_str());
        } else {
            ok = j->snapshot(s, *side_[s].doc);
            side_[s].version = side_[s].doc->version();
        }
        if (!ok) {
            delete j;
            tell("There is not enough memory to compare the files.");
            return;
        }
    }
    next_ = j;
    comparing_ = true;
    cancelled_ = false;
    update_status();
    if (pipe_[1] < 0 || !j->start(pipe_[1])) {
        /* No thread: do it here, and handle the stages at once. */
        j->run();
        loaded(j);
        j->set_ended();
        done(j);
    }
}

/* Compare Again: the sides not edited are read again (that catches
 * changes on disk); edited ones are compared as they are. */
void App::recompare()
{
    bool load[2];
    for (int s = 0; s < 2; s++)
        load[s] = binary_ || side_[s].err || !side_[s].read || !side_[s].doc->modified();
    start(load[0], load[1]);
}

/* A message from a worker. */
void App::message()
{
    Message m;
    ssize_t k = read(pipe_[0], &m, sizeof(m));
    if (k != (ssize_t)sizeof(m))
        return;
    if (m.stage == STAGE_LOADED) {
        if (m.job == next_ && !m.job->cancelled())
            loaded(m.job);
        return;
    }
    m.job->set_ended();
    done(m.job);
}

/* The files the job read go into the panes, unaligned until it is done. */
void App::loaded(Job* j)
{
    /* A comparison of the texts as they are has nothing to show yet. */
    if (!j->loads(LEFT) && !j->loads(RIGHT))
        return;
    binary_ = j->binary;
    if (binary_) {
        same_ = j->same;
        differ_at_ = j->differ_at;
        for (int s = 0; s < 2; s++) {
            set_doc(s, new te::Document, 0);
            side_[s].err = j->err[s];
            side_[s].disk = side_[s].asked = j->stamp[s];
            side_[s].read = true;
            side_[s].version = side_[s].doc->version();
            forget_steps(s);
        }
    } else {
        for (int s = 0; s < 2; s++) {
            if (!j->loads(s))
                continue;
            te::Document* d = j->take(s);
            if (!d)
                continue;
            set_doc(s, d, j);
            side_[s].err = j->err[s];
            side_[s].disk = side_[s].asked = j->stamp[s];
            side_[s].read = true;
            side_[s].version = d->version();
            forget_steps(s);
        }
    }
    plain_.plain(compared_lines(*side_[0].doc), compared_lines(*side_[1].doc));
    map_ = &plain_;
    cur_hunk_ = -1;
    for (int i = 0; i < k_spans; i++)
        spans_[i].row = -1;
    over_valid_ = false;
    update_headers();
    update_all();
}

/* A job has ended. If it is the one waited for, its map becomes the
 * window's, unless a side was edited meanwhile: then the texts are
 * compared again. */
void App::done(Job* j)
{
    for (int s = 0; s < 2; s++)
        if (side_[s].reader == j)
            side_[s].reader = 0;
    if (j != next_) {
        unretire(j);
        delete j;
        return;
    }
    next_ = 0;
    comparing_ = false;
    if (!j->cancelled() && !j->binary) {
        if (side_[0].doc->version() != side_[0].version ||
            side_[1].doc->version() != side_[1].version) {
            delete j;
            start(false, false);
            return;
        }
        long keep = row_top_;
        long line = map_->line(LEFT, keep);
        diff_.swap(j->map);
        map_ = &diff_;
        exact_ = j->exact;
        seconds_ = j->seconds;
        /* Stay at the same left line. */
        if (line >= 0 && map_->row_of(LEFT, line) >= 0)
            row_top_ = map_->row_of(LEFT, line);
        long r = map_->row_of(focus_, view_[focus_]->cursor().line);
        cur_hunk_ = r >= 0 ? map_->hunk_at(r) : -1;
        for (int i = 0; i < k_spans; i++)
            spans_[i].row = -1;
        over_valid_ = false;
        set_top(row_top_);
        /* At the first difference when the files are new. */
        if (jump_first_ && map_->hunks() > 0)
            go_hunk(map_->next_hunk(0));
        jump_first_ = false;
    }
    delete j;
    update_all();
}

void App::retire(Job* j)
{
    if (nretired_ == cap_retired_) {
        int cap = cap_retired_ ? cap_retired_ * 2 : 4;
        Job** p = (Job**)realloc(retired_, (size_t)cap * sizeof(Job*));
        if (!p)
            return;     /* leaked, rather than freed while it runs */
        retired_ = p;
        cap_retired_ = cap;
    }
    retired_[nretired_++] = j;
}

void App::unretire(Job* j)
{
    for (int i = 0; i < nretired_; i++)
        if (retired_[i] == j) {
            retired_[i] = retired_[--nretired_];
            return;
        }
}

/* ---- rows ---- */

void App::row_info(int side, long r, tg::RowInfo* out)
{
    const RowMap& m = *map_;
    out->line = m.line(side, r);
    out->kind = tg::ROW_PLAIN;
    out->current = false;
    out->nspans = 0;
    out->spans = 0;
    if (m.is_plain()) {
        if (out->line < 0)
            out->kind = tg::ROW_NONE;
        return;
    }
    long h = m.hunk_at(r);
    if (h < 0)
        return;
    out->current = h == cur_hunk_;
    long other = m.line(1 - side, r);
    if (out->line < 0) {
        out->kind = tg::ROW_FILLER;
        return;
    }
    if (m.ignored(h)) {
        out->kind = tg::ROW_IGNORED;
        return;
    }
    if (other < 0) {
        out->kind = side == LEFT ? tg::ROW_REMOVED : tg::ROW_ADDED;
        return;
    }
    out->kind = tg::ROW_CHANGED;
    /* What changed inside the pair, for the rows on screen. */
    Spans& sp = spans_[r % k_spans];
    if (sp.row != r) {
        sp.row = r;
        sp.n[0] = sp.n[1] = 0;
        const te::Document& a = *side_[LEFT].doc;
        const te::Document& b = *side_[RIGHT].doc;
        long la = m.line(LEFT, r), lb = m.line(RIGHT, r);
        size_t an = a.length(la), bn = b.length(lb);
        if (an <= k_long_line && bn <= k_long_line) {
            linediff_.compare(a.line(la), an, b.line(lb), bn, opt_.compare.flags);
            if (!linediff_.whole()) {
                long n[2] = { linediff_.count_a(), linediff_.count_b() };
                for (int s = 0; s < 2; s++) {
                    if (n[s] > sp.cap[s]) {
                        tv::Span* p = (tv::Span*)realloc(sp.s[s], (size_t)n[s] * sizeof(tv::Span));
                        if (!p)
                            continue;
                        sp.s[s] = p;
                        sp.cap[s] = n[s];
                    }
                    for (long i = 0; i < n[s]; i++)
                        sp.s[s][i] = s == 0 ? linediff_.a(i) : linediff_.b(i);
                    sp.n[s] = n[s];
                }
            } else {
                /* Changed through and through: the whole line strong. */
                for (int s = 0; s < 2; s++) {
                    if (sp.cap[s] < 1) {
                        tv::Span* p = (tv::Span*)malloc(sizeof(tv::Span));
                        if (!p)
                            continue;
                        sp.s[s] = p;
                        sp.cap[s] = 1;
                    }
                    sp.s[s][0].at = 0;
                    sp.s[s][0].n = s == 0 ? an : bn;
                    sp.n[s] = (s == 0 ? an : bn) > 0 ? 1 : 0;
                }
            }
        }
    }
    out->nspans = sp.n[side];
    out->spans = sp.s[side];
}

long App::page() const
{
    long p = src_[0].rows();
    return p > 0 ? p : 1;
}

void App::set_top(long top)
{
    long max = map_->rows() - 1;
    if (top > max)
        top = max;
    if (top < 0)
        top = 0;
    row_top_ = top;
    for (int s = 0; s < 2; s++)
        src_[s].set_top(top);
}

/* Bring a pane's cursor into view, on the row axis, and line the other
 * pane's columns up with it. */
void App::follow(int side)
{
    te::View& v = *view_[side];
    v.follow();
    long r = map_->row_of(side, v.cursor().line);
    if (r >= 0) {
        if (r < row_top_)
            set_top(r);
        else if (r >= row_top_ + page())
            set_top(r - page() + 1);
    }
    view_[1 - side]->set_left(v.left());
    /* The difference the cursor is in becomes the current one. */
    if (r >= 0) {
        long h = map_->hunk_at(r);
        if (h >= 0)
            cur_hunk_ = h;
    }
}

/* Put a pane's cursor on a row: its line, or the next line that side
 * has (a filler row has none). */
void App::cursor_to_row(int side, long row)
{
    long line = -1;
    for (long r = row; r < map_->rows() && line < 0; r++)
        line = map_->line(side, r);
    if (line < 0) {
        for (long r = row; r >= 0 && line < 0; r--)
            line = map_->line(side, r);
    }
    if (line < 0)
        line = 0;
    view_[side]->set_cursor(te::Pos(line, 0), false);
}

/* Make difference h the current one: a third of the way down the
 * window, both cursors on its first rows. */
void App::go_hunk(long h)
{
    if (h < 0 || h >= map_->hunks())
        return;
    cur_hunk_ = h;
    long r = map_->hunk_row(h);
    long n = map_->hunk_rows(h);
    long top = r - page() / 3;
    if (n > page() - page() / 3)
        top = r - 1;
    set_top(top);
    for (int s = 0; s < 2; s++) {
        cursor_to_row(s, r);
        view_[s]->set_left(0);
    }
    update_all();
}

void App::update_all()
{
    for (int s = 0; s < 2; s++)
        if (grid_[s])
            TwGridDamage(grid_[s]);
    update_scrollbar();
    update_status();
    if (strip_ && XtIsRealized(strip_))
        draw_strip();
    if (over_ && XtIsRealized(over_))
        draw_overview();
}

void App::update_scrollbar()
{
    long rows = map_->rows();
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


/* ---- editing ---- */

bool App::editable(int side) const
{
    return !binary_ && side_[side].err == 0;
}

/* Around every edit of a side: before_edit(), the edit, after_edit(). */
void App::before_edit(int side)
{
    te::Document& d = *side_[side].doc;
    /* A step of one side does not grow into the other's turn. */
    if (nundo_ == 0 || undo_[nundo_ - 1].side != side)
        d.break_merge();
    edit_version_ = d.version();
}

void App::after_edit(int side)
{
    te::Document& d = *side_[side].doc;
    if (d.version() != edit_version_) {
        nredo_ = 0;
        unsigned long id = d.undo_step();
        if (id && !(nundo_ > 0 && undo_[nundo_ - 1].side == side && undo_[nundo_ - 1].id == id)) {
            if (nundo_ == cap_undo_) {
                long cap = cap_undo_ ? cap_undo_ * 2 : 64;
                Step* p = (Step*)realloc(undo_, (size_t)cap * sizeof(Step));
                if (p) {
                    undo_ = p;
                    cap_undo_ = cap;
                }
            }
            if (nundo_ < cap_undo_) {
                undo_[nundo_].side = side;
                undo_[nundo_].id = id;
                nundo_++;
            }
        }
        edited(side);
    }
    follow(side);
    update_headers();
    update_all();
}

/* A side's text changed: compare the region of the change again (E8),
 * or, past the budget, everything in a worker. */
void App::edited(int side)
{
    for (int i = 0; i < k_spans; i++)
        spans_[i].row = -1;
    over_valid_ = false;
    te::Document& d = *side_[side].doc;
    long first, tail;
    if (!d.take_edits(&first, &tail))
        return;
    long n[2] = { compared_lines(*side_[0].doc), compared_lines(*side_[1].doc) };
    if (map_->is_plain()) {
        plain_.plain(n[0], n[1]);
        map_ = &plain_;
        return;
    }
    /* The compared lines the edit touched: the empty line after a final
     * line end is not one of them. */
    long n_old = diff_.lines(side);
    long hidden = d.lines() - n[side];
    long ct = tail > 0 ? tail - hidden : 0;
    if (ct < 0)
        ct = 0;
    if (first > n_old)
        first = n_old;
    if (first > n[side])
        first = n[side];
    if (ct > n_old - first)
        ct = n_old - first;
    if (ct > n[side] - first)
        ct = n[side] - first;
    Edit e;
    e.side = side;
    e.first = first;
    e.old_end = n_old - ct;
    e.new_end = n[side] - ct;
    tv::Hunk* h;
    unsigned char* ign;
    long nh;
    bool failed;
    Reuse reuse;
    bool exact = rediff(diff_, e, lines_, opt_.compare, k_rediff_budget, &h, &ign, &nh, &failed,
                        &reuse);
    if (failed || !spare_.build(h, nh, ign, &lines_, n[0], n[1], &reuse)) {
        free(h);
        free(ign);
        plain_.plain(n[0], n[1]);
        map_ = &plain_;
        start(false, false);
        return;
    }
    free(h);
    free(ign);
    diff_.swap(spare_);
    if (!exact)
        start(false, false);
    long r = map_->row_of(side, view_[side]->cursor().line);
    cur_hunk_ = r >= 0 ? map_->hunk_at(r) : -1;
}

/* A side got another document: its undo steps are gone. */
void App::forget_steps(int side)
{
    long k = 0;
    for (long i = 0; i < nundo_; i++)
        if (undo_[i].side != side)
            undo_[k++] = undo_[i];
    nundo_ = k;
    k = 0;
    for (long i = 0; i < nredo_; i++)
        if (redo_[i].side != side)
            redo_[k++] = redo_[i];
    nredo_ = k;
}

/* Undo and redo go by the order of the steps over both sides, so that
 * Ctrl+Z after copying a difference across undoes the copy. */
void App::undo(bool redo)
{
    Step* stack = redo ? redo_ : undo_;
    long& n = redo ? nredo_ : nundo_;
    if (n == 0)
        return;
    int side = stack[n - 1].side;
    n--;
    te::View& v = *view_[side];
    if (!(redo ? v.redo() : v.undo()))
        return;
    /* Onto the other stack. */
    Step** other = redo ? &undo_ : &redo_;
    long& on = redo ? nundo_ : nredo_;
    long& ocap = redo ? cap_undo_ : cap_redo_;
    if (on == ocap) {
        long cap = ocap ? ocap * 2 : 64;
        Step* p = (Step*)realloc(*other, (size_t)cap * sizeof(Step));
        if (p) {
            *other = p;
            ocap = cap;
        }
    }
    if (on < ocap) {
        (*other)[on].side = side;
        (*other)[on].id = side_[side].doc->undo_step();
        on++;
    }
    edited(side);
    follow(side);
    update_headers();
    update_all();
}

/* Difference h's lines of the other side replace those of side 'to',
 * as one undo step. */
void App::copy_hunk(long h, int to)
{
    if (map_->is_plain() || h < 0 || h >= map_->hunks() || !editable(to))
        return;
    int from = 1 - to;
    tv::Hunk k = map_->hunk(h);
    long at = to == LEFT ? k.a : k.b, n = to == LEFT ? k.an : k.bn;
    long src = from == LEFT ? k.a : k.b, count = from == LEFT ? k.an : k.bn;
    te::Document& d = *side_[to].doc;
    before_edit(to);
    d.begin_group();
    te::replace_lines(d, at, n, *side_[from].doc, src, count);
    d.end_group();
    d.break_merge();
    view_[to]->set_cursor(te::Pos(at, 0), false);
    view_[from]->clear_selection();
    after_edit(to);
}

/* Every difference that counts, to one side, as one undo step. */
void App::copy_all(int to)
{
    if (map_->is_plain() || map_->counted() == 0 || !editable(to))
        return;
    int from = 1 - to;
    te::Document& d = *side_[to].doc;
    before_edit(to);
    d.begin_group();
    /* From the last, so that the earlier ones' lines stay where they are. */
    for (long h = map_->hunks() - 1; h >= 0; h--) {
        if (map_->ignored(h))
            continue;
        tv::Hunk k = map_->hunk(h);
        long at = to == LEFT ? k.a : k.b, n = to == LEFT ? k.an : k.bn;
        long src = from == LEFT ? k.a : k.b, count = from == LEFT ? k.an : k.bn;
        te::replace_lines(d, at, n, *side_[from].doc, src, count);
    }
    d.end_group();
    d.break_merge();
    view_[to]->clear_selection();
    after_edit(to);
}

/* One side's lines of a difference, gone (Meld's Shift+click). */
void App::delete_hunk(long h, int side)
{
    if (map_->is_plain() || h < 0 || h >= map_->hunks() || !editable(side))
        return;
    tv::Hunk k = map_->hunk(h);
    long at = side == LEFT ? k.a : k.b, n = side == LEFT ? k.an : k.bn;
    if (n == 0)
        return;
    te::Document& d = *side_[side].doc;
    before_edit(side);
    d.begin_group();
    te::replace_lines(d, at, n, d, at, 0);
    d.end_group();
    d.break_merge();
    view_[side]->set_cursor(te::Pos(at < d.lines() ? at : d.lines() - 1, 0), false);
    view_[1 - side]->clear_selection();
    after_edit(side);
}

/* The empty line after a final line end has no row: the cursor stays
 * at the end of the line before it. */
void App::clamp_cursor(int side)
{
    te::View& v = *view_[side];
    const te::Document& d = *side_[side].doc;
    long n = compared_lines(d);
    if (n > 0 && v.cursor().line >= n)
        v.set_cursor(te::Pos(n - 1, d.length(n - 1)), v.has_selection());
}

/* ---- files ---- */

bool App::save(int side)
{
    Side& sd = side_[side];
    if (!editable(side))
        return false;
    Stamp now = stamp_of(sd.path.c_str());
    if (sd.disk.exists && now != sd.disk) {
        char m[2300];
        snprintf(m, sizeof(m),
                 "%.2000s\n\nwas changed by another program since ttrm read it.\nSave over it?",
                 sd.path.c_str());
        if (ask(m, "Save", 0, "Cancel") != 0)
            return false;
    }
    int e = te::save_file(*sd.doc, sd.path.c_str(), 0);
    if (e) {
        char m[2300];
        snprintf(m, sizeof(m), "Could not save %.2000s:\n%s", sd.path.c_str(), strerror(e));
        tell(m);
        return false;
    }
    sd.disk = sd.asked = stamp_of(sd.path.c_str());
    update_headers();
    update_status();
    if (host_)
        host_->file_saved(this, side);
    return true;
}

/* Before quitting: false if the user cancels. */
bool App::ask_saves()
{
    for (int s = 0; s < 2; s++) {
        if (!editable(s) || !side_[s].doc->modified())
            continue;
        char m[2300];
        snprintf(m, sizeof(m), "Save the changes to %.2000s?", side_[s].path.c_str());
        int a = ask(m, "Save", "Discard", "Cancel");
        if (a == 0) {
            if (!save(s))
                return false;
        } else if (a != 1) {
            return false;
        }
    }
    return true;
}

void App::reload(int side)
{
    if (binary_) {
        start(true, true);
        return;
    }
    start(side == LEFT, side == RIGHT);
}

/* Every few seconds: a file changed by another program is offered for
 * reloading, once per change, never reloaded silently. */
void App::watch()
{
    watch_ = 0;
    for (int s = 0; s < 2 && !in_dialog(); s++) {
        Side& sd = side_[s];
        if (!sd.read)
            continue;
        Stamp now = stamp_of(sd.path.c_str());
        if (now == sd.disk || now == sd.asked)
            continue;
        sd.asked = now;
        if (!now.exists)
            continue;       /* deleted: saving makes it again */
        char m[2400];
        snprintf(m, sizeof(m), "%.2000s\n\nwas changed by another program. Reload it?%s",
                 sd.path.c_str(),
                 sd.doc->modified() ? "\n\nYour changes to it would be lost." : "");
        if (ask(m, "Reload", 0, "Keep") == 0)
            reload(s);
    }
    watch_ = XtAppAddTimeOut(XtWidgetToApplicationContext(top_), k_watch_ms, watch_cb,
                             (XtPointer)this);
}

/* ---- dialogs ---- */

int App::ask(const char* text, const char* ok, const char* other, const char* cancel)
{
    return ttrm::ask(top_, text, ok, other, cancel);
}

void App::tell(const char* text)
{
    ttrm::tell(top_, text);
}

bool App::ask_text(const char* title, const char* label, const char* initial, ttr::Str* out)
{
    return ttrm::ask_text(top_, title, label, initial, out);
}

/* ---- find, go to line ---- */

/* The text searched for, in the pane with focus, from the cursor; the
 * case does not matter. */
void App::find(bool forward)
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
    if (wrapped) {
        set_label(status_, forward ? " Found from the start again" : " Found from the end again");
    }
}

void App::goto_line()
{
    ttr::Str s;
    char cur[32];
    sprintf(cur, "%ld", view_[focus_]->cursor().line + 1);
    if (!ask_text("Go to Line", focus_ == LEFT ? "Line of the left file:" : "Line of the right file:",
                  cur, &s))
        return;
    long line = atol(s.c_str());
    long n = compared_lines(*side_[focus_].doc);
    if (line < 1 || n == 0)
        return;
    if (line > n)
        line = n;
    view_[focus_]->set_cursor(te::Pos(line - 1, 0), false);
    long r = map_->row_of(focus_, line - 1);
    if (r >= 0)
        set_top(r - page() / 3);
    follow(focus_);
    update_all();
}

/* ---- the clipboard ---- */

void App::own_clipboard(Time t)
{
    if (!XtOwnSelection(grid_[0], atoms_.clipboard, t, convert_sel, lose_sel, 0)) {
        free(clipboard_);
        clipboard_ = 0;
        clipboard_len_ = 0;
    }
}

Boolean App::convert(Atom sel, Atom target, Atom* type, XtPointer* value, unsigned long* length,
                     int* format)
{
    if (sel != atoms_.clipboard)
        return False;
    return convert_text(atoms_, clipboard_, clipboard_len_, target, type, value, length, format);
}

void App::lost(Atom sel)
{
    if (sel == atoms_.clipboard) {
        free(clipboard_);
        clipboard_ = 0;
        clipboard_len_ = 0;
    }
}

void App::request_paste(Atom sel, Time t)
{
    XtGetSelectionValue(grid_[focus_], sel, atoms_.utf8, got_paste_cb, 0, t);
}

void App::got_paste(Widget w, Atom sel, Atom type, XtPointer value, unsigned long length,
                    int format, bool second_try)
{
    int side = focus_;
    if (value && format == 8 && type == atoms_.utf8 && !second_try) {
        if (editable(side)) {
            before_edit(side);
            view_[side]->paste((const char*)value, (size_t)length);
            after_edit(side);
        }
    } else if (value && format == 8 && (type == XA_STRING || type == atoms_.text)) {
        size_t o;
        char* u = latin1_to_utf8((const char*)value, length, &o);
        if (u && editable(side)) {
            before_edit(side);
            view_[side]->paste(u, o);
            after_edit(side);
        }
        free(u);
    } else if (!second_try) {
        XtGetSelectionValue(w, sel, XA_STRING, got_paste_string_cb, 0, now());
    }
    if (value)
        XtFree((char*)value);
}

void App::update_headers()
{
    for (int s = 0; s < 2; s++) {
        char b[2300];
        const Side& sd = side_[s];
        const te::Document& d = *sd.doc;
        bool text = !binary_ && sd.read;
        static const char* enc[] = { "", "  (UTF-8 BOM)", "  (UTF-16 LE)", "  (UTF-16 BE)" };
        snprintf(b, sizeof(b), " %.2000s%s%s%s%s%s", sd.path.c_str(),
                 text && d.modified() ? "  [modified]" : "",
                 text && !sd.disk.exists ? "  (does not exist)" : "",
                 text ? enc[d.encoding()] : "",
                 text && d.crlf() ? "  CRLF" : "",
                 text && !final_eol(d) ? "  (no line end at the end)" : "");
        if (strcmp(hdr_text_[s].c_str(), b) != 0) {
            hdr_text_[s] = b;
            set_label(hdr_[s], b);
        }
    }
}

void App::update_status()
{
    char b[600];
    b[0] = 0;
    const char* algo = opt_.compare.algorithm == tv::HISTOGRAM ? "Histogram" : "Myers";
    unsigned f = opt_.compare.flags;
    char what[200];
    snprintf(what, sizeof(what), "%s%s%s%s", algo,
             f & tv::IGNORE_ALL_SPACE ? ", ignore all white space"
             : f & tv::IGNORE_SPACE_CHANGE ? ", ignore white space changes"
             : f & tv::IGNORE_TRAILING_SPACE ? ", ignore trailing white space" : "",
             f & tv::IGNORE_CASE ? ", ignore case" : "",
             f & tv::IGNORE_BLANK_LINES ? ", ignore blank lines" : "");
    if (side_[0].err || side_[1].err) {
        int s = side_[0].err ? 0 : 1;
        snprintf(b, sizeof(b), " %.400s: %s", side_[s].path.c_str(), strerror(side_[s].err));
    } else if (comparing_) {
        snprintf(b, sizeof(b), " Comparing...     Esc stops");
    } else if (cancelled_) {
        snprintf(b, sizeof(b), " Stopped: the files are shown as they are, not lined up.     F5 compares again");
    } else if (binary_) {
        if (same_)
            snprintf(b, sizeof(b), " Binary files, identical");
        else
            snprintf(b, sizeof(b), " Binary files, they differ from byte %ld", differ_at_);
    } else if (!map_->is_plain()) {
        long n = map_->counted();
        long ign = map_->hunks() - n;
        char ignored[60];
        ignored[0] = 0;
        if (ign > 0)
            snprintf(ignored, sizeof(ignored), " (and %ld ignored)", ign);
        char tail[80];
        snprintf(tail, sizeof(tail), "%s", exact_ ? "" : ", approximate");
        if (n == 0 && ign == 0) {
            bool eol = final_eol(*side_[0].doc) == final_eol(*side_[1].doc);
            snprintf(b, sizeof(b), " %s     %s%s",
                     eol ? "Identical" : "Identical but for the line end at the end", what, tail);
        } else if (cur_hunk_ >= 0 && !map_->ignored(cur_hunk_)) {
            long k = cur_hunk_ + 1;
            if (ign > 0) {
                k = 0;
                for (long i = 0; i <= cur_hunk_; i++)
                    if (!map_->ignored(i))
                        k++;
            }
            snprintf(b, sizeof(b), " %ld of %ld differences%s     %s%s", k, n, ignored, what, tail);
        } else {
            snprintf(b, sizeof(b), " %ld difference%s%s     %s%s", n, n == 1 ? "" : "s", ignored,
                     what, tail);
        }
    }
    if (overwrite_) {
        size_t n = strlen(b);
        snprintf(b + n, sizeof(b) - n, "%sOVR", n ? "     " : " ");
    }
    set_label(status_, b[0] ? b : " ");
}

/* ---- overview bar and strip ---- */

void App::overview_build()
{
    Dimension h = 0;
    XtVaGetValues(over_, XmNheight, &h, (char*)0);
    if (over_valid_ && (int)h == over_h_)
        return;
    free(over_kind_);
    over_h_ = h;
    over_kind_ = (unsigned char*)calloc((size_t)(h > 0 ? h : 1), 1);
    over_valid_ = true;
    long rows = map_->rows();
    if (!over_kind_ || rows <= 0 || h < 4)
        return;
    int usable = h - 4;
    /* Each difference marks at least one pixel; a changed one wins over
     * an added or removed one on the same pixel, which wins over an
     * ignored one. */
    static const int rank[] = { 0, 3, 2, 2, 1 };
    for (long i = 0; i < map_->hunks(); i++) {
        int k = hunk_kind(*map_, i);
        long r = map_->hunk_row(i);
        long n = map_->hunk_rows(i);
        int y0 = (int)((double)r * usable / rows);
        int y1 = (int)((double)(r + n) * usable / rows);
        if (y1 <= y0)
            y1 = y0 + 1;
        for (int y = y0; y < y1 && y < usable; y++)
            if (rank[k] > rank[over_kind_[y]])
                over_kind_[y] = (unsigned char)k;
    }
}

void App::draw_overview()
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
    /* The part on screen. */
    long rows = map_->rows();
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

void App::overview_click(int y)
{
    long rows = map_->rows();
    int usable = over_h_ - 4;
    if (rows <= 0 || usable <= 0)
        return;
    long r = (long)((double)(y - 2) * rows / usable);
    set_top(r - page() / 2);
    /* On a difference's mark: that difference. */
    long h = map_->hunk_at(r);
    if (h >= 0) {
        cur_hunk_ = h;
        for (int s = 0; s < 2; s++)
            cursor_to_row(s, map_->hunk_row(h));
    } else {
        for (int s = 0; s < 2; s++)
            cursor_to_row(s, row_top_ + page() / 3);
    }
    update_all();
}


/* Where difference h is on the strip: each side's lines, from its
 * first row with a line to its last; no line: a line at the top of the
 * difference. y[side][0] and y[side][1] in pixels. */
static void band_of(const RowMap& m, long h, long first, int cell_h, int y[2][2])
{
    /* The grid draws its cells 2 pixels in from its edge (tw's margin). */
    const int margin = 2;
    long r0 = m.hunk_row(h), n = m.hunk_rows(h);
    for (int s = 0; s < 2; s++) {
        long a = -1, b = -1;
        for (long r = r0; r < r0 + n; r++)
            if (m.line(s, r) >= 0) {
                if (a < 0)
                    a = r;
                b = r;
            }
        if (a < 0) {
            y[s][0] = y[s][1] = margin + (int)(r0 - first) * cell_h;
        } else {
            y[s][0] = margin + (int)(a - first) * cell_h;
            y[s][1] = margin + (int)(b + 1 - first) * cell_h;
        }
    }
}

/* The first difference that ends at or after a row. */
static long first_hunk_from(const RowMap& m, long row)
{
    long lo = 0, hi = m.hunks();
    while (lo < hi) {
        long mid = lo + (hi - lo) / 2;
        if (m.hunk_row(mid) + m.hunk_rows(mid) <= row)
            lo = mid + 1;
        else
            hi = mid;
    }
    return lo;
}

void App::draw_strip()
{
    if (!gc_ || !XtIsRealized(strip_))
        return;
    Display* dpy = XtDisplay(strip_);
    Window w = XtWindow(strip_);
    Dimension width = 0, height = 0;
    XtVaGetValues(strip_, XmNwidth, &width, XmNheight, &height, (char*)0);
    XSetForeground(dpy, gc_, px_[K_NONE]);
    XFillRectangle(dpy, w, gc_, 0, 0, width, height);
    if (map_->is_plain() || map_->hunks() == 0)
        return;
    long first = row_top_, last = row_top_ + page();
    for (long h = first_hunk_from(*map_, first); h < map_->hunks() && map_->hunk_row(h) < last;
         h++) {
        int y[2][2];
        band_of(*map_, h, first, cell_h_, y);
        XPoint p[4];
        p[0].x = 0;
        p[0].y = (short)y[0][0];
        p[1].x = (short)width;
        p[1].y = (short)y[1][0];
        p[2].x = (short)width;
        p[2].y = (short)y[1][1];
        p[3].x = 0;
        p[3].y = (short)y[0][1];
        int k = hunk_kind(*map_, h);
        XSetForeground(dpy, gc_, px_[k]);
        XFillPolygon(dpy, w, gc_, p, 4, Convex, CoordModeOrigin);
        XSetForeground(dpy, gc_, px_[h == cur_hunk_ ? K_CURRENT : K_OUTLINE]);
        XSetLineAttributes(dpy, gc_, h == cur_hunk_ ? 2 : 1, LineSolid, CapButt, JoinMiter);
        XDrawLine(dpy, w, gc_, p[0].x, p[0].y, p[1].x, p[1].y);
        XDrawLine(dpy, w, gc_, p[3].x, p[3].y, p[2].x, p[2].y);
        XSetLineAttributes(dpy, gc_, 1, LineSolid, CapButt, JoinMiter);
        /* The buttons, at each side's first row: copy across, or with
         * Shift delete that side's lines (Meld's). */
        int bs = strip_button_size(cell_h_), gap = ttr::scaled(3);
        for (int s = 0; s < 2; s++) {
            if (!strip_button(h, s))
                continue;
            int bx = s == LEFT ? gap : (int)width - gap - bs;
            int by = y[s][0] + (cell_h_ - bs) / 2;
            int glyph = shift_ ? SB_DELETE : s == LEFT ? SB_RIGHT : SB_LEFT;
            draw_strip_button(dpy, w, gc_, spx_, bx, by, bs, glyph,
                              h == hover_hunk_ && s == hover_side_);
        }
    }
}

/* Whether side's button of hunk h is shown: a copy when the other side
 * can be edited; with Shift, a delete when this side can and has lines. */
bool App::strip_button(long h, int side) const
{
    if (!shift_)
        return editable(1 - side);
    if (!editable(side))
        return false;
    const tv::Hunk& k = map_->hunk(h);
    return (side == LEFT ? k.an : k.bn) > 0;
}

/* The button at x, y in the strip. */
bool App::strip_hit(int x, int y, long* hunk, int* side) const
{
    if (map_->is_plain() || map_->hunks() == 0)
        return false;
    Dimension width = 0;
    XtVaGetValues(strip_, XmNwidth, &width, (char*)0);
    int bs = strip_button_size(cell_h_), gap = ttr::scaled(3), slack = 2;
    int s;
    if (x >= gap - slack && x < gap + bs + slack)
        s = LEFT;
    else if (x >= (int)width - gap - bs - slack && x < (int)width - gap + slack)
        s = RIGHT;
    else
        return false;
    long first = row_top_, last = row_top_ + page();
    for (long h = first_hunk_from(*map_, first); h < map_->hunks() && map_->hunk_row(h) < last;
         h++) {
        if (!strip_button(h, s))
            continue;
        int b[2][2];
        band_of(*map_, h, first, cell_h_, b);
        int by = b[s][0] + (cell_h_ - bs) / 2;
        if (y >= by - slack && y < by + bs + slack) {
            *hunk = h;
            *side = s;
            return true;
        }
    }
    return false;
}

/* A click on a button of the strip copies that difference across; with
 * Shift it deletes that side's lines of it. */
void App::strip_click(int x, int y, bool shift)
{
    set_shift(shift);
    long h;
    int s;
    if (!strip_hit(x, y, &h, &s))
        return;
    cur_hunk_ = h;
    if (shift)
        delete_hunk(h, s);
    else
        copy_hunk(h, 1 - s);
}

void App::strip_pointer(int x, int y, unsigned state, bool inside)
{
    set_shift((state & ShiftMask) != 0);
    long h = -1;
    int s = 0;
    if (!inside || !strip_hit(x, y, &h, &s))
        h = -1;
    if (h != hover_hunk_ || s != hover_side_) {
        hover_hunk_ = h;
        hover_side_ = s;
        draw_strip();
    }
}

void App::set_shift(bool on)
{
    if (on == shift_)
        return;
    shift_ = on;
    draw_strip();
}

/* ---- input ---- */

te::Pos App::pos_at(int side, int col, int row) const
{
    long r = row_top_ + row;
    long line = map_->line(side, r);
    const te::Document& d = *side_[side].doc;
    if (line < 0) {
        /* A filler: the start of the next line of that side. */
        for (long k = r + 1; k < map_->rows() && line < 0; k++)
            line = map_->line(side, k);
        if (line >= 0)
            return te::Pos(line, 0);
        long n = compared_lines(d);
        return n > 0 ? te::Pos(n - 1, d.length(n - 1)) : te::Pos(0, 0);
    }
    int x = col - src_[side].gutter() + view_[side]->left();
    if (x < 0)
        x = 0;
    return view_[side]->pos_at(line, x);
}

void App::key(int side, TwGridCallbackStruct* cb)
{
    KeySym ks = cb->keysym;
    unsigned state = cb->state;
    bool ctrl = (state & ControlMask) != 0, shift = (state & ShiftMask) != 0;
    bool alt = (state & Mod1Mask) != 0;
    focus_ = side;
    te::View& v = *view_[side];
    if (alt && !ctrl) {
        switch (ks) {
        case XK_Down: case XK_KP_Down: command(CMD_NEXT_DIFF); return;
        case XK_Up: case XK_KP_Up: command(CMD_PREV_DIFF); return;
        case XK_Home: case XK_KP_Home: command(CMD_FIRST_DIFF); return;
        case XK_End: case XK_KP_End: command(CMD_LAST_DIFF); return;
        case XK_Right: case XK_KP_Right:
            command(shift ? CMD_DELETE_RIGHT : CMD_COPY_RIGHT);
            return;
        case XK_Left: case XK_KP_Left:
            command(shift ? CMD_DELETE_LEFT : CMD_COPY_LEFT);
            return;
        case XK_BackSpace: command(CMD_UNDO); return;
        default: return;
        }
    }
    if (ks == XK_F5 && !ctrl && !alt) {
        command(CMD_RECOMPARE);
        return;
    }
    if (ks == XK_F3 && !ctrl && !alt) {
        command(shift ? CMD_FIND_PREV : CMD_FIND_NEXT);
        return;
    }
    if (ks == XK_Escape) {
        if (comparing_)
            command(CMD_CANCEL);
        else {
            v.clear_selection();
            update_all();
        }
        return;
    }
    if (ks == XK_F6 || (ctrl && (ks == XK_Tab || ks == XK_ISO_Left_Tab))) {
        XmProcessTraversal(grid_[1 - side], XmTRAVERSE_CURRENT);
        return;
    }
    if (ctrl && !alt) {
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
            if (!editable(side))
                return;
            before_edit(side);
            if (!v.has_selection())
                v.move(ks == XK_BackSpace ? te::MOVE_WORD_LEFT : te::MOVE_WORD_RIGHT, true);
            if (ks == XK_BackSpace)
                v.backspace();
            else
                v.del();
            after_edit(side);
            return;
        default:
            return;
        }
    }
    if (alt)
        return;
    te::Move m;
    switch (ks) {
    case XK_Left: case XK_KP_Left: m = te::MOVE_LEFT; break;
    case XK_Right: case XK_KP_Right: m = te::MOVE_RIGHT; break;
    case XK_Up: case XK_KP_Up: m = te::MOVE_UP; break;
    case XK_Down: case XK_KP_Down: m = te::MOVE_DOWN; break;
    case XK_Home: case XK_KP_Home: m = te::MOVE_HOME; break;
    case XK_End: case XK_KP_End: m = te::MOVE_END; break;
    case XK_Prior: case XK_KP_Prior: {
        /* A page of rows, both panes; the cursor keeps its place on screen. */
        long r = map_->row_of(side, v.cursor().line);
        long d = page() > 1 ? page() - 1 : 1;
        set_top(row_top_ - d);
        if (r >= 0) {
            te::Pos anchor = v.anchor();
            cursor_to_row(side, r - d < 0 ? 0 : r - d);
            if (shift)
                v.set_anchor(anchor);
        }
        after_move();
        return;
    }
    case XK_Next: case XK_KP_Next: {
        long r = map_->row_of(side, v.cursor().line);
        long d = page() > 1 ? page() - 1 : 1;
        set_top(row_top_ + d);
        if (r >= 0) {
            te::Pos anchor = v.anchor();
            cursor_to_row(side, r + d >= map_->rows() ? map_->rows() - 1 : r + d);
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
            for (int s = 0; s < 2; s++) {
                if (view_[s])
                    view_[s]->overwrite = overwrite_;
                src_[s].redraw_all();
                TwGridDamage(grid_[s]);
            }
            update_status();
        }
        return;
    default:
        if (!editable(side)) {
            if (cb->text_len > 0 || ks == XK_Return || ks == XK_BackSpace || ks == XK_Delete)
                XBell(XtDisplay(form_), 0);
            return;
        }
        before_edit(side);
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
            /* Only printable text: control characters come as keys. */
            if (n <= 0 || (unsigned char)t[0] < 0x20 || t[0] == 0x7f)
                return;
            v.type(t, (size_t)n);
            break;
        }
        }
        after_edit(side);
        return;
    }
    v.move(m, shift);
    after_move();
}

void App::after_move()
{
    clamp_cursor(focus_);
    follow(focus_);
    update_all();
}

void App::pointer(int side, TwGridCallbackStruct* cb)
{
    te::View& v = *view_[side];
    if (cb->reason == TW_CR_BUTTON_PRESS) {
        switch (cb->button) {
        case 1:
            XmProcessTraversal(grid_[side], XmTRAVERSE_CURRENT);
            focus_ = side;
            v.set_cursor(pos_at(side, cb->col, cb->row), (cb->state & ShiftMask) != 0);
            selecting_ = true;
            follow(side);
            update_all();
            break;
        case 2:
            /* The primary selection, pasted where the click is. */
            if (!editable(side))
                break;
            XmProcessTraversal(grid_[side], XmTRAVERSE_CURRENT);
            focus_ = side;
            v.set_cursor(pos_at(side, cb->col, cb->row), false);
            request_paste(XA_PRIMARY, cb->event ? cb->event->xbutton.time : now());
            break;
        case 4: case 5:
            if (cb->state & ShiftMask) {
                int l = v.left() + (cb->button == 4 ? -8 : 8);
                for (int s = 0; s < 2; s++)
                    view_[s]->set_left(l);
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
        v.set_cursor(pos_at(side, cb->col, row), true);
        update_all();
        return;
    }
    if (cb->reason == TW_CR_BUTTON_RELEASE && cb->button == 1)
        selecting_ = false;
}

void App::resized(int side, TwGridCallbackStruct* cb)
{
    src_[side].set_size(cb->cols, cb->rows);
    TwGridGetCellSize(grid_[side], &cell_w_, &cell_h_);
    over_valid_ = false;
    TwGridDamage(grid_[side]);
    update_scrollbar();
    if (XtIsRealized(strip_))
        draw_strip();
}

void App::focused(int side, bool in)
{
    if (in) {
        focus_ = side;
        src_[side].set_cursor_visible(true);
        src_[1 - side].set_cursor_visible(false);
        for (int s = 0; s < 2; s++)
            TwGridDamage(grid_[s]);
    }
}

void App::scrolled(int value)
{
    if (in_scroll_update_)
        return;
    set_top(value);
    for (int s = 0; s < 2; s++)
        TwGridDamage(grid_[s]);
    draw_strip();
    draw_overview();
}


/* ---- commands ---- */

void App::set_flags(unsigned clear, unsigned set)
{
    opt_.compare.flags = (opt_.compare.flags & ~clear) | set;
    sync_toggles();
    save_settings();
    /* The texts as they are: an option is no reason to read the files. */
    bool load[2];
    for (int s = 0; s < 2; s++)
        load[s] = binary_ || side_[s].err || !side_[s].read;
    start(load[0], load[1]);
}

void App::command(int cmd)
{
    const unsigned space = tv::IGNORE_TRAILING_SPACE | tv::IGNORE_SPACE_CHANGE | tv::IGNORE_ALL_SPACE;
    te::View& v = *view_[focus_];
    switch (cmd) {
    case CMD_RECOMPARE:
        recompare();
        break;
    case CMD_CANCEL:
        if (next_ && comparing_) {
            next_->cancel();
            retire(next_);
            next_ = 0;
            comparing_ = false;
            cancelled_ = map_->is_plain();
            update_status();
        }
        break;
    case CMD_SAVE:
        save(focus_);
        break;
    case CMD_SAVE_LEFT:
        save(LEFT);
        break;
    case CMD_SAVE_RIGHT:
        save(RIGHT);
        break;
    case CMD_QUIT:
        if (!ask_saves())
            break;
        if (host_)
            host_->file_closed(this);
        else
            exit(0);
        break;
    case CMD_UNDO:
        undo(false);
        break;
    case CMD_REDO:
        undo(true);
        break;
    case CMD_CUT:
        if (v.has_selection() && editable(focus_)) {
            free(clipboard_);
            before_edit(focus_);
            clipboard_ = v.cut(&clipboard_len_);
            own_clipboard(now());
            after_edit(focus_);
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
        if (editable(focus_))
            request_paste(atoms_.clipboard, now());
        break;
    case CMD_SELECT_ALL:
        v.select_all();
        clamp_cursor(focus_);
        update_all();
        break;
    case CMD_FIND: {
        /* The selection, if it is on one line, is what to look for. */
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
        if (ask_text("Find", "Find:", init.c_str(), &s) && !s.empty()) {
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
    case CMD_NEXT_DIFF: {
        long from = cur_hunk_ >= 0 ? map_->hunk_row(cur_hunk_) + 1
                                   : map_->row_of(focus_, v.cursor().line) + 1;
        long h = map_->next_hunk(from);
        if (h >= 0)
            go_hunk(h);
        break;
    }
    case CMD_PREV_DIFF: {
        long from = cur_hunk_ >= 0 ? map_->hunk_row(cur_hunk_)
                                   : map_->row_of(focus_, v.cursor().line);
        long h = map_->prev_hunk(from);
        if (h >= 0)
            go_hunk(h);
        break;
    }
    case CMD_FIRST_DIFF:
        go_hunk(map_->next_hunk(0));
        break;
    case CMD_LAST_DIFF:
        go_hunk(map_->prev_hunk(map_->rows() + 1));
        break;
    case CMD_COPY_RIGHT:
    case CMD_COPY_LEFT: {
        long h = cur_hunk_;
        if (h < 0) {
            long r = map_->row_of(focus_, v.cursor().line);
            h = r >= 0 ? map_->hunk_at(r) : -1;
        }
        copy_hunk(h, cmd == CMD_COPY_RIGHT ? RIGHT : LEFT);
        break;
    }
    case CMD_DELETE_LEFT:
    case CMD_DELETE_RIGHT: {
        long h = cur_hunk_;
        if (h < 0) {
            long r = map_->row_of(focus_, v.cursor().line);
            h = r >= 0 ? map_->hunk_at(r) : -1;
        }
        delete_hunk(h, cmd == CMD_DELETE_LEFT ? LEFT : RIGHT);
        break;
    }
    case CMD_SETTINGS:
        settings_dialog(top_);
        break;
    case CMD_COPY_ALL_RIGHT:
        copy_all(RIGHT);
        break;
    case CMD_COPY_ALL_LEFT:
        copy_all(LEFT);
        break;
    case CMD_LINE_NUMBERS:
        opt_.line_numbers = XmToggleButtonGetState(t_numbers_) != 0;
        for (int s = 0; s < 2; s++)
            src_[s].set_line_numbers(opt_.line_numbers);
        save_settings();
        update_all();
        break;
    case CMD_WHITESPACE:
        opt_.show_whitespace = XmToggleButtonGetState(t_space_) != 0;
        for (int s = 0; s < 2; s++) {
            view_[s]->show_whitespace = opt_.show_whitespace;
            src_[s].redraw_all();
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
    case CMD_IGNORE_BLANK:
        set_flags(tv::IGNORE_BLANK_LINES,
                  XmToggleButtonGetState(t_blank_) ? tv::IGNORE_BLANK_LINES : 0);
        break;
    case CMD_MYERS:
    case CMD_HISTOGRAM:
        opt_.compare.algorithm = cmd == CMD_MYERS ? tv::MYERS : tv::HISTOGRAM;
        set_flags(0, 0);
        break;
    case CMD_ABOUT: {
        Widget d = XmCreateInformationDialog(top_, (char*)"about", 0, 0);
        XmString t = XmStringGenerate((XtPointer) "ttrm, the ttr compare tool\n\n"
                                      "Compares two files side by side, and merges them.",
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

ttr::Str settings_path()
{
    const char* xdg = getenv("XDG_CONFIG_HOME");
    const char* home = getenv("HOME");
    char path[1100];
    if (xdg && *xdg && strlen(xdg) < 1000)
        sprintf(path, "%s/ttrm/settings", xdg);
    else
        sprintf(path, "%.1000s/.config/ttrm/settings", home ? home : ".");
    return ttr::Str(path);
}

void App::save_settings()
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
    f.set("ignoreBlankLines", fl & tv::IGNORE_BLANK_LINES ? "true" : "false");
    f.set("lineNumbers", opt_.line_numbers ? "true" : "false");
    f.set("showWhitespace", opt_.show_whitespace ? "true" : "false");
    f.save(path.c_str());
}

} /* namespace ttrm */
