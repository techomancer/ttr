/*
 * ttrf's painters (ttrf/DESIGN.md section 4): what the game draws with,
 * twice over. XPainter draws with Xlib into a pixmap and works on any
 * visual, the Indy's 8-bit PseudoColor too, where it allocates the few
 * dozen colours the game uses. GLPainter draws with OpenGL 1.1 (IMPACT,
 * VPro, any Linux) and can blend: see-through overlays, glowing lines,
 * gradients. Callers ask fancy() and draw the extras only there.
 *
 * Colours are 0xRRGGBB; alpha 0..255. Text is a stroke font of our own
 * (capitals, digits, a little punctuation), made of lines, so it looks
 * the same in both and scales to any size.
 */
#ifndef TTRF_PAINT_H
#define TTRF_PAINT_H

#include <X11/Xlib.h>
#include <X11/Xutil.h>

namespace ttrf {

class Painter {
public:
    virtual ~Painter() {}

    /* A frame of w x h pixels, everything in it drawn anew. */
    virtual void begin(int w, int h) = 0;
    virtual void end() = 0;

    virtual void fill(int x, int y, int w, int h, unsigned rgb) = 0;
    /* See-through. Without blending (XPainter), mixed with the backdrop
     * colour instead, which is right over a plain background. */
    virtual void fill_alpha(int x, int y, int w, int h, unsigned rgb, int alpha) = 0;
    /* Top to bottom; XPainter fills with the colour between. */
    virtual void gradient(int x, int y, int w, int h, unsigned top, unsigned bottom) = 0;
    /* A filled convex polygon of n points (xy pairs). */
    virtual void polygon(const int* xy, int n, unsigned rgb) = 0;
    virtual void line(int x1, int y1, int x2, int y2, unsigned rgb, int width) = 0;
    /* A line that shines: GL adds light round it, X draws a dim wide one
     * under a bright thin one. */
    virtual void glow_line(int x1, int y1, int x2, int y2, unsigned rgb, int width) = 0;
    /* Where see-through things land, for XPainter's mixing. */
    virtual void set_backdrop(unsigned rgb) = 0;

    virtual bool fancy() const = 0;
    /* Partial drawing (X only; GL draws everything each frame):
     * clip limits drawing to a rectangle, damage marks what end() must
     * put on the screen. With no damage, end() shows nothing. */
    virtual void clip(int, int, int, int) {}
    virtual void unclip() {}
    virtual void damage(int, int, int, int) {}
    virtual void damage_all() {}
    virtual const char* name() const = 0;

    /* ---- built from the above ---- */

    /* The stroke font: h is the capital height in pixels. */
    void text(int x, int y, int h, const char* s, unsigned rgb, bool glow = false);
    void text_centered(int cx, int y, int h, const char* s, unsigned rgb, bool glow = false);
    static int text_width(int h, const char* s);
    /* A square with bevelled edges, lit from the top left. */
    void bevel(int x, int y, int s, unsigned base, int alpha = 255);
    void frame(int x, int y, int w, int h, unsigned rgb, int width);
};

/* Colour arithmetic. */
unsigned mix(unsigned a, unsigned b, int t);    /* t 0..255: a to b */
unsigned lighter(unsigned c, int t);            /* toward white */
unsigned darker(unsigned c, int t);             /* toward black */

class XPainter : public Painter {
public:
    XPainter();
    ~XPainter();

    /* Draw in win, a window of the visual and colormap given. */
    bool init(Display* dpy, Window win, Visual* vis, int depth, Colormap cmap);

    void begin(int w, int h);
    void end();
    void fill(int x, int y, int w, int h, unsigned rgb);
    void fill_alpha(int x, int y, int w, int h, unsigned rgb, int alpha);
    void gradient(int x, int y, int w, int h, unsigned top, unsigned bottom);
    void polygon(const int* xy, int n, unsigned rgb);
    void line(int x1, int y1, int x2, int y2, unsigned rgb, int width);
    void glow_line(int x1, int y1, int x2, int y2, unsigned rgb, int width);
    void set_backdrop(unsigned rgb) { backdrop_ = rgb; }
    bool fancy() const { return false; }
    const char* name() const;
    void clip(int x, int y, int w, int h);
    void unclip();
    void damage(int x, int y, int w, int h);
    void damage_all();

private:
    unsigned long pixel(unsigned rgb);
    void use(unsigned rgb);
    void width(int w);

    enum { CACHE = 128 };
    Display* dpy_;
    Window win_;
    Visual* vis_;
    int depth_;
    Colormap cmap_;
    GC gc_;
    Pixmap back_;
    int bw_, bh_;
    int w_, h_;
    bool true_color_;
    int rshift_, gshift_, bshift_, rbits_, gbits_, bbits_;
    unsigned backdrop_;
    unsigned cache_rgb_[CACHE];
    unsigned long cache_px_[CACHE];
    int cache_n_;
    XColor* map_;               /* PseudoColor: the colormap, for nearest */
    int map_n_;
    unsigned long cur_px_;
    bool cur_set_;
    int cur_w_;
    enum { DAMAGE = 12 };
    XRectangle damage_[DAMAGE];
    int damage_n_;              /* DAMAGE + 1: all of it */
};

class GLPainter : public Painter {
public:
    GLPainter();
    ~GLPainter();

    /* A GLX visual worth asking for, false if there is none. */
    static bool choose_visual(Display* dpy, int screen, XVisualInfo* out);
    /* A context for win (made in vi's visual). why: what went wrong. */
    bool init(Display* dpy, Window win, const XVisualInfo& vi, char* why, int n);
    /* Hardware that draws polygons and blends fast: what "auto" wants. */
    bool accelerated() const { return accelerated_; }

    void begin(int w, int h);
    void end();
    void fill(int x, int y, int w, int h, unsigned rgb);
    void fill_alpha(int x, int y, int w, int h, unsigned rgb, int alpha);
    void gradient(int x, int y, int w, int h, unsigned top, unsigned bottom);
    void polygon(const int* xy, int n, unsigned rgb);
    void line(int x1, int y1, int x2, int y2, unsigned rgb, int width);
    void glow_line(int x1, int y1, int x2, int y2, unsigned rgb, int width);
    void set_backdrop(unsigned) {}
    bool fancy() const { return true; }
    const char* name() const { return name_; }

    /* Light added, not painted over: particles, glows. */
    void additive(bool on);
    void fill_alpha_f(float x, float y, float w, float h, unsigned rgb, int alpha);

private:
    Display* dpy_;
    Window win_;
    void* ctx_;
    bool dbl_;
    bool accelerated_;
    bool smooth_lines_;
    char name_[160];
};

} /* namespace ttrf */

#endif
