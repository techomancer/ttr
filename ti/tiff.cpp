/*
 * TIFF through libtiff's TIFFClientOpen and TIFFReadRGBAImage, which
 * 3.4 (IRIX 6.5) and 4.x share. 4.x widened toff_t to 64 bits, so the
 * procedures use libtiff's own typedefs; its RGBA raster is bottom-up
 * in both (TIFFReadRGBAImageOriented is newer), so rows are flipped,
 * and premultiplied by alpha, which is undone. Palette images of 1 to 8
 * bits in strips are read by scanline for decode_picture(), keeping the
 * palette. Writing: palette, RGB or RGBA (unassociated alpha), LZW where
 * the library has it (3.4 builds may not: then PackBits).
 */
#include "internal.h"

#if defined(TTR_HAVE_TIFF)

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <tiffio.h>

namespace ti {
namespace internal {

namespace {

#if defined(TIFF_VERSION_BIG)
typedef uint32_t U32;
typedef uint16_t U16;
#else
typedef uint32 U32;
typedef uint16 U16;
#endif

struct Src {
    Ctx* c;
    size_t pos;
};

/* libtiff reports through process-wide handlers; ti runs on one thread. */
char g_msg[200];

void error_fn(const char*, const char* fmt, va_list ap)
{
    vsnprintf(g_msg, sizeof(g_msg), fmt, ap);
}

void warning_fn(const char*, const char*, va_list)
{
}

tsize_t read_fn(thandle_t h, tdata_t buf, tsize_t n)
{
    Src* s = (Src*)h;
    size_t left = s->c->n - s->pos;
    size_t k = (size_t)n < left ? (size_t)n : left;
    memcpy(buf, s->c->d + s->pos, k);
    s->pos += k;
    return (tsize_t)k;
}

tsize_t write_fn(thandle_t, tdata_t, tsize_t)
{
    return 0;
}

toff_t seek_fn(thandle_t h, toff_t off, int whence)
{
    Src* s = (Src*)h;
    double to = whence == SEEK_SET ? (double)off
              : whence == SEEK_CUR ? (double)s->pos + (double)off
              : (double)s->c->n + (double)off;
    if (to < 0 || to > (double)s->c->n)
        return (toff_t)-1;
    s->pos = (size_t)to;
    return (toff_t)s->pos;
}

int close_fn(thandle_t)
{
    return 0;
}

toff_t size_fn(thandle_t h)
{
    return (toff_t)((Src*)h)->c->n;
}

int map_fn(thandle_t, tdata_t*, toff_t*)
{
    return 0;
}

void unmap_fn(thandle_t, tdata_t, toff_t)
{
}

/* The first value of a SHORT or LONG entry in the first directory; 'dflt'
 * if absent, -1 if the file is broken. */
long ifd_value(const unsigned char* d, size_t n, bool le, unsigned tag, long dflt)
{
#define TI_U16(p) (le ? (unsigned)(p)[0] | (unsigned)(p)[1] << 8 : (unsigned)(p)[0] << 8 | (p)[1])
#define TI_U32(p) (le ? (unsigned long)TI_U16(p) | (unsigned long)TI_U16((p) + 2) << 16 \
                      : (unsigned long)TI_U16(p) << 16 | (unsigned long)TI_U16((p) + 2))
    if (n < 8)
        return -1;
    unsigned long ifd = TI_U32(d + 4);
    if (ifd + 2 > n)
        return -1;
    unsigned count = TI_U16(d + ifd);
    if (ifd + 2 + (unsigned long)count * 12 > n)
        return -1;
    for (unsigned i = 0; i < count; i++) {
        const unsigned char* e = d + ifd + 2 + i * 12;
        if (TI_U16(e) != tag)
            continue;
        unsigned type = TI_U16(e + 2);
        unsigned long cnt = TI_U32(e + 4);
        size_t size = type == 3 ? 2 : type == 4 ? 4 : 0;
        if (!size || !cnt)
            return -1;
        const unsigned char* v = e + 8;
        if (size * cnt > 4) {
            unsigned long at = TI_U32(e + 8);
            if (at + size > n)
                return -1;
            v = d + at;
        }
        return size == 2 ? (long)TI_U16(v) : (long)TI_U32(v);
    }
    return dflt;
#undef TI_U32
#undef TI_U16
}

/* Every entry of the first directory whose values are elsewhere in the
 * file has them inside it. */
bool entries_inside(const unsigned char* d, size_t n, bool le)
{
#define TI_U16(p) (le ? (unsigned)(p)[0] | (unsigned)(p)[1] << 8 : (unsigned)(p)[0] << 8 | (p)[1])
#define TI_U32(p) (le ? (unsigned long)TI_U16(p) | (unsigned long)TI_U16((p) + 2) << 16 \
                      : (unsigned long)TI_U16(p) << 16 | (unsigned long)TI_U16((p) + 2))
    static const int k_size[13] = { 0, 1, 1, 2, 4, 8, 1, 1, 2, 4, 8, 4, 8 };
    unsigned long ifd = TI_U32(d + 4);
    if (ifd + 2 > n)
        return false;
    unsigned count = TI_U16(d + ifd);
    if (ifd + 2 + (unsigned long)count * 12 > n)
        return false;
    for (unsigned i = 0; i < count; i++) {
        const unsigned char* e = d + ifd + 2 + i * 12;
        unsigned type = TI_U16(e + 2);
        if (type == 0 || type > 12)
            continue;       /* libtiff skips types it does not know */
        double bytes = (double)TI_U32(e + 4) * k_size[type];
        if (bytes > 4 && (double)TI_U32(e + 8) + bytes > (double)n)
            return false;
    }
    return true;
#undef TI_U32
#undef TI_U16
}

/* libtiff 3.4 (IRIX) divides by the scanline size while it reads the
 * directory, and traps when that is 0, and crashes in
 * EstimateStripByteCounts on directories whose values lie past the end
 * of the file or that have no strip sizes: refuse such files first. */
bool sane(const unsigned char* d, size_t n)
{
    bool le = d[0] == 'I';
    if (n < 8 || !entries_inside(d, n, le))
        return false;
    long w = ifd_value(d, n, le, 256, -1), h = ifd_value(d, n, le, 257, -1);
    long bits = ifd_value(d, n, le, 258, 1), spp = ifd_value(d, n, le, 277, 1);
    long tw = ifd_value(d, n, le, 322, 0), th = ifd_value(d, n, le, 323, 0);
    if (w <= 0 || h <= 0 || bits <= 0 || spp <= 0 || tw < 0 || th < 0)
        return false;
    /* No usable StripByteCounts or TileByteCounts (which the spec
     * requires; a type that is neither SHORT nor LONG makes libtiff drop
     * the tag): 3.4 guesses them in EstimateStripByteCounts, which
     * crashes on damaged files. The same for the offsets. */
    if (ifd_value(d, n, le, 279, -1) < 0 && ifd_value(d, n, le, 325, -1) < 0)
        return false;
    if (ifd_value(d, n, le, 273, -1) < 0 && ifd_value(d, n, le, 324, -1) < 0)
        return false;
    double line = (double)w * (double)bits * (double)spp;
    double tile = (double)tw * (double)bits * (double)spp * (double)th;
    return line >= 1 && line < 4294967296.0 && tile < 4294967296.0;
}

/* A palette image's indices and palette into c.idx; false (with
 * nothing written) if it is not one this reads. */
bool read_palette(TIFF* t, Ctx& c, U32 w, U32 h, bool* failed)
{
    U16 photo = 0, bps = 1, spp = 1, planar = PLANARCONFIG_CONTIG;
    TIFFGetField(t, TIFFTAG_PHOTOMETRIC, &photo);
    TIFFGetFieldDefaulted(t, TIFFTAG_BITSPERSAMPLE, &bps);
    TIFFGetFieldDefaulted(t, TIFFTAG_SAMPLESPERPIXEL, &spp);
    TIFFGetFieldDefaulted(t, TIFFTAG_PLANARCONFIG, &planar);
    if (photo != PHOTOMETRIC_PALETTE || spp != 1 || TIFFIsTiled(t) ||
        (bps != 1 && bps != 2 && bps != 4 && bps != 8))
        return false;
    U16 *r = 0, *g = 0, *b = 0;
    if (!TIFFGetField(t, TIFFTAG_COLORMAP, &r, &g, &b) || !r || !g || !b)
        return false;
    tsize_t sl = TIFFScanlineSize(t);
    if (sl <= 0 || (size_t)sl * 8 < (size_t)w * bps)
        return false;
    unsigned char* line = (unsigned char*)malloc((size_t)sl);
    if (!line || !c.idx->alloc((int)w, (int)h)) {
        free(line);
        *failed = true;
        fail(c, "Out of memory.");
        return true;
    }
    int n = 1 << bps;
    /* Some writers put 8-bit values in the 16-bit map. */
    bool eight = true;
    for (int i = 0; i < n; i++)
        if (r[i] > 255 || g[i] > 255 || b[i] > 255)
            eight = false;
    Palette& pal = c.idx->pal;
    pal.n = n;
    for (int i = 0; i < n; i++) {
        pal.c[i][0] = (unsigned char)(eight ? r[i] : r[i] >> 8);
        pal.c[i][1] = (unsigned char)(eight ? g[i] : g[i] >> 8);
        pal.c[i][2] = (unsigned char)(eight ? b[i] : b[i] >> 8);
        pal.c[i][3] = 255;
    }
    int per = 8 / bps, mask = n - 1;
    for (U32 y = 0; y < h; y++) {
        if (TIFFReadScanline(t, line, y, 0) < 0) {
            if (y == 0) {
                *failed = true;
                fail(c, "TIFF: %s", g_msg[0] ? g_msg : "the image data is damaged.");
            }
            break;
        }
        unsigned char* o = c.idx->row((int)y);
        for (U32 x = 0; x < w; x++)
            o[x] = (unsigned char)((line[x / per] >> ((per - 1 - (int)(x % per)) * bps)) & mask);
    }
    free(line);
    if (*failed)
        c.idx->clear();
    return true;
}

} /* namespace */

