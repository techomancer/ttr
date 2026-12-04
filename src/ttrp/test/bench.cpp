/*
 * ttrp_bench: the drawing path's speed, without the event loop.
 *
 *   ttrp_bench [put] [W H]
 *
 * Needs a display (for the visual and the frame's format). Times, in a
 * W x H frame (default 1280 x 800):
 *   - a whole frame of an indexed and of an RGB picture at a few zooms;
 *   - a filled rectangle dragged out over 100 steps, each step as the
 *     tool does it (the last shape taken back, the new one painted) and
 *     the damage drawn.
 * put: also to a window on the screen, waiting for the server each time
 * (what the transfer costs, MIT-SHM or not).
 *
 *   ttrp_bench check
 *
 * prints a hash of the frame for a set of pictures, zooms, grids and
 * partial redraws instead, to compare two builds' output.
 *
 *   ttrp_bench mode
 *
 * times Picture > To Indexed (no display needed): Wu's quantizer and the
 * remapping with each dither, on a smooth RGB picture.
 */
#include "../canvas.h"
#include "../paint.h"
#include "../picture.h"
#include "../render.h"
#include "../tools.h"
#include "../xcolors.h"

#include "../../../tw/ximage.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>

using namespace ttrp;

namespace {

double now_ms()
{
    struct timeval t;
    gettimeofday(&t, 0);
    return t.tv_sec * 1000.0 + t.tv_usec / 1000.0;
}

Display* g_dpy;
Window g_win;
GC g_gc;

void put(tw::ClientImage& f, const Rect& r)
{
    if (!g_win)
        return;
    f.put(g_win, g_gc, r.x, r.y, r.x, r.y, r.w, r.h);
    f.wait();
}

void fill_picture(Picture& p)
{
    Layer* l = p.layer(p.current());
    for (int y = 0; y < p.height(); y++)
        for (int x = 0; x < p.width(); x++) {
            unsigned char* d = l->put(x, y, 0);
            if (!d)
                continue;
            int v = ((x / 8) ^ (y / 8)) * 37 + x / 3 + y / 5;
            if (p.mode() == MODE_INDEXED) {
                d[0] = (unsigned char)(v & 31);
                d[1] = 255;
            } else {
                d[0] = (unsigned char)(v * 3);
                d[1] = (unsigned char)(x * 255 / p.width());
                d[2] = (unsigned char)(y * 255 / p.height());
                d[3] = 255;
            }
        }
}

ViewGeom centred(const Picture& p, int W, int H, int num, int den)
{
    ViewGeom g;
    g.area = Rect(0, 0, W, H);
    g.num = num;
    g.den = den;
    g.ox = (W - p.width() * num / den) / 2;
    g.oy = (H - p.height() * num / den) / 2;
    return g;
}

void bench_frame(const char* what, const Picture& p, ViewColors& vc, tw::ClientImage& f, int num,
                 int den)
{
    ViewGeom g = centred(p, f.width(), f.height(), num, den);
    Rect all(0, 0, f.width(), f.height());
    int n = 0;
    double t0 = now_ms(), t;
    do {
        render(p, vc, g, all, 0, &f);
        put(f, all);
        n++;
        t = now_ms() - t0;
    } while (t < 1000 && n < 1000);
    double per = t / n;
    printf("  %-34s %7.2f ms  %6.1f ns/window px\n", what, per,
           per * 1e6 / ((double)f.width() * f.height()));
}

/* The tools' host: the damage, in window rectangles. */
class Host : public ToolsHost {
public:
    Picture* pic;
    PaintState st;
    ViewGeom g;
    bool whole;                 /* one rectangle around all the damage */
    Rect rects[64];
    int n;
    Host() : pic(0), whole(false), n(0) {}
    Picture* tools_picture() { return pic; }
    const PaintState& tools_state() { return st; }
    void tools_damage(const Rect& r)
    {
        Rect w = g.to_win(r);
        if (w.empty())
            return;
        if (whole || n == 64) {
            if (!n)
                n = 1;
            rects[0].unite(w);
        } else {
            rects[n++] = w;
        }
    }
    void tools_changed() {}
    void tools_marquee(const Rect&) {}
    void tools_picked(int, int, int) {}
    void tools_cut(const Rect&, bool) {}
    void tools_timer(bool) {}
    const ttrp::Mask* tools_selection() { return 0; }
    void tools_select(ttrp::Mask&, int) {}
    void tools_path(const int*, int, bool) {}
    void tools_moved(int, int) {}
    void tools_move_done(unsigned, int, int) {}
};

/* A shape tool dragged out over 100 steps, through Tools. whole: the
 * damage drawn as one rectangle (as before the damage was exact). */
void bench_drag(const char* what, Picture& p, ViewColors& vc, tw::ClientImage& f, int num, int den,
                int tool, bool whole)
{
    Host h;
    h.pic = &p;
    h.g = centred(p, f.width(), f.height(), num, den);
    h.whole = whole;
    h.st.fg.index = 7;
    h.st.fg.rgba[0] = 200, h.st.fg.rgba[1] = 40, h.st.fg.rgba[2] = 40;
    Tools t(&h);
    t.set_tool(tool);
    const int steps = 100;
    int ax = p.width() / 8, ay = p.height() / 8;
    int bx = p.width() * 7 / 8, by = p.height() * 7 / 8;
    double paint_ms = 0, render_ms = 0;
    long px = 0;
    t.press(ax, ay, 1, false, false, false);
    for (int k = 1; k <= steps; k++) {
        double t0 = now_ms();
        h.n = 0;
        int x = ax + (bx - ax) * k / steps, y = ay + (by - ay) * k / steps;
        t.motion(x, y, false);
        double t1 = now_ms();
        for (int i = 0; i < h.n; i++) {
            render(p, vc, h.g, h.rects[i], 0, &f);
            put(f, h.rects[i]);
            px += (long)h.rects[i].w * h.rects[i].h;
        }
        double t2 = now_ms();
        paint_ms += t1 - t0;
        render_ms += t2 - t1;
    }
    t.release(bx, by, 1, false);
    /* Leave the picture as it was. */
    bool a = false;
    p.undo.undo(&a);
    printf("  %-34s %7.2f ms a step (paint %.2f, draw %.2f), %.0f K px a step\n", what,
           (paint_ms + render_ms) / steps, paint_ms / steps, render_ms / steps,
           px / 1000.0 / steps);
}

/* $TTRP_BENCH_DUMP/name.ppm, for a 32-bit frame. */
void dump(const tw::ClientImage& f, const char* name)
{
    const char* dir = getenv("TTRP_BENCH_DUMP");
    if (!dir || f.bits_per_pixel() != 32)
        return;
    char path[512];
    sprintf(path, "%.400s/%.100s.ppm", dir, name);
    FILE* o = fopen(path, "wb");
    if (!o)
        return;
    fprintf(o, "P6 %d %d 255\n", f.width(), f.height());
    for (int y = 0; y < f.height(); y++)
        for (int x = 0; x < f.width(); x++) {
            unsigned long v = get_pixel(&f, x, y);
            putc((int)((v >> 16) & 255), o);
            putc((int)((v >> 8) & 255), o);
            putc((int)(v & 255), o);
        }
    fclose(o);
}

unsigned long frame_hash(const tw::ClientImage& f)
{
    unsigned long h = 2166136261UL;
    int bytes = f.width() * f.bits_per_pixel() / 8;
    for (int y = 0; y < f.height(); y++) {
        const unsigned char* r = (const unsigned char*)f.row(y);
        for (int i = 0; i < bytes; i++)
            h = ((h ^ r[i]) * 16777619UL) & 0xffffffffUL;
    }
    return h;
}

/* A second layer over the first: clear, set and half see-through
 * parts. */
void add_upper(Picture& p, int opacity, bool door)
{
    Layer* l = p.add_layer(p.nlayers(), "upper");
    l->opacity = opacity;
    l->screendoor = door;
    for (int y = 0; y < p.height(); y++)
        for (int x = 0; x < p.width(); x++) {
            if (((x / 5) + (y / 7)) % 3 == 0)
                continue;
            unsigned char* d = l->put(x, y, 0);
            if (p.mode() == MODE_INDEXED) {
                d[0] = (unsigned char)((x + y) & 15);
                d[1] = 255;
            } else {
                d[0] = (unsigned char)x;
                d[1] = (unsigned char)(255 - y);
                d[2] = 90;
                d[3] = (unsigned char)((x * 7 + y) % 3 == 0 ? 255 : (x * 5) & 255);
            }
        }
}

/* Shape tools dragged about (growing and shrinking), the frame drawn
 * only where the tools said: after each step it must equal the whole
 * picture drawn again. Returns the steps that differ. */
int check_damage(ViewColors& vc, tw::ClientImage& f, Picture& p)
{
    static const int tools[] = { T_FRECT, T_RECT, T_FCIRCLE, T_CIRCLE, T_FELLIPSE, T_LINE };
    int bad = 0;
    tw::ClientImage ref;
    ref.create(g_dpy, vc.visual(), vc.depth(), f.width(), f.height());
    for (unsigned k = 0; k < sizeof(tools) / sizeof(tools[0]); k++) {
        Host h;
        h.pic = &p;
        h.g = centred(p, f.width(), f.height(), 2, 1);
        h.st.fg.index = 3 + (int)k;
        h.st.fg.rgba[0] = (unsigned char)(40 * k);
        Tools t(&h);
        t.set_tool(tools[k]);
        Rect all(0, 0, f.width(), f.height());
        render(p, vc, h.g, all, 0, &f);
        int cx = p.width() / 2, cy = p.height() / 2;
        h.n = 0;
        t.press(cx, cy, 1, false, false, false);
        for (int i = 0; i < h.n; i++)
            render(p, vc, h.g, h.rects[i], 0, &f);
        for (int s = 0; s < 60; s++) {
            /* Out, round and back in. */
            int rad = s < 30 ? s * 2 : (60 - s) * 2;
            int x = cx + (int)(rad * ((s % 7) - 3) / 3), y = cy + (int)(rad * ((s % 5) - 2) / 2);
            h.n = 0;
            t.motion(x, y, false);
            for (int i = 0; i < h.n; i++)
                render(p, vc, h.g, h.rects[i], 0, &f);
            render(p, vc, h.g, all, 0, &ref);
            if (frame_hash(f) != frame_hash(ref)) {
                printf("damage: tool %d step %d: the frame differs\n", tools[k], s);
                bad++;
                break;
            }
        }
        t.release(cx, cy, 1, false);
    }
    return bad;
}

int check()
{
    const int W = 403, H = 297;
    for (int rgb = 0; rgb < 2; rgb++)
        for (int v = 0; v < 2; v++) {
            ViewColors vc;
            if (!vc.init(g_dpy, DefaultScreen(g_dpy), v ? "ci" : "auto", rgb != 0))
                continue;
            tw::ClientImage f;
            if (!f.create(g_dpy, vc.visual(), vc.depth(), W, H))
                return 1;
            for (int layers = 0; layers < 4; layers++) {
                Picture p;
                p.create(150, 110, rgb ? MODE_RGB : MODE_INDEXED);
                fill_picture(p);
                if (layers == 1)
                    add_upper(p, 255, false);
                if (layers == 2)
                    add_upper(p, 140, false);
                if (layers == 3)
                    add_upper(p, 140, true);
                vc.set_colors(p.mode(), p.colors);
                static const int zooms[][2] = { { 1, 1 }, { 3, 1 }, { 4, 1 }, { 1, 2 }, { 1, 3 } };
                for (int z = 0; z < 5; z++)
                    for (int gr = 0; gr < 2; gr++) {
                        ViewGeom g = centred(p, W, H, zooms[z][0], zooms[z][1]);
                        g.ox -= 7;
                        g.oy += 3;
                        Grid grid;
                        grid.w = 8;
                        grid.h = 6;
                        grid.x = 2;
                        grid.y = 1;
                        grid.gap_x = gr ? 2 : 0;
                        const Grid* gp = gr || z == 2 ? &grid : 0;
                        fill_frame(&f, Rect(0, 0, W, H), 0);
                        render(p, vc, g, Rect(0, 0, W, H), gp, &f);
                        unsigned long whole = frame_hash(f);
                        char name[64];
                        sprintf(name, "%d%d%d-z%d-g%d", rgb, v, layers, z, gp ? 1 + gr : 0);
                        dump(f, name);
                        /* The same drawn in odd pieces. */
                        fill_frame(&f, Rect(0, 0, W, H), 0);
                        for (int y = 0; y < H; y += 37)
                            for (int x = 0; x < W; x += 29)
                                render(p, vc, g, Rect(x, y, 29, 37), gp, &f);
                        unsigned long pieces = frame_hash(f);
                        strcat(name, "p");
                        dump(f, name);
                        printf("%s %s layers %d zoom %d:%d grid %d: %08lx %08lx%s\n",
                               rgb ? "rgb" : "idx", vc.ci() ? "ci" : "tc", layers, zooms[z][0],
                               zooms[z][1], gp ? 1 + gr : 0, whole, pieces,
                               whole == pieces ? "" : " PIECES DIFFER");
                    }
                printf("%s %s layers %d: damage %s\n", rgb ? "rgb" : "idx", vc.ci() ? "ci" : "tc",
                       layers, check_damage(vc, f, p) ? "DIFFERS" : "exact");
            }
        }
    return 0;
}

} /* namespace */

