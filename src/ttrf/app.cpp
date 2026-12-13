/*
 * ttrf's window (app.h).
 */
#include "app.h"
#include "settingsdlg.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>
#include <X11/Xatom.h>
#include <X11/keysym.h>
#include <Xm/CascadeB.h>
#include <Xm/DrawingA.h>
#include <Xm/Form.h>
#include <Xm/MwmUtil.h>
#include <Xm/Protocols.h>
#include <Xm/PushB.h>
#include <Xm/RowColumn.h>
#include <Xm/Separator.h>
#include <Xm/Xm.h>

namespace ttrf {

namespace {

App* g_app = 0;

enum {
    I_MARATHON, I_SPRINT, I_VERSUS, I_SCORES, I_SETTINGS, I_QUIT, I_RESUME, I_RESTART, I_MENU,
    I_AGAIN, I_FULL
};

const long k_events = KeyPressMask | KeyReleaseMask | FocusChangeMask | ExposureMask |
                      StructureNotifyMask | ButtonPressMask;

enum { FRAME_MS = 15, COUNT_STEP = 500, GO_SHOWN = 450, OVER_GUARD = 700 };

int64_t now_ms()
{
    struct timeval tv;
    gettimeofday(&tv, 0);
    return (int64_t)tv.tv_sec * 1000 + tv.tv_usec / 1000;
}

void format_time(char* out, int64_t ms)
{
    long s = (long)(ms / 1000);
    sprintf(out, "%ld:%02ld.%02ld", s / 60, s % 60, (long)(ms % 1000) / 10);
}

void menu_cb(Widget, XtPointer data, XtPointer)
{
    g_app->command((int)(long)data);
}

void close_cb(Widget, XtPointer data, XtPointer)
{
    g_app->command((int)(long)data);
}

Widget menu_item(Widget menu, const char* label, char mnemonic, const char* accel, int cmd)
{
    Widget w;
    if (accel) {
        XmString acc = XmStringCreateLocalized((char*)accel);
        w = XtVaCreateManagedWidget(label, xmPushButtonWidgetClass, menu, XmNmnemonic, mnemonic,
                                    XmNacceleratorText, acc, (char*)0);
        XmStringFree(acc);
    } else {
        w = XtVaCreateManagedWidget(label, xmPushButtonWidgetClass, menu, XmNmnemonic, mnemonic,
                                    (char*)0);
    }
    XtAddCallback(w, XmNactivateCallback, menu_cb, (XtPointer)(long)cmd);
    return w;
}

/* A window in another visual than its shell's: the window manager is
 * told, so that it installs that window's colormap. */
void add_colormap_window(Widget w, Window win)
{
    Widget shell = w;
    while (XtParent(shell) && !XtIsShell(shell))
        shell = XtParent(shell);
    if (!XtIsRealized(shell))
        return;
    Display* dpy = XtDisplay(w);
    Window* old = 0;
    int n = 0;
    XGetWMColormapWindows(dpy, XtWindow(shell), &old, &n);
    Window* list = (Window*)malloc(sizeof(Window) * (size_t)(n + 2));
    if (!list)
        return;
    int k = 0;
    for (int i = 0; i < n; i++)
        if (old[i] != win && old[i] != XtWindow(shell))
            list[k++] = old[i];
    list[k++] = win;
    list[k++] = XtWindow(shell);
    XSetWMColormapWindows(dpy, XtWindow(shell), list, k);
    free(list);
    if (old)
        XFree(old);
}

} /* namespace */

App::App(Widget top, const char* program, int renderer)
    : top_(top), form_(0), bar_(0), fs_shell_(0), full_(false), renderer_override_(renderer),
      ctx_(XtWidgetToApplicationContext(top)), timer_(0), players_(1), mode_(M_MARATHON),
      screen_(SC_TITLE), back_screen_(SC_TITLE), selected_(0), last_(0), screen_at_(0),
      countdown_at_(0), dirty_(true), new_rank_(-1), new_mode_(-1), item_count_(0),
      repeat_skip_(0), settings_(0)
{
    (void)program;
    g_app = this;
    memset(&win_, 0, sizeof(win_));
    memset(&fs_, 0, sizeof(fs_));
    wins_[0] = wins_[1] = 0;
    versions_[0] = versions_[1] = 0;
    name_[0] = 0;
    heading_[0] = 0;
    memset(lines_, 0, sizeof(lines_));
    memset(&pending_, 0, sizeof(pending_));
    prefs_.load();
    scores_.load();
    view_.set_prefs(&prefs_);

    Display* dpy = XtDisplay(top);
    Screen* scr = XtScreen(top);
    XtVaSetValues(top, XmNtitle, "ttr falling block game", XmNiconName, "ttrf",
                  XmNdeleteResponse, XmDO_NOTHING, (char*)0);
    Atom del = XInternAtom(dpy, "WM_DELETE_WINDOW", False);
    XmAddWMProtocolCallback(top, del, close_cb, (XtPointer)(long)CMD_QUIT);

    form_ = XmCreateForm(top, (char*)"form", 0, 0);
    make_menus(form_);
    /* Room for one field at a comfortable size, and two side by side. */
    int sh = HeightOfScreen(scr), sw = WidthOfScreen(scr);
    int h = sh * 3 / 4, w = h * 3 / 2;
    if (w > sw * 9 / 10)
        w = sw * 9 / 10;
    win_.da = XtVaCreateManagedWidget("game", xmDrawingAreaWidgetClass, form_,
                                      XmNtopAttachment, XmATTACH_WIDGET, XmNtopWidget, bar_,
                                      XmNleftAttachment, XmATTACH_FORM,
                                      XmNrightAttachment, XmATTACH_FORM,
                                      XmNbottomAttachment, XmATTACH_FORM,
                                      XmNwidth, w, XmNheight, h, XmNtraversalOn, True,
                                      XmNbackground, BlackPixelOfScreen(scr),
                                      XmNmarginWidth, 0, XmNmarginHeight, 0, (char*)0);
    XtAddEventHandler(win_.da, k_events, False, event_cb, this);
    XtManageChild(form_);
    build_items();
}

App::~App()
{
    drop_painter(&win_);
    drop_painter(&fs_);
    delete settings_;
}

void App::make_menus(Widget form)
{
    Arg ba[4];
    Cardinal bn = 0;
    XtSetArg(ba[bn], XmNtopAttachment, XmATTACH_FORM); bn++;
    XtSetArg(ba[bn], XmNleftAttachment, XmATTACH_FORM); bn++;
    XtSetArg(ba[bn], XmNrightAttachment, XmATTACH_FORM); bn++;
    bar_ = XmCreateMenuBar(form, (char*)"menuBar", ba, bn);
    XtManageChild(bar_);
    static const char* const titles[] = { "Game", "View", "Options" };
    static const char mnemonics[] = { 'G', 'V', 'O' };
    Widget m[3];
    for (int i = 0; i < 3; i++) {
        m[i] = XmCreatePulldownMenu(bar_, (char*)titles[i], 0, 0);
        XtVaCreateManagedWidget(titles[i], xmCascadeButtonWidgetClass, bar_, XmNsubMenuId, m[i],
                                XmNmnemonic, mnemonics[i], (char*)0);
    }
    menu_item(m[0], "Marathon", 'M', 0, CMD_MARATHON);
    menu_item(m[0], "40 Lines", '4', 0, CMD_SPRINT);
    menu_item(m[0], "Versus", 'V', 0, CMD_VERSUS);
    XtVaCreateManagedWidget("sep", xmSeparatorWidgetClass, m[0], (char*)0);
    menu_item(m[0], "Pause", 'P', "Esc", CMD_PAUSE);
    menu_item(m[0], "High Scores", 'H', 0, CMD_SCORES);
    menu_item(m[0], "Main Menu", 'n', 0, CMD_MENU);
    XtVaCreateManagedWidget("sep", xmSeparatorWidgetClass, m[0], (char*)0);
    menu_item(m[0], "Exit", 'x', "Ctrl+Q", CMD_QUIT);
    menu_item(m[1], "Full Screen", 'F', "F11", CMD_FULLSCREEN);
    menu_item(m[2], "Settings...", 'S', 0, CMD_SETTINGS);
}

void App::realized()
{
    ensure_painter(&win_);
    XmProcessTraversal(win_.da, XmTRAVERSE_CURRENT);
    last_ = now_ms();
    screen_at_ = last_;
    timer_ = XtAppAddTimeOut(ctx_, FRAME_MS, tick_cb, this);
}

/* ---- painters ---- */

bool App::ensure_painter(Canvas* c)
{
    if (c->painter)
        return true;
    if (!c->da || !XtIsRealized(c->da))
        return false;
    Display* dpy = XtDisplay(c->da);
    int screen = XScreenNumberOfScreen(XtScreen(c->da));
    int r = renderer_override_ >= 0 ? renderer_override_ : prefs_.renderer;
    Dimension dw = 0, dh = 0;
    XtVaGetValues(c->da, XmNwidth, &dw, XmNheight, &dh, (char*)0);
    bool verbose = getenv("TTRF_VERBOSE") != 0;
    if (r != R_X) {
        XVisualInfo vi;
        char why[200] = "the display has no GLX visual";
        if (GLPainter::choose_visual(dpy, screen, &vi)) {
            Colormap cm = XCreateColormap(dpy, RootWindow(dpy, screen), vi.visual, AllocNone);
            XSetWindowAttributes sa;
            sa.colormap = cm;
            sa.background_pixmap = None;
            sa.border_pixel = 0;
            sa.event_mask = ExposureMask | ButtonPressMask;
            Window win = XCreateWindow(dpy, XtWindow(c->da), 0, 0, dw > 0 ? dw : 1,
                                       dh > 0 ? dh : 1, 0, vi.depth, InputOutput, vi.visual,
                                       CWColormap | CWBackPixmap | CWBorderPixel | CWEventMask,
                                       &sa);
            GLPainter* gl = new GLPainter;
            bool ok = gl->init(dpy, win, vi, why, sizeof(why));
            if (ok && (r == R_GL || gl->accelerated())) {
                c->painter = gl;
                c->win = win;
                c->own_win = true;
                c->cmap = cm;
                XtRegisterDrawable(dpy, win, c->da);
                XMapWindow(dpy, win);
                add_colormap_window(c->da, win);
                if (verbose)
                    fprintf(stderr, "ttrf: drawing with %s\n", gl->name());
                return true;
            }
            if (ok && verbose)
                fprintf(stderr, "ttrf: %s is slower than X here\n", gl->name());
            delete gl;
            XDestroyWindow(dpy, win);
            XFreeColormap(dpy, cm);
        }
        if (r == R_GL)
            fprintf(stderr, "ttrf: no OpenGL (%s); drawing with X\n", why);
    }
    XPainter* xp = new XPainter;
    Widget sh = c->da;
    while (XtParent(sh) && !XtIsShell(sh))
        sh = XtParent(sh);
    Visual* vis = 0;
    XtVaGetValues(sh, XmNvisual, &vis, (char*)0);
    if (!vis)
        vis = DefaultVisual(dpy, screen);
    int depth = 0;
    Colormap cmap = 0;
    XtVaGetValues(c->da, XmNdepth, &depth, XmNcolormap, &cmap, (char*)0);
    if (!xp->init(dpy, XtWindow(c->da), vis, depth, cmap)) {
        delete xp;
        return false;
    }
    XSetWindowBackgroundPixmap(dpy, XtWindow(c->da), None);
    c->painter = xp;
    c->win = XtWindow(c->da);
    c->own_win = false;
    if (verbose)
        fprintf(stderr, "ttrf: drawing with %s\n", xp->name());
    return true;
}

void App::drop_painter(Canvas* c)
{
    if (!c->painter)
        return;
    Display* dpy = XtDisplay(c->da);
    delete c->painter;
    c->painter = 0;
    if (c->own_win) {
        XtUnregisterDrawable(dpy, c->win);
        XDestroyWindow(dpy, c->win);
        XFreeColormap(dpy, c->cmap);
    }
    c->own_win = false;
    c->win = 0;
}

/* ---- full screen ---- */

void App::make_fullscreen_shell()
{
    if (fs_shell_)
        return;
    Display* dpy = XtDisplay(top_);
    Screen* scr = XtScreen(top_);
    fs_shell_ = XtVaAppCreateShell("ttrfFullScreen", "TTRf", topLevelShellWidgetClass, dpy,
                                   XmNx, 0, XmNy, 0, XmNwidth, WidthOfScreen(scr), XmNheight,
                                   HeightOfScreen(scr), XmNmwmDecorations, 0, XmNtitle,
                                   "ttr falling block game", XmNdeleteResponse, XmDO_NOTHING,
                                   (char*)0);
    Atom del = XInternAtom(dpy, "WM_DELETE_WINDOW", False);
    XmAddWMProtocolCallback(fs_shell_, del, close_cb, (XtPointer)(long)CMD_FULLSCREEN);
    Widget form = XtVaCreateManagedWidget("form", xmFormWidgetClass, fs_shell_, (char*)0);
    fs_.da = XtVaCreateManagedWidget("game", xmDrawingAreaWidgetClass, form,
                                     XmNtopAttachment, XmATTACH_FORM,
                                     XmNbottomAttachment, XmATTACH_FORM,
                                     XmNleftAttachment, XmATTACH_FORM,
                                     XmNrightAttachment, XmATTACH_FORM, XmNtraversalOn, True,
                                     XmNbackground, BlackPixelOfScreen(scr), (char*)0);
    XtAddEventHandler(fs_.da, k_events, False, event_cb, this);
    XtRealizeWidget(fs_shell_);
    /* For window managers without EWMH (4Dwm): the size and place. */
    XSizeHints hints;
    memset(&hints, 0, sizeof(hints));
    hints.flags = USPosition | USSize;
    hints.width = WidthOfScreen(scr);
    hints.height = HeightOfScreen(scr);
    XSetWMNormalHints(dpy, XtWindow(fs_shell_), &hints);
}

void App::set_fullscreen(bool on)
{
    if (on == full_)
        return;
    if (on) {
        make_fullscreen_shell();
        Display* dpy = XtDisplay(fs_shell_);
        /* EWMH full screen, asked each time before it is mapped. */
        Atom state = XInternAtom(dpy, "_NET_WM_STATE", False);
        Atom fs = XInternAtom(dpy, "_NET_WM_STATE_FULLSCREEN", False);
        XChangeProperty(dpy, XtWindow(fs_shell_), state, XA_ATOM, 32, PropModeReplace,
                        (unsigned char*)&fs, 1);
        full_ = true;
        XtPopup(fs_shell_, XtGrabNone);
        XmProcessTraversal(fs_.da, XmTRAVERSE_CURRENT);
    } else {
        full_ = false;
        XtPopdown(fs_shell_);
        XmProcessTraversal(win_.da, XmTRAVERSE_CURRENT);
    }
    for (int i = 0; i < 2; i++)
        games_[i].release_all();
    dirty_ = true;
}

/* ---- the clock ---- */

void App::tick_cb(XtPointer data, XtIntervalId*)
{
    App* a = (App*)data;
    a->timer_ = 0;
    a->tick();
    a->timer_ = XtAppAddTimeOut(a->ctx_, FRAME_MS, tick_cb, a);
}

void App::tick()
{
    int64_t now = now_ms();
    int64_t d = now - last_;
    if (d < 0)
        d = 0;
    if (d > 100)
        d = 100;      /* a stall (a drag, a slow frame) is not lost time */
    last_ = now;
    bool redraw = dirty_;
    if (screen_ == SC_COUNTDOWN) {
        if (now - countdown_at_ >= 3 * COUNT_STEP) {
            screen_ = SC_PLAY;
            screen_at_ = now;
        }
        redraw = true;
    } else if (screen_ == SC_PLAY) {
        int i;
        for (i = 0; i < players_; i++)
            games_[i].step((int)d);
        if (players_ == 2) {
            int a0 = games_[0].take_attack(), a1 = games_[1].take_attack();
            games_[1].receive(a0);
            games_[0].receive(a1);
        }
        for (i = 0; i < players_; i++) {
            Event e;
            while (games_[i].poll(&e))
                view_.event(i, e, games_[i], now);
        }
        bool done = false;
        for (i = 0; i < players_; i++)
            if (games_[i].over() || games_[i].finished())
                done = true;
        if (done)
            end_game();
        redraw = true;
    } else if (screen_ == SC_TITLE || screen_ == SC_NAME) {
        redraw = true;      /* things move on the title; the cursor blinks */
    }
    if (view_.animating(now))
        redraw = true;
    if (redraw)
        draw();
}

void App::draw()
{
    Canvas* c = canvas();
    if (!ensure_painter(c))
        return;
    Dimension w = 0, h = 0;
    XtVaGetValues(c->da, XmNwidth, &w, XmNheight, &h, (char*)0);
    if (c->own_win && (c->w != w || c->h != h))
        XResizeWindow(XtDisplay(c->da), c->win, w > 0 ? w : 1, h > 0 ? h : 1);
    c->w = w;
    c->h = h;
    int64_t now = now_ms();

    Scene s;
    s.screen = screen_;
    s.players = players_;
    s.game[0] = &games_[0];
    s.game[1] = &games_[1];
    s.wins[0] = wins_[0];
    s.wins[1] = wins_[1];
    s.items = items_;
    s.item_count = item_count_;
    s.selected = selected_;
    s.scores = &scores_;
    s.new_mode = new_mode_;
    s.new_rank = new_rank_;
    s.name = name_;
    switch (screen_) {
    case SC_TITLE:
        s.hint = "ARROWS AND ENTER    F11 FULL SCREEN";
        break;
    case SC_COUNTDOWN:
        s.countdown = 3 - (int)((now - countdown_at_) / COUNT_STEP);
        if (s.countdown < 1)
            s.countdown = 1;
        break;
    case SC_PLAY:
        if (now - screen_at_ < GO_SHOWN) {
            s.screen = SC_COUNTDOWN;
            s.countdown = 0;
        }
        s.hint = players_ == 2 ? 0 : "ESC PAUSE";
        break;
    case SC_PAUSED:
        s.heading = "PAUSED";
        s.hint = "ESC TO GO ON";
        break;
    case SC_OVER:
    case SC_NAME:
        s.heading = heading_;
        for (int i = 0; i < 4; i++)
            s.lines[i] = lines_[i][0] ? lines_[i] : 0;
        break;
    case SC_SCORES:
        s.hint = "ENTER TO GO BACK";
        break;
    default:
        break;
    }
    if (dirty_)
        view_.invalidate();     /* exposed, switched, or a menu moved */
    view_.draw(*c->painter, w, h, s, now);
    dirty_ = false;
}

/* ---- events and keys ---- */

void App::event_cb(Widget w, XtPointer data, XEvent* ev, Boolean*)
{
    ((App*)data)->handle(w, ev);
}

void App::handle(Widget w, XEvent* ev)
{
    switch (ev->type) {
    case KeyPress:
        key(&ev->xkey, true);
        break;
    case KeyRelease:
        key(&ev->xkey, false);
        break;
    case FocusOut:
        if (ev->xfocus.mode == NotifyNormal || ev->xfocus.mode == NotifyWhileGrabbed) {
            /* Keys held when the focus went never come up here. */
            games_[0].release_all();
            games_[1].release_all();
            if (screen_ == SC_PLAY && !(full_ && w == win_.da))
                pause(true);
        }
        break;
    case ButtonPress:
        XmProcessTraversal(w, XmTRAVERSE_CURRENT);
        break;
    case Expose:
    case ConfigureNotify:
        dirty_ = true;
        break;
    default:
        break;
    }
}

void App::key(XKeyEvent* ev, bool down)
{
    Display* dpy = ev->display;
    bool repeat = false;
    if (!down) {
        /* An auto-repeat comes as a release and a press at the same time:
         * drop the release, and mark the press as a repeat. */
        if (XEventsQueued(dpy, QueuedAfterReading) > 0) {
            XEvent next;
            XPeekEvent(dpy, &next);
            if (next.type == KeyPress && next.xkey.keycode == ev->keycode &&
                next.xkey.time - ev->time <= 1) {
                repeat_skip_ = (KeyCode)ev->keycode;
                return;
            }
        }
    } else if (repeat_skip_ && repeat_skip_ == ev->keycode) {
        repeat_skip_ = 0;
        repeat = true;
    }
    KeySym ks = XLookupKeysym(ev, 0);
    bool ctrl = (ev->state & ControlMask) != 0, alt = (ev->state & Mod1Mask) != 0;
    if (down && !repeat) {
        if (ks == XK_F11 || (alt && (ks == XK_Return || ks == XK_KP_Enter))) {
            set_fullscreen(!full_);
            return;
        }
        if (ctrl && ks == XK_q) {
            command(CMD_QUIT);
            return;
        }
    }
    if (screen_ == SC_PLAY || screen_ == SC_COUNTDOWN) {
        if (down && (ks == XK_Escape || ks == XK_Pause || ks == XK_F1)) {
            if (!repeat && screen_ == SC_PLAY)
                pause(true);
            return;
        }
        if (repeat)
            return;
        /* In the countdown keys can go up, not down. */
        if (down && screen_ == SC_COUNTDOWN)
            return;
        KeySym k1 = XLookupKeysym(ev, 1);
        for (int p = 0; p < players_; p++) {
            int set = players_ == 2 ? (p == 0 ? KS_P1 : KS_P2) : KS_SINGLE;
            int a = prefs_.action_of(set, ks);
            if (a < 0 && k1 != NoSymbol)
                a = prefs_.action_of(set, k1);
            if (a < 0)
                continue;
            if (down)
                games_[p].press((Action)a);
            else
                games_[p].release((Action)a);
        }
        return;
    }
    if (down)
        menu_key(ks, ev);
}

void App::menu_key(KeySym ks, XKeyEvent* ev)
{
    int64_t now = now_ms();
    dirty_ = true;
    if (screen_ == SC_NAME) {
        if (now - screen_at_ < OVER_GUARD)
            return;     /* the keys of the last moments, still coming */
        int n = (int)strlen(name_);
        if (ks == XK_Return || ks == XK_KP_Enter) {
            enter_name_done();
            return;
        }
        if (ks == XK_Escape) {
            screen_ = SC_OVER;
            screen_at_ = now;
            build_items();
            return;
        }
        if (ks == XK_BackSpace || ks == XK_Delete) {
            if (n > 0)
                name_[n - 1] = 0;
            return;
        }
        char buf[8];
        KeySym sym;
        int len = XLookupString(ev, buf, sizeof(buf), &sym, 0);
        if (len == 1 && n < NAME_MAX_LEN) {
            char c = buf[0];
            if (c >= 'a' && c <= 'z')
                c = (char)(c - 'a' + 'A');
            if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || (c == ' ' && n > 0) ||
                c == '-' || c == '.' || c == '!' || c == '?') {
                name_[n] = c;
                name_[n + 1] = 0;
            }
        }
        return;
    }
    if (screen_ == SC_SCORES) {
        if (ks == XK_Return || ks == XK_KP_Enter || ks == XK_Escape || ks == XK_space) {
            screen_ = back_screen_;
            screen_at_ = now;
            new_rank_ = -1;
            build_items();
        }
        return;
    }
    if (screen_ == SC_OVER && now - screen_at_ < OVER_GUARD)
        return;     /* the keys of the last moments, still coming */
    if (item_count_ == 0)
        return;
    if (ks == XK_Up || ks == XK_KP_Up || ks == XK_KP_8) {
        selected_ = (selected_ + item_count_ - 1) % item_count_;
    } else if (ks == XK_Down || ks == XK_KP_Down || ks == XK_KP_2) {
        selected_ = (selected_ + 1) % item_count_;
    } else if ((ks == XK_Left || ks == XK_Right || ks == XK_KP_Left || ks == XK_KP_Right) &&
               screen_ == SC_TITLE && item_cmd_[selected_] == I_MARATHON) {
        int d = ks == XK_Left || ks == XK_KP_Left ? -1 : 1;
        int l = prefs_.start_level + d;
        if (l >= 1 && l <= 15) {
            prefs_.start_level = l;
            build_items();
        }
    } else if (ks == XK_Return || ks == XK_KP_Enter || ks == XK_space) {
        select(item_cmd_[selected_]);
    } else if (ks == XK_Escape) {
        if (screen_ == SC_PAUSED)
            pause(false);
        else if (screen_ == SC_OVER)
            to_title();
        else if (screen_ == SC_TITLE && full_)
            set_fullscreen(false);
    }
}

