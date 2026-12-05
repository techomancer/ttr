/* Pictures (picture.h): layers, compositing, files. */
#include "picture.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace ttrp {

int Colors::range_of(int i) const
{
    for (int k = 0; k < nranges; k++)
        if (i >= ranges[k].low && i <= ranges[k].high)
            return k;
    return -1;
}

bool Colors::cycle_steps(double secs, int* steps) const
{
    bool any = false;
    for (int k = 0; k < ti::k_max_ranges; k++) {
        steps[k] = 0;
        if (k >= nranges)
            continue;
        const ti::Range& r = ranges[k];
        int len = r.high - r.low + 1;
        if (!r.active || r.rate <= 0 || len < 2)
            continue;
        any = true;
        /* 16384 is 60 steps a second. */
        double n = secs * r.rate * 60.0 / 16384.0;
        steps[k] = (int)fmod(floor(n), (double)len);
    }
    return any;
}

void Colors::cycled(const int* steps, Colors* out) const
{
    *out = *this;
    for (int k = 0; k < nranges; k++) {
        const ti::Range& r = ranges[k];
        int len = r.high - r.low + 1;
        int s = steps[k] % len;
        if (!r.active || len < 2 || s == 0 || r.low < 0 || r.high > 255)
            continue;
        if (r.reverse)
            s = len - s;
        unsigned char t[256][4];
        memcpy(t, out->pal.c[r.low], (size_t)len * 4);
        for (int i = 0; i < len; i++)
            memcpy(out->pal.c[r.low + (i + s) % len], t[i], 4);
    }
}

bool same_colors(const Colors& a, const Colors& b)
{
    if (a.pal.n != b.pal.n || memcmp(a.pal.c, b.pal.c, sizeof(a.pal.c)) != 0 ||
        a.nranges != b.nranges)
        return false;
    for (int k = 0; k < a.nranges; k++) {
        const ti::Range &x = a.ranges[k], &y = b.ranges[k];
        if (x.low != y.low || x.high != y.high || x.rate != y.rate || x.active != y.active ||
            x.reverse != y.reverse)
            return false;
    }
    return true;
}

bool Grid::cell_at(int px, int py, int* col, int* row) const
{
    if (!on() || px < x || py < y)
        return false;
    int sx = w + gap_x, sy = h + gap_y;
    int c = (px - x) / sx, r = (py - y) / sy;
    if ((px - x) % sx >= w || (py - y) % sy >= h)
        return false;
    *col = c;
    *row = r;
    return true;
}

Rect Grid::cell(int col, int row) const
{
    return Rect(x + col * (w + gap_x), y + row * (h + gap_y), w, h);
}

int Grid::cols(int pw) const
{
    if (!on() || pw < x + w)
        return 0;
    return (pw - x - w) / (w + gap_x) + 1;
}

int Grid::rows(int ph) const
{
    if (!on() || ph < y + h)
        return 0;
    return (ph - y - h) / (h + gap_y) + 1;
}

void Grid::format(char* buf) const
{
    sprintf(buf, "%dx%d+%d+%d gap %dx%d", w, h, x, y, gap_x, gap_y);
}

bool Grid::parse(const char* s)
{
    int v[6];
    if (sscanf(s, "%dx%d+%d+%d gap %dx%d", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5]) != 6)
        return false;
    for (int i = 0; i < 6; i++)
        if (v[i] < 0 || v[i] > 65535)
            return false;
    if (v[0] < 1 || v[1] < 1)
        return false;
    w = v[0], h = v[1], x = v[2], y = v[3], gap_x = v[4], gap_y = v[5];
    return true;
}

