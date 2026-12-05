/* ttrp's own files (ttrpfile.h). */
#include "ttrpfile.h"
#include "picture.h"

#include "../../ti/ti.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace ttrp {

namespace {

const int k_version = 1;
const size_t k_tile_px = (size_t)k_tile * k_tile;

/* A growing buffer, big-endian numbers, IFF chunks. */
struct Buf {
    unsigned char* d;
    size_t n, cap;
    bool failed;
    Buf() : d(0), n(0), cap(0), failed(false) {}
    void put(const void* p, size_t len)
    {
        if (failed)
            return;
        if (n + len > cap) {
            size_t nc = cap ? cap : 4096;
            while (nc < n + len)
                nc *= 2;
            unsigned char* nd = (unsigned char*)realloc(d, nc);
            if (!nd) {
                failed = true;
                return;
            }
            d = nd;
            cap = nc;
        }
        memcpy(d + n, p, len);
        n += len;
    }
    void u8(int v)
    {
        unsigned char b = (unsigned char)v;
        put(&b, 1);
    }
    void u16(int v)
    {
        unsigned char b[2] = { (unsigned char)(v >> 8), (unsigned char)v };
        put(b, 2);
    }
    void u32(unsigned long v)
    {
        unsigned char b[4] = { (unsigned char)(v >> 24), (unsigned char)(v >> 16),
                               (unsigned char)(v >> 8), (unsigned char)v };
        put(b, 4);
    }
    /* A chunk: its id and a length to fill in; returns where. */
    size_t begin(const char* id)
    {
        put(id, 4);
        u32(0);
        return n;
    }
    void end(size_t at)
    {
        if (failed)
            return;
        unsigned long len = (unsigned long)(n - at);
        d[at - 4] = (unsigned char)(len >> 24);
        d[at - 3] = (unsigned char)(len >> 16);
        d[at - 2] = (unsigned char)(len >> 8);
        d[at - 1] = (unsigned char)len;
        if (len & 1)
            u8(0);
    }
};

unsigned rd16(const unsigned char* p)
{
    return (unsigned)p[0] << 8 | p[1];
}

unsigned long rd32(const unsigned char* p)
{
    return (unsigned long)p[0] << 24 | (unsigned long)p[1] << 16 | (unsigned long)p[2] << 8 |
           p[3];
}

long rds32(const unsigned char* p)
{
    unsigned long v = rd32(p);
    return v & 0x80000000UL ? -(long)(0xffffffffUL - v) - 1 : (long)v;
}

void put_view(Buf& b, const FileView& v)
{
    size_t at = b.begin("VIEW");
    b.u32((unsigned long)v.num);
    b.u32((unsigned long)v.den);
    b.u32((unsigned long)v.ox);
    b.u32((unsigned long)v.oy);
    b.u32((unsigned long)v.mag_num);
    b.u32((unsigned long)v.mag_cx);
    b.u32((unsigned long)v.mag_cy);
    b.u32(v.placed ? 1 : 0);
    b.end(at);
    const FileSprite& s = v.sprite;
    if (!s.have)
        return;
    at = b.begin("SPRT");
    b.u8((s.on ? 1 : 0) | (s.dim ? 2 : 0) | (s.bounce ? 4 : 0) | (s.placed ? 8 : 0));
    b.u8(s.arrange);
    b.u8(s.onion);
    b.u8(s.fps);
    b.u16(s.col);
    b.u16(s.row);
    b.u32((unsigned long)s.from);
    b.u32((unsigned long)s.to);
    b.u32((unsigned long)s.num);
    b.u32((unsigned long)s.den);
    b.u32((unsigned long)s.ox);
    b.u32((unsigned long)s.oy);
    for (int i = 0; i < 9; i++) {
        b.u16(s.chosen_col[i] & 0xffff);
        b.u16(s.chosen_row[i] & 0xffff);
    }
    b.end(at);
}

bool put_body(Buf& b, const Picture& p, const FileView* view, bool colours, char* err,
              size_t errlen)
{
    size_t at = b.begin("THDR");
    b.u16(k_version);
    b.u32((unsigned long)p.width());
    b.u32((unsigned long)p.height());
    b.u8(p.mode() == MODE_RGB ? 1 : 0);
    b.u8(0);
    b.u16(p.aspect_x);
    b.u16(p.aspect_y);
    b.u16(p.nlayers());
    b.u16(p.current());
    b.end(at);
    if (colours) {
        const Colors& c = p.colors;
        at = b.begin("CMAP");
        for (int i = 0; i < c.pal.n; i++)
            b.put(c.pal.c[i], 4);
        b.end(at);
        for (int k = 0; k < c.nranges; k++) {
            const ti::Range& r = c.ranges[k];
            at = b.begin("CRNG");
            b.u16(0);
            b.u16(r.rate);
            b.u16((r.active ? 1 : 0) | (r.reverse ? 2 : 0));
            b.u8(r.low);
            b.u8(r.high);
            b.end(at);
        }
        if (p.grid.on()) {
            at = b.begin("GRID");
            b.u16(p.grid.w);
            b.u16(p.grid.h);
            b.u16(p.grid.x);
            b.u16(p.grid.y);
            b.u16(p.grid.gap_x);
            b.u16(p.grid.gap_y);
            b.end(at);
        }
    }
    if (view)
        put_view(b, *view);
    const size_t tile_bytes = k_tile_px * (size_t)p.bpp();
    for (int i = 0; i < p.nlayers(); i++) {
        const Layer* l = p.layer(i);
        at = b.begin("LAYR");
        b.u8((l->visible ? 1 : 0) | (l->locked ? 2 : 0) | (l->lock_alpha ? 4 : 0) |
             (l->screendoor ? 8 : 0));
        b.u8(l->opacity);
        b.u8(l->blend);
        size_t nl = strlen(l->name);
        if (nl > 63)
            nl = 63;
        b.u8((int)nl);
        b.put(l->name, nl);
        for (int t = 0; t < l->ntiles(); t++) {
            const Tile* tile = l->tile(t);
            if (!tile)
                continue;
            size_t zn = 0;
            unsigned char* z = ti::deflate(tile->px, tile_bytes, &zn);
            if (!z) {
                snprintf(err, errlen, "Out of memory.");
                return false;
            }
            b.u32((unsigned long)t);
            b.u32((unsigned long)zn);
            b.put(z, zn);
            free(z);
        }
        b.end(at);
    }
    if (b.failed) {
        snprintf(err, errlen, "Out of memory.");
        return false;
    }
    return true;
}

/* Reading: the chunks of one body (the file's, or SCRT's). */
struct Reader {
    Picture* pic;
    FileView* view;
    bool have_hdr;
    int layers;         /* LAYR chunks read */
    int current;
    bool ranges_set;
    char* err;
    size_t errlen;
};

bool fail(Reader& r, const char* what)
{
    snprintf(r.err, r.errlen, "This ttrp file is damaged (%s).", what);
    return false;
}

bool read_layer(Reader& r, const unsigned char* p, size_t n)
{
    Picture& pic = *r.pic;
    if (n < 4)
        return fail(r, "a layer");
    size_t nl = p[3];
    if (4 + nl > n)
        return fail(r, "a layer's name");
    Layer* l;
    char name[64];
    memcpy(name, p + 4, nl);
    name[nl] = 0;
    if (r.layers == 0) {
        l = pic.layer(0);
        memcpy(l->name, name, sizeof(name));
    } else {
        l = pic.add_layer(pic.nlayers(), name);
        if (!l) {
            snprintf(r.err, r.errlen, "Out of memory.");
            return false;
        }
    }
    r.layers++;
    l->visible = (p[0] & 1) != 0;
    l->locked = (p[0] & 2) != 0;
    l->lock_alpha = (p[0] & 4) != 0;
    l->screendoor = (p[0] & 8) != 0;
    l->opacity = p[1];
    l->blend = p[2] < BLEND_COUNT ? (int)p[2] : (int)BLEND_NORMAL;
    const size_t tile_bytes = k_tile_px * (size_t)pic.bpp();
    size_t at = 4 + nl;
    while (at < n) {
        if (n - at < 8)
            return fail(r, "a tile");
        unsigned long idx = rd32(p + at), zn = rd32(p + at + 4);
        at += 8;
        if (idx >= (unsigned long)l->ntiles() || zn > n - at)
            return fail(r, "a tile");
        Tile* t = tile_new(pic.bpp());
        if (!t) {
            snprintf(r.err, r.errlen, "Out of memory.");
            return false;
        }
        if (!ti::inflate(p + at, zn, t->px, tile_bytes)) {
            tile_unref(t);
            return fail(r, "a tile's pixels");
        }
        tile_unref(l->swap_tile((int)idx, t));
        at += zn;
    }
    return true;
}

bool read_chunks(Reader& r, const unsigned char* p, size_t n, Picture* scratch,
                 FileView* scratch_view, bool* has_scratch);

bool read_chunk(Reader& r, const char* id, const unsigned char* p, size_t n, Picture* scratch,
                FileView* scratch_view, bool* has_scratch)
{
    Picture& pic = *r.pic;
    if (!memcmp(id, "THDR", 4)) {
        if (n < 20 || r.have_hdr)
            return fail(r, "the header");
        if (rd16(p) > k_version) {
            snprintf(r.err, r.errlen, "The file is from a newer ttrp (version %u).", rd16(p));
            return false;
        }
        unsigned long w = rd32(p + 2), h = rd32(p + 6);
        if (w < 1 || h < 1 || w > (unsigned long)k_max_side || h > (unsigned long)k_max_side ||
            !pic.create((int)w, (int)h, p[10] ? MODE_RGB : MODE_INDEXED)) {
            snprintf(r.err, r.errlen, "The picture is too large (%lu x %lu).", w, h);
            return false;
        }
        pic.aspect_x = (int)rd16(p + 12);
        pic.aspect_y = (int)rd16(p + 14);
        r.current = (int)rd16(p + 18);
        r.have_hdr = true;
        return true;
    }
    if (!r.have_hdr)
        return true;    /* nothing before the header is ours */
    if (!memcmp(id, "CMAP", 4)) {
        int k = (int)(n / 4);
        if (k > 256)
            k = 256;
        pic.colors.pal.n = k;
        for (int i = 0; i < k; i++)
            memcpy(pic.colors.pal.c[i], p + i * 4, 4);
        if (!r.ranges_set)
            pic.colors.nranges = 0;
        return true;
    }
    if (!memcmp(id, "CRNG", 4)) {
        if (n < 8)
            return fail(r, "a range");
        if (!r.ranges_set) {
            pic.colors.nranges = 0;
            r.ranges_set = true;
        }
        if (pic.colors.nranges >= ti::k_max_ranges || p[6] > p[7])
            return true;
        ti::Range& g = pic.colors.ranges[pic.colors.nranges++];
        g = ti::Range();
        g.rate = (int)rd16(p + 2);
        g.active = (rd16(p + 4) & 1) != 0;
        g.reverse = (rd16(p + 4) & 2) != 0;
        g.low = p[6];
        g.high = p[7];
        return true;
    }
    if (!memcmp(id, "GRID", 4)) {
        if (n < 12)
            return fail(r, "the grid");
        pic.grid.w = (int)rd16(p);
        pic.grid.h = (int)rd16(p + 2);
        pic.grid.x = (int)rd16(p + 4);
        pic.grid.y = (int)rd16(p + 6);
        pic.grid.gap_x = (int)rd16(p + 8);
        pic.grid.gap_y = (int)rd16(p + 10);
        return true;
    }
    if (!memcmp(id, "VIEW", 4)) {
        if (n < 32 || !r.view)
            return true;
        FileView& v = *r.view;
        v.num = (int)rds32(p);
        v.den = (int)rds32(p + 4);
        v.ox = (int)rds32(p + 8);
        v.oy = (int)rds32(p + 12);
        v.mag_num = (int)rds32(p + 16);
        v.mag_cx = (int)rds32(p + 20);
        v.mag_cy = (int)rds32(p + 24);
        v.placed = rd32(p + 28) != 0;
        v.have = v.num >= 1 && v.den >= 1 && v.num <= 256 && v.den <= 256;
        return true;
    }
    if (!memcmp(id, "SPRT", 4)) {
        if (n < 32 + 9 * 4 || !r.view)
            return true;
        FileSprite& s = r.view->sprite;
        s.on = (p[0] & 1) != 0;
        s.dim = (p[0] & 2) != 0;
        s.bounce = (p[0] & 4) != 0;
        s.placed = (p[0] & 8) != 0;
        s.arrange = p[1] < 3 ? p[1] : 0;
        s.onion = p[2] <= 8 ? p[2] : 0;
        s.fps = p[3] >= 1 && p[3] <= 60 ? p[3] : 8;
        s.col = (int)rd16(p + 4);
        s.row = (int)rd16(p + 6);
        s.from = (int)rds32(p + 8);
        s.to = (int)rds32(p + 12);
        s.num = (int)rds32(p + 16);
        s.den = (int)rds32(p + 20);
        s.ox = (int)rds32(p + 24);
        s.oy = (int)rds32(p + 28);
        if (s.num < 1 || s.den < 1 || s.num > 256 || s.den > 256)
            s.num = s.den = 1, s.placed = false;
        for (int i = 0; i < 9; i++) {
            int c = (int)rd16(p + 32 + i * 4), w = (int)rd16(p + 34 + i * 4);
            if (c >= 0x8000)
                c -= 0x10000;
            if (w >= 0x8000)
                w -= 0x10000;
            s.chosen_col[i] = c >= 0 && w >= 0 ? c : -1;
            s.chosen_row[i] = c >= 0 && w >= 0 ? w : -1;
        }
        s.have = true;
        return true;
    }
    if (!memcmp(id, "LAYR", 4))
        return read_layer(r, p, n);
    if (!memcmp(id, "SCRT", 4) && scratch) {
        Reader s;
        s.pic = scratch;
        s.view = scratch_view;
        s.have_hdr = false;
        s.layers = 0;
        s.current = 0;
        s.ranges_set = false;
        s.err = r.err;
        s.errlen = r.errlen;
        if (!read_chunks(s, p, n, 0, 0, 0))
            return false;
        if (s.have_hdr) {
            if (scratch->width() != pic.width() || scratch->height() != pic.height() ||
                scratch->mode() != pic.mode())
                return fail(r, "the scratch page");
            if (s.current >= 0 && s.current < scratch->nlayers())
                scratch->set_current_raw(s.current);
            *has_scratch = true;
        }
        return true;
    }
    return true;
}

bool read_chunks(Reader& r, const unsigned char* p, size_t n, Picture* scratch,
                 FileView* scratch_view, bool* has_scratch)
{
    size_t at = 0;
    while (n - at >= 8) {
        char id[4];
        memcpy(id, p + at, 4);
        unsigned long len = rd32(p + at + 4);
        at += 8;
        if (len > n - at)
            return fail(r, "a chunk's length");
        if (!read_chunk(r, id, p + at, len, scratch, scratch_view, has_scratch))
            return false;
        at += len + (len & 1);
        if (at > n)
            break;
    }
    return true;
}

} /* namespace */

