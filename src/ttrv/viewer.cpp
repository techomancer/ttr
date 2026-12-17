/* ttrv's viewer (viewer.h). */
#include "viewer.h"

#include "render.h"

#include <math.h>
#include <stdio.h>
#include <string.h>
#include <X11/Xatom.h>
#include <X11/keysym.h>
#include <X11/Shell.h>
#include <X11/Xutil.h>
#include <Xm/Form.h>

namespace ttrv {

namespace {

/* Zoom levels, as ACDSee stepped through them. */
const double k_levels[] = { 1.0 / 16, 1.0 / 12, 1.0 / 10, 1.0 / 8, 1.0 / 6, 1.0 / 5, 1.0 / 4,
                            1.0 / 3, 1.0 / 2, 2.0 / 3, 1.0, 1.5, 2.0, 3.0, 4.0, 6.0, 8.0,
                            12.0, 16.0, 24.0, 32.0 };
const int k_nlevels = (int)(sizeof(k_levels) / sizeof(k_levels[0]));

void event_cb(Widget, XtPointer closure, XEvent* ev, Boolean*)
{
    ((Viewer*)closure)->event(ev);
}

void flash_cb(XtPointer closure, XtIntervalId*)
{
    ((Viewer*)closure)->flash_done();
}

void slide_cb(XtPointer closure, XtIntervalId*)
{
    ((Viewer*)closure)->slide_tick();
}

/* How long a new image's name stays up. */
const unsigned long k_flash_ms = 2500;

const EventMask k_events = KeyPressMask | ButtonPressMask | ButtonReleaseMask | Button1MotionMask;

} /* namespace */

Viewer::Viewer(Widget box, Widget top, ViewerHost* host)
    : box_(box), top_(top), host_(host), win_view_(0), fs_shell_(0), full_view_(0),
      active_(false), full_(false), index_(-1), dir_(1), zoom_(0), cx_(0), cy_(0), moved_(false), rot_(0),
      overlay_(false), enlarge_(false), fill_(false), flash_on_(true), flashing_(false), flash_id_(0),
      lock_(false), sliding_(false), slide_ms_(5000), slide_id_(0),
      bg_(0x000000), rot_src_(0), rot_q_(0), dragging_(false), drag_x_(0),
      drag_y_(0), drag_cx_(0), drag_cy_(0), click_at_(0)
{
    win_view_ = new ImageView(box, "viewer", this, true);
    XtVaSetValues(win_view_->widget(), XmNtopAttachment, XmATTACH_FORM, XmNbottomAttachment,
                  XmATTACH_FORM, XmNleftAttachment, XmATTACH_FORM, XmNrightAttachment,
                  XmATTACH_FORM, XmNtraversalOn, True, (char*)0);
    win_view_->set_background(bg_);
    XtAddEventHandler(win_view_->widget(), k_events, False, event_cb, this);
    note_[0] = 0;
}

Viewer::~Viewer()
{
    if (flash_id_)
        XtRemoveTimeOut(flash_id_);
    if (slide_id_)
        XtRemoveTimeOut(slide_id_);
    delete win_view_;
    delete full_view_;
    if (fs_shell_)
        XtDestroyWidget(fs_shell_);
}

ttr::Str Viewer::current_path()
{
    if (!active_ || index_ < 0)
        return ttr::Str("");
    return host_->viewer_path(index_);
}

/* The box row i's fitted decode is asked for, upright: the window,
 * turned with the image. Filling, the image's size at the fill zoom
 * (larger than the window one way), once that size is known. */
void Viewer::fit_box(int i, int* bw, int* bh) const
{
    int w, h;
    view()->size(&w, &h);
    int rot = i == index_ ? rot_ : 0;
    *bw = rot & 1 ? h : w;
    *bh = rot & 1 ? w : h;
    int rw, rh;
    if (fill_ && dims_of(i, rot, &rw, &rh)) {
        double z = fit_zoom_of(rw, rh);
        int sw = (int)ceil(rw * z - 0.001), sh = (int)ceil(rh * z - 0.001);
        *bw = rot & 1 ? sh : sw;
        *bh = rot & 1 ? sw : sh;
    }
}

/* The image's size as shown (turned), from its header or a decode. */
bool Viewer::dims(int* rw, int* rh) const
{
    return dims_of(index_, rot_, rw, rh);
}

bool Viewer::dims_of(int i, int rot, int* rw, int* rh) const
{
    const Row* r = host_->viewer_row(i);
    int w = 0, h = 0;
    if (r && r->probed && r->info.width) {
        w = r->info.width;
        h = r->info.height;
    } else {
        const Result* b = host_->viewer_best(i);
        if (b && b->info.width) {
            w = b->info.width;
            h = b->info.height;
        }
    }
    if (!w || !h)
        return false;
    *rw = rot & 1 ? h : w;
    *rh = rot & 1 ? w : h;
    return true;
}

double Viewer::fit_zoom() const
{
    int rw, rh;
    if (!dims(&rw, &rh))
        return 1.0;
    return fit_zoom_of(rw, rh);
}

/* Fit: the whole image in the window. Fill: the window covered, the
 * shorter side fitted. Neither enlarges unless asked to. */
double Viewer::fit_zoom_of(int rw, int rh) const
{
    int w, h;
    view()->size(&w, &h);
    double zw = (double)w / rw, zh = (double)h / rh;
    double z = fill_ ? (zw > zh ? zw : zh) : (zw < zh ? zw : zh);
    return z > 1.0 && !enlarge_ ? 1.0 : z;
}

void Viewer::set_background(unsigned long rgb)
{
    bg_ = rgb;
    win_view_->set_background(bg_);
    if (full_view_)
        full_view_->set_background(bg_);
    redraw();
}

void Viewer::set_enlarge(bool on)
{
    if (enlarge_ == on)
        return;
    enlarge_ = on;
    if (active_ && zoom_ <= 0) {
        host_->viewer_changed();
        redraw();
    }
}

void Viewer::set_fill(bool on)
{
    if (fill_ == on)
        return;
    fill_ = on;
    if (active_ && zoom_ <= 0) {
        host_->viewer_changed();
        redraw();
    }
}

void Viewer::action(Action a)
{
    if (!active_)
        return;
    int w, h;
    view()->size(&w, &h);
    switch (a) {
    case V_PREVIOUS:
        step(-1);
        break;
    case V_NEXT:
        step(1);
        break;
    case V_ZOOM_IN:
        zoom_step(1, w / 2, h / 2);
        break;
    case V_ZOOM_OUT:
        zoom_step(-1, w / 2, h / 2);
        break;
    case V_ACTUAL:
        zoom_to(1.0, w / 2, h / 2);
        break;
    case V_DOUBLE:
        zoom_to(2.0, w / 2, h / 2);
        break;
    case V_FIT:
    case V_FILL:
        fill_ = a == V_FILL;
        zoom_ = 0;
        centre();
        host_->viewer_changed();
        redraw();
        break;
    case V_TURN_LEFT:
    case V_TURN_RIGHT:
        rot_ = (rot_ + (a == V_TURN_RIGHT ? 1 : 3)) & 3;
        rot_src_ = 0;
        if (zoom_ > 0) {
            double t = cx_;
            cx_ = cy_;
            cy_ = t;
            clamp();
        } else {
            centre();
        }
        host_->viewer_changed();
        redraw();
        break;
    case V_FULLSCREEN:
        set_fullscreen(!full_);
        break;
    case V_FIT_WIDTH:
    case V_FIT_HEIGHT:
        fit_side(a == V_FIT_WIDTH);
        break;
    case V_ZOOM_LOCK:
        lock_ = !lock_;
        update_text();
        break;
    case V_SLIDESHOW:
        slideshow(!sliding_);
        break;
    case V_INFO:
        /* On, or off for good (a new image's name too). */
        overlay_ = !overlay_ && !flashing_;
        flashing_ = false;
        update_text();
        break;
    case V_CLOSE:
        close();
        break;
    }
}

void Viewer::open(int i, bool fullscreen)
{
    active_ = true;
    if (fullscreen != full_)
        set_fullscreen(fullscreen);
    flash();
    go_to(i);
    XmProcessTraversal(view()->widget(), XmTRAVERSE_CURRENT);
}

void Viewer::reset(int i)
{
    go_to(i);
}

void Viewer::close()
{
    if (!active_)
        return;
    active_ = false;
    slideshow(false);
    if (full_)
        set_fullscreen(false);
    flashing_ = false;
    rot_src_ = 0;
    rot_img_.clear();
    win_view_->show(0);
    host_->viewer_closed(index_);
}

void Viewer::make_fullscreen()
{
    if (fs_shell_)
        return;
    Display* dpy = XtDisplay(top_);
    Screen* scr = XtScreen(top_);
    fs_shell_ = XtVaAppCreateShell("ttrvFullScreen", "TTRv", topLevelShellWidgetClass, dpy,
                                   XmNx, 0, XmNy, 0, XmNwidth, WidthOfScreen(scr), XmNheight,
                                   HeightOfScreen(scr), XmNmwmDecorations, 0, XmNtitle, "ttrv",
                                   XmNdeleteResponse, XmDO_NOTHING, (char*)0);
    Widget form = XtVaCreateManagedWidget("form", xmFormWidgetClass, fs_shell_, (char*)0);
    full_view_ = new ImageView(form, "viewer", this, true);
    XtVaSetValues(full_view_->widget(), XmNtopAttachment, XmATTACH_FORM, XmNbottomAttachment,
                  XmATTACH_FORM, XmNleftAttachment, XmATTACH_FORM, XmNrightAttachment,
                  XmATTACH_FORM, XmNtraversalOn, True, (char*)0);
    full_view_->set_background(bg_);
    XtAddEventHandler(full_view_->widget(), k_events, False, event_cb, this);
    XtRealizeWidget(fs_shell_);
    /* The geometry and no decorations for window managers without EWMH
     * (4Dwm); the others are asked each time it is shown. */
    XSizeHints hints;
    memset(&hints, 0, sizeof(hints));
    hints.flags = USPosition | USSize;
    hints.width = WidthOfScreen(scr);
    hints.height = HeightOfScreen(scr);
    XSetWMNormalHints(dpy, XtWindow(fs_shell_), &hints);
}

/* EWMH full screen (ttr, the modern window managers), before the shell
 * is mapped: they take the state off a window when it is withdrawn, so
 * every time, or the second time it would come back as a plain window
 * under the taskbar. */
void Viewer::ask_fullscreen()
{
    Display* dpy = XtDisplay(fs_shell_);
    Atom state = XInternAtom(dpy, "_NET_WM_STATE", False);
    Atom fs = XInternAtom(dpy, "_NET_WM_STATE_FULLSCREEN", False);
    XChangeProperty(dpy, XtWindow(fs_shell_), state, XA_ATOM, 32, PropModeReplace,
                    (unsigned char*)&fs, 1);
}

void Viewer::set_fullscreen(bool on)
{
    if (on == full_)
        return;
    if (on) {
        make_fullscreen();
        full_ = true;
        ask_fullscreen();
        XtPopup(fs_shell_, XtGrabNone);
        XmProcessTraversal(full_view_->widget(), XmTRAVERSE_CURRENT);
    } else {
        full_ = false;
        full_view_->show(0);
        XtPopdown(fs_shell_);
        if (active_)
            host_->viewer_windowed();
        XmProcessTraversal(win_view_->widget(), XmTRAVERSE_CURRENT);
    }
    rot_src_ = 0;
    zoom_ = 0;
    centre();
    host_->viewer_changed();
    redraw();
}

void Viewer::go_to(int i)
{
    bool other = i != index_;
    index_ = i;
    /* Locked, a zoom stays (fit and fill stay anyway). */
    if (!lock_)
        zoom_ = 0;
    rot_ = 0;
    rot_src_ = 0;
    rot_img_.clear();
    centre();
    clamp();
    if (other)
        flash();
    host_->viewer_changed();
    redraw();
}

/* Alt+Right / Alt+Down: the width (or height) fits the window, the
 * image shown from its top (or left) edge, to be read down (across). */
void Viewer::fit_side(bool width)
{
    int rw, rh, w, h;
    if (!dims(&rw, &rh))
        return;
    view()->size(&w, &h);
    double z = width ? (double)w / rw : (double)h / rh;
    zoom_to(z, w / 2, h / 2);
    if (width)
        cy_ = 0;
    else
        cx_ = 0;
    clamp();
    redraw();
}

/* Pause: the next image every slide_ms_, round to the first after the
 * last. */
void Viewer::slideshow(bool on)
{
    if (slide_id_) {
        XtRemoveTimeOut(slide_id_);
        slide_id_ = 0;
    }
    sliding_ = on && active_;
    if (sliding_)
        slide_id_ = XtAppAddTimeOut(XtWidgetToApplicationContext(box_), (unsigned long)slide_ms_,
                                    slide_cb, this);
    update_text();
}

void Viewer::slide_tick()
{
    slide_id_ = 0;
    if (!sliding_ || !active_)
        return;
    int was = index_;
    step(1);
    if (index_ == was) {
        int n = host_->viewer_count();
        for (int j = 0; j < n; j++)
            if (host_->viewer_row(j) && host_->viewer_row(j)->image) {
                if (j != index_) {
                    dir_ = 1;
                    go_to(j);
                }
                break;
            }
    }
    slide_id_ = XtAppAddTimeOut(XtWidgetToApplicationContext(box_), (unsigned long)slide_ms_,
                                slide_cb, this);
}

/* A new image's name and size at the bottom, for k_flash_ms. */
void Viewer::flash()
{
    if (!flash_on_ || overlay_)
        return;
    flashing_ = true;
    if (flash_id_)
        XtRemoveTimeOut(flash_id_);
    flash_id_ = XtAppAddTimeOut(XtWidgetToApplicationContext(box_), k_flash_ms, flash_cb, this);
}

void Viewer::flash_done()
{
    flash_id_ = 0;
    if (!flashing_)
        return;
    flashing_ = false;
    update_text();
}

/* The next (d > 0) or previous image in the browser's order. */
void Viewer::step(int d)
{
    int n = host_->viewer_count();
    for (int j = index_ + d; j >= 0 && j < n; j += d) {
        const Row* r = host_->viewer_row(j);
        if (r && r->image) {
            dir_ = d > 0 ? 1 : -1;
            go_to(j);
            return;
        }
    }
}

void Viewer::clamp()
{
    int rw, rh, w, h;
    if (!movable() || !dims(&rw, &rh))
        return;
    view()->size(&w, &h);
    double z = zoom_ > 0 ? zoom_ : fit_zoom();
    double hw = w / (2 * z), hh = h / (2 * z);
    if (rw * z <= w)
        cx_ = rw / 2.0;
    else if (cx_ < hw)
        cx_ = hw;
    else if (cx_ > rw - hw)
        cx_ = rw - hw;
    if (rh * z <= h)
        cy_ = rh / 2.0;
    else if (cy_ < hh)
        cy_ = hh;
    else if (cy_ > rh - hh)
        cy_ = rh - hh;
}

/* A new zoom, keeping the image point under the window point (px, py)
 * where it is. */
void Viewer::zoom_to(double z, int px, int py)
{
    int w, h;
    view()->size(&w, &h);
    double old = zoom_ > 0 ? zoom_ : fit_zoom();
    if (zoom_ <= 0 && !moved_)
        centre();
    double ix = cx_ + (px - w / 2.0) / old, iy = cy_ + (py - h / 2.0) / old;
    zoom_ = z;
    cx_ = ix - (px - w / 2.0) / z;
    cy_ = iy - (py - h / 2.0) / z;
    clamp();
    host_->viewer_changed();
    redraw();
}

void Viewer::zoom_step(int d, int px, int py)
{
    double z = zoom_ > 0 ? zoom_ : fit_zoom();
    double next = z;
    if (d > 0) {
        for (int i = 0; i < k_nlevels; i++)
            if (k_levels[i] > z * 1.001) {
                next = k_levels[i];
                break;
            }
    } else {
        for (int i = k_nlevels - 1; i >= 0; i--)
            if (k_levels[i] < z * 0.999) {
                next = k_levels[i];
                break;
            }
    }
    zoom_to(next, px, py);
}

/* Zoomed in, or filled: the image can be bigger than the window, and
 * dragging or the arrows move it. */
bool Viewer::movable() const
{
    return zoom_ > 0 || fill_;
}

/* The image's middle in the window's (fitted or filled, until moved). */
void Viewer::centre()
{
    int rw, rh;
    moved_ = false;
    if (dims(&rw, &rh)) {
        cx_ = rw / 2.0;
        cy_ = rh / 2.0;
    }
}

void Viewer::pan(double dx, double dy)
{
    cx_ += dx;
    cy_ += dy;
    moved_ = zoom_ <= 0;
    clamp();
    redraw();
}

const ti::Image* Viewer::rotated(const ti::Image* im)
{
    if (!rot_ || !im)
        return im;
    if (rot_src_ != im || rot_q_ != rot_ || rot_img_.empty()) {
        if (!rotate(*im, rot_, &rot_img_))
            return im;
        rot_src_ = im;
        rot_q_ = rot_;
    }
    return &rot_img_;
}

void Viewer::redraw()
{
    if (!active_)
        return;
    ImageView* v = view();
    int w, h;
    v->size(&w, &h);
    const Row* row = host_->viewer_row(index_);
    if (!row || !row->image) {
        v->show(0);
        v->set_text("No images in this folder.");
        host_->viewer_status("No images in this folder.");
        return;
    }
    int bw, bh;
    fit_box(index_, &bw, &bh);
    const Result* fit = host_->viewer_image(index_, bw, bh);
    const Result* full = host_->viewer_image(index_, 0, 0);
    const Result* best = host_->viewer_best(index_);
    const char* note = "";
    int rw = 0, rh = 0;
    bool known = dims(&rw, &rh);
    double z = zoom_ > 0 ? zoom_ : fit_zoom();
    /* The image's name for GL's textures: the file, the decode's size and
     * the turn. */
    char key[1200];
    if (zoom_ <= 0 && !fill_ && fit && !fit->image.empty() && z <= 1.0) {
        /* Fitted: as decoded, turned. */
        snprintf(key, sizeof(key), "%.1100s|%dx%d|%d", fit->path.c_str(), fit->image.w,
                 fit->image.h, rot_);
        v->show(rotated(&fit->image), key);
    } else {
        /* Zoomed, or fitted from another size until the fitted one
         * comes: the best source there is, drawn at the zoom. */
        const Result* src = full && !full->image.empty() ? full : 0;
        if (!src && fit && !fit->image.empty())
            src = fit;
        if (!src || (best && !best->image.empty() && best->image.w > src->image.w))
            src = best && !best->image.empty() ? best : src;
        /* Zoomed out: the fitted decode has all the pixels shown, and is
         * smaller to render from (and to keep in textures). */
        if (known && zoom_ > 0 && fit && !fit->image.empty() &&
            z <= (double)(rot_ & 1 ? fit->image.h : fit->image.w) / rw * 1.0001)
            src = fit;
        if (src && known) {
            const ti::Image* im = rotated(&src->image);
            double s = (double)im->w / rw;      /* source pixels per image pixel */
            double cx = movable() ? cx_ : rw / 2.0, cy = movable() ? cy_ : rh / 2.0;
            double x0 = (cx - w / (2 * z)) * s, y0 = (cy - h / (2 * z)) * s;
            snprintf(key, sizeof(key), "%.1100s|%dx%d|%d", src->path.c_str(), src->image.w,
                     src->image.h, rot_);
            v->show_at(im, key, z / s, x0, y0);
            if (zoom_ <= 0 ? !fit : (z > s * 1.01 && src != full)) {
                /* The whole image failed (too big, say): why, drawn
                 * from the fitted one; nothing more is coming. */
                if (zoom_ > 0 && full && full->image.empty())
                    note = full->err ? strerror(full->err) : full->msg;
                else
                    note = "Decoding...";
            }
        } else {
            v->show(0);
            const Result* failed = fit ? fit : full;
            if (failed && failed->image.empty())
                note = failed->err ? strerror(failed->err) : failed->msg;
            else
                note = "Decoding...";
        }
    }
    snprintf(note_, sizeof(note_), "%s", note);
    update_text();
}

/* The status bar's first field (the others show the file), and the line
 * at the bottom: the name, size and the rest while it flashes or the
 * overlay is on, else only the note. Text alone costs no new frame. */
void Viewer::update_text()
{
    if (!active_)
        return;
    const Row* row = host_->viewer_row(index_);
    if (!row || !row->image)
        return;
    int rw = 0, rh = 0;
    bool known = dims(&rw, &rh);
    double z = zoom_ > 0 ? zoom_ : fit_zoom();
    int pos = 0, count = 0;
    for (int i = 0; i < host_->viewer_count(); i++) {
        const Row* r = host_->viewer_row(i);
        if (r && r->image) {
            count++;
            if (i <= index_)
                pos = count;
        }
    }
    const char* note = note_;
    char modes[60];
    snprintf(modes, sizeof(modes), "%s%s", lock_ ? " (locked)" : "",
             sliding_ ? "   slide show" : "");
    char status[400];
    if (known)
        snprintf(status, sizeof(status), "%d of %d   %d%%%s%s%.120s", pos, count,
                 (int)(z * 100 + 0.5), modes, *note ? "   " : "", note);
    else
        snprintf(status, sizeof(status), "%d of %d%s%.150s", pos, count, *note ? "   " : "", note);
    char shot[100] = "";
    if (row->exif)
        ti::exif_summary(*row->exif, shot, sizeof(shot));
    char text[600];
    bool info = overlay_ || flashing_;
    if (info && known)
        snprintf(text, sizeof(text), "%.300s   %d x %d   %.200s%s%.90s", row->name.c_str(),
                 rot_ & 1 ? rh : rw, rot_ & 1 ? rw : rh, status, shot[0] ? "   " : "", shot);
    else if (info)
        snprintf(text, sizeof(text), "%.300s   %.200s", row->name.c_str(), status);
    else
        snprintf(text, sizeof(text), "%s", note);
    view()->set_text(text);
    host_->viewer_status(status);
}

void Viewer::wants(ttr::Vector<Want*>* out)
{
    if (!active_ || index_ < 0)
        return;
    int bw, bh;
    fit_box(index_, &bw, &bh);
    if (bw < 8 || bh < 8)
        return;
    const Row* row = host_->viewer_row(index_);
    if (row && row->image) {
        if (!host_->viewer_image(index_, bw, bh))
            out->push_back(new Want(JOB_IMAGE, host_->viewer_path(index_).c_str(), bw, bh));
        /* Zoomed past what the fitted decode has: the whole image. */
        const Result* fit = host_->viewer_image(index_, bw, bh);
        int rw, rh;
        if (zoom_ > 0 && dims(&rw, &rh) && !host_->viewer_image(index_, 0, 0)) {
            int have = fit && !fit->image.empty() ? (rot_ & 1 ? fit->image.h : fit->image.w) : 0;
            if (zoom_ * rw > have * 1.01)
                out->push_back(new Want(JOB_IMAGE, host_->viewer_path(index_).c_str(), 0, 0));
        }
    }
    /* Ahead: two in the direction of travel, one behind. */
    int n = host_->viewer_count();
    int ahead = 0, behind = 0;
    for (int j = index_ + dir_; j >= 0 && j < n && ahead < 2; j += dir_) {
        const Row* r = host_->viewer_row(j);
        if (r && r->image) {
            ahead++;
            int jw, jh;
            fit_box(j, &jw, &jh);
            if (!host_->viewer_image(j, jw, jh))
                out->push_back(new Want(JOB_IMAGE, host_->viewer_path(j).c_str(), jw, jh));
        }
    }
    for (int j = index_ - dir_; j >= 0 && j < n && behind < 1; j -= dir_) {
        const Row* r = host_->viewer_row(j);
        if (r && r->image) {
            behind++;
            int jw, jh;
            fit_box(j, &jw, &jh);
            if (!host_->viewer_image(j, jw, jh))
                out->push_back(new Want(JOB_IMAGE, host_->viewer_path(j).c_str(), jw, jh));
        }
    }
}

void Viewer::loaded(const Result* r)
{
    if (!active_ || index_ < 0)
        return;
    if (strcmp(r->path.c_str(), host_->viewer_path(index_).c_str()) != 0)
        return;
    if (zoom_ <= 0 && !moved_)
        centre();
    clamp();
    redraw();
}

void Viewer::view_resized(ImageView* v)
{
    if (!active_ || v != view())
        return;
    clamp();
    host_->viewer_changed();
    redraw();
}

bool Viewer::key(XKeyEvent* ev)
{
    char buf[8];
    KeySym ks = 0;
    XLookupString(ev, buf, sizeof(buf), &ks, 0);
    bool ctrl = (ev->state & ControlMask) != 0;
    bool alt = (ev->state & Mod1Mask) != 0;
    int w, h;
    view()->size(&w, &h);
    int rw = 0, rh = 0;
    dims(&rw, &rh);
    double z = zoom_ > 0 ? zoom_ : fit_zoom();
    bool wide = movable() && rw * z > w + 1, tall = movable() && rh * z > h + 1;
    /* ACDSee's: Alt+Right fits the width, Alt+Down the height, Alt+\
     * locks the zoom. (In the window Alt+Right is Go > Forward's key:
     * the application sends it here while the viewer is up.) */
    if (alt && !ctrl) {
        switch (ks) {
        case XK_Right: case XK_KP_Right:
            action(V_FIT_WIDTH);
            return true;
        case XK_Down: case XK_KP_Down:
            action(V_FIT_HEIGHT);
            return true;
        case XK_backslash:
            action(V_ZOOM_LOCK);
            return true;
        default:
            break;
        }
    }
    /* Ctrl+Right / Ctrl+Left step even when zoomed in. */
    if (ctrl && !alt && (ks == XK_Right || ks == XK_KP_Right || ks == XK_Left || ks == XK_KP_Left)) {
        step(ks == XK_Right || ks == XK_KP_Right ? 1 : -1);
        return true;
    }
    switch (ks) {
    case XK_Pause:
        action(V_SLIDESHOW);
        return true;
    case XK_space: case XK_Next: case XK_KP_Next:
        action(V_NEXT);
        return true;
    case XK_BackSpace: case XK_Prior: case XK_KP_Prior:
        action(V_PREVIOUS);
        return true;
    case XK_Right: case XK_KP_Right:
        if (wide)
            pan(w / 8.0 / z, 0);
        else
            step(1);
        return true;
    case XK_Left: case XK_KP_Left:
        if (wide)
            pan(-w / 8.0 / z, 0);
        else
            step(-1);
        return true;
    case XK_Down: case XK_KP_Down:
        if (ctrl)
            host_->viewer_folder(1);
        else if (tall)
            pan(0, h / 8.0 / z);
        return true;
    case XK_Up: case XK_KP_Up:
        if (ctrl)
            host_->viewer_folder(-1);
        else if (tall)
            pan(0, -h / 8.0 / z);
        return true;
    case XK_Home: case XK_KP_Home: {
        int n = host_->viewer_count();
        for (int j = 0; j < n; j++)
            if (host_->viewer_row(j) && host_->viewer_row(j)->image) {
                dir_ = 1;
                go_to(j);
                break;
            }
        return true;
    }
    case XK_End: case XK_KP_End:
        for (int j = host_->viewer_count() - 1; j >= 0; j--)
            if (host_->viewer_row(j) && host_->viewer_row(j)->image) {
                dir_ = -1;
                go_to(j);
                break;
            }
        return true;
    case XK_Return: case XK_KP_Enter:
        if (alt)
            set_fullscreen(!full_);
        else
            close();
        return true;
    case XK_Escape:
        if (host_->viewer_escape())
            return true;
        action(V_CLOSE);
        return true;
    case XK_f: case XK_F:
        action(V_FULLSCREEN);
        return true;
    case XK_plus: case XK_equal: case XK_KP_Add:
        action(V_ZOOM_IN);
        return true;
    case XK_minus: case XK_KP_Subtract:
        action(V_ZOOM_OUT);
        return true;
    case XK_1: case XK_asterisk: case XK_KP_Multiply: case XK_slash: case XK_KP_Divide:
        action(V_ACTUAL);
        return true;
    case XK_2:
        action(V_DOUBLE);
        return true;
    case XK_0: case XK_period: case XK_z: case XK_Z: case XK_KP_Decimal:
        action(V_FIT);
        return true;
    case XK_x: case XK_X:
        action(V_FILL);
        return true;
    case XK_bracketright: case XK_bracketleft:
        action(ks == XK_bracketright ? V_TURN_RIGHT : V_TURN_LEFT);
        return true;
    case XK_i: case XK_I:
        action(V_INFO);
        return true;
    default:
        return host_->viewer_key(ev);
    }
}

void Viewer::event(XEvent* ev)
{
    if (!active_)
        return;
    if (ev->type == KeyPress) {
        key(&ev->xkey);
        return;
    }
    if (ev->type == ButtonPress) {
        XButtonEvent* b = &ev->xbutton;
        XmProcessTraversal(view()->widget(), XmTRAVERSE_CURRENT);
        if (b->button == 4 || b->button == 5) {
            zoom_step(b->button == 4 ? 1 : -1, b->x, b->y);
            return;
        }
        if (b->button != 1)
            return;
        if (b->time - click_at_ < 400) {
            click_at_ = 0;
            set_fullscreen(!full_);
            return;
        }
        click_at_ = b->time;
        dragging_ = movable();
        drag_x_ = b->x;
        drag_y_ = b->y;
        drag_cx_ = cx_;
        drag_cy_ = cy_;
        return;
    }
    if (ev->type == MotionNotify && dragging_) {
        double z = zoom_ > 0 ? zoom_ : fit_zoom();
        cx_ = drag_cx_ - (ev->xmotion.x - drag_x_) / z;
        cy_ = drag_cy_ - (ev->xmotion.y - drag_y_) / z;
        moved_ = zoom_ <= 0;
        clamp();
        redraw();
        return;
    }
    if (ev->type == ButtonRelease && ev->xbutton.button == 1)
        dragging_ = false;
}

} /* namespace ttrv */
