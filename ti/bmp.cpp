/*
 * BMP, ti's own: the reader of 1, 4 and 8-bit files (RLE4, RLE8 or
 * not) as palette indices for decode_picture() (stb_image expands
 * them, and reads the deeper ones for decode()), and the writer: 1, 4
 * or 8-bit indexed, 24-bit, or 32-bit with alpha in a V5 header.
 */
#include "internal.h"

#include <stdlib.h>
#include <string.h>

namespace ti {
namespace internal {

namespace {

unsigned long le32(const unsigned char* p)
{
    return (unsigned long)p[0] | ((unsigned long)p[1] << 8) | ((unsigned long)p[2] << 16) |
           ((unsigned long)p[3] << 24);
}

unsigned le16(const unsigned char* p)
{
    return (unsigned)p[0] | ((unsigned)p[1] << 8);
}

struct Header {
    long w, h;
    bool top_down;
    int bpp, comp, ncolors, entry;     /* palette entries' size: 3 (OS/2) or 4 */
    size_t pal_at, data_at;
};

bool header(const unsigned char* d, size_t n, Header* hd)
{
    if (n < 26 || d[0] != 'B' || d[1] != 'M')
        return false;
    unsigned long hs = le32(d + 14);
    hd->data_at = le32(d + 10);
    if (hs == 12) {
        hd->w = le16(d + 18);
        hd->h = le16(d + 20);
        hd->bpp = le16(d + 24);
        hd->comp = 0;
        hd->ncolors = 0;
        hd->entry = 3;
    } else if (hs >= 40 && n >= 54) {
        hd->w = (long)(int)le32(d + 18);
        hd->h = (long)(int)le32(d + 22);
        hd->bpp = le16(d + 28);
        hd->comp = (int)le32(d + 30);
        unsigned long used = le32(d + 46);
        hd->ncolors = used > 256 ? 256 : (int)used;
        hd->entry = 4;
    } else {
        return false;
    }
    hd->top_down = hd->h < 0;
    if (hd->h < 0)
        hd->h = -hd->h;
    hd->pal_at = 14 + hs;
    if (hd->bpp <= 8 && hd->ncolors == 0)
        hd->ncolors = 1 << hd->bpp;
    return true;
}

} /* namespace */

bool bmp_paletted(const unsigned char* d, size_t n)
{
    Header hd;
    if (!header(d, n, &hd))
        return false;
    if (hd.bpp == 1 || hd.bpp == 4 || hd.bpp == 8)
        return hd.comp == 0 || (hd.comp == 1 && hd.bpp == 8) || (hd.comp == 2 && hd.bpp == 4);
    return false;
}

bool bmp_decode(Ctx& c)
{
    Header hd;
    if (!header(c.d, c.n, &hd) || !bmp_paletted(c.d, c.n))
        return fail(c, "BMP: not a paletted BMP.");
    if (!check_size(c, hd.w, hd.h))
        return false;
    if (hd.top_down && hd.comp)
        return fail(c, "BMP: compressed rows top down.");
    const unsigned char* d = c.d;
    size_t n = c.n;
    Palette pal;
    pal.n = hd.ncolors;
    for (int i = 0; i < pal.n; i++) {
        size_t at = hd.pal_at + (size_t)i * hd.entry;
        if (at + 3 > n || at + 3 > hd.data_at) {
            pal.n = i;
            break;
        }
        pal.c[i][0] = d[at + 2];
        pal.c[i][1] = d[at + 1];
        pal.c[i][2] = d[at];
        pal.c[i][3] = 255;
    }
    if (hd.data_at >= n)
        return fail(c, "BMP: there are no pixels.");
    Indexed& ix = *c.idx;
    int w = (int)hd.w, h = (int)hd.h;
    if (!ix.alloc(w, h))
        return fail(c, "Out of memory.");
    int maxv = 0;
    if (hd.comp == 0) {
        size_t stride = (((size_t)w * hd.bpp + 31) / 32) * 4;
        int per = 8 / hd.bpp, mask = (1 << hd.bpp) - 1;
        for (int r = 0; r < h; r++) {
            size_t at = hd.data_at + stride * (size_t)r;
            if (at + ((size_t)w * hd.bpp + 7) / 8 > n)
                break;
            unsigned char* o = ix.row(hd.top_down ? r : h - 1 - r);
            for (int x = 0; x < w; x++) {
                int v = (d[at + x / per] >> ((per - 1 - x % per) * hd.bpp)) & mask;
                o[x] = (unsigned char)v;
                if (v > maxv)
                    maxv = v;
            }
        }
    } else {
        /* RLE8 and RLE4: bottom-up rows; escapes 0 end of line, 1 end of
         * picture, 2 a move, else that many literals. */
        bool four = hd.comp == 2;
        size_t at = hd.data_at;
        int x = 0, y = 0;
        while (at + 1 < n && y < h) {
            int cnt = d[at], v = d[at + 1];
            at += 2;
            if (cnt) {
                for (int k = 0; k < cnt && x < w; k++, x++) {
                    int p = four ? (k & 1 ? v & 15 : v >> 4) : v;
                    ix.row(h - 1 - y)[x] = (unsigned char)p;
                    if (p > maxv)
                        maxv = p;
                }
                continue;
            }
            if (v == 0) {
                x = 0;
                y++;
            } else if (v == 1) {
                break;
            } else if (v == 2) {
                if (at + 1 >= n)
                    break;
                x += d[at];
                y += d[at + 1];
                at += 2;
            } else {
                size_t bytes = four ? ((size_t)v + 1) / 2 : (size_t)v;
                if (at + bytes > n)
                    break;
                for (int k = 0; k < v; k++, x++) {
                    int p = four ? (k & 1 ? d[at + k / 2] & 15 : d[at + k / 2] >> 4) : d[at + k];
                    if (x < w && y < h) {
                        ix.row(h - 1 - y)[x] = (unsigned char)p;
                        if (p > maxv)
                            maxv = p;
                    }
                }
                at += (bytes + 1) & ~(size_t)1;
            }
        }
    }
    while (pal.n <= maxv && pal.n < 256) {
        memset(pal.c[pal.n], 0, 3);
        pal.c[pal.n][3] = 255;
        pal.n++;
    }
    ix.pal = pal;
    return true;
}

bool bmp_encode(Enc& e)
{
    const Indexed* ix = e.idx;
    int w = ix ? ix->w : e.rgba->w, h = ix ? ix->h : e.rgba->h;
    int bpp, ncol = 0;
    bool alpha = false;
    if (ix) {
        ncol = ix->pal.n > 0 ? ix->pal.n : 1;
        bpp = ncol <= 2 ? 1 : ncol <= 16 ? 4 : 8;
    } else {
        size_t np = (size_t)w * (size_t)h;
        for (size_t i = 0; i < np && !alpha; i++)
            alpha = e.rgba->rgba[i * 4 + 3] != 255;
        bpp = alpha ? 32 : 24;
    }
    unsigned long hs = alpha ? 124 : 40;
    size_t stride = (((size_t)w * bpp + 31) / 32) * 4;
    unsigned long pal_bytes = (unsigned long)ncol * 4;
    unsigned long off = 14 + hs + pal_bytes;
    unsigned long size = off + (unsigned long)(stride * (size_t)h);
    Out& o = e.out;
    o.put("BM", 2);
    o.le32(size);
    o.le32(0);
    o.le32(off);
    o.le32(hs);
    o.le32((unsigned long)w);
    o.le32((unsigned long)h);
    o.le16(1);
    o.le16((unsigned long)bpp);
    o.le32(alpha ? 3 : 0);                  /* BI_BITFIELDS or BI_RGB */
    o.le32((unsigned long)(stride * (size_t)h));
    o.le32(2835);                           /* 72 dpi */
    o.le32(2835);
    o.le32((unsigned long)ncol);
    o.le32(0);
    if (alpha) {
        o.le32(0x00ff0000UL);
        o.le32(0x0000ff00UL);
        o.le32(0x000000ffUL);
        o.le32(0xff000000UL);
        o.le32(0x73524742UL);               /* 'sRGB' */
        unsigned char zero[48 + 16];
        memset(zero, 0, sizeof(zero));
        o.put(zero, 36 + 12);               /* endpoints, gamma */
        o.le32(4);                          /* intent: perceptual */
        o.put(zero, 12);                    /* profile, reserved */
    }
    for (int i = 0; i < ncol; i++) {
        const unsigned char* c = ix->pal.c[i];
        o.byte(c[2]);
        o.byte(c[1]);
        o.byte(c[0]);
        o.byte(0);
    }
    if (!o.grow(stride * (size_t)h))
        return efail(e, "Out of memory.");
    for (int r = h - 1; r >= 0; r--) {
        unsigned char* row = o.d + o.n;
        memset(row, 0, stride);
        if (ix) {
            const unsigned char* s = ix->row(r);
            int per = 8 / bpp;
            for (int x = 0; x < w; x++)
                row[x / per] |= (unsigned char)(s[x] << ((per - 1 - x % per) * bpp));
        } else {
            const unsigned char* s = e.rgba->row(r);
            int k = bpp / 8;
            for (int x = 0; x < w; x++, s += 4) {
                row[x * k] = s[2];
                row[x * k + 1] = s[1];
                row[x * k + 2] = s[0];
                if (k == 4)
                    row[x * k + 3] = s[3];
            }
        }
        o.n += stride;
    }
    return true;
}

} /* namespace internal */
} /* namespace ti */
