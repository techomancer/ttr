/*
 * Paletted pictures (ti.h): Indexed, decode_picture(), and
 * exact_palette() for writing RGBA to the formats that hold only
 * palettes.
 */
#include "internal.h"

#include <stdlib.h>
#include <string.h>

namespace ti {

using namespace internal;

Indexed::Indexed() : w(0), h(0), px(0), nranges(0) {}

Indexed::~Indexed()
{
    free(px);
}

bool Indexed::alloc(int nw, int nh)
{
    free(px);
    px = 0;
    w = h = 0;
    if (nw <= 0 || nh <= 0 || (double)nw * (double)nh > (double)k_max_pixels)
        return false;
    px = (unsigned char*)calloc((size_t)nw * (size_t)nh, 1);
    if (!px)
        return false;
    w = nw;
    h = nh;
    return true;
}

void Indexed::clear()
{
    free(px);
    px = 0;
    w = h = 0;
    pal = Palette();
    nranges = 0;
}

void Indexed::take(Indexed& o)
{
    if (&o == this)
        return;
    clear();
    w = o.w;
    h = o.h;
    px = o.px;
    pal = o.pal;
    nranges = o.nranges;
    for (int i = 0; i < o.nranges; i++)
        ranges[i] = o.ranges[i];
    o.px = 0;
    o.clear();
}

bool Indexed::to_rgba(Image* out) const
{
    if (empty() || !out->alloc(w, h))
        return false;
    size_t n = (size_t)w * (size_t)h;
    const unsigned char* s = px;
    unsigned char* d = out->rgba;
    for (size_t i = 0; i < n; i++, d += 4) {
        int v = *s++;
        if (v < pal.n)
            memcpy(d, pal.c[v], 4);
        else
            d[0] = d[1] = d[2] = 0, d[3] = 255;
    }
    return true;
}

bool exact_palette(const Image& im, Indexed* out)
{
    out->clear();
    if (im.empty())
        return false;
    /* An open hash of the colours seen, keyed by RGBA (transparent ones
     * all as 0). 512 slots for at most 257 colours. */
    unsigned long key[512];
    int slot[512];
    for (int i = 0; i < 512; i++)
        slot[i] = -1;
    Palette pal;
    if (!out->alloc(im.w, im.h))
        return false;
    for (int y = 0; y < im.h; y++) {
        const unsigned char* p = im.row(y);
        unsigned char* o = out->row(y);
        for (int x = 0; x < im.w; x++, p += 4) {
            unsigned long k = p[3] ? ((unsigned long)p[0] << 24) | ((unsigned long)p[1] << 16) |
                                         ((unsigned long)p[2] << 8) | p[3]
                                   : 0;
            unsigned h = (unsigned)((k * 2654435761UL) >> 7) & 511;
            while (slot[h] >= 0 && key[h] != k)
                h = (h + 1) & 511;
            if (slot[h] < 0) {
                if (pal.n == 256) {
                    out->clear();
                    return false;
                }
                key[h] = k;
                slot[h] = pal.n;
                pal.c[pal.n][0] = (unsigned char)(k >> 24);
                pal.c[pal.n][1] = (unsigned char)(k >> 16);
                pal.c[pal.n][2] = (unsigned char)(k >> 8);
                pal.c[pal.n][3] = (unsigned char)k;
                pal.n++;
            }
            o[x] = (unsigned char)slot[h];
        }
    }
    out->pal = pal;
    return true;
}

bool decode_picture(const unsigned char* d, size_t n, Picture* out, Info* info, char* err,
                    size_t errlen, const DecodeOptions& opt)
{
    out->clear();
    Format f = sniff(d, n);
    bool own = false;
    switch (f) {
    case FMT_GIF:
    case FMT_ILBM:
    case FMT_PCX:
        own = true;
        break;
    case FMT_BMP:
        own = bmp_paletted(d, n);
        break;
    case FMT_PNG:
    case FMT_TIFF:
    case FMT_XPM:
        own = (f == FMT_XPM || system_has(f)) && opt.backend != BACKEND_BUILTIN;
        break;
    default:
        break;
    }
    if (!own || opt.raw)
        return decode(d, n, &out->rgba, info, err, errlen, opt);

    Info dummy;
    if (!info)
        info = &dummy;
    *info = Info();
    if (err && errlen)
        err[0] = 0;
    Ctx c;
    c.d = d;
    c.n = n;
    c.out = &out->rgba;
    c.idx = &out->idx;
    c.info = info;
    c.err = err;
    c.errlen = errlen;
    c.reduce_to = 0;
    info->format = f;
    info->decoder = f == FMT_PNG || f == FMT_TIFF ? decoder_name(f, BACKEND_SYSTEM) : "ti";
    bool ok;
    switch (f) {
    case FMT_GIF: ok = gif_decode(c); break;
    case FMT_ILBM: ok = ilbm_decode(c); break;
    case FMT_PCX: ok = pcx_decode(c); break;
    case FMT_BMP: ok = bmp_decode(c); break;
    case FMT_PNG: ok = png_system(c); break;
    case FMT_TIFF: ok = tiff_system(c); break;
    default: ok = xpm_decode(c); break;
    }
    if (!ok) {
        out->clear();
        if (err && errlen && !err[0])
            fail(c, "The %s file is damaged.", format_name(f));
        return false;
    }
    Info h;
    if (probe(d, n, &h)) {
        info->bits = h.bits;
        info->colors = h.colors;
    }
    return true;
}

} /* namespace ti */
