/*
 * Tests for ttrp's core (ttrp/DESIGN.md milestone 2): scripts that paint
 * and compare the picture with pixels drawn as text, and checks in C++
 * for what text cannot show (undo's memory, blending, files).
 *
 * build/ttrp_test [script.t ...]: the scripts are in src/ttrp/test/core.
 * A script is lines of commands (the list is in run_line below); 'expect'
 * is followed by the picture's rows, one character a pixel:
 *   indexed: the index in base 36 (0-9, a-z), '.' clear;
 *   RGB: the palette entry whose colour the pixel has, '.' clear, '?' none.
 * 'expectsel' is followed by the selection's rows: '#' in, '.' out.
 * 'show' and 'showsel' print them the same way, to write a test from.
 */
#include "../brush.h"
#include "../effect.h"
#include "../extfx.h"
#include "../mask.h"
#include "../paint.h"
#include "../picture.h"
#include "../ttrpfile.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

using namespace ttrp;

static int g_checks, g_failures;

#define CHECK(c) check((c), __FILE__, __LINE__, #c)

static void check(bool ok, const char* file, int line, const char* what)
{
    g_checks++;
    if (!ok) {
        g_failures++;
        printf("%s:%d: failed: %s\n", file, line, what);
    }
}

/* ------------------------------------------------------------ scripts */

struct Script {
    const char* file;
    int line;
    Picture pic;
    PaintState st;
    Brush brush;
    Mask sel;
    bool have_sel;
    bool composite;
};

static char digit(int v)
{
    return (char)(v < 10 ? '0' + v : v < 36 ? 'a' + v - 10 : '?');
}

static int undigit(char c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'a' && c <= 'z')
        return c - 'a' + 10;
    return -1;
}

/* The character for pixel x, y of the layer or the composite. */
static char pixel_char(Script& s, int x, int y, bool composite)
{
    unsigned char px[4];
    Picture& p = s.pic;
    if (p.mode() == MODE_INDEXED) {
        if (composite)
            p.composite_index(Rect(x, y, 1, 1), px, 2);
        else
            memcpy(px, p.cur()->at(x, y), 2);
        return px[1] ? digit(px[0]) : '.';
    }
    if (composite)
        p.composite(Rect(x, y, 1, 1), px, 4);
    else
        memcpy(px, p.cur()->at(x, y), 4);
    if (!px[3])
        return '.';
    for (int i = 0; i < p.colors.pal.n && i < 36; i++)
        if (memcmp(p.colors.pal.c[i], px, 4) == 0)
            return digit(i);
    return '?';
}

static void show(Script& s, bool composite)
{
    for (int y = 0; y < s.pic.height(); y++) {
        printf("    ");
        for (int x = 0; x < s.pic.width(); x++)
            putchar(pixel_char(s, x, y, composite));
        putchar('\n');
    }
}

static void fail(Script& s, const char* msg)
{
    g_failures++;
    printf("%s:%d: %s\n", s.file, s.line, msg);
}

static bool parse_colour(Script& s, const char* a, Colour* c)
{
    /* xRRGGBB or xRRGGBBAA ('#' starts a comment). */
    if (a[0] == 'x') {
        unsigned long v = strtoul(a + 1, 0, 16);
        bool alpha = strlen(a + 1) == 8;
        c->rgba[0] = (unsigned char)(v >> (alpha ? 24 : 16));
        c->rgba[1] = (unsigned char)(v >> (alpha ? 16 : 8));
        c->rgba[2] = (unsigned char)(v >> (alpha ? 8 : 0));
        c->rgba[3] = alpha ? (unsigned char)v : 255;
        c->index = -1;
        return true;
    }
    int i = atoi(a);
    if (i < 0 || i >= s.pic.colors.pal.n)
        return false;
    c->index = i;
    memcpy(c->rgba, s.pic.colors.pal.c[i], 4);
    return true;
}

static int op_of(const char* a)
{
    if (!a)
        return SEL_REPLACE;
    if (strcmp(a, "add") == 0)
        return SEL_ADD;
    if (strcmp(a, "sub") == 0)
        return SEL_SUBTRACT;
    if (strcmp(a, "and") == 0)
        return SEL_INTERSECT;
    return SEL_REPLACE;
}

/* Words of a line; the last may be "right". */
struct Words {
    char buf[1024];
    const char* w[128];
    int n;
    bool right;
    int num(int i) const { return i < n ? atoi(w[i]) : 0; }
    const char* str(int i) const { return i < n ? w[i] : ""; }
};

static void split(const char* line, Words* ws)
{
    strncpy(ws->buf, line, sizeof(ws->buf) - 1);
    ws->buf[sizeof(ws->buf) - 1] = 0;
    ws->n = 0;
    ws->right = false;
    char* p = ws->buf;
    while (*p && ws->n < 128) {
        while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r')
            *p++ = 0;
        if (!*p || *p == '#')
            break;
        ws->w[ws->n++] = p;
        while (*p && *p != ' ' && *p != '\t' && *p != '\n' && *p != '\r')
            p++;
    }
    if (ws->n > 0 && strcmp(ws->w[ws->n - 1], "right") == 0) {
        ws->right = true;
        ws->n--;
    }
}

/* Builds the mask for a select command from words[2...]. */
static bool shape_mask(Script& s, const Words& w, Mask* m, int* opword)
{
    const char* kind = w.str(1);
    m->create(s.pic.width(), s.pic.height());
    if (strcmp(kind, "rect") == 0) {
        mask_rect(m, Rect(w.num(2), w.num(3), w.num(4), w.num(5)));
        *opword = 6;
    } else if (strcmp(kind, "ellipse") == 0) {
        mask_ellipse(m, w.num(2), w.num(3), w.num(4), w.num(5));
        *opword = 6;
    } else if (strcmp(kind, "poly") == 0) {
        int xy[120], n = 0;
        int i = 2;
        while (i + 1 < w.n && undigit(w.w[i][0]) >= 0 && n < 60) {
            xy[n * 2] = atoi(w.w[i]);
            xy[n * 2 + 1] = atoi(w.w[i + 1]);
            n++;
            i += 2;
        }
        mask_polygon(m, xy, n);
        *opword = i;
    } else if (strcmp(kind, "wand") == 0 || strcmp(kind, "color") == 0) {
        int tol = w.n > 4 && undigit(w.w[4][0]) >= 0 ? w.num(4) : 0;
        mask_similar(m, s.pic, s.pic.cur(), w.num(2), w.num(3), tol, kind[0] == 'w');
        *opword = tol || (w.n > 4 && strcmp(w.w[4], "0") == 0) ? 5 : 4;
    } else if (strcmp(kind, "layer") == 0) {
        mask_opaque(m, *s.pic.cur());
        *opword = 2;
    } else {
        return false;
    }
    return true;
}

static int g_xy[256];

static int points(const Words& w, int from)
{
    int n = 0;
    for (int i = from; i + 1 < w.n && n < 128; i += 2, n++) {
        g_xy[n * 2] = atoi(w.w[i]);
        g_xy[n * 2 + 1] = atoi(w.w[i + 1]);
    }
    return n;
}

static bool on(const char* a)
{
    return strcmp(a, "on") == 0;
}

/* One command; false on an error (reported). */
static bool same_word(const char* a, const char* b)
{
    for (; *a && *b; a++, b++) {
        int ca = *a >= 'A' && *a <= 'Z' ? *a - 'A' + 'a' : *a;
        int cb = *b >= 'A' && *b <= 'Z' ? *b - 'A' + 'a' : *b;
        if (ca != cb)
            return false;
    }
    return !*a && !*b;
}

/* effect NAME [param=value ...] [dither=none|ordered|fs]: a colour is
 * fg, bg or clear; a choice its word or number. */