void default_colors(Colors* c)
{
    ti::Palette& p = c->pal;
    p.n = 256;
    for (int i = 0; i < 16; i++) {
        p.c[i][0] = p.c[i][1] = p.c[i][2] = (unsigned char)(i * 17);
        p.c[i][3] = 255;
    }
    /* 15 hues, 24 degrees apart; each from near black through the full
     * colour to near white. */
    for (int h = 0; h < 15; h++) {
        double hue = h * 24.0 / 60.0;
        int sector = (int)hue;
        double f = hue - sector;
        double rgb[3];
        double q = 1 - f, t = f;
        switch (sector) {
        case 0: rgb[0] = 1; rgb[1] = t; rgb[2] = 0; break;
        case 1: rgb[0] = q; rgb[1] = 1; rgb[2] = 0; break;
        case 2: rgb[0] = 0; rgb[1] = 1; rgb[2] = t; break;
        case 3: rgb[0] = 0; rgb[1] = q; rgb[2] = 1; break;
        case 4: rgb[0] = t; rgb[1] = 0; rgb[2] = 1; break;
        default: rgb[0] = 1; rgb[1] = 0; rgb[2] = q; break;
        }
        for (int s = 0; s < 16; s++) {
            int i = 16 + h * 16 + s;
            for (int k = 0; k < 3; k++) {
                double v;
                if (s < 10)
                    v = rgb[k] * (s + 1) / 10.0;                    /* dark to full */
                else
                    v = rgb[k] + (1 - rgb[k]) * (s - 9) / 7.0;      /* full to light */
                int iv = (int)(v * 255 + 0.5);
                p.c[i][k] = (unsigned char)(iv > 255 ? 255 : iv);
            }
            p.c[i][3] = 255;
        }
    }
    c->nranges = 16;
    for (int k = 0; k < 16; k++) {
        c->ranges[k] = ti::Range();
        c->ranges[k].low = k * 16;
        c->ranges[k].high = k * 16 + 15;
        c->ranges[k].rate = 4096;
    }
}

int screendoor_threshold(int x, int y)
{
    static const unsigned char k_bayer[4][4] = {
        { 0, 8, 2, 10 }, { 12, 4, 14, 6 }, { 3, 11, 1, 9 }, { 15, 7, 13, 5 }
    };
    return k_bayer[y & 3][x & 3] * 16 + 8;
}

const char* blend_name(int b)
{
    static const char* const names[BLEND_COUNT] = { "normal", "multiply", "screen", "overlay",
                                                    "add", "lighten", "darken" };
    return b >= 0 && b < BLEND_COUNT ? names[b] : "normal";
}

int blend_of(const char* name)
{
    for (int b = 0; b < BLEND_COUNT; b++)
        if (strcmp(name, blend_name(b)) == 0)
            return b;
    return -1;
}

Picture::Picture() : aspect_x(0), aspect_y(0), w_(0), h_(0), mode_(MODE_RGB), current_(0)
{
    undo.attach(this);
}

Picture::~Picture()
{
    release();
}

void Picture::release()
{
    undo.clear();
    for (int i = 0; i < layers_.size(); i++)
        layers_[i]->unref();
    layers_.clear();
    current_ = 0;
}

bool Picture::create(int w, int h, Mode m)
{
    release();
    if (w <= 0 || h <= 0 || w > k_max_side || h > k_max_side ||
        (double)w * h > (double)ti::k_max_pixels)
        return false;
    w_ = w;
    h_ = h;
    mode_ = m;
    colors = Colors();
    default_colors(&colors);
    grid = Grid();
    aspect_x = aspect_y = 0;
    Layer* l = new Layer;
    if (!l->create(w, h, m)) {
        l->unref();
        return false;
    }
    strcpy(l->name, "Background");
    layers_.push_back(l);
    current_ = 0;
    return true;
}