const char* tiff_system_name()
{
    /* "LIBTIFF, Version 4.7.0\n...": "libtiff 4.7.0". */
    static char name[40];
    if (!name[0]) {
        const char* v = TIFFGetVersion();
        const char* p = v ? strstr(v, "Version ") : 0;
        int n = 0;
        if (p) {
            p += 8;
            while (p[n] && p[n] != '\n' && p[n] != ' ' && n < 20)
                n++;
        }
        sprintf(name, "libtiff %.*s", n, p ? p : "");
    }
    return name;
}

/* Under ti's lock: libtiff's handlers and g_msg are process-wide. */
static bool tiff_locked(Ctx& c)
{
    if (!sane(c.d, c.n))
        return fail(c, "TIFF: the image's size or layout is damaged.");
    Src src;
    src.c = &c;
    src.pos = 0;
    g_msg[0] = 0;
    TIFFErrorHandler old_err = TIFFSetErrorHandler(error_fn);
    TIFFErrorHandler old_warn = TIFFSetWarningHandler(warning_fn);
    bool ok = false;
    /* 'c': no strip chopping. libtiff 3.4 divides by zero chopping a
     * single uncompressed strip whose rows are over 8 KB; the whole file
     * is in memory anyway. */
    TIFF* t = TIFFClientOpen("image", "rmc", (thandle_t)&src, read_fn, write_fn, seek_fn, close_fn,
                             size_fn, map_fn, unmap_fn);
    if (!t) {
        fail(c, "TIFF: %s", g_msg[0] ? g_msg : "not a TIFF file.");
    } else {
        U32 w = 0, h = 0;
        TIFFGetField(t, TIFFTAG_IMAGEWIDTH, &w);
        TIFFGetField(t, TIFFTAG_IMAGELENGTH, &h);
        bool failed = false;
        if (check_size(c, (long)w, (long)h) && c.idx && read_palette(t, c, w, h, &failed)) {
            ok = !failed;
        } else if (c.info->width > 0 && c.info->height > 0 &&
                   (double)w * h <= (double)k_max_pixels) {
            if (!c.out->alloc((int)w, (int)h)) {
                fail(c, "Out of memory.");
            } else if (!TIFFReadRGBAImage(t, w, h, (U32*)c.out->rgba, 0)) {
                fail(c, "TIFF: %s", g_msg[0] ? g_msg : "cannot read this kind of TIFF.");
            } else {
                /* ABGR words, bottom row first: RGBA bytes from the top. */
                for (U32 y = 0; y < h; y++) {
                    U32* r = (U32*)c.out->row((int)y);
                    for (U32 x = 0; x < w; x++) {
                        U32 v = r[x];
                        unsigned char* o = (unsigned char*)(r + x);
                        o[0] = (unsigned char)TIFFGetR(v);
                        o[1] = (unsigned char)TIFFGetG(v);
                        o[2] = (unsigned char)TIFFGetB(v);
                        unsigned al = TIFFGetA(v);
                        o[3] = (unsigned char)al;
                        /* libtiff premultiplies by alpha; ti does not. */
                        if (al && al < 255)
                            for (int k = 0; k < 3; k++) {
                                unsigned cv = (o[k] * 255u + al / 2) / al;
                                o[k] = (unsigned char)(cv > 255 ? 255 : cv);
                            }
                    }
                }
                size_t rb = (size_t)w * 4;
                unsigned char* tmp = (unsigned char*)malloc(rb);
                if (tmp) {
                    for (U32 y = 0; y < h / 2; y++) {
                        unsigned char* a = c.out->row((int)y);
                        unsigned char* b = c.out->row((int)(h - 1 - y));
                        memcpy(tmp, a, rb);
                        memcpy(a, b, rb);
                        memcpy(b, tmp, rb);
                    }
                    free(tmp);
                    ok = true;
                } else {
                    fail(c, "Out of memory.");
                }
            }
        }
        TIFFClose(t);
    }
    TIFFSetErrorHandler(old_err);
    TIFFSetWarningHandler(old_warn);
    return ok;
}