static bool run_effect(Script& s, const Words& w)
{
    const Effect* e = fx_find(w.str(1));
    if (!e) {
        fail(s, "unknown effect");
        return false;
    }
    FxValues v;
    fx_defaults(*e, &v);
    int dither = ti::DITHER_NONE;
    for (int i = 2; i < w.n; i++) {
        char key[64];
        const char* eq = strchr(w.w[i], '=');
        if (!eq || eq - w.w[i] >= 63) {
            fail(s, "param=value");
            return false;
        }
        sprintf(key, "%.*s", (int)(eq - w.w[i]), w.w[i]);
        const char* val = eq + 1;
        if (strcmp(key, "dither") == 0) {
            dither = strcmp(val, "fs") == 0        ? ti::DITHER_FS
                     : strcmp(val, "ordered") == 0 ? ti::DITHER_ORDERED
                                                   : ti::DITHER_NONE;
            continue;
        }
        int k;
        for (k = 0; k < e->nparams(); k++)
            if (same_word(e->param(k)->name, key))
                break;
        if (k == e->nparams()) {
            fail(s, "unknown parameter");
            return false;
        }
        const FxParam* fp = e->param(k);
        if (fp->kind == FXP_COLOUR)
            v.v[k] = strcmp(val, "bg") == 0 ? FXC_BG : strcmp(val, "clear") == 0 ? FXC_CLEAR
                                                                                 : FXC_FG;
        else if (fp->kind == FXP_CHOICE && !(val[0] >= '0' && val[0] <= '9')) {
            int n = fx_nchoices(fp->choices);
            for (int j = 0; j < n; j++) {
                char b[64];
                fx_choice(fp->choices, j, b, sizeof(b));
                if (same_word(b, val))
                    v.v[k] = j;
            }
        } else
            v.v[k] = atof(val);
    }
    Rect dirty;
    char err[200];
    if (!fx_apply(s.pic, *e, v, s.st, s.have_sel ? &s.sel : 0, dither, &dirty, err,
                  sizeof(err))) {
        fail(s, err);
        return false;
    }
    return true;
}

