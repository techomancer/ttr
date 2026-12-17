/*
 * ttrv's viewer (ttrv/DESIGN.md section 3): one image at a time, fitted
 * or zoomed, in the main window in place of the browser or full screen
 * in a shell of its own. Space and Backspace step through the folder in
 * the browser's order; the next images are decoded ahead, so stepping
 * shows them at once. It never shows an empty window while it decodes:
 * any size of the image the cache has is drawn, scaled, until the right
 * one comes.
 */
#ifndef TTRV_VIEWER_H
#define TTRV_VIEWER_H

#include "filelist.h"
#include "imageview.h"
#include "loader.h"

#include <Xm/Xm.h>

namespace ttrv {

class ViewerHost {
public:
    virtual ~ViewerHost() {}
    virtual int viewer_count() = 0;
    virtual const Row* viewer_row(int i) = 0;
    virtual ttr::Str viewer_path(int i) = 0;
    /* The cached decode of row i fitted in w x h (0 x 0: full size), or
     * 0. */
    virtual const Result* viewer_image(int i, int w, int h) = 0;
    /* The largest cached decode of row i, or 0. */
    virtual const Result* viewer_best(int i) = 0;
    /* What the viewer wants loaded changed. */
    virtual void viewer_changed() = 0;
    /* Back to the browser, on row i. */
    virtual void viewer_closed(int i) = 0;
    /* Out of full screen, still viewing: the viewer in the window. */
    virtual void viewer_windowed() = 0;
    /* Ctrl+Down / Ctrl+Up: the next or previous folder. */
    virtual void viewer_folder(int step) = 0;
    /* A line for the status bar (the viewer in the window). */
    virtual void viewer_status(const char* text) = 0;
    /* A key the viewer does not use (F2, Del: the file shown). */
    virtual bool viewer_key(XKeyEvent* ev) { (void)ev; return false; }
    /* Escape, before it closes the viewer; true when the host took it
     * (ttrv started on an image quits). */
    virtual bool viewer_escape() { return false; }
};

class Viewer : public ImageViewHost {
public:
    /* What the toolbar does (the keys do the same). */
    enum Action {
        V_PREVIOUS,
        V_NEXT,
        V_ZOOM_IN,
        V_ZOOM_OUT,
        V_ACTUAL,       /* 1:1 */
        V_FIT,
        V_TURN_LEFT,
        V_TURN_RIGHT,
        V_FULLSCREEN,   /* toggles */
        V_INFO,         /* the overlay, toggles */
        V_CLOSE,        /* back to the browser */
        V_DOUBLE,       /* 2:1 */
        V_FILL,         /* fit the shorter side: no bars */
        V_FIT_WIDTH,    /* the width fits, from the top */
        V_FIT_HEIGHT,   /* the height fits, from the left */
        V_ZOOM_LOCK,    /* the zoom kept from image to image, toggles */
        V_SLIDESHOW     /* the next image every few seconds, toggles */
    };

    /* box: where the viewer goes in the main window (managed by the
     * host); top: the application's shell (for the full-screen one). */
    Viewer(Widget box, Widget top, ViewerHost* host);
    ~Viewer();

    bool active() const { return active_; }
    bool fullscreen() const { return full_; }
    int index() const { return index_; }
    /* Show row i (an image), in the window or full screen. */
    void open(int i, bool fullscreen);
    /* The rows changed (another folder): show row i, or "no images". */
    void reset(int i);
    void close();
    void set_fullscreen(bool on);
    void action(Action a);
    /* The colour around the image (0xRRGGBB). */
    void set_background(unsigned long rgb);
    /* Fit enlarges images smaller than the window (else they stay 1:1). */
    void set_enlarge(bool on);
    /* Fitting fills the window (the image's shorter side fits, the
     * rest is cut off) rather than showing all of it. Kept from image
     * to image; Z and X choose it too. */
    void set_fill(bool on);
    bool fill() const { return fill_; }
    /* Each new image shows its name and size at the bottom for a
     * moment. */
    void set_flash(bool on) { flash_on_ = on; }
    /* The slide show's step (Pause). */
    void set_slide_seconds(int s) { slide_ms_ = (s > 0 ? s : 5) * 1000; }
    /* How the viewer draws ("soft", the GL board), 0 before it has. */
    const char* renderer() const { return view()->renderer(); }

    /* The wants, most important first (appended). */
    void wants(ttr::Vector<Want*>* out);
    /* A decode arrived: redraw if it is the one shown. */
    void loaded(const Result* r);
    /* The path shown, or "": the cache keeps it. */
    ttr::Str current_path();

    /* ImageViewHost */
    void view_resized(ImageView* v);

    /* Callbacks (public for the C trampolines). */
    void event(XEvent* ev);
    void flash_done();
    void slide_tick();

private:
    Viewer(const Viewer&);
    Viewer& operator=(const Viewer&);

    ImageView* view() const { return full_ ? full_view_ : win_view_; }
    void fit_box(int i, int* bw, int* bh) const;
    bool dims(int* rw, int* rh) const;
    bool dims_of(int i, int rot, int* rw, int* rh) const;
    double fit_zoom() const;
    double fit_zoom_of(int rw, int rh) const;
    void step(int d);
    void go_to(int i);
    void zoom_to(double z, int px, int py);
    void zoom_step(int d, int px, int py);
    void clamp();
    void pan(double dx, double dy);
    bool movable() const;
    void centre();
    void redraw();
    void update_text();
    void flash();
    void ask_fullscreen();
    void fit_side(bool width);
    void slideshow(bool on);
    const ti::Image* rotated(const ti::Image* im);
    bool key(XKeyEvent* ev);
    void make_fullscreen();

    Widget box_, top_;
    ViewerHost* host_;
    ImageView* win_view_;
    Widget fs_shell_;
    ImageView* full_view_;
    bool active_, full_;
    int index_;
    int dir_;                   /* the last step: 1 forward, -1 back */
    double zoom_;               /* window pixels per image pixel; 0: fit */
    double cx_, cy_;            /* the image point in the window's centre */
    bool moved_;                /* fill, moved off the centre by hand */
    int rot_;                   /* quarter turns clockwise */
    bool overlay_;
    bool enlarge_;
    bool fill_;
    bool flash_on_, flashing_;
    XtIntervalId flash_id_;
    bool lock_;                 /* Alt+\: the zoom stays when stepping */
    bool sliding_;
    int slide_ms_;
    XtIntervalId slide_id_;
    char note_[200];            /* "Decoding...", why it failed */
    unsigned long bg_;
    const ti::Image* rot_src_;  /* rot_img_ is rot_src_ turned rot_q_ */
    int rot_q_;
    ti::Image rot_img_;
    bool dragging_;
    int drag_x_, drag_y_;
    double drag_cx_, drag_cy_;
    Time click_at_;
};

} /* namespace ttrv */

#endif