/* RGB to indexed on a w x h picture of smooth gradients. */
void bench_mode(int w, int h)
{
    static const char* const names[3] = { "none", "ordered", "Floyd-Steinberg" };
    for (int n = 16; n <= 256; n *= 16) {
        Picture p;
        p.create(w, h, MODE_RGB);
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) {
                unsigned char* d = p.layer(0)->put(x, y, 0);
                d[0] = (unsigned char)(x * 255 / (w - 1));
                d[1] = (unsigned char)(y * 255 / (h - 1));
                d[2] = (unsigned char)((x + y) * 255 / (w + h - 2));
                d[3] = 255;
            }
        ti::Palette q;
        bool exact = false;
        double t0 = now_ms();
        p.quantize(n, &q, &exact);
        double t1 = now_ms();
        printf("%dx%d to %d colours: quantize %.0f ms", w, h, n, t1 - t0);
        for (int d = ti::DITHER_NONE; d <= ti::DITHER_FS; d++) {
            Colors c;
            c.pal = q;
            p.undo.begin("Mode");
            double t2 = now_ms();
            p.change_mode(MODE_INDEXED, c, d);
            double t3 = now_ms();
            p.undo.end();
            bool all;
            p.undo.undo(&all);
            printf(", %s %.0f ms", names[d], t3 - t2);
        }
        printf("\n");
    }
}