static bool run_line(Script& s, const Words& w)
{
    const char* c = w.w[0];
    Picture& p = s.pic;
    if (strcmp(c, "new") == 0) {
        Mode m = strcmp(w.str(3), "rgb") == 0 ? MODE_RGB : MODE_INDEXED;
        if (!p.create(w.num(1), w.num(2), m)) {
            fail(s, "cannot create the picture");
            return false;
        }
        s.st = PaintState();
        s.st.fg.index = 1;
        memcpy(s.st.fg.rgba, p.colors.pal.c[1], 4);
        s.st.bg.index = 0;
        memcpy(s.st.bg.rgba, p.colors.pal.c[0], 4);
        s.brush.builtin(SHAPE_ROUND, 1, m);
        s.st.brush = &s.brush;
        s.have_sel = false;
        s.st.selection = 0;
        return true;
    }
    if (p.width() == 0) {
        fail(s, "no picture: 'new' first");
        return false;
    }
    if (strcmp(c, "pal") == 0) {
        unsigned long v = strtoul(w.str(2), 0, 16);
        int i = w.num(1);
        bool alpha = strlen(w.str(2)) == 8;
        p.colors.pal.c[i][0] = (unsigned char)(v >> (alpha ? 24 : 16));
        p.colors.pal.c[i][1] = (unsigned char)(v >> (alpha ? 16 : 8));
        p.colors.pal.c[i][2] = (unsigned char)(v >> (alpha ? 8 : 0));
        p.colors.pal.c[i][3] = alpha ? (unsigned char)v : 255;
        if (i >= p.colors.pal.n)
            p.colors.pal.n = i + 1;
    } else if (strcmp(c, "ranges") == 0) {
        p.colors.nranges = 0;
    } else if (strcmp(c, "range") == 0) {
        ti::Range r;
        r.low = w.num(1);
        r.high = w.num(2);
        p.colors.ranges[p.colors.nranges++] = r;
    } else if (strcmp(c, "fg") == 0 || strcmp(c, "bg") == 0) {
        Colour col;
        if (!parse_colour(s, w.str(1), &col)) {
            fail(s, "bad colour");
            return false;
        }
        if (c[0] == 'f')
            s.st.fg = col;
        else
            s.st.bg = col;
    } else if (strcmp(c, "brush") == 0) {
        const char* k = w.str(1);
        if (strcmp(k, "cut") == 0) {
            s.brush.cut(p, strcmp(w.str(6), "layer") == 0 ? p.cur() : 0,
                        Rect(w.num(2), w.num(3), w.num(4), w.num(5)),
                        s.have_sel ? &s.sel : 0);
        } else if (strcmp(k, "handle") == 0) {
            s.brush.set_handle(w.num(2), w.num(3));
        } else {
            int shape = strcmp(k, "square") == 0 ? SHAPE_SQUARE
                      : strcmp(k, "dither") == 0 ? SHAPE_DITHER
                                                 : SHAPE_ROUND;
            s.brush.builtin(shape, w.num(2), p.mode());
        }
    } else if (strcmp(c, "brushop") == 0) {
        const char* k = w.str(1);
        if (strcmp(k, "flipx") == 0)
            s.brush.flip_x();
        else if (strcmp(k, "flipy") == 0)
            s.brush.flip_y();
        else if (strcmp(k, "rot90") == 0)
            s.brush.rotate90();
        else if (strcmp(k, "rotate") == 0)
            s.brush.rotate(atof(w.str(2)));
        else if (strcmp(k, "half") == 0)
            s.brush.halve();
        else if (strcmp(k, "double") == 0)
            s.brush.twice();
        else if (strcmp(k, "scale") == 0)
            s.brush.scale(w.num(2), w.num(3));
        else if (strcmp(k, "trim") == 0)
            s.brush.trim();
        else if (strcmp(k, "torgb") == 0)
            s.brush.convert(MODE_RGB, p.colors, p.colors);
        else if (strcmp(k, "toindexed") == 0)
            s.brush.convert(MODE_INDEXED, p.colors, p.colors);
        else if (strcmp(k, "remap") == 0) {
            /* From a palette whose entry i is entry 15 - i of this one. */
            Colors from = p.colors;
            for (int i = 0; i < 16; i++)
                memcpy(from.pal.c[i], p.colors.pal.c[15 - i], 4);
            s.brush.convert(MODE_INDEXED, from, p.colors);
        }
        else if (strcmp(k, "outline") == 0) {
            Colour col;
            parse_colour(s, w.str(2), &col);
            unsigned char px[4];
            if (p.mode() == MODE_INDEXED) {
                px[0] = (unsigned char)col.index;
                px[1] = 255;
            } else {
                memcpy(px, col.rgba, 4);
            }
            s.brush.outline(px);
        } else {
            fail(s, "unknown brushop");
            return false;
        }
    } else if (strcmp(c, "mode") == 0) {
        int m = draw_mode_of(w.str(1));
        if (m < 0) {
            fail(s, "unknown mode");
            return false;
        }
        s.st.mode = m;
    } else if (strcmp(c, "opacity") == 0) {
        s.st.opacity = w.num(1);
    } else if (strcmp(c, "blendamt") == 0) {
        s.st.blend = w.num(1);
    } else if (strcmp(c, "pp") == 0) {
        s.st.pixel_perfect = on(w.str(1));
    } else if (strcmp(c, "sym") == 0) {
        Symmetry& y = s.st.sym;
        y = Symmetry();
        const char* k = w.str(1);
        if (strcmp(k, "mirror") == 0) {
            y.kind = SYM_MIRROR;
            y.mirror_x = strchr(w.str(2), 'x') != 0;
            y.mirror_y = strchr(w.str(2), 'y') != 0;
            y.cx2 = w.num(3);
            y.cy2 = w.num(4);
        } else if (strcmp(k, "point") == 0) {
            y.kind = SYM_POINT;
            y.order = w.num(2);
            y.cx2 = w.num(3);
            y.cy2 = w.num(4);
            y.point_mirror = strcmp(w.str(5), "mirror") == 0;
        } else if (strcmp(k, "tile") == 0) {
            y.kind = SYM_TILE;
            y.tile_w = w.num(2);
            y.tile_h = w.num(3);
        }
    } else if (strcmp(c, "dab") == 0 || strcmp(c, "line") == 0 || strcmp(c, "free") == 0 ||
               strcmp(c, "rect") == 0 || strcmp(c, "frect") == 0 || strcmp(c, "ellipse") == 0 ||
               strcmp(c, "fellipse") == 0 || strcmp(c, "poly") == 0 ||
               strcmp(c, "fpoly") == 0 || strcmp(c, "curve") == 0 || strcmp(c, "air") == 0 ||
               strcmp(c, "fill") == 0 || strcmp(c, "clear") == 0 || strcmp(c, "lift") == 0 ||
               strcmp(c, "stamp") == 0) {
        Painter pt(p, s.st, w.right);
        pt.begin(c);
        if (strcmp(c, "dab") == 0) {
            pt.dab(w.num(1), w.num(2));
        } else if (strcmp(c, "line") == 0) {
            pt.line(w.num(1), w.num(2), w.num(3), w.num(4), false);
        } else if (strcmp(c, "free") == 0) {
            int n = points(w, 1);
            for (int i = 0; i < n; i++)
                pt.freehand(g_xy[i * 2], g_xy[i * 2 + 1]);
            pt.finish();
        } else if (strcmp(c, "rect") == 0) {
            pt.rect(Rect(w.num(1), w.num(2), w.num(3), w.num(4)));
        } else if (strcmp(c, "frect") == 0) {
            pt.fill_rect(Rect(w.num(1), w.num(2), w.num(3), w.num(4)));
        } else if (strcmp(c, "ellipse") == 0) {
            pt.ellipse(w.num(1), w.num(2), w.num(3), w.num(4));
        } else if (strcmp(c, "fellipse") == 0) {
            pt.fill_ellipse(w.num(1), w.num(2), w.num(3), w.num(4));
        } else if (strcmp(c, "poly") == 0) {
            int n = points(w, 1);
            pt.polygon(g_xy, n, true);
        } else if (strcmp(c, "fpoly") == 0) {
            int n = points(w, 1);
            pt.fill_polygon(g_xy, n);
        } else if (strcmp(c, "curve") == 0) {
            pt.curve(w.num(1), w.num(2), w.num(3), w.num(4), w.num(5), w.num(6));
        } else if (strcmp(c, "air") == 0) {
            pt.airbrush(w.num(1), w.num(2));
        } else if (strcmp(c, "fill") == 0) {
            pt.flood(w.num(1), w.num(2));
        } else if (strcmp(c, "lift") == 0) {
            /* What moving the selection leaves: clear, or BG. */
            if (s.have_sel)
                pt.erase_mask(s.sel, strcmp(w.str(1), "bg") == 0 ? &s.st.bg : 0);
        } else if (strcmp(c, "stamp") == 0) {
            pt.stamp(s.brush, w.num(1), w.num(2));
        } else {
            pt.clear_to(w.right ? s.st.fg : s.st.bg);
        }
        pt.end();
    } else if (strcmp(c, "airparams") == 0) {
        s.st.airbrush_radius = w.num(1);
        s.st.airbrush_dabs = w.num(2);
        s.st.seed = (unsigned long)w.num(3);
    } else if (strcmp(c, "filltype") == 0) {
        FillSettings& f = s.st.fill;
        const char* k = w.str(1);
        if (strcmp(k, "solid") == 0) {
            f.kind = FILL_SOLID;
        } else if (strcmp(k, "pattern") == 0) {
            f.kind = FILL_PATTERN;
        } else {
            f.kind = FILL_GRADIENT;
            const char* g = w.str(2);
            f.grad = strcmp(g, "h") == 0 ? GRAD_HORIZONTAL
                   : strcmp(g, "line") == 0 ? GRAD_LINE
                   : strcmp(g, "radial") == 0 ? GRAD_RADIAL
                   : strcmp(g, "contour") == 0 ? GRAD_CONTOUR
                                              : GRAD_VERTICAL;
            const char* d = w.str(3);
            f.dither = strcmp(d, "none") == 0 ? DITHER_NONE
                     : strcmp(d, "random") == 0 ? DITHER_RANDOM
                                                : DITHER_ORDERED;
            f.x0 = w.num(4);
            f.y0 = w.num(5);
            f.x1 = w.num(6);
            f.y1 = w.num(7);
        }
    } else if (strcmp(c, "fillfrom") == 0) {
        s.st.fill.from_shown = strcmp(w.str(1), "shown") == 0;
    } else if (strcmp(c, "tolerance") == 0) {
        s.st.fill.tolerance = w.num(1);
    } else if (strcmp(c, "select") == 0) {
        const char* k = w.str(1);
        if (!s.have_sel) {
            s.sel.create(p.width(), p.height());
            s.have_sel = true;
        }
        if (strcmp(k, "none") == 0) {
            s.have_sel = false;
        } else if (strcmp(k, "all") == 0) {
            s.sel.fill();
        } else if (strcmp(k, "invert") == 0) {
            s.sel.invert();
        } else if (strcmp(k, "grow") == 0) {
            s.sel.grow(w.num(2));
        } else if (strcmp(k, "shrink") == 0) {
            s.sel.shrink(w.num(2));
        } else if (strcmp(k, "border") == 0) {
            s.sel.border(w.num(2));
        } else if (strcmp(k, "move") == 0) {
            s.sel.translate(w.num(2), w.num(3));
        } else {
            Mask m;
            int opword = 0;
            if (!shape_mask(s, w, &m, &opword)) {
                fail(s, "unknown select");
                return false;
            }
            s.sel.combine(m, (SelOp)op_of(opword < w.n ? w.w[opword] : 0));
        }
        s.st.selection = s.have_sel ? &s.sel : 0;
    } else if (strcmp(c, "layer") == 0) {
        const char* k = w.str(1);
        p.undo.begin("Layer");
        if (strcmp(k, "new") == 0) {
            p.add_layer(p.current() + 1, w.str(2));
        } else if (strcmp(k, "dup") == 0) {
            p.duplicate_layer(p.current());
        } else if (strcmp(k, "delete") == 0) {
            p.delete_layer(w.num(2));
        } else if (strcmp(k, "select") == 0) {
            p.set_current(w.num(2));
        } else if (strcmp(k, "move") == 0) {
            p.move_layer(w.num(2), w.num(3));
        } else if (strcmp(k, "merge") == 0) {
            p.merge_down(w.num(2));
        } else if (strcmp(k, "flatten") == 0) {
            p.flatten_layers();
        } else {
            Layer* l = p.layer(w.num(2));
            p.undo.save_layers();
            if (strcmp(k, "hide") == 0)
                l->visible = false;
            else if (strcmp(k, "show") == 0)
                l->visible = true;
            else if (strcmp(k, "opacity") == 0)
                l->opacity = w.num(3);
            else if (strcmp(k, "screendoor") == 0)
                l->screendoor = on(w.str(3));
            else if (strcmp(k, "blend") == 0)
                l->blend = blend_of(w.str(3));
            else if (strcmp(k, "lock") == 0)
                l->locked = on(w.str(3));
            else if (strcmp(k, "lockalpha") == 0)
                l->lock_alpha = on(w.str(3));
            else {
                p.undo.end();
                fail(s, "unknown layer command");
                return false;
            }
        }
        p.undo.end();
    } else if (strcmp(c, "clip") == 0) {
        s.st.clip = strcmp(w.str(1), "none") == 0
                        ? Rect()
                        : Rect(w.num(1), w.num(2), w.num(3), w.num(4));
    } else if (strcmp(c, "effect") == 0) {
        return run_effect(s, w);
    } else if (strcmp(c, "undo") == 0) {
        bool all;
        p.undo.undo(&all);
    } else if (strcmp(c, "redo") == 0) {
        bool all;
        p.undo.redo(&all);
    } else if (strcmp(c, "begin") == 0) {
        p.undo.begin(w.str(1));
    } else if (strcmp(c, "end") == 0) {
        p.undo.end();
    } else if (strcmp(c, "show") == 0) {
        printf("%s:%d: %s\n", s.file, s.line, strcmp(w.str(1), "composite") == 0 ? "composite"
                                                                             : "layer");
        show(s, strcmp(w.str(1), "composite") == 0);
    } else if (strcmp(c, "showsel") == 0) {
        printf("%s:%d: selection\n", s.file, s.line);
        for (int y = 0; y < p.height(); y++) {
            printf("    ");
            for (int x = 0; x < p.width(); x++)
                putchar(s.have_sel && s.sel.at(x, y) ? '#' : '.');
            putchar('\n');
        }
    } else if (strcmp(c, "steps") == 0) {
        g_checks++;
        if (p.undo.steps() != w.num(1)) {
            char m[80];
            sprintf(m, "%d undo steps, not %d", p.undo.steps(), w.num(1));
            fail(s, m);
        }
    } else {
        fail(s, "unknown command");
        return false;
    }
    return true;
}