bool Picture::load(ti::Picture& p, const ti::Info& info, char* err, size_t errlen)
{
    int w = p.indexed() ? p.idx.w : p.rgba.w, h = p.indexed() ? p.idx.h : p.rgba.h;
    if (!create(w, h, p.indexed() ? MODE_INDEXED : MODE_RGB)) {
        snprintf(err, errlen, "The picture is too large (%d x %d).", w, h);
        return false;
    }
    aspect_x = info.aspect_x;
    aspect_y = info.aspect_y;
    Layer* l = layers_[0];
    if (p.indexed()) {
        colors.pal = p.idx.pal;
        colors.nranges = p.idx.nranges;
        for (int i = 0; i < p.idx.nranges; i++)
            colors.ranges[i] = p.idx.ranges[i];
        for (int y = 0; y < h; y++) {
            const unsigned char* s = p.idx.row(y);
            for (int x = 0; x < w; x++) {
                int v = s[x];
                if (v < colors.pal.n && colors.pal.c[v][3] == 0)
                    continue;           /* clear */
                unsigned char* d = l->put(x, y, 0);
                if (!d) {
                    snprintf(err, errlen, "Out of memory.");
                    return false;
                }
                d[0] = (unsigned char)v;
                d[1] = 255;
            }
        }
    } else {
        for (int y = 0; y < h; y++) {
            const unsigned char* s = p.rgba.row(y);
            for (int x = 0; x < w; x++, s += 4) {
                if (!s[3])
                    continue;
                unsigned char* d = l->put(x, y, 0);
                if (!d) {
                    snprintf(err, errlen, "Out of memory.");
                    return false;
                }
                memcpy(d, s, 4);
            }
        }
    }
    p.clear();
    return true;
}

bool Picture::flatten(ti::Picture* out, char* warn, size_t warnlen) const
{
    out->clear();
    if (warn && warnlen)
        warn[0] = 0;
    if (mode_ == MODE_RGB) {
        if (!out->rgba.alloc(w_, h_))
            return false;
        composite(bounds(), out->rgba.rgba, w_ * 4);
        return true;
    }
    unsigned char* row = (unsigned char*)malloc((size_t)w_ * 2);
    if (!row || !out->idx.alloc(w_, h_)) {
        free(row);
        return false;
    }
    out->idx.pal = colors.pal;
    out->idx.nranges = colors.nranges;
    for (int i = 0; i < colors.nranges; i++)
        out->idx.ranges[i] = colors.ranges[i];
    int clear = -2;     /* -2: not looked for yet */
    for (int y = 0; y < h_; y++) {
        composite_index(Rect(0, y, w_, 1), row, w_ * 2);
        unsigned char* o = out->idx.row(y);
        for (int x = 0; x < w_; x++) {
            if (row[x * 2 + 1]) {
                o[x] = row[x * 2];
                continue;
            }
            if (clear == -2) {
                clear = -1;
                ti::Palette& p = out->idx.pal;
                for (int i = 0; i < p.n && clear < 0; i++)
                    if (p.c[i][3] == 0)
                        clear = i;
                if (clear < 0 && p.n < 256) {
                    clear = p.n++;
                    memset(p.c[clear], 0, 4);
                }
                if (clear < 0) {
                    clear = 0;
                    if (warn && warnlen)
                        snprintf(warn, warnlen,
                                 "The palette is full, so the clear pixels are colour 0.");
                }
            }
            o[x] = (unsigned char)clear;
        }
    }
    free(row);
    return true;
}

void Picture::set_current(int i)
{
    if (i < 0 || i >= layers_.size() || i == current_)
        return;
    undo.save_layers();
    current_ = i;
}

Layer* Picture::add_layer(int at, const char* name)
{
    Layer* l = new Layer;
    if (!l->create(w_, h_, mode_)) {
        l->unref();
        return 0;
    }
    snprintf(l->name, sizeof(l->name), "%s", name ? name : "Layer");
    undo.save_layers();
    if (at < 0 || at > layers_.size())
        at = layers_.size();
    layers_.push_back(l);
    for (int i = layers_.size() - 1; i > at; i--)
        layers_[i] = layers_[i - 1];
    layers_[at] = l;
    current_ = at;
    return l;
}

Layer* Picture::duplicate_layer(int i)
{
    if (i < 0 || i >= layers_.size())
        return 0;
    Layer* s = layers_[i];
    char name[64];
    snprintf(name, sizeof(name), "%.56s copy", s->name);
    Layer* l = add_layer(i + 1, name);
    if (!l)
        return 0;
    for (int k = 0; k < s->ntiles(); k++) {
        Tile* t = s->tile(k);
        tile_ref(t);
        tile_unref(l->swap_tile(k, t));
    }
    l->visible = s->visible;
    l->lock_alpha = s->lock_alpha;
    l->opacity = s->opacity;
    l->blend = s->blend;
    l->screendoor = s->screendoor;
    return l;
}

