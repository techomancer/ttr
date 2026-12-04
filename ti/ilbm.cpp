/*
 * IFF ILBM, Electronic Arts' interleaved bitmap of 1985 (Deluxe Paint's
 * format), and DPaint IIe's chunky PBM. ti reads:
 * - 1 to 8 bitplanes, uncompressed or ByteRun1, as palette indices;
 * - a mask plane (an extra palette entry, transparent) and a
 *   transparent colour;
 * - Extra Half-Brite (64 colours) and HAM6/HAM8 (as RGBA);
 * - 24-bit and 32-bit deep ILBMs (RGBA);
 * - the colour ranges of CRNG and CCRT, and BMHD's pixel aspect.
 * It writes indexed pictures, ByteRun1, with CRNG for the ranges and a
 * transparent colour for one transparent entry.
 */
#include "internal.h"

#include <stdlib.h>
#include <string.h>

namespace ti {
namespace internal {

namespace {

unsigned long be32(const unsigned char* p)
{
    return ((unsigned long)p[0] << 24) | ((unsigned long)p[1] << 16) | ((unsigned long)p[2] << 8) |
           p[3];
}

unsigned be16(const unsigned char* p)
{
    return ((unsigned)p[0] << 8) | p[1];
}

/* ByteRun1 (PackBits) of 'want' bytes from s (up to end) into o; the
 * position after them, or 0 if the data ends early. */
const unsigned char* unpack(const unsigned char* s, const unsigned char* end, unsigned char* o,
                            size_t want)
{
    size_t got = 0;
    while (got < want) {
        if (s >= end)
            return 0;
        int c = (signed char)*s++;
        if (c >= 0) {
            size_t k = (size_t)c + 1;
            if ((size_t)(end - s) < k)
                return 0;
            if (k > want - got)
                k = want - got;
            memcpy(o + got, s, k);
            got += k;
            s += (size_t)c + 1;
        } else if (c != -128) {
            size_t k = (size_t)(1 - c);
            if (s >= end)
                return 0;
            if (k > want - got)
                k = want - got;
            memset(o + got, *s++, k);
            got += k;
        }
    }
    return s;
}

/* ByteRun1 of n bytes into o. */
void pack(const unsigned char* s, size_t n, Out& o)
{
    size_t i = 0;
    while (i < n) {
        size_t run = 1;
        while (i + run < n && run < 128 && s[i + run] == s[i])
            run++;
        if (run >= 3) {
            o.byte((int)(257 - run) & 255);
            o.byte(s[i]);
            i += run;
            continue;
        }
        size_t lit = 0;
        while (i + lit < n && lit < 128) {
            if (i + lit + 2 < n && s[i + lit] == s[i + lit + 1] && s[i + lit] == s[i + lit + 2])
                break;
            lit++;
        }
        o.byte((int)lit - 1);
        o.put(s + i, lit);
        i += lit;
    }
}

} /* namespace */

bool ilbm_decode(Ctx& c)
{
    const unsigned char* d = c.d;
    size_t n = c.n;
    if (n < 12 || memcmp(d, "FORM", 4) != 0)
        return fail(c, "ILBM: not an IFF file.");
    bool pbm = memcmp(d + 8, "PBM ", 4) == 0;
    if (!pbm && memcmp(d + 8, "ILBM", 4) != 0)
        return fail(c, "ILBM: an IFF file of another kind.");
    size_t end = 8 + be32(d + 4);
    if (end > n || end < 12)
        end = n;

    const unsigned char* bmhd = 0;
    const unsigned char* cmap = 0;
    size_t ncmap = 0;
    const unsigned char* body = 0;
    size_t nbody = 0;
    unsigned long camg = 0;
    Range ranges[k_max_ranges];
    int nranges = 0;
    size_t at = 12;
    while (at + 8 <= end) {
        const unsigned char* id = d + at;
        size_t len = be32(d + at + 4);
        const unsigned char* p = d + at + 8;
        size_t avail = end - at - 8;
        if (len > avail)
            len = avail;        /* a cut file: take what is there */
        if (memcmp(id, "BMHD", 4) == 0 && len >= 20) {
            bmhd = p;
        } else if (memcmp(id, "CMAP", 4) == 0) {
            cmap = p;
            ncmap = len / 3;
        } else if (memcmp(id, "CAMG", 4) == 0 && len >= 4) {
            camg = be32(p);
        } else if (memcmp(id, "CRNG", 4) == 0 && len >= 8 && nranges < k_max_ranges) {
            Range& r = ranges[nranges];
            r.rate = (int)be16(p + 2);
            int flags = (int)be16(p + 4);
            r.active = (flags & 1) != 0;
            r.reverse = (flags & 2) != 0;
            r.low = p[6];
            r.high = p[7];
            if (r.low <= r.high)
                nranges++;
        } else if (memcmp(id, "CCRT", 4) == 0 && len >= 14 && nranges < k_max_ranges) {
            Range& r = ranges[nranges];
            int dir = (short)be16(p);
            r.low = p[2];
            r.high = p[3];
            double secs = (double)be32(p + 4) + (double)be32(p + 8) / 1e6;
            r.rate = secs > 0 ? (int)(16384.0 / 60.0 / secs + 0.5) : 0;
            if (r.rate > 32767)
                r.rate = 32767;
            r.active = dir != 0;
            r.reverse = dir < 0;
            if (r.low <= r.high)
                nranges++;
        } else if (memcmp(id, "BODY", 4) == 0) {
            body = p;
            nbody = len;
        }
        at += 8 + len + (len & 1);
    }
    if (!bmhd)
        return fail(c, "ILBM: there is no BMHD.");
    unsigned w = be16(bmhd), h = be16(bmhd + 2);
    int planes = bmhd[8], masking = bmhd[9], comp = bmhd[10];
    unsigned trans = be16(bmhd + 12);
    c.info->aspect_x = bmhd[14];
    c.info->aspect_y = bmhd[15];
    if (!check_size(c, (long)w, (long)h))
        return false;
    if (!body)
        return fail(c, "ILBM: there is no BODY.");
    if (comp > 1)
        return fail(c, "ILBM: compression %d is not ByteRun1.", comp);
    bool deep = planes == 24 || planes == 32;
    if (planes < 1 || (planes > 8 && !deep) || (pbm && planes != 8))
        return fail(c, "ILBM: %d planes.", planes);
    bool ham = !pbm && (camg & 0x800) && (planes == 6 || planes == 8);
    bool ehb = !pbm && !ham && (camg & 0x80) && planes == 6;
    bool mask = masking == 1 && !pbm;

    /* The palette: CMAP, scaled up if it holds only 4-bit values (old
     * writers shifted them into the high nibble). */
    Palette pal;
    if (cmap) {
        int cn = ncmap > 256 ? 256 : (int)ncmap;
        bool low = true;
        for (int i = 0; i < cn * 3; i++)
            if (cmap[i] & 0x0f)
                low = false;
        for (int i = 0; i < cn; i++) {
            for (int k = 0; k < 3; k++) {
                unsigned v = cmap[i * 3 + k];
                pal.c[i][k] = (unsigned char)(low ? v | (v >> 4) : v);
            }
            pal.c[i][3] = 255;
        }
        pal.n = cn;
    }
    if (!deep && !ham) {
        int want = ehb ? 64 : 1 << planes;
        if (!cmap) {
            for (int i = 0; i < want; i++) {
                int v = want > 1 ? i * 255 / (want - 1) : 0;
                pal.c[i][0] = pal.c[i][1] = pal.c[i][2] = (unsigned char)v;
                pal.c[i][3] = 255;
            }
            pal.n = want;
        }
        if (ehb) {
            for (int i = 0; i < 32; i++) {
                for (int k = 0; k < 3; k++)
                    pal.c[i + 32][k] = (unsigned char)(i < pal.n ? pal.c[i][k] >> 1 : 0);
                pal.c[i + 32][3] = 255;
            }
            pal.n = 64;
        }
        while (pal.n < want && pal.n < 256) {
            memset(pal.c[pal.n], 0, 3);
            pal.c[pal.n][3] = 255;
            pal.n++;
        }
    }

    /* A mask plane on a full palette, HAM and deep files: RGBA. */
    int maskidx = -1;
    bool rgba = deep || ham;
    if (mask && !rgba) {
        if (pal.n < 256) {
            maskidx = pal.n;
            memset(pal.c[maskidx], 0, 4);
            pal.n++;
        } else {
            rgba = true;
        }
    }
    if (!rgba && masking == 2 && trans < (unsigned)pal.n)
        pal.c[trans][3] = 0;
    if (!rgba && !c.idx)
        return fail(c, "ILBM: no place for the indices.");

    size_t rowbytes = pbm ? (w + 1) & ~1U : ((w + 15) / 16) * 2;
    int nplanes = pbm ? 1 : planes + (mask ? 1 : 0);
    size_t line = rowbytes * (size_t)nplanes;
    unsigned char* buf = (unsigned char*)malloc(line);
    if (!buf)
        return fail(c, "Out of memory.");
    if (rgba ? !c.out->alloc((int)w, (int)h) : !c.idx->alloc((int)w, (int)h)) {
        free(buf);
        return fail(c, "Out of memory.");
    }
    const unsigned char* s = body;
    const unsigned char* send = body + nbody;
    unsigned rows = 0;
    for (unsigned y = 0; y < h; y++) {
        if (comp) {
            /* Each plane's row is packed on its own; take them one by
             * one, so a writer that ran over a row's end still reads. */
            const unsigned char* q = s;
            for (int pl = 0; pl < nplanes && q; pl++)
                q = unpack(q, send, buf + rowbytes * pl, rowbytes);
            if (!q)
                break;
            s = q;
        } else {
            if ((size_t)(send - s) < line)
                break;
            memcpy(buf, s, line);
            s += line;
        }
        rows++;
        if (pbm) {
            memcpy(c.idx->row((int)y), buf, w);
            continue;
        }
        /* HAM starts each row from the background colour. */
        unsigned char rgb[3] = { 0, 0, 0 };
        if (ham && pal.n)
            memcpy(rgb, pal.c[0], 3);
        for (unsigned x = 0; x < w; x++) {
            size_t byte = x >> 3;
            int bit = 7 - (int)(x & 7);
            unsigned long v = 0;
            for (int pl = 0; pl < planes; pl++)
                v |= (unsigned long)((buf[rowbytes * pl + byte] >> bit) & 1) << pl;
            bool shown = !mask || ((buf[rowbytes * planes + byte] >> bit) & 1);
            if (!rgba) {
                c.idx->row((int)y)[x] = (unsigned char)(shown ? v : (unsigned long)maskidx);
                continue;
            }
            unsigned char* o = c.out->row((int)y) + x * 4;
            if (deep) {
                o[0] = (unsigned char)v;
                o[1] = (unsigned char)(v >> 8);
                o[2] = (unsigned char)(v >> 16);
                o[3] = planes == 32 ? (unsigned char)(v >> 24) : 255;
            } else if (ham) {
                int db = planes - 2;
                unsigned ctl = (unsigned)(v >> db), val = (unsigned)(v & ((1U << db) - 1));
                if (ctl == 0) {
                    if ((int)val < pal.n)
                        memcpy(rgb, pal.c[val], 3);
                    else
                        rgb[0] = rgb[1] = rgb[2] = 0;
                } else {
                    /* The new value replaces the channel's high bits and
                     * the low ones stay, as AGA's 8-bit channels do (and
                     * netpbm's ilbmtoppm). */
                    int ch = ctl == 1 ? 2 : ctl == 2 ? 0 : 1;
                    unsigned low = (1U << (8 - db)) - 1;
                    rgb[ch] = (unsigned char)((val << (8 - db)) | (rgb[ch] & low));
                }
                memcpy(o, rgb, 3);
                o[3] = 255;
            } else {
                if ((int)v < pal.n)
                    memcpy(o, pal.c[v], 4);
                else
                    o[0] = o[1] = o[2] = 0, o[3] = 255;
            }
            if (!shown)
                o[3] = 0;
        }
    }
    free(buf);
    if (rows == 0) {
        c.out->clear();
        if (c.idx)
            c.idx->clear();
        return fail(c, "ILBM: the BODY is damaged.");
    }
    if (!rgba) {
        c.idx->pal = pal;
        c.idx->nranges = 0;
        for (int i = 0; i < nranges; i++)
            if (ranges[i].high < pal.n)
                c.idx->ranges[c.idx->nranges++] = ranges[i];
    }
    return true;
}

bool ilbm_encode(Enc& e)
{
    const Indexed& ix = *e.idx;
    Out& o = e.out;
    int n = ix.pal.n > 0 ? ix.pal.n : 1;
    int planes = 1;
    while ((1 << planes) < n)
        planes++;
    /* One transparent colour, as in GIF. */
    int trans = -1;
    unsigned char remap[256];
    for (int i = 0; i < 256; i++)
        remap[i] = (unsigned char)i;
    for (int i = 0; i < ix.pal.n; i++)
        if (ix.pal.c[i][3] < 128) {
            if (trans < 0)
                trans = i;
            remap[i] = (unsigned char)trans;
        }

    o.put("FORM\0\0\0\0ILBM", 12);
    o.put("BMHD", 4);
    o.be32(20);
    o.be16((unsigned long)ix.w);
    o.be16((unsigned long)ix.h);
    o.be32(0);                              /* x, y */
    o.byte(planes);
    o.byte(trans >= 0 ? 2 : 0);             /* mskHasTransparentColor */
    o.byte(1);                              /* ByteRun1 */
    o.byte(0);
    o.be16(trans >= 0 ? (unsigned long)trans : 0);
    int ax = e.opt->aspect_x, ay = e.opt->aspect_y;
    if (ax <= 0 || ay <= 0 || ax > 255 || ay > 255)
        ax = ay = 1;
    o.byte(ax);
    o.byte(ay);
    o.be16((unsigned long)ix.w);
    o.be16((unsigned long)ix.h);

    int cn = 1 << planes;
    o.put("CMAP", 4);
    o.be32((unsigned long)cn * 3);
    for (int i = 0; i < cn; i++) {
        if (i < ix.pal.n)
            o.put(ix.pal.c[i], 3);
        else
            o.put("\0\0\0", 3);
    }
    if (cn * 3 & 1)
        o.byte(0);
    for (int i = 0; i < ix.nranges; i++) {
        const Range& r = ix.ranges[i];
        o.put("CRNG", 4);
        o.be32(8);
        o.be16(0);
        o.be16((unsigned long)r.rate & 0xffff);
        o.be16((r.active ? 1 : 0) | (r.reverse ? 2 : 0));
        o.byte(r.low);
        o.byte(r.high);
    }

    size_t rowbytes = ((size_t)(ix.w + 15) / 16) * 2;
    unsigned char* plane = (unsigned char*)malloc(rowbytes);
    if (!plane)
        return efail(e, "Out of memory.");
    o.put("BODY\0\0\0\0", 8);
    size_t body = o.n;
    for (int y = 0; y < ix.h; y++) {
        const unsigned char* s = ix.row(y);
        for (int pl = 0; pl < planes; pl++) {
            memset(plane, 0, rowbytes);
            for (int x = 0; x < ix.w; x++)
                if ((remap[s[x]] >> pl) & 1)
                    plane[x >> 3] |= (unsigned char)(0x80 >> (x & 7));
            pack(plane, rowbytes, o);
        }
    }
    free(plane);
    if (o.failed)
        return efail(e, "Out of memory.");
    size_t blen = o.n - body;
    o.d[body - 4] = (unsigned char)(blen >> 24);
    o.d[body - 3] = (unsigned char)(blen >> 16);
    o.d[body - 2] = (unsigned char)(blen >> 8);
    o.d[body - 1] = (unsigned char)blen;
    if (blen & 1)
        o.byte(0);
    if (o.failed)
        return efail(e, "Out of memory.");
    size_t flen = o.n - 8;
    o.d[4] = (unsigned char)(flen >> 24);
    o.d[5] = (unsigned char)(flen >> 16);
    o.d[6] = (unsigned char)(flen >> 8);
    o.d[7] = (unsigned char)flen;
    return true;
}

} /* namespace internal */
} /* namespace ti */