static void run_script(const char* path)
{
    FILE* f = fopen(path, "r");
    if (!f) {
        printf("%s: cannot open\n", path);
        g_failures++;
        return;
    }
    Script* s = new Script;
    s->file = path;
    s->line = 0;
    s->have_sel = false;
    char line[1024];
    while (fgets(line, sizeof(line), f)) {
        s->line++;
        Words w;
        split(line, &w);
        if (w.n == 0)
            continue;
        if (strcmp(w.w[0], "expect") == 0 || strcmp(w.w[0], "expectsel") == 0) {
            bool comp = strcmp(w.str(1), "composite") == 0;
            bool sel = w.w[0][6] == 's';
            int start = s->line;
            bool ok = true;
            for (int y = 0; y < s->pic.height(); y++) {
                if (!fgets(line, sizeof(line), f))
                    break;
                s->line++;
                const char* r = line;
                while (*r == ' ')
                    r++;
                for (int x = 0; x < s->pic.width(); x++) {
                    char got = sel ? (s->have_sel && s->sel.at(x, y) ? '#' : '.')
                                   : pixel_char(*s, x, y, comp);
                    if (r[x] != got)
                        ok = false;
                }
            }
            g_checks++;
            if (!ok) {
                g_failures++;
                printf("%s:%d: the %s is not as expected; it is:\n", path, start,
                       sel ? "selection" : comp ? "composite" : "layer");
                if (sel) {
                    for (int y = 0; y < s->pic.height(); y++) {
                        printf("    ");
                        for (int x = 0; x < s->pic.width(); x++)
                            putchar(s->have_sel && s->sel.at(x, y) ? '#' : '.');
                        putchar('\n');
                    }
                } else {
                    show(*s, comp);
                }
            }
            continue;
        }
        if (!run_line(*s, w))
            break;
    }
    fclose(f);
    delete s;
}

/* ------------------------------------------------------------ C++ checks */

/* Undo keeps old tiles by reference: a dab costs one tile, undo and redo
 * swap them, and an untouched layer shares nothing new. */
static void test_undo()
{
    Picture p;
    CHECK(p.create(200, 100, MODE_RGB));
    CHECK(p.cur()->ntiles() == 8 && p.cur()->bytes() == 0);
    PaintState st;
    Brush b;
    b.builtin(SHAPE_SQUARE, 3, MODE_RGB);
    st.brush = &b;
    st.fg.rgba[0] = 200;
    {
        Painter pt(p, st, false);
        pt.begin("dab");
        pt.dab(10, 10);
        pt.end();
    }
    CHECK(p.cur()->bytes() == 64 * 64 * 4);
    CHECK(p.undo.steps() == 1 && p.undo.bytes() == 0);     /* the old tile was absent */
    {
        Painter pt(p, st, false);
        pt.begin("dab");
        pt.dab(11, 11);
        pt.dab(150, 50);
        pt.end();
    }
    CHECK(p.undo.steps() == 2 && p.undo.bytes() == 64 * 64 * 4);
    CHECK(p.cur()->at(11, 11)[0] == 200 && p.cur()->at(150, 50)[0] == 200);
    bool all;
    Rect r = p.undo.undo(&all);
    CHECK(!all && r.x == 0 && r.y == 0 && r.w == 192 && r.h == 64);   /* tiles 0 and 2 */
    CHECK(p.cur()->at(12, 12)[3] == 0 && p.cur()->at(10, 10)[0] == 200);
    CHECK(p.cur()->at(150, 50)[3] == 0);
    p.undo.redo(&all);
    CHECK(p.cur()->at(12, 12)[0] == 200 && p.cur()->at(150, 50)[0] == 200);
    /* A new step drops what was undone. */
    p.undo.undo(&all);
    {
        Painter pt(p, st, false);
        pt.begin("dab");
        pt.dab(50, 80);
        pt.end();
    }
    CHECK(p.undo.steps() == 2 && !p.undo.can_redo());
    /* The budget: old steps go first. */
    p.undo.set_budget(1);
    {
        Painter pt(p, st, false);
        pt.begin("dab");
        pt.dab(12, 12);
        pt.end();
    }
    CHECK(p.undo.steps() == 1);
    /* Duplicated layers share tiles until painted. */
    p.undo.set_budget(64L << 20);
    p.undo.begin("dup");
    Layer* d = p.duplicate_layer(0);
    p.undo.end();
    CHECK(d && d->tile(0) == p.layer(0)->tile(0));
    {
        Painter pt(p, st, false);
        pt.begin("dab");
        pt.dab(30, 30);
        pt.end();
    }
    CHECK(d->tile(0) != p.layer(0)->tile(0) && p.layer(0)->at(30, 30)[3] == 0);
    p.undo.undo(&all);
    CHECK(d->tile(0) == p.layer(0)->tile(0));
    p.undo.undo(&all);
    CHECK(all && p.nlayers() == 1);
    p.undo.redo(&all);
    CHECK(p.nlayers() == 2 && p.current() == 1);
    /* An empty step is no step (with nothing to redo, which a new step
     * would drop). */
    while (p.undo.can_redo())
        p.undo.redo(&all);
    int n = p.undo.steps();
    p.undo.begin("nothing");
    p.undo.end();
    CHECK(p.undo.steps() == n);
}

/* Blending in RGB: half alpha over opaque, the blend modes, screen
 * door. */