bool Picture::delete_layer(int i)
{
    if (layers_.size() < 2 || i < 0 || i >= layers_.size())
        return false;
    undo.save_layers();
    layers_[i]->unref();
    layers_.remove_at(i);
    if (current_ >= layers_.size() || current_ > i)
        current_--;
    if (current_ < 0)
        current_ = 0;
    return true;
}

void Picture::move_layer(int from, int to)
{
    int n = layers_.size();
    if (from < 0 || from >= n || to < 0 || to >= n || from == to)
        return;
    undo.save_layers();
    Layer* l = layers_[from];
    if (from < to)
        for (int i = from; i < to; i++)
            layers_[i] = layers_[i + 1];
    else
        for (int i = from; i > to; i--)
            layers_[i] = layers_[i - 1];
    layers_[to] = l;
    if (current_ == from)
        current_ = to;
    else if (from < current_ && to >= current_)
        current_--;
    else if (from > current_ && to <= current_)
        current_++;
}

namespace {

unsigned char clamp255(int v)
{
    return (unsigned char)(v < 0 ? 0 : v > 255 ? 255 : v);
}

/* The blend mode's colour from backdrop b and source s (0 to 255). */
int blend_channel(int mode, int b, int s)
{
    switch (mode) {
    case BLEND_MULTIPLY: return (b * s + 127) / 255;
    case BLEND_SCREEN: return b + s - (b * s + 127) / 255;
    case BLEND_OVERLAY:
        return b < 128 ? (2 * b * s + 127) / 255 : 255 - (2 * (255 - b) * (255 - s) + 127) / 255;
    case BLEND_ADD: return b + s > 255 ? 255 : b + s;
    case BLEND_LIGHTEN: return b > s ? b : s;
    case BLEND_DARKEN: return b < s ? b : s;
    default: return s;
    }
}

/* Source pixel s (RGBA) of layer l at x, y over d (RGBA), in place. */
void over(unsigned char* d, const unsigned char* s, const Layer* l, int x, int y)
{
    int a = s[3];
    if (!a)
        return;
    if (l->screendoor) {
        if (l->opacity <= screendoor_threshold(x, y))
            return;
    } else if (l->opacity < 255) {
        a = (a * l->opacity + 127) / 255;
        if (!a)
            return;
    }
    int ab = d[3];
    int c[3];
    for (int k = 0; k < 3; k++) {
        int cs = s[k];
        if (l->blend != BLEND_NORMAL && ab) {
            /* W3C compositing: the blended colour where the backdrop is. */
            int bl = blend_channel(l->blend, d[k], cs);
            cs = (cs * (255 - ab) + bl * ab + 127) / 255;
        }
        c[k] = cs;
    }
    if (a == 255 || ab == 0) {
        d[0] = (unsigned char)c[0];
        d[1] = (unsigned char)c[1];
        d[2] = (unsigned char)c[2];
        d[3] = (unsigned char)a;
        return;
    }
    /* Source over, straight alpha: ao = a + ab (1 - a). */
    int ao = a * 255 + ab * (255 - a);              /* scaled by 255 */
    if (!ao)
        return;
    for (int k = 0; k < 3; k++) {
        int v = (c[k] * a * 255 + d[k] * ab * (255 - a) + ao / 2) / ao;
        d[k] = clamp255(v);
    }
    d[3] = (unsigned char)((ao + 127) / 255);
}

} /* namespace */