bool tiff_system(Ctx& c)
{
    lock();
    bool ok = tiff_locked(c);
    unlock();
    return ok;
}

namespace {

/* Writing into memory: libtiff seeks back to fill in offsets. */
struct Sink {
    Out* o;
    size_t pos;
};

tsize_t sink_read(thandle_t h, tdata_t buf, tsize_t n)
{
    Sink* s = (Sink*)h;
    size_t left = s->pos < s->o->n ? s->o->n - s->pos : 0;
    size_t k = (size_t)n < left ? (size_t)n : left;
    memcpy(buf, s->o->d + s->pos, k);
    s->pos += k;
    return (tsize_t)k;
}

tsize_t sink_write(thandle_t h, tdata_t buf, tsize_t n)
{
    Sink* s = (Sink*)h;
    size_t end = s->pos + (size_t)n;
    if (end > s->o->n) {
        if (!s->o->grow(end - s->o->n))
            return 0;
        memset(s->o->d + s->o->n, 0, end - s->o->n);
        s->o->n = end;
    }
    memcpy(s->o->d + s->pos, buf, (size_t)n);
    s->pos = end;
    return n;
}

toff_t sink_seek(thandle_t h, toff_t off, int whence)
{
    Sink* s = (Sink*)h;
    double to = whence == SEEK_SET ? (double)off
              : whence == SEEK_CUR ? (double)s->pos + (double)off
              : (double)s->o->n + (double)off;
    if (to < 0)
        return (toff_t)-1;
    s->pos = (size_t)to;
    return (toff_t)s->pos;
}

toff_t sink_size(thandle_t h)
{
    return (toff_t)((Sink*)h)->o->n;
}

bool tiff_encode_locked(Enc& e)
{
    const Indexed* ix = e.idx;
    const Image* im = e.rgba;
    U32 w = (U32)(ix ? ix->w : im->w), h = (U32)(ix ? ix->h : im->h);
    bool alpha = false;
    if (im) {
        size_t np = (size_t)w * (size_t)h;
        for (size_t i = 0; i < np && !alpha; i++)
            alpha = im->rgba[i * 4 + 3] != 255;
    }
    Sink sink;
    sink.o = &e.out;
    sink.pos = 0;
    g_msg[0] = 0;
    TIFF* t = TIFFClientOpen("image", "w", (thandle_t)&sink, sink_read, sink_write, sink_seek,
                             close_fn, sink_size, map_fn, unmap_fn);
    if (!t)
        return efail(e, "TIFF: %s", g_msg[0] ? g_msg : "cannot write.");
    int spp = ix ? 1 : alpha ? 4 : 3;
    TIFFSetField(t, TIFFTAG_IMAGEWIDTH, w);
    TIFFSetField(t, TIFFTAG_IMAGELENGTH, h);
    TIFFSetField(t, TIFFTAG_BITSPERSAMPLE, 8);
    TIFFSetField(t, TIFFTAG_SAMPLESPERPIXEL, spp);
    TIFFSetField(t, TIFFTAG_PLANARCONFIG, PLANARCONFIG_CONTIG);
    TIFFSetField(t, TIFFTAG_ORIENTATION, ORIENTATION_TOPLEFT);
    TIFFSetField(t, TIFFTAG_PHOTOMETRIC, ix ? PHOTOMETRIC_PALETTE : PHOTOMETRIC_RGB);
    if (alpha) {
        U16 extra = EXTRASAMPLE_UNASSALPHA;
        TIFFSetField(t, TIFFTAG_EXTRASAMPLES, 1, &extra);
    }
    if (!e.opt->compress || !TIFFSetField(t, TIFFTAG_COMPRESSION, COMPRESSION_LZW))
        TIFFSetField(t, TIFFTAG_COMPRESSION,
                     e.opt->compress ? COMPRESSION_PACKBITS : COMPRESSION_NONE);
    TIFFSetField(t, TIFFTAG_ROWSPERSTRIP, TIFFDefaultStripSize(t, 0));
    U16 map[3][256];
    if (ix) {
        for (int i = 0; i < 256; i++)
            for (int k = 0; k < 3; k++)
                map[k][i] = (U16)(i < ix->pal.n ? ix->pal.c[i][k] * 257 : 0);
        TIFFSetField(t, TIFFTAG_COLORMAP, map[0], map[1], map[2]);
    }
    unsigned char* line = (unsigned char*)malloc((size_t)w * 4);
    bool ok = line != 0;
    for (U32 y = 0; ok && y < h; y++) {
        if (ix) {
            memcpy(line, ix->row((int)y), w);
        } else if (alpha) {
            memcpy(line, im->row((int)y), (size_t)w * 4);
        } else {
            const unsigned char* s = im->row((int)y);
            for (U32 x = 0; x < w; x++)
                memcpy(line + x * 3, s + x * 4, 3);
        }
        if (TIFFWriteScanline(t, line, y, 0) < 0)
            ok = false;
    }
    free(line);
    TIFFClose(t);
    if (!ok)
        return efail(e, "TIFF: %s", g_msg[0] ? g_msg : "cannot write.");
    return !e.out.failed || efail(e, "Out of memory.");
}

} /* namespace */

bool tiff_encode(Enc& e)
{
    lock();
    TIFFErrorHandler old_err = TIFFSetErrorHandler(error_fn);
    TIFFErrorHandler old_warn = TIFFSetWarningHandler(warning_fn);
    bool ok = tiff_encode_locked(e);
    TIFFSetErrorHandler(old_err);
    TIFFSetWarningHandler(old_warn);
    unlock();
    return ok;
}

} /* namespace internal */
} /* namespace ti */

#else

namespace ti {
namespace internal {

const char* tiff_system_name()
{
    return 0;
}

bool tiff_system(Ctx& c)
{
    return fail(c, "No libtiff in this build.");
}

bool tiff_encode(Enc& e)
{
    return efail(e, "No libtiff in this build.");
}

} /* namespace internal */
} /* namespace ti */

#endif