static void test_blend()
{
    Picture p;
    CHECK(p.create(4, 4, MODE_RGB));
    unsigned char* d = p.layer(0)->put(0, 0, 0);
    d[0] = 100;
    d[1] = 100;
    d[2] = 100;
    d[3] = 255;
    p.add_layer(1, "top");
    unsigned char* t = p.layer(1)->put(0, 0, 0);
    t[0] = 200;
    t[1] = 0;
    t[2] = 50;
    t[3] = 128;
    unsigned char px[4];
    p.composite_pixel(0, 0, px);
    CHECK(px[3] == 255 && px[0] == 150 && px[1] == 50 && px[2] == 75);
    t[3] = 255;
    p.layer(1)->blend = BLEND_MULTIPLY;
    p.composite_pixel(0, 0, px);
    CHECK(px[0] == 78 && px[1] == 0 && px[2] == 20);
    p.layer(1)->blend = BLEND_SCREEN;
    p.composite_pixel(0, 0, px);
    CHECK(px[0] == 222 && px[1] == 100 && px[2] == 130);
    p.layer(1)->blend = BLEND_NORMAL;
    p.layer(1)->opacity = 128;
    p.layer(1)->screendoor = true;
    /* Half of a 4 x 4 block shows. */
    for (int y = 0; y < 4; y++)
        for (int x = 0; x < 4; x++) {
            unsigned char* b = p.layer(0)->put(x, y, 0);
            b[0] = b[1] = b[2] = 0;
            b[3] = 255;
            unsigned char* q = p.layer(1)->put(x, y, 0);
            q[0] = q[1] = q[2] = 255;
            q[3] = 255;
        }
    int shown = 0;
    for (int y = 0; y < 4; y++)
        for (int x = 0; x < 4; x++) {
            p.composite_pixel(x, y, px);
            CHECK(px[0] == 0 || px[0] == 255);
            shown += px[0] == 255;
        }
    CHECK(shown == 8);
}

/* Files: an indexed picture from a decoded GIF and back, its palette,
 * transparency and ranges kept; RGB through PNG. */
static void test_files()
{
    Picture p;
    CHECK(p.create(5, 3, MODE_INDEXED));
    for (int x = 0; x < 5; x++) {
        unsigned char* d = p.layer(0)->put(x, 1, 0);
        d[0] = (unsigned char)(20 + x);
        d[1] = 255;
    }
    ti::Picture out;
    char warn[200];
    CHECK(p.flatten(&out, warn, sizeof(warn)));
    CHECK(out.indexed() && out.idx.pal.n == 256 && warn[0] && out.idx.px[0] == 0);
    /* Clear pixels need a transparent entry; with one, it is used. */
    p.colors.pal.c[7][3] = 0;
    CHECK(p.flatten(&out, warn, sizeof(warn)));
    CHECK(!warn[0] && out.idx.px[0] == 7 && out.idx.px[5 + 2] == 22);
    CHECK(out.idx.nranges == 16 && out.idx.ranges[3].low == 48);
    unsigned char* data = 0;
    size_t len = 0;
    char err[200];
    ti::EncodeOptions o;
    CHECK(ti::encode(ti::FMT_GIF, out, o, &data, &len, err, sizeof(err)));
    ti::Picture back;
    ti::Info info;
    CHECK(ti::decode_picture(data, len, &back, &info, err, sizeof(err)));
    free(data);
    Picture q;
    CHECK(q.load(back, info, err, sizeof(err)));
    CHECK(q.mode() == MODE_INDEXED && q.width() == 5 && q.height() == 3);
    CHECK(q.layer(0)->at(0, 0)[1] == 0 && q.layer(0)->at(3, 1)[0] == 23 &&
          q.layer(0)->at(3, 1)[1] == 255);
    /* Layers flatten: the upper one's pixels win. */
    p.add_layer(1, "top");
    unsigned char* d = p.layer(1)->put(2, 1, 0);
    d[0] = 99;
    d[1] = 255;
    CHECK(p.flatten(&out, warn, sizeof(warn)));
    CHECK(out.idx.px[5 + 2] == 99 && out.idx.px[5 + 1] == 21);
}

/* RGB painting's arithmetic: opacity, Blend, Smooth, lock alpha; the
 * airbrush stays in its radius and repeats with its seed. */
static void test_rgb_paint()
{
    Picture p;
    CHECK(p.create(5, 1, MODE_RGB));
    for (int x = 0; x < 5; x++) {
        unsigned char* d = p.layer(0)->put(x, 0, 0);
        d[0] = 0;
        d[1] = 0;
        d[2] = 200;
        d[3] = 255;
    }
    PaintState st;
    Brush b;
    b.builtin(SHAPE_ROUND, 1, MODE_RGB);
    st.brush = &b;
    st.fg.rgba[0] = 200;
    st.fg.rgba[1] = 0;
    st.fg.rgba[2] = 0;
    st.fg.rgba[3] = 255;
    st.opacity = 128;
    {
        Painter pt(p, st, false);
        pt.begin("half");
        pt.dab(0, 0);
        pt.end();
    }
    const unsigned char* q = p.layer(0)->at(0, 0);
    CHECK(q[0] == 100 && q[1] == 0 && q[2] == 100 && q[3] == 255);
    st.opacity = 255;
    st.mode = DM_BLEND;
    st.blend = 64;
    {
        Painter pt(p, st, false);
        pt.begin("blend");
        pt.dab(1, 0);
        pt.end();
    }
    q = p.layer(0)->at(1, 0);
    CHECK(q[0] == 50 && q[2] == 150 && q[3] == 255);
    /* Smooth: the middle of red, blue, red. */
    st.mode = DM_MATTE;
    {
        Painter pt(p, st, false);
        pt.begin("red");
        pt.dab(2, 0);
        pt.dab(4, 0);
        pt.end();
    }
    st.mode = DM_SMOOTH;
    {
        Painter pt(p, st, false);
        pt.begin("smooth");
        pt.dab(3, 0);
        pt.end();
    }
    q = p.layer(0)->at(3, 0);
    CHECK(q[0] == 133 && q[2] == 67);
    /* Lock alpha keeps alpha. */
    unsigned char* d = p.layer(0)->put(4, 0, 0);
    d[3] = 100;
    p.layer(0)->lock_alpha = true;
    st.mode = DM_REPLACE;
    {
        Painter pt(p, st, false);
        pt.begin("locked");
        pt.dab(4, 0);
        pt.end();
    }
    CHECK(p.layer(0)->at(4, 0)[3] == 100 && p.layer(0)->at(4, 0)[0] == 200);
    p.layer(0)->lock_alpha = false;

    /* The airbrush. */
    int counts[2] = { 0, 0 };
    for (int run = 0; run < 2; run++) {
        Picture a;
        CHECK(a.create(40, 40, MODE_INDEXED));
        PaintState as;
        Brush ab;
        ab.builtin(SHAPE_ROUND, 1, MODE_INDEXED);
        as.brush = &ab;
        as.fg.index = 1;
        as.airbrush_radius = 6;
        as.airbrush_dabs = 30;
        as.seed = 77;
        Painter pt(a, as, false);
        pt.begin("air");
        pt.airbrush(20, 20);
        pt.end();
        bool inside = true;
        for (int y = 0; y < 40; y++)
            for (int x = 0; x < 40; x++)
                if (a.layer(0)->at(x, y)[1]) {
                    counts[run]++;
                    if ((x - 20) * (x - 20) + (y - 20) * (y - 20) > 36)
                        inside = false;
                }
        CHECK(inside);
    }
    CHECK(counts[0] > 10 && counts[0] == counts[1]);
}

/* Colour cycling: the steps from the time, and the palette they show. */
static void test_cycle()
{
    Colors c;
    c.pal.n = 8;
    for (int i = 0; i < 8; i++) {
        c.pal.c[i][0] = (unsigned char)(i * 10);
        c.pal.c[i][3] = 255;
    }
    int steps[ti::k_max_ranges];
    CHECK(!c.cycle_steps(1, steps));
    c.nranges = 2;
    c.ranges[0].low = 2;
    c.ranges[0].high = 5;
    c.ranges[0].rate = 16384;   /* 60 a second */
    c.ranges[0].active = true;
    c.ranges[1].low = 6;
    c.ranges[1].high = 7;
    c.ranges[1].rate = 8192;
    c.ranges[1].active = false;
    CHECK(c.cycle_steps(0.5 / 60, steps) && steps[0] == 0 && steps[1] == 0);
    CHECK(c.cycle_steps(1.01 / 60, steps) && steps[0] == 1);
    /* Round its four entries: 5 steps is 1. */
    CHECK(c.cycle_steps(5.01 / 60, steps) && steps[0] == 1 && steps[1] == 0);
    Colors out;
    c.cycled(steps, &out);
    /* Forward: each colour one entry up, the last to the first. */
    CHECK(out.pal.c[2][0] == 50 && out.pal.c[3][0] == 20 && out.pal.c[4][0] == 30 &&
          out.pal.c[5][0] == 40);
    CHECK(out.pal.c[1][0] == 10 && out.pal.c[6][0] == 60 && out.pal.c[7][0] == 70);
    c.ranges[0].reverse = true;
    c.cycled(steps, &out);
    CHECK(out.pal.c[2][0] == 30 && out.pal.c[3][0] == 40 && out.pal.c[4][0] == 50 &&
          out.pal.c[5][0] == 20);
    CHECK(same_colors(c, c) && !same_colors(c, out));
    out = c;
    out.ranges[1].active = true;
    CHECK(!same_colors(c, out));
}