bool is_ttrp(const unsigned char* data, size_t len)
{
    return len >= 12 && !memcmp(data, "FORM", 4) && !memcmp(data + 8, "TTRP", 4);
}

bool save_ttrp(const Picture& pic, const FileView* view, const Picture* scratch,
               const FileView* scratch_view, unsigned char** out, size_t* len, char* err,
               size_t errlen)
{
    *out = 0;
    *len = 0;
    Buf b;
    size_t form = b.begin("FORM");
    b.put("TTRP", 4);
    bool ok = put_body(b, pic, view, true, err, errlen);
    if (ok && scratch) {
        size_t at = b.begin("SCRT");
        ok = put_body(b, *scratch, scratch_view, false, err, errlen);
        b.end(at);
    }
    b.end(form);
    if (!ok || b.failed) {
        if (ok)
            snprintf(err, errlen, "Out of memory.");
        free(b.d);
        return false;
    }
    *out = b.d;
    *len = b.n;
    return true;
}

bool load_ttrp(const unsigned char* data, size_t len, Picture* pic, FileView* view,
               Picture* scratch, FileView* scratch_view, bool* has_scratch, char* err,
               size_t errlen)
{
    bool dummy = false;
    if (!has_scratch)
        has_scratch = &dummy;
    *has_scratch = false;
    if (!is_ttrp(data, len)) {
        snprintf(err, errlen, "This is not a ttrp file.");
        return false;
    }
    unsigned long flen = rd32(data + 4);
    size_t n = flen < len - 8 ? (size_t)flen : len - 8;
    Reader r;
    r.pic = pic;
    r.view = view;
    r.have_hdr = false;
    r.layers = 0;
    r.current = 0;
    r.ranges_set = false;
    r.err = err;
    r.errlen = errlen;
    if (!read_chunks(r, data + 12, n - 4, scratch, scratch_view, has_scratch))
        return false;
    if (!r.have_hdr) {
        snprintf(err, errlen, "This ttrp file has no header.");
        return false;
    }
    if (r.current >= 0 && r.current < pic->nlayers())
        pic->set_current_raw(r.current);
    if (*has_scratch)
        scratch->colors = pic->colors;
    pic->undo.clear();
    if (scratch)
        scratch->undo.clear();
    return true;
}

} /* namespace ttrp */