void Picture::composite(const Rect& rr, unsigned char* out, int stride) const
{
    Rect r = rr;
    r.clip(bounds());
    if (r.empty())
        return;
    if (mode_ == MODE_INDEXED) {
        unsigned char* row = (unsigned char*)malloc((size_t)r.w * 2);
        if (!row)
            return;
        for (int y = 0; y < r.h; y++) {
            composite_index(Rect(r.x, r.y + y, r.w, 1), row, r.w * 2);
            unsigned char* o = out + (size_t)y * stride;
            for (int x = 0; x < r.w; x++, o += 4) {
                int v = row[x * 2];
                if (!row[x * 2 + 1] || v >= colors.pal.n) {
                    o[0] = o[1] = o[2] = o[3] = 0;
                } else {
                    memcpy(o, colors.pal.c[v], 4);
                }
            }
        }
        free(row);
        return;
    }
    for (int y = 0; y < r.h; y++) {
        unsigned char* o = out + (size_t)y * stride;
        int py = r.y + y;
        memset(o, 0, (size_t)r.w * 4);
        bool first = true;
        for (int i = 0; i < layers_.size(); i++) {
            const Layer* l = layers_[i];
            if (!l->visible || l->opacity == 0)
                continue;
            /* Over nothing a plain layer is itself. */
            bool copy = first && l->opacity == 255 && !l->screendoor;
            first = false;
            for (int x = r.x; x < r.x + r.w;) {
                int n;
                const unsigned char* s = l->span(x, py, r.x + r.w - x, &n);
                if (s) {
                    unsigned char* d = o + (x - r.x) * 4;
                    if (copy) {
                        for (int k = 0; k < n; k++, s += 4, d += 4)
                            if (s[3])
                                memcpy(d, s, 4);
                    } else {
                        for (int k = 0; k < n; k++, s += 4, d += 4)
                            over(d, s, l, x + k, py);
                    }
                }
                x += n;
            }
        }
    }
}

void Picture::composite_index(const Rect& rr, unsigned char* out, int stride) const
{
    Rect r = rr;
    r.clip(bounds());
    /* Bottom up, each layer's set pixels over what is below. */
    for (int y = 0; y < r.h; y++) {
        unsigned char* o = out + (size_t)y * stride;
        int py = r.y + y;
        memset(o, 0, (size_t)r.w * 2);
        for (int i = 0; i < layers_.size(); i++) {
            const Layer* l = layers_[i];
            if (!l->visible || l->opacity == 0)
                continue;
            /* Indexed layers have no partial opacity but the screen
             * door's. */
            bool door = l->opacity < 255;
            for (int x = r.x; x < r.x + r.w;) {
                int n;
                const unsigned char* s = l->span(x, py, r.x + r.w - x, &n);
                if (s) {
                    unsigned char* d = o + (x - r.x) * 2;
                    for (int k = 0; k < n; k++, s += 2, d += 2) {
                        if (!s[1] || (door && l->opacity <= screendoor_threshold(x + k, py)))
                            continue;
                        d[0] = s[0];
                        d[1] = 255;
                    }
                }
                x += n;
            }
        }
    }
}

void Picture::composite_pixel(int x, int y, unsigned char* px) const
{
    if (mode_ == MODE_INDEXED)
        composite_index(Rect(x, y, 1, 1), px, 2);
    else
        composite(Rect(x, y, 1, 1), px, 4);
}

bool Picture::merge_down(int i)
{
    if (i <= 0 || i >= layers_.size())
        return false;
    Layer* top = layers_[i];
    Layer* bot = layers_[i - 1];
    undo.save_layers();
    /* The upper layer's pixels, with its opacity and blend, over the
     * lower one's; the lower one keeps its own settings. */
    for (int y = 0; y < h_; y++)
        for (int x = 0; x < w_; x++) {
            const unsigned char* s = top->at(x, y);
            if (!s[bpp() - 1] || !top->visible)
                continue;
            if (mode_ == MODE_INDEXED) {
                if (top->opacity < 255 && top->opacity <= screendoor_threshold(x, y))
                    continue;
                unsigned char* d = bot->put(x, y, &undo);
                if (d) {
                    d[0] = s[0];
                    d[1] = 255;
                }
            } else {
                unsigned char tmp[4];
                memcpy(tmp, bot->at(x, y), 4);
                over(tmp, s, top, x, y);
                if (memcmp(tmp, bot->at(x, y), 4) != 0) {
                    unsigned char* d = bot->put(x, y, &undo);
                    if (d)
                        memcpy(d, tmp, 4);
                }
            }
        }
    top->ref();
    delete_layer(i);
    top->unref();
    current_ = i - 1;
    return true;
}