/* Picture > Mode: indexed to RGB and back, undone and redone. */
static void test_mode()
{
    Picture p;
    CHECK(p.create(8, 4, MODE_INDEXED));
    unsigned char* d = p.layer(0)->put(1, 1, 0);
    d[0] = 40;
    d[1] = 255;
    d = p.layer(0)->put(2, 1, 0);
    d[0] = 200;
    d[1] = 255;
    unsigned char c40[4], c200[4];
    memcpy(c40, p.colors.pal.c[40], 4);
    memcpy(c200, p.colors.pal.c[200], 4);
    Colors keep = p.colors;
    p.undo.begin("Mode");
    CHECK(p.change_mode(MODE_RGB, p.colors, ti::DITHER_NONE));
    p.undo.end();
    CHECK(p.mode() == MODE_RGB && p.layer(0)->bpp() == 4);
    CHECK(memcmp(p.layer(0)->at(1, 1), c40, 4) == 0);
    CHECK(memcmp(p.layer(0)->at(2, 1), c200, 4) == 0);
    CHECK(p.layer(0)->at(0, 0)[3] == 0);
    bool all = false;
    p.undo.undo(&all);
    CHECK(all && p.mode() == MODE_INDEXED && p.layer(0)->bpp() == 2);
    CHECK(p.layer(0)->at(1, 1)[0] == 40);
    p.undo.redo(&all);
    CHECK(p.mode() == MODE_RGB && memcmp(p.layer(0)->at(2, 1), c200, 4) == 0);
    /* Back to indexed: two colours, quantized exactly; clear stays clear. */
    ti::Palette q;
    bool exact = false;
    CHECK(p.quantize(256, &q, &exact) && q.n == 2 && exact);
    Colors to;
    to.pal = q;
    p.undo.begin("Mode");
    CHECK(p.change_mode(MODE_INDEXED, to, ti::DITHER_FS));
    p.undo.end();
    CHECK(p.mode() == MODE_INDEXED && p.colors.pal.n == 2 && p.colors.nranges == 0);
    const unsigned char* a = p.layer(0)->at(1, 1);
    const unsigned char* b = p.layer(0)->at(2, 1);
    CHECK(a[1] == 255 && memcmp(p.colors.pal.c[a[0]], c40, 3) == 0);
    CHECK(b[1] == 255 && memcmp(p.colors.pal.c[b[0]], c200, 3) == 0);
    CHECK(p.layer(0)->at(0, 0)[1] == 0);
    p.undo.undo(&all);
    CHECK(p.mode() == MODE_RGB && p.colors.pal.n == keep.pal.n);
}

/* ttrp's own files: everything back as it was. */
static void test_ttrp_file()
{
    Picture p;
    CHECK(p.create(70, 66, MODE_RGB));
    unsigned char* d = p.layer(0)->put(1, 2, 0);
    d[0] = 10, d[1] = 20, d[2] = 30, d[3] = 255;
    Layer* l = p.add_layer(1, "Ink");
    CHECK(l != 0);
    d = l->put(69, 65, 0);      /* in the last tile */
    d[0] = 200, d[1] = 100, d[2] = 50, d[3] = 128;
    l->opacity = 77;
    l->set_combine(COMBINE_BLEND + BLEND_SCREEN - 1);
    l->locked = true;
    p.add_layer(2, "Hidden")->visible = false;
    p.set_current_raw(1);
    p.colors.pal.c[5][3] = 0;
    p.colors.nranges = 2;
    p.colors.ranges[1].rate = 1234;
    p.colors.ranges[1].reverse = true;
    p.colors.ranges[1].active = true;
    p.grid.w = 16, p.grid.h = 8, p.grid.gap_x = 1;
    p.aspect_x = 5, p.aspect_y = 6;
    Picture sc;
    CHECK(sc.create(70, 66, MODE_RGB));
    d = sc.layer(0)->put(3, 3, 0);
    d[0] = d[1] = d[2] = d[3] = 255;
    FileView v;
    v.num = 4, v.ox = -12, v.oy = 7, v.placed = true;
    v.sprite.have = v.sprite.on = v.sprite.bounce = true;
    v.sprite.dim = false;
    v.sprite.arrange = 2, v.sprite.onion = 3, v.sprite.fps = 12;
    v.sprite.col = 2, v.sprite.row = 5, v.sprite.from = 1, v.sprite.to = -1;
    v.sprite.num = 1, v.sprite.den = 2, v.sprite.ox = -40, v.sprite.oy = 9;
    v.sprite.chosen_col[0] = 3, v.sprite.chosen_row[0] = 4;
    unsigned char* data = 0;
    size_t len = 0;
    char err[200];
    CHECK(save_ttrp(p, &v, &sc, 0, &data, &len, err, sizeof(err)));
    CHECK(is_ttrp(data, len));
    Picture q, qs;
    FileView qv, qsv;
    bool has = false;
    CHECK(load_ttrp(data, len, &q, &qv, &qs, &qsv, &has, err, sizeof(err)));
    CHECK(q.width() == 70 && q.height() == 66 && q.mode() == MODE_RGB);
    CHECK(q.nlayers() == 3 && q.current() == 1);
    CHECK(!strcmp(q.layer(1)->name, "Ink") && !strcmp(q.layer(0)->name, "Background"));
    CHECK(q.layer(1)->opacity == 77 && q.layer(1)->blend == BLEND_SCREEN && q.layer(1)->locked);
    CHECK(!q.layer(2)->visible && q.layer(2)->tile(0) == 0);
    CHECK(memcmp(q.layer(0)->at(1, 2), p.layer(0)->at(1, 2), 4) == 0);
    CHECK(memcmp(q.layer(1)->at(69, 65), p.layer(1)->at(69, 65), 4) == 0);
    CHECK(q.layer(1)->at(0, 0)[3] == 0);
    CHECK(same_colors(q.colors, p.colors));
    CHECK(q.grid.w == 16 && q.grid.h == 8 && q.grid.gap_x == 1);
    CHECK(q.aspect_x == 5 && q.aspect_y == 6);
    CHECK(qv.have && qv.num == 4 && qv.ox == -12 && qv.oy == 7 && qv.placed);
    const FileSprite& qp = qv.sprite;
    CHECK(qp.have && qp.on && qp.bounce && !qp.dim && !qp.placed);
    CHECK(qp.arrange == 2 && qp.onion == 3 && qp.fps == 12);
    CHECK(qp.col == 2 && qp.row == 5 && qp.from == 1 && qp.to == -1);
    CHECK(qp.num == 1 && qp.den == 2 && qp.ox == -40 && qp.oy == 9);
    CHECK(qp.chosen_col[0] == 3 && qp.chosen_row[0] == 4 && qp.chosen_col[1] == -1);
    CHECK(has && qs.nlayers() == 1 && qs.layer(0)->at(3, 3)[0] == 255 && !qsv.have);
    /* Damaged: cut short anywhere, it fails or loads, but never reads
     * past the end. */
    for (size_t cut = 0; cut < len; cut += 7) {
        Picture z;
        load_ttrp(data, cut, &z, 0, 0, 0, 0, err, sizeof(err));
    }
    free(data);
    /* Indexed, without a scratch page. */
    Picture ip;
    CHECK(ip.create(5, 5, MODE_INDEXED));
    d = ip.layer(0)->put(4, 4, 0);
    d[0] = 33, d[1] = 255;
    CHECK(save_ttrp(ip, 0, 0, 0, &data, &len, err, sizeof(err)));
    Picture iq;
    has = true;
    CHECK(load_ttrp(data, len, &iq, 0, &qs, 0, &has, err, sizeof(err)));
    CHECK(!has && iq.mode() == MODE_INDEXED && iq.layer(0)->at(4, 4)[0] == 33);
    free(data);
}