/* ---- screens ---- */

void App::build_items()
{
    int n = 0;
    switch (screen_) {
    case SC_TITLE:
        sprintf(marathon_label_, "MARATHON   LEVEL %d", prefs_.start_level);
        items_[n] = marathon_label_;
        item_cmd_[n++] = I_MARATHON;
        items_[n] = "40 LINES";
        item_cmd_[n++] = I_SPRINT;
        items_[n] = "VERSUS";
        item_cmd_[n++] = I_VERSUS;
        items_[n] = "HIGH SCORES";
        item_cmd_[n++] = I_SCORES;
        items_[n] = "SETTINGS";
        item_cmd_[n++] = I_SETTINGS;
        items_[n] = full_ ? "WINDOW" : "FULL SCREEN";
        item_cmd_[n++] = I_FULL;
        items_[n] = "QUIT";
        item_cmd_[n++] = I_QUIT;
        break;
    case SC_PAUSED:
        items_[n] = "GO ON";
        item_cmd_[n++] = I_RESUME;
        items_[n] = "START AGAIN";
        item_cmd_[n++] = I_RESTART;
        items_[n] = "MAIN MENU";
        item_cmd_[n++] = I_MENU;
        break;
    case SC_OVER:
        items_[n] = players_ == 2 ? "REMATCH" : "PLAY AGAIN";
        item_cmd_[n++] = I_AGAIN;
        if (players_ == 1) {
            items_[n] = "HIGH SCORES";
            item_cmd_[n++] = I_SCORES;
        }
        items_[n] = "MAIN MENU";
        item_cmd_[n++] = I_MENU;
        break;
    default:
        break;
    }
    if (n != item_count_ || selected_ >= n)
        selected_ = 0;
    item_count_ = n;
    dirty_ = true;
}