bool Picture::quantize(int n, ti::Palette* out, bool* exact) const
{
    ti::Quantizer q;
    if (mode_ != MODE_RGB || !q.init())
        return false;
    for (int k = 0; k < layers_.size(); k++) {
        const Layer* l = layers_[k];
        for (int t = 0; t < l->ntiles(); t++) {
            const Tile* tile = l->tile(t);
            if (!tile)
                continue;
            Rect r = l->tile_rect(t);
            for (int y = 0; y < r.h; y++) {
                const unsigned char* p = tile->px + (size_t)y * k_tile * 4;
                for (int x = 0; x < r.w; x++, p += 4)
                    if (p[3] >= 128)
                        q.add(p[0], p[1], p[2], 1);
            }
        }
    }
    q.build(n, out);
    *exact = q.exact();
    return true;
}

bool Picture::change_mode(Mode m, const Colors& c, int dither)
{
    if (m == mode_) {
        undo.save_colors();
        colors = c;
        return true;
    }
    ttr::Vector<Layer*> made;
    ti::Remapper rm;
    unsigned char* rgba = (unsigned char*)malloc((size_t)w_ * 6);
    bool ok = rgba != 0 && (m == MODE_RGB || rm.init(c.pal, dither, w_));
    unsigned char* idx = rgba ? rgba + (size_t)w_ * 4 : 0;
    unsigned char* cov = idx ? idx + w_ : 0;
    for (int k = 0; ok && k < layers_.size(); k++) {
        const Layer* from = layers_[k];
        Layer* l = new Layer;
        if (!l->create(w_, h_, m)) {
            l->unref();
            ok = false;
            break;
        }
        memcpy(l->name, from->name, sizeof(l->name));
        l->visible = from->visible;
        l->locked = from->locked;
        l->lock_alpha = from->lock_alpha;
        l->opacity = from->opacity;
        l->blend = from->blend;
        l->screendoor = from->screendoor;
        made.push_back(l);
        for (int y = 0; ok && y < h_; y++) {
            if (m == MODE_RGB) {
                for (int x = 0; x < w_; x++) {
                    const unsigned char* s = from->at(x, y);
                    if (!s[1])
                        continue;
                    unsigned char* d = l->put(x, y, 0);
                    if (!d) {
                        ok = false;
                        break;
                    }
                    memcpy(d, colors.pal.c[s[0]], 4);
                }
                continue;
            }
            for (int x = 0; x < w_; x++)
                memcpy(rgba + x * 4, from->at(x, y), 4);
            rm.row(rgba, y, idx, cov);
            for (int x = 0; x < w_; x++) {
                if (!cov[x])
                    continue;
                unsigned char* d = l->put(x, y, 0);
                if (!d) {
                    ok = false;
                    break;
                }
                d[0] = idx[x];
                d[1] = 255;
            }
        }
    }
    free(rgba);
    if (!ok) {
        for (int k = 0; k < made.size(); k++)
            made[k]->unref();
        return false;
    }
    undo.save_colors();
    undo.save_layers();
    for (int k = 0; k < layers_.size(); k++) {
        layers_[k]->unref();
        layers_[k] = made[k];
    }
    mode_ = m;
    colors = c;
    return true;
}

bool Picture::flatten_layers()
{
    if (layers_.size() < 2)
        return false;
    /* Hidden layers go; the rest merge downwards in order. */
    for (int i = layers_.size() - 1; i >= 0 && layers_.size() > 1; i--)
        if (!layers_[i]->visible)
            delete_layer(i);
    while (layers_.size() > 1)
        merge_down(layers_.size() - 1);
    return true;
}

} /* namespace ttrp */