/* The sprite view's painting: only in the cell, and with wrap what goes
 * past an edge comes back at the other; floods stay in the cell. Grid
 * cells and their text form. */
static void test_sprite_paint()
{
    Picture p;
    CHECK(p.create(32, 16, MODE_INDEXED));
    Grid g;
    g.w = 8, g.h = 8, g.x = 0, g.y = 0, g.gap_x = 2;
    CHECK(g.cols(32) == 3 && g.rows(16) == 2 && g.cols(7) == 0);
    CHECK(g.cell(1, 1).x == 10 && g.cell(1, 1).y == 8);
    char buf[80];
    g.format(buf);
    CHECK(!strcmp(buf, "8x8+0+0 gap 2x0"));
    Grid h;
    CHECK(h.parse(buf) && h.w == 8 && h.gap_x == 2 && !h.parse("8x8") && !h.parse("0x8+0+0 gap 0x0"));
    PaintState st;
    Brush b;
    CHECK(b.builtin(SHAPE_SQUARE, 3, MODE_INDEXED));  /* 3 x 3, handle in the middle */
    st.brush = &b;
    st.fg.index = 9;
    st.clip = g.cell(1, 0);                            /* 10..17 */
    {
        Painter pt(p, st, false);
        pt.dab(17, 3);                                 /* its right edge */
    }
    CHECK(p.layer(0)->at(17, 3)[1] && p.layer(0)->at(16, 3)[1]);
    CHECK(!p.layer(0)->at(18, 3)[1] && !p.layer(0)->at(10, 3)[1]);
    st.wrap = true;
    {
        Painter pt(p, st, false);
        pt.dab(17, 6);                                 /* comes back at the left edge */
    }
    CHECK(p.layer(0)->at(10, 6)[1] && !p.layer(0)->at(11, 6)[1] && !p.layer(0)->at(18, 6)[1]);
    {
        Painter pt(p, st, false);
        pt.dab(25, 1);                                 /* in the slot to the right: at 17 */
    }
    CHECK(p.layer(0)->at(17, 1)[1] && p.layer(0)->at(16, 1)[1] && !p.layer(0)->at(15, 1)[1]);
    CHECK(!p.layer(0)->at(25, 1)[1]);
    /* A flood from a point past the cell fills the cell's pixel there,
     * and stays in the cell. */
    Picture f;
    CHECK(f.create(32, 16, MODE_INDEXED));
    st.fg.index = 4;
    {
        Painter pt(f, st, false);
        pt.flood(2, 2);                                /* wraps to 10 + 2 */
    }
    CHECK(f.layer(0)->at(12, 2)[0] == 4 && f.layer(0)->at(17, 7)[0] == 4);
    CHECK(!f.layer(0)->at(9, 2)[1] && !f.layer(0)->at(18, 2)[1] && !f.layer(0)->at(12, 9)[1]);
}

/* A clear colour erases: in an indexed picture to clear, in RGB by the
 * strength, colour kept; an entry with no alpha paints clear. */
static void test_erase()
{
    Picture p;
    CHECK(p.create(4, 1, MODE_INDEXED));
    PaintState st;
    Brush b;
    CHECK(b.builtin(SHAPE_SQUARE, 1, MODE_INDEXED));
    st.brush = &b;
    st.fg.index = 7;
    {
        Painter pt(p, st, false);
        pt.clear_to(st.fg);
    }
    CHECK(p.layer(0)->at(2, 0)[1] == 255);
    st.fg.clear = true;
    {
        Painter pt(p, st, false);
        pt.begin("Erase");
        pt.dab(2, 0);
        pt.end();
    }
    CHECK(p.layer(0)->at(2, 0)[1] == 0 && p.layer(0)->at(1, 0)[1] == 255);
    st.fg.clear = false;
    st.fg.index = 9;
    p.colors.pal.c[9][3] = 0;
    {
        Painter pt(p, st, false);
        pt.begin("Erase");
        pt.dab(1, 0);
        pt.end();
    }
    CHECK(p.layer(0)->at(1, 0)[1] == 0);

    Picture r;
    CHECK(r.create(2, 1, MODE_RGB));
    Brush rb;
    CHECK(rb.builtin(SHAPE_SQUARE, 1, MODE_RGB));
    PaintState rs;
    rs.brush = &rb;
    rs.fg.rgba[0] = 200, rs.fg.rgba[1] = 100, rs.fg.rgba[2] = 50, rs.fg.rgba[3] = 255;
    {
        Painter pt(r, rs, false);
        pt.clear_to(rs.fg);
    }
    rs.fg.clear = true;
    rs.opacity = 128;
    {
        Painter pt(r, rs, false);
        pt.begin("Erase");
        pt.dab(0, 0);
        pt.end();
    }
    const unsigned char* e = r.layer(0)->at(0, 0);
    CHECK(e[0] == 200 && e[1] == 100 && e[3] > 120 && e[3] < 135);
    CHECK(r.layer(0)->at(1, 0)[3] == 255);
}

/* A progress that stops at a point, and checks the bar only goes on. */
class StopAt : public FxProgress {
public:
    explicit StopAt(double at) : at_(at), last(-1), calls(0), backwards(false) {}
    bool step(double done)
    {
        calls++;
        if (done < last)
            backwards = true;
        last = done;
        return done < at_;
    }
    double at_, last;
    int calls;
    bool backwards;
};