void App::select(int item)
{
    switch (item) {
    case I_MARATHON:
        prefs_.save();
        start(M_MARATHON);
        break;
    case I_SPRINT:
        start(M_SPRINT);
        break;
    case I_VERSUS:
        wins_[0] = wins_[1] = 0;
        start(M_VERSUS);
        break;
    case I_SCORES:
        command(CMD_SCORES);
        break;
    case I_SETTINGS:
        command(CMD_SETTINGS);
        break;
    case I_FULL:
        set_fullscreen(!full_);
        build_items();
        break;
    case I_QUIT:
        command(CMD_QUIT);
        break;
    case I_RESUME:
        pause(false);
        break;
    case I_RESTART:
    case I_AGAIN:
        start(mode_);
        break;
    case I_MENU:
        to_title();
        break;
    default:
        break;
    }
}

void App::start(int mode)
{
    int64_t now = now_ms();
    mode_ = mode;
    players_ = mode == M_VERSUS ? 2 : 1;
    uint32_t seed = (uint32_t)now ^ ((uint32_t)getpid() << 16);
    for (int i = 0; i < players_; i++) {
        games_[i].release_all();
        games_[i].start((Mode)mode, seed, mode == M_MARATHON ? prefs_.start_level : 1,
                        prefs_.handling);
        view_.reset(i);
        Event e;
        while (games_[i].poll(&e)) {
        }
    }
    screen_ = SC_COUNTDOWN;
    countdown_at_ = now;
    screen_at_ = now;
    new_rank_ = -1;
    item_count_ = 0;
    dirty_ = true;
}

