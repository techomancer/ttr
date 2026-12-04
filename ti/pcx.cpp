/*
 * PCX, ZSoft's format of PC Paintbrush and Deluxe Paint II on DOS. ti
 * reads 1, 2, 4 and 8 bits a pixel in 1 to 4 planes as palette indices
 * (the VGA palette at the end, or the header's 16 colours, or EGA's
 * when the header has none), and 24 and 32-bit files (3 or 4 planes of
 * 8 bits) as RGBA. It writes 8-bit indexed files with the VGA palette,
 * and 24-bit ones.
 */
#include "internal.h"

#include <stdlib.h>
#include <string.h>

namespace ti {
namespace internal {

namespace {

unsigned le16(const unsigned char* p)
{
    return (unsigned)p[0] | ((unsigned)p[1] << 8);
}

const unsigned char k_ega[16][3] = {
    { 0, 0, 0 },       { 0, 0, 170 },     { 0, 170, 0 },     { 0, 170, 170 },
    { 170, 0, 0 },     { 170, 0, 170 },   { 170, 85, 0 },    { 170, 170, 170 },
    { 85, 85, 85 },    { 85, 85, 255 },   { 85, 255, 85 },   { 85, 255, 255 },
    { 255, 85, 85 },   { 255, 85, 255 },  { 255, 255, 85 },  { 255, 255, 255 },
};

} /* namespace */

bool pcx_decode(Ctx& c)
{
    const unsigned char* d = c.d;
    size_t n = c.n;
    if (n < 128 || d[0] != 0x0a)
        return fail(c, "PCX: not a PCX file.");
    int version = d[1], enc = d[2], bpp = d[3];
    unsigned x0 = le16(d + 4), y0 = le16(d + 6), x1 = le16(d + 8), y1 = le16(d + 10);
    int planes = d[65];
    unsigned bpl = le16(d + 66);
    if (x1 < x0 || y1 < y0)
        return fail(c, "PCX: the window is empty.");
    unsigned w = x1 - x0 + 1, h = y1 - y0 + 1;
    if (!check_size(c, (long)w, (long)h))
        return false;
    bool rgb = bpp == 8 && (planes == 3 || planes == 4);
    bool idx = (planes == 1 && (bpp == 1 || bpp == 2 || bpp == 4 || bpp == 8)) ||
               (bpp == 1 && planes >= 2 && planes <= 4);
    if (!rgb && !idx)
        return fail(c, "PCX: %d bits in %d planes.", bpp, planes);
    if ((size_t)bpl * 8 < (size_t)w * bpp || bpl == 0)
        return fail(c, "PCX: %u bytes a line is too few.", bpl);
    if (idx && !c.idx)
        return fail(c, "PCX: no place for the indices.");

    Palette pal;
    if (idx) {
        int bits = bpp * planes;
        if (bits == 8) {
            /* The VGA palette: 0x0c and 768 bytes at the end. */
            if (n >= 128 + 769 && d[n - 769] == 0x0c && version >= 5) {
                for (int i = 0; i < 256; i++) {
                    memcpy(pal.c[i], d + n - 768 + i * 3, 3);
                    pal.c[i][3] = 255;
                }
            } else {
                for (int i = 0; i < 256; i++) {
                    pal.c[i][0] = pal.c[i][1] = pal.c[i][2] = (unsigned char)i;
                    pal.c[i][3] = 255;
                }
            }
            pal.n = 256;
        } else if (bits == 1) {
            pal.n = 2;
            memset(pal.c[0], 0, 3);
            memset(pal.c[1], 255, 3);
            pal.c[0][3] = pal.c[1][3] = 255;
        } else {
            pal.n = 1 << bits;
            bool empty = true;
            for (int i = 0; i < 48; i++)
                if (d[16 + i])
                    empty = false;
            for (int i = 0; i < pal.n; i++) {
                memcpy(pal.c[i], empty || version == 3 ? k_ega[i] : d + 16 + i * 3, 3);
                pal.c[i][3] = 255;
            }
        }
    }

    size_t line = (size_t)bpl * planes;
    unsigned char* buf = (unsigned char*)malloc(line);
    if (!buf)
        return fail(c, "Out of memory.");
    if (rgb ? !c.out->alloc((int)w, (int)h) : !c.idx->alloc((int)w, (int)h)) {
        free(buf);
        return fail(c, "Out of memory.");
    }
    size_t at = 128, end = n;
    if (idx && bpp * planes == 8 && n >= 128 + 769 && d[n - 769] == 0x0c)
        end = n - 769;
    unsigned rows = 0;
    for (unsigned y = 0; y < h; y++) {
        size_t got = 0;
        if (enc == 1) {
            while (got < line && at < end) {
                int b = d[at++];
                if ((b & 0xc0) == 0xc0) {
                    size_t k = (size_t)(b & 0x3f);
                    if (at >= end)
                        break;
                    int v = d[at++];
                    if (k > line - got)
                        k = line - got;
                    memset(buf + got, v, k);
                    got += k;
                } else {
                    buf[got++] = (unsigned char)b;
                }
            }
        } else {
            got = end - at < line ? end - at : line;
            memcpy(buf, d + at, got);
            at += got;
        }
        if (got < line)
            break;
        rows++;
        if (rgb) {
            unsigned char* o = c.out->row((int)y);
            for (unsigned x = 0; x < w; x++, o += 4) {
                o[0] = buf[x];
                o[1] = buf[bpl + x];
                o[2] = buf[2 * bpl + x];
                o[3] = planes == 4 ? buf[3 * bpl + x] : 255;
            }
            continue;
        }
        unsigned char* o = c.idx->row((int)y);
        int per = 8 / bpp, mask = (1 << bpp) - 1;
        for (unsigned x = 0; x < w; x++) {
            int v = 0;
            for (int p = 0; p < planes; p++) {
                int byte = buf[(size_t)bpl * p + x / per];
                v |= ((byte >> ((per - 1 - (int)(x % per)) * bpp)) & mask) << (p * bpp);
            }
            o[x] = (unsigned char)v;
        }
    }
    free(buf);
    if (rows == 0) {
        c.out->clear();
        if (c.idx)
            c.idx->clear();
        return fail(c, "PCX: the image data is damaged.");
    }
    if (idx)
        c.idx->pal = pal;
    return true;
}

namespace {

/* PCX's RLE of one plane's line. */
void rle(const unsigned char* s, size_t n, Out& o)
{
    size_t i = 0;
    while (i < n) {
        size_t run = 1;
        while (i + run < n && run < 63 && s[i + run] == s[i])
            run++;
        if (run > 1 || (s[i] & 0xc0) == 0xc0)
            o.byte(0xc0 | (int)run);
        o.byte(s[i]);
        i += run;
    }
}

} /* namespace */

bool pcx_encode(Enc& e)
{
    const Indexed* ix = e.idx;
    int w = ix ? ix->w : e.rgba->w, h = ix ? ix->h : e.rgba->h;
    int planes = ix ? 1 : 3;
    unsigned bpl = ((unsigned)w + 1) & ~1U;
    Out& o = e.out;
    unsigned char hdr[128];
    memset(hdr, 0, sizeof(hdr));
    hdr[0] = 0x0a;
    hdr[1] = 5;
    hdr[2] = 1;
    hdr[3] = 8;
    hdr[8] = (unsigned char)(w - 1);
    hdr[9] = (unsigned char)((w - 1) >> 8);
    hdr[10] = (unsigned char)(h - 1);
    hdr[11] = (unsigned char)((h - 1) >> 8);
    hdr[12] = hdr[14] = 72;
    hdr[65] = (unsigned char)planes;
    hdr[66] = (unsigned char)bpl;
    hdr[67] = (unsigned char)(bpl >> 8);
    hdr[68] = 1;
    o.put(hdr, 128);
    unsigned char* line = (unsigned char*)calloc(bpl, 1);
    if (!line)
        return efail(e, "Out of memory.");
    for (int y = 0; y < h; y++) {
        for (int p = 0; p < planes; p++) {
            if (ix) {
                memcpy(line, ix->row(y), (size_t)w);
            } else {
                const unsigned char* s = e.rgba->row(y) + p;
                for (int x = 0; x < w; x++)
                    line[x] = s[x * 4];
            }
            rle(line, bpl, o);
        }
    }
    free(line);
    if (ix) {
        /* The palette, its alpha put over the background. */
        o.byte(0x0c);
        unsigned long bg = e.opt->bg;
        for (int i = 0; i < 256; i++) {
            unsigned char rgb[3] = { 0, 0, 0 };
            if (i < ix->pal.n) {
                const unsigned char* c = ix->pal.c[i];
                unsigned a = c[3];
                for (int k = 0; k < 3; k++) {
                    unsigned b = (unsigned)(bg >> (16 - 8 * k)) & 255;
                    rgb[k] = (unsigned char)((c[k] * a + b * (255 - a) + 127) / 255);
                }
            }
            o.put(rgb, 3);
        }
    }
    return true;
}

} /* namespace internal */
} /* namespace ti */