/* Effects in RGB pictures, and external effects' files and pictures. */
static void test_effects()
{
    Picture p;
    CHECK(p.create(9, 9, MODE_RGB));
    PaintState st;
    st.fg.index = -1;
    st.fg.rgba[0] = 200, st.fg.rgba[1] = 40, st.fg.rgba[2] = 10, st.fg.rgba[3] = 255;
    {
        p.undo.begin("dot");
        unsigned char* d = p.cur()->put(4, 4, &p.undo);
        memcpy(d, st.fg.rgba, 4);
        p.undo.end();
    }
    /* Blur spreads the dot, its colour kept, its alpha shared out. */
    const Effect* blur = fx_find("blur");
    CHECK(blur != 0);
    FxValues v;
    fx_defaults(*blur, &v);
    Rect dirty;
    char err[200];
    CHECK(fx_apply(p, *blur, v, st, 0, 0, &dirty, err, sizeof(err)));
    const unsigned char* c = p.cur()->at(4, 4);
    const unsigned char* n = p.cur()->at(5, 4);
    CHECK(c[3] > 0 && c[3] < 255 && n[3] > 0 && n[3] <= c[3]);
    CHECK(c[0] == 200 && c[1] == 40 && c[2] == 10);
    CHECK(p.cur()->at(0, 0)[3] == 0);
    CHECK(!dirty.empty());
    bool all;
    p.undo.undo(&all);
    CHECK(p.cur()->at(5, 4)[3] == 0 && p.cur()->at(4, 4)[3] == 255);

    /* A soft selection blends: half selected, half inverted. */
    Mask m;
    m.create(9, 9);
    m.set(4, 4, 128);
    const Effect* inv = fx_find("invert");
    CHECK(fx_apply(p, *inv, v, st, &m, 0, &dirty, err, sizeof(err)));
    c = p.cur()->at(4, 4);
    CHECK(c[0] == 127 || c[0] == 128);
    p.undo.undo(&all);

    /* Hue, saturation, lightness: a turn of 360 is no change; HSL there
     * and back keeps colours. */
    int r, g, b;
    double h, s2, l;
    rgb_to_hsl(200, 40, 10, &h, &s2, &l);
    hsl_to_rgb(h + 360, s2, l, &r, &g, &b);
    CHECK(r == 200 && g == 40 && b == 10);

    /* Long effects say how far they are, and stop when told: nothing
     * changed, no undo step. */
    {
        Picture big;
        CHECK(big.create(64, 64, MODE_INDEXED));
        Mask none;
        const char* const names[] = { "blur", "rotsprite", "scale2x", "outline", "invert" };
        for (int i = 0; i < 5; i++) {
            const Effect* fx = fx_find(names[i]);
            FxValues fv;
            fx_defaults(*fx, &fv);
            StopAt go(2), stop(0.3);
            CHECK(fx_apply(big, *fx, fv, st, 0, 0, &dirty, err, sizeof(err), &go));
            CHECK(go.calls > 0 && !go.backwards && go.last <= 1);
            int steps = big.undo.steps();
            CHECK(!fx_apply(big, *fx, fv, st, 0, 0, &dirty, err, sizeof(err), &stop));
            CHECK(strcmp(err, "Stopped") == 0 && big.undo.steps() == steps);
        }
    }

    /* Dither to Palette is for RGB pictures only. */
    Picture q;
    CHECK(q.create(4, 4, MODE_INDEXED));
    const Effect* dp = fx_find("dithertopalette");
    CHECK(dp && dp->rgb_only());
    CHECK(!fx_apply(q, *dp, v, st, 0, 0, &dirty, err, sizeof(err)));
    /* A locked layer is refused. */
    q.cur()->locked = true;
    CHECK(!fx_apply(q, *inv, v, st, 0, 0, &dirty, err, sizeof(err)));
    q.cur()->locked = false;

    /* An external effect's run: the input sent and freed, output of
     * the same size comes back inside the selection only. */
    {
        Picture r;
        CHECK(r.create(4, 1, MODE_RGB));
        r.undo.begin("fill");
        for (int x = 0; x < 4; x++) {
            unsigned char* d = r.cur()->put(x, 0, &r.undo);
            d[0] = d[1] = d[2] = 10, d[3] = 255;
        }
        r.undo.end();
        Mask sm;
        sm.create(4, 1);
        sm.set(1, 0, 255);
        sm.set(3, 0, 255);
        FxRun run;
        CHECK(run.begin(r, &sm, Rect(), 0, true, false, err, sizeof(err)));
        run.in.free();
        FxImage o;
        CHECK(o.alloc(3, 1, 4));
        memset(o.px, 200, 12);
        CHECK(run.commit(r, o, false, FXA_TOP_LEFT, 0, "ext", &dirty, err, sizeof(err)));
        CHECK(r.cur()->at(0, 0)[0] == 10 && r.cur()->at(1, 0)[0] == 200);
        CHECK(r.cur()->at(2, 0)[0] == 10 && r.cur()->at(3, 0)[0] == 200);
    }

    /* External effect files. */
    ExtEffect e;
    CHECK(e.parse("# a comment\n"
                  "name: Oil Paint\n"
                  "command: magick pam:- -paint $RADIUS pam:-\n"
                  "anchor: centre\n"
                  "param: RADIUS int 1 10 3 Brush radius\n"
                  "param: SIGMA number 0 5 1.5 Sigma\n"
                  "param: SOFT toggle 1\n"
                  "param: KIND choice box|gauss 1 Kind\n"
                  "param: INK colour bg Ink\n",
                  err, sizeof(err)));
    CHECK(strcmp(e.title, "Oil Paint") == 0 && e.n == 5 && e.anchor() == FXA_CENTRE);
    CHECK(strcmp(e.param(0)->label, "Brush radius") == 0 && e.param(0)->def == 3);
    CHECK(strcmp(e.param(2)->label, "SOFT") == 0 && e.param(2)->def == 1);
    CHECK(e.param(3)->max == 1 && e.param(4)->def == FXC_BG);
    FxEnv env;
    fx_defaults(e, &env.values);
    env.pic_mode = MODE_RGB;
    env.fg = st.fg;
    env.bg.rgba[0] = 1, env.bg.rgba[1] = 2, env.bg.rgba[2] = 3, env.bg.rgba[3] = 128;
    char out[ExtEffect::k_env_max][ExtEffect::k_env_len];
    int k = e.environment(env, 16, 8, out);
    CHECK(k == 9);
    CHECK(strcmp(out[0], "RADIUS=3") == 0 && strcmp(out[1], "SIGMA=1.50") == 0);
    CHECK(strcmp(out[2], "SOFT=1") == 0 && strcmp(out[3], "KIND=gauss") == 0);
    CHECK(strcmp(out[4], "INK=#01020380") == 0 && strcmp(out[5], "TTRP_WIDTH=16") == 0);
    CHECK(strcmp(out[7], "TTRP_FG=#c8280a") == 0);
    CHECK(!e.parse("name: x\n", err, sizeof(err)));
    CHECK(!e.parse("name: x\ncommand: y\nparam: PATH int 0 1 0\n", err, sizeof(err)));
    CHECK(!e.parse("name: x\ncommand: y\nparam: A int 5 1 0\n", err, sizeof(err)));
    CHECK(!e.parse("name: x\ncommand: y\nparam: A slider 0 1 0\n", err, sizeof(err)));
    CHECK(!e.parse("name: x\ncommand: y\nwhat: z\n", err, sizeof(err)));
    CHECK(e.parse("name: x\ncommand: y\nneeds: /nonexistent/prog\n", err, sizeof(err)));
    CHECK(!e.available);
    CHECK(ext_have("sh"));

    /* PAM out and back. */
    FxImage im, back;
    CHECK(im.alloc(3, 2, 4));
    for (int i = 0; i < 24; i++)
        im.px[i] = (unsigned char)(i * 10);
    unsigned char* pam;
    size_t len;
    CHECK(pam_encode(im, &pam, &len));
    CHECK(ext_decode(pam, len, &back, err, sizeof(err)));
    CHECK(back.w == 3 && back.h == 2 && memcmp(back.px, im.px, 24) == 0);
    free(pam);
    CHECK(!ext_decode((const unsigned char*)"", 0, &back, err, sizeof(err)));

    /* The effects that come with ttrp all read (run from the tree). */
    const char* dirs[1] = { "data/ttrp/effects" };
    ttr::Vector<ExtEffect*> found;
    char errs[1000];
    ext_scan(dirs, 1, &found, errs, sizeof(errs));
    CHECK(errs[0] == 0);
    if (errs[0])
        printf("%s", errs);
    for (int i = 1; i < found.size(); i++)
        CHECK(strcmp(found[i - 1]->title, found[i]->title) <= 0);
    for (int i = 0; i < found.size(); i++)
        delete found[i];
}

int main(int argc, char** argv)
{
    test_effects();
    test_ttrp_file();
    test_erase();
    test_sprite_paint();
    test_cycle();
    test_mode();
    test_undo();
    test_blend();
    test_files();
    test_rgb_paint();
    for (int i = 1; i < argc; i++)
        run_script(argv[i]);
    printf("ttrp core: %d checks, %d failures (%d scripts)\n", g_checks, g_failures, argc - 1);
    return g_failures ? 1 : 0;
}