void App::pause(bool on)
{
    if (on && screen_ == SC_PLAY) {
        screen_ = SC_PAUSED;
        games_[0].release_all();
        games_[1].release_all();
        build_items();
    } else if (!on && screen_ == SC_PAUSED) {
        screen_ = SC_PLAY;
        /* Not "GO" again, and no time lost while paused. */
        screen_at_ = now_ms() - GO_SHOWN;
        last_ = now_ms();
    }
    dirty_ = true;
}

void App::to_title()
{
    screen_ = SC_TITLE;
    screen_at_ = now_ms();
    build_items();
}

void App::end_game()
{
    int64_t now = now_ms();
    memset(lines_, 0, sizeof(lines_));
    char t[32];
    if (players_ == 2) {
        bool o0 = games_[0].over(), o1 = games_[1].over();
        if (o0 && o1) {
            strcpy(heading_, "A DRAW");
        } else {
            int winner = o0 ? 1 : 0;
            wins_[winner]++;
            sprintf(heading_, "PLAYER %d WINS", winner + 1);
        }
        sprintf(lines_[0], "WINS  %d - %d", wins_[0], wins_[1]);
        format_time(t, games_[0].time_ms());
        sprintf(lines_[1], "TIME %s", t);
        screen_ = SC_OVER;
        screen_at_ = now;
        build_items();
        return;
    }
    const Game& g = games_[0];
    format_time(t, g.time_ms());
    memset(&pending_, 0, sizeof(pending_));
    pending_.mode = mode_;
    pending_.score = g.score();
    pending_.lines = g.lines();
    pending_.level = g.level();
    pending_.ms = (long)g.time_ms();
    time_t tt = time(0);
    struct tm* tm = localtime(&tt);
    if (tm)
        strftime(pending_.date, sizeof(pending_.date), "%Y-%m-%d", tm);
    if (mode_ == M_SPRINT) {
        if (g.finished()) {
            strcpy(heading_, "40 LINES DONE");
            sprintf(lines_[0], "TIME %s", t);
            double secs = g.time_ms() / 1000.0;
            sprintf(lines_[1], "%d PIECES, %.2f A SECOND", g.pieces(),
                    secs > 0 ? g.pieces() / secs : 0.0);
        } else {
            strcpy(heading_, "GAME OVER");
            sprintf(lines_[0], "%d OF %d LINES", g.lines(), (int)SPRINT_LINES);
            sprintf(lines_[1], "TIME %s", t);
        }
    } else {
        strcpy(heading_, "GAME OVER");
        sprintf(lines_[0], "SCORE %ld", g.score());
        sprintf(lines_[1], "LEVEL %d   LINES %d", g.level(), g.lines());
        sprintf(lines_[2], "TIME %s", t);
    }
    screen_at_ = now;
    if (scores_.qualifies(pending_)) {
        screen_ = SC_NAME;
        strcpy(heading_, "NEW HIGH SCORE");
        sprintf(name_, "%.12s", prefs_.name.c_str());
        item_count_ = 0;
    } else {
        screen_ = SC_OVER;
        build_items();
    }
    dirty_ = true;
}