int main(int argc, char** argv)
{
    if (argc > 1 && strcmp(argv[1], "mode") == 0) {
        bench_mode(320, 200);
        bench_mode(1024, 1024);
        return 0;
    }
    int a = 1;
    bool do_put = false;
    if (a < argc && strcmp(argv[a], "put") == 0) {
        do_put = true;
        a++;
    }
    int W = 1280, H = 800;
    if (a + 1 < argc) {
        W = atoi(argv[a]);
        H = atoi(argv[a + 1]);
    }
    g_dpy = XOpenDisplay(0);
    if (!g_dpy) {
        fprintf(stderr, "ttrp_bench: no display\n");
        return 1;
    }
    if (a < argc && strcmp(argv[a], "check") == 0)
        return check();
    for (int rgb = 0; rgb < 2; rgb++) {
        ViewColors vc;
        if (!vc.init(g_dpy, DefaultScreen(g_dpy), "auto", rgb != 0)) {
            fprintf(stderr, "ttrp_bench: no visual\n");
            return 1;
        }
        Picture idx, big;
        if (rgb) {
            idx.create(320, 200, MODE_RGB);
            big.create(640, 400, MODE_RGB);
        } else {
            idx.create(320, 200, MODE_INDEXED);
            big.create(640, 400, MODE_INDEXED);
        }
        fill_picture(idx);
        fill_picture(big);
        vc.set_colors(idx.mode(), idx.colors);
        tw::ClientImage f;
        if (!f.create(g_dpy, vc.visual(), vc.depth(), W, H)) {
            fprintf(stderr, "ttrp_bench: no image\n");
            return 1;
        }
        g_win = 0;
        if (do_put) {
            XSetWindowAttributes wa;
            wa.colormap = vc.colormap();
            wa.background_pixel = 0;
            wa.border_pixel = 0;
            g_win = XCreateWindow(g_dpy, DefaultRootWindow(g_dpy), 0, 0, (unsigned)W, (unsigned)H,
                                  0, vc.depth(), InputOutput, vc.visual(),
                                  CWColormap | CWBackPixel | CWBorderPixel, &wa);
            XMapWindow(g_dpy, g_win);
            g_gc = XCreateGC(g_dpy, g_win, 0, 0);
            XSync(g_dpy, False);
        }
        printf("%s picture, frame %dx%d, %d bits a pixel%s%s:\n", rgb ? "RGB" : "indexed", W, H,
               f.bits_per_pixel(), vc.ci() ? ", colour index" : "", do_put ? ", put" : "");
        bench_frame("320x200 at 4:1, whole frame", idx, vc, f, 4, 1);
        bench_frame("640x400 at 2:1, whole frame", big, vc, f, 2, 1);
        bench_frame("640x400 at 1:1, whole frame", big, vc, f, 1, 1);
        bench_drag("filled rect 320x200 4:1, all of it", idx, vc, f, 4, 1, T_FRECT, true);
        bench_drag("filled rect 320x200 4:1, exact", idx, vc, f, 4, 1, T_FRECT, false);
        bench_drag("filled rect 640x400 2:1, all of it", big, vc, f, 2, 1, T_FRECT, true);
        bench_drag("filled rect 640x400 2:1, exact", big, vc, f, 2, 1, T_FRECT, false);
        bench_drag("filled circle 640x400 2:1, exact", big, vc, f, 2, 1, T_FCIRCLE, false);
        if (g_win) {
            XFreeGC(g_dpy, g_gc);
            XDestroyWindow(g_dpy, g_win);
            g_win = 0;
        }
    }
    XCloseDisplay(g_dpy);
    return 0;
}