void App::enter_name_done()
{
    int n = (int)strlen(name_);
    while (n > 0 && name_[n - 1] == ' ')
        name_[--n] = 0;
    sprintf(pending_.name, "%.12s", name_[0] ? name_ : "PLAYER");
    prefs_.name = name_;
    prefs_.save();
    new_rank_ = scores_.add(pending_);
    new_mode_ = pending_.mode;
    if (!scores_.save())
        fprintf(stderr, "ttrf: cannot write %s\n", prefs_path("scores").c_str());
    strcpy(heading_, mode_ == M_SPRINT ? "40 LINES DONE" : "GAME OVER");
    screen_ = SC_SCORES;
    back_screen_ = SC_OVER;
    screen_at_ = now_ms();
    dirty_ = true;
}

void App::command(int cmd)
{
    switch (cmd) {
    case CMD_MARATHON:
        start(M_MARATHON);
        break;
    case CMD_SPRINT:
        start(M_SPRINT);
        break;
    case CMD_VERSUS:
        wins_[0] = wins_[1] = 0;
        start(M_VERSUS);
        break;
    case CMD_PAUSE:
        pause(screen_ == SC_PLAY);
        break;
    case CMD_SCORES:
        if (screen_ == SC_PLAY)
            pause(true);
        back_screen_ = screen_ == SC_SCORES ? back_screen_ : screen_;
        if (back_screen_ == SC_COUNTDOWN || back_screen_ == SC_NAME)
            back_screen_ = SC_TITLE;
        screen_ = SC_SCORES;
        dirty_ = true;
        break;
    case CMD_MENU:
        to_title();
        break;
    case CMD_FULLSCREEN:
        set_fullscreen(!full_);
        build_items();
        break;
    case CMD_SETTINGS:
        if (full_)
            set_fullscreen(false);
        if (screen_ == SC_PLAY)
            pause(true);
        if (screen_ == SC_TITLE)
            build_items();
        if (!settings_)
            settings_ = new SettingsDialog(this);
        settings_->show(top_);
        break;
    case CMD_QUIT:
        prefs_.save();
        exit(0);
        break;
    default:
        break;
    }
}

void App::prefs_changed(bool renderer_changed)
{
    for (int i = 0; i < 2; i++)
        games_[i].set_handling(prefs_.handling);
    if (renderer_changed) {
        drop_painter(&win_);
        drop_painter(&fs_);
    }
    build_items();
    dirty_ = true;
}

} /* namespace ttrf */
