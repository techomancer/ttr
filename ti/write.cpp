/*
 * Writing (ti.h: encode): the dispatcher, which turns a picture into a
 * form the format holds, and the writers of PNG, SGI and XPM. The other
 * writers live with their readers (gif.cpp, ilbm.cpp, pcx.cpp, bmp.cpp,
 * pnm.cpp, jpeg.cpp, tiff.cpp).
 */
#include "internal.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern "C" {
unsigned char* ti_stbiw_zlib(const unsigned char* d, int n, int* out_n);
}

namespace ti {
namespace internal {

Out::~Out()
{
    free(d);
}

bool Out::grow(size_t more)
{
    if (failed)
        return false;
    if (n + more <= cap)
        return true;
    size_t nc = cap ? cap * 2 : 65536;
    while (nc < n + more)
        nc *= 2;
    unsigned char* nd = (unsigned char*)realloc(d, nc);
    if (!nd) {
        failed = true;
        return false;
    }
    d = nd;
    cap = nc;
    return true;
}

void Out::put(const void* p, size_t len)
{
    if (len && grow(len)) {
        memcpy(d + n, p, len);
        n += len;
    }
}

void Out::byte(int b)
{
    if (grow(1))
        d[n++] = (unsigned char)b;
}

void Out::be16(unsigned long v)
{
    byte((int)(v >> 8) & 255);
    byte((int)v & 255);
}

void Out::be32(unsigned long v)
{
    be16((v >> 16) & 0xffff);
    be16(v & 0xffff);
}

void Out::le16(unsigned long v)
{
    byte((int)v & 255);
    byte((int)(v >> 8) & 255);
}

void Out::le32(unsigned long v)
{
    le16(v & 0xffff);
    le16((v >> 16) & 0xffff);
}

unsigned char* Out::release()
{
    unsigned char* r = d;
    d = 0;
    n = cap = 0;
    return r;
}

bool efail(Enc& e, const char* fmt, ...)
{
    if (e.err && e.errlen && !e.err[0]) {
        va_list ap;
        va_start(ap, fmt);
        vsnprintf(e.err, e.errlen, fmt, ap);
        va_end(ap);
    }
    return false;
}

unsigned char* zlib_compress(const unsigned char* d, size_t n, size_t* out_n)
{
    *out_n = 0;
    if (n > 0x7fffffffUL)
        return 0;
    int len = 0;
    unsigned char* z = ti_stbiw_zlib(d, (int)n, &len);
    if (z)
        *out_n = (size_t)len;
    return z;
}

} /* namespace internal */

unsigned char* deflate(const unsigned char* in, size_t n, size_t* out_n)
{
    return internal::zlib_compress(in, n, out_n);
}

namespace internal {

namespace {

bool opaque(const Image& im)
{
    size_t n = (size_t)im.w * (size_t)im.h;
    for (size_t i = 0; i < n; i++)
        if (im.rgba[i * 4 + 3] != 255)
            return false;
    return true;
}

bool pal_opaque(const Palette& p)
{
    for (int i = 0; i < p.n; i++)
        if (p.c[i][3] != 255)
            return false;
    return true;
}

/* ------------------------------------------------------------------ PNG */

void chunk(Out& o, const char* type, const unsigned char* d, size_t n)
{
    o.be32((unsigned long)n);
    size_t start = o.n;
    o.put(type, 4);
    o.put(d, n);
    if (!o.failed)
        o.be32(crc32(o.d + start, n + 4));
}

unsigned paeth(int a, int b, int c)
{
    int p = a + b - c;
    int pa = p > a ? p - a : a - p, pb = p > b ? p - b : b - p, pc = p > c ? p - c : c - p;
    return (unsigned)(pa <= pb && pa <= pc ? a : pb <= pc ? b : c);
}

/* One row filtered with filter f into out (row bytes, bpp bytes a
 * pixel); prev is the row above or 0. The sum of the bytes as signed,
 * for choosing. */
unsigned long filter_row(int f, const unsigned char* row, const unsigned char* prev, size_t len,
                         int bpp, unsigned char* out)
{
    unsigned long sum = 0;
    for (size_t i = 0; i < len; i++) {
        int a = i >= (size_t)bpp ? row[i - bpp] : 0;
        int b = prev ? prev[i] : 0;
        int c = prev && i >= (size_t)bpp ? prev[i - bpp] : 0;
        int v;
        switch (f) {
        case 1: v = row[i] - a; break;
        case 2: v = row[i] - b; break;
        case 3: v = row[i] - ((a + b) >> 1); break;
        case 4: v = row[i] - (int)paeth(a, b, c); break;
        default: v = row[i]; break;
        }
        out[i] = (unsigned char)v;
        signed char s = (signed char)(unsigned char)v;
        sum += (unsigned long)(s < 0 ? -s : s);
    }
    return sum;
}

} /* namespace */

bool png_encode(Enc& e)
{
    const Indexed* ix = e.idx;
    int w = ix ? ix->w : e.rgba->w, h = ix ? ix->h : e.rgba->h;
    int depth = 8, type, bpp;
    if (ix) {
        int n = ix->pal.n;
        depth = n <= 2 ? 1 : n <= 4 ? 2 : n <= 16 ? 4 : 8;
        type = 3;
        bpp = 1;
    } else if (opaque(*e.rgba)) {
        type = 2;
        bpp = 3;
    } else {
        type = 6;
        bpp = 4;
    }
    size_t rowlen = ix ? ((size_t)w * depth + 7) / 8 : (size_t)w * bpp;
    size_t rawlen = (rowlen + 1) * (size_t)h;
    unsigned char* raw = (unsigned char*)malloc(rawlen);
    unsigned char* cur = (unsigned char*)malloc(rowlen * 2);
    unsigned char* trial = (unsigned char*)malloc(rowlen);
    if (!raw || !cur || !trial) {
        free(raw);
        free(cur);
        free(trial);
        return efail(e, "Out of memory.");
    }
    unsigned char* prev = cur + rowlen;
    for (int y = 0; y < h; y++) {
        /* The row as PNG's bytes. */
        if (ix) {
            const unsigned char* s = ix->row(y);
            if (depth == 8) {
                memcpy(cur, s, rowlen);
            } else {
                memset(cur, 0, rowlen);
                int per = 8 / depth;
                for (int x = 0; x < w; x++)
                    cur[x / per] |= (unsigned char)(s[x] << ((per - 1 - x % per) * depth));
            }
        } else {
            const unsigned char* s = e.rgba->row(y);
            if (bpp == 4) {
                memcpy(cur, s, rowlen);
            } else {
                for (int x = 0; x < w; x++)
                    memcpy(cur + x * 3, s + x * 4, 3);
            }
        }
        unsigned char* o = raw + (size_t)y * (rowlen + 1);
        const unsigned char* up = y ? prev : 0;
        if (ix) {
            /* Palettes compress best unfiltered (the PNG book). */
            o[0] = 0;
            memcpy(o + 1, cur, rowlen);
        } else {
            unsigned long best = filter_row(0, cur, up, rowlen, bpp, o + 1);
            o[0] = 0;
            for (int f = 1; f <= 4; f++) {
                unsigned long s = filter_row(f, cur, up, rowlen, bpp, trial);
                if (s < best) {
                    best = s;
                    o[0] = (unsigned char)f;
                    memcpy(o + 1, trial, rowlen);
                }
            }
        }
        memcpy(prev, cur, rowlen);
    }
    free(cur);
    free(trial);
    size_t zn = 0;
    unsigned char* z = zlib_compress(raw, rawlen, &zn);
    free(raw);
    if (!z)
        return efail(e, "Out of memory.");

    Out& o = e.out;
    o.put("\x89PNG\r\n\x1a\n", 8);
    unsigned char ihdr[13];
    ihdr[0] = (unsigned char)(w >> 24);
    ihdr[1] = (unsigned char)(w >> 16);
    ihdr[2] = (unsigned char)(w >> 8);
    ihdr[3] = (unsigned char)w;
    ihdr[4] = (unsigned char)(h >> 24);
    ihdr[5] = (unsigned char)(h >> 16);
    ihdr[6] = (unsigned char)(h >> 8);
    ihdr[7] = (unsigned char)h;
    ihdr[8] = (unsigned char)depth;
    ihdr[9] = (unsigned char)type;
    ihdr[10] = ihdr[11] = ihdr[12] = 0;
    chunk(o, "IHDR", ihdr, 13);
    const char* const* text = e.opt->text;
    for (int i = 0; text && text[i] && text[i + 1]; i += 2) {
        size_t kl = strlen(text[i]), vl = strlen(text[i + 1]);
        if (kl == 0 || kl > 79)
            continue;
        unsigned char* t = (unsigned char*)malloc(kl + 1 + vl);
        if (!t)
            continue;
        memcpy(t, text[i], kl + 1);
        memcpy(t + kl + 1, text[i + 1], vl);
        chunk(o, "tEXt", t, kl + 1 + vl);
        free(t);
    }
    if (ix) {
        int n = ix->pal.n > 0 ? ix->pal.n : 1;
        unsigned char plte[768], trns[256];
        memset(plte, 0, sizeof(plte));
        int last = -1;
        for (int i = 0; i < ix->pal.n; i++) {
            memcpy(plte + i * 3, ix->pal.c[i], 3);
            trns[i] = ix->pal.c[i][3];
            if (trns[i] != 255)
                last = i;
        }
        chunk(o, "PLTE", plte, (size_t)n * 3);
        if (last >= 0)
            chunk(o, "tRNS", trns, (size_t)last + 1);
    }
    chunk(o, "IDAT", z, zn);
    free(z);
    chunk(o, "IEND", 0, 0);
    return !o.failed || efail(e, "Out of memory.");
}

/* ------------------------------------------------------------------ SGI */

namespace {

/* SGI's RLE of n bytes (every step-th of s) into o; its length. */
size_t sgi_rle(const unsigned char* s, int n, int step, unsigned char* o)
{
    size_t at = 0;
    int i = 0;
    while (i < n) {
        /* A run of 3 or more of the same: a repeat; else literals up to
         * the next such run. */
        int run = 1;
        while (i + run < n && run < 127 && s[(i + run) * step] == s[i * step])
            run++;
        if (run >= 3 || i + run == n) {
            if (run == 1) {
                o[at++] = 0x81;
                o[at++] = s[i * step];
            } else {
                o[at++] = (unsigned char)run;
                o[at++] = s[i * step];
            }
            i += run;
            continue;
        }
        int lit = 0;
        while (i + lit < n && lit < 127) {
            if (i + lit + 2 < n && s[(i + lit) * step] == s[(i + lit + 1) * step] &&
                s[(i + lit) * step] == s[(i + lit + 2) * step])
                break;
            lit++;
        }
        o[at++] = (unsigned char)(0x80 | lit);
        for (int k = 0; k < lit; k++)
            o[at++] = s[(i + k) * step];
        i += lit;
    }
    o[at++] = 0;
    return at;
}

} /* namespace */

bool sgi_encode(Enc& e)
{
    const Image& im = *e.rgba;
    int z = opaque(im) ? 3 : 4;
    bool rle = e.opt->compress;
    Out& o = e.out;
    o.be16(474);
    o.byte(rle ? 1 : 0);
    o.byte(1);
    o.be16(3);
    o.be16((unsigned long)im.w);
    o.be16((unsigned long)im.h);
    o.be16((unsigned long)z);
    o.be32(0);
    o.be32(255);
    o.be32(0);
    unsigned char name[80];
    memset(name, 0, sizeof(name));
    o.put(name, 80);
    o.be32(0);
    unsigned char pad[404];
    memset(pad, 0, sizeof(pad));
    o.put(pad, sizeof(pad));
    if (im.w > 65535 || im.h > 65535)
        return efail(e, "SGI images are at most 65535 pixels on a side.");
    if (!rle) {
        for (int c = 0; c < z; c++)
            for (int y = im.h - 1; y >= 0; y--) {
                const unsigned char* p = im.row(y) + c;
                if (!o.grow((size_t)im.w))
                    break;
                for (int x = 0; x < im.w; x++)
                    o.d[o.n++] = p[x * 4];
            }
        return !o.failed || efail(e, "Out of memory.");
    }
    size_t nrows = (size_t)im.h * (size_t)z;
    size_t table = o.n;
    for (size_t i = 0; i < nrows * 2; i++)
        o.be32(0);
    unsigned char* buf = (unsigned char*)malloc((size_t)im.w * 2 + 2);
    if (!buf)
        return efail(e, "Out of memory.");
    size_t k = 0;
    for (int c = 0; c < z; c++)
        for (int y = im.h - 1; y >= 0; y--, k++) {
            size_t len = sgi_rle(im.row(y) + c, im.w, 4, buf);
            unsigned long at = (unsigned long)o.n;
            o.put(buf, len);
            if (o.failed)
                break;
            unsigned char* t = o.d + table + k * 4;
            t[0] = (unsigned char)(at >> 24);
            t[1] = (unsigned char)(at >> 16);
            t[2] = (unsigned char)(at >> 8);
            t[3] = (unsigned char)at;
            t += nrows * 4;
            t[0] = (unsigned char)(len >> 24);
            t[1] = (unsigned char)(len >> 16);
            t[2] = (unsigned char)(len >> 8);
            t[3] = (unsigned char)len;
        }
    free(buf);
    return !o.failed || efail(e, "Out of memory.");
}

/* ------------------------------------------------------------------ XPM */

bool xpm_encode(Enc& e)
{
    static const char k_chars[] =
        " .XoO+@#$%&*=-;:>,<1234567890qwertyuipasdfghjklzxcvbnmMNBVCZASDFGHJKLPIUYTREWQ!~^/()_`'][{}|";
    const int nc = (int)sizeof(k_chars) - 1;
    const Indexed& ix = *e.idx;
    int n = ix.pal.n > 0 ? ix.pal.n : 1;
    int cpp = n <= nc ? 1 : 2;
    Out& o = e.out;
    char line[128];
    static const char k_head[] =
        "/* XPM */\nstatic char *image[] = {\n/* columns rows colors chars-per-pixel */\n";
    o.put(k_head, sizeof(k_head) - 1);
    sprintf(line, "\"%d %d %d %d \",\n", ix.w, ix.h, n, cpp);
    o.put(line, strlen(line));
    for (int i = 0; i < n; i++) {
        char key[3];
        key[0] = k_chars[cpp == 1 ? i : i / nc];
        key[1] = cpp == 1 ? 0 : k_chars[i % nc];
        key[2] = 0;
        const unsigned char* c = ix.pal.c[i];
        if (i < ix.pal.n && c[3] < 128)
            sprintf(line, "\"%s c None\",\n", key);
        else if (i < ix.pal.n)
            sprintf(line, "\"%s c #%02X%02X%02X\",\n", key, c[0], c[1], c[2]);
        else
            sprintf(line, "\"%s c #000000\",\n", key);
        o.put(line, strlen(line));
    }
    o.put("/* pixels */\n", 13);
    for (int y = 0; y < ix.h; y++) {
        if (!o.grow((size_t)ix.w * cpp + 4))
            break;
        o.d[o.n++] = '"';
        const unsigned char* s = ix.row(y);
        for (int x = 0; x < ix.w; x++) {
            int v = s[x];
            if (cpp == 1) {
                o.d[o.n++] = (unsigned char)k_chars[v];
            } else {
                o.d[o.n++] = (unsigned char)k_chars[v / nc];
                o.d[o.n++] = (unsigned char)k_chars[v % nc];
            }
        }
        o.put(y + 1 < ix.h ? "\",\n" : "\"\n", y + 1 < ix.h ? 3 : 2);
    }
    o.put("};\n", 3);
    return !o.failed || efail(e, "Out of memory.");
}

} /* namespace internal */

using namespace internal;

int encode_caps(Format f)
{
    switch (f) {
    case FMT_PNG: return CAN_INDEXED | CAN_RGB | CAN_ALPHA | CAN_MASK;
    case FMT_GIF: return CAN_INDEXED | CAN_MASK;
    case FMT_ILBM: return CAN_INDEXED | CAN_MASK;
    case FMT_PCX: return CAN_INDEXED | CAN_RGB;
    case FMT_BMP: return CAN_INDEXED | CAN_RGB | CAN_ALPHA | CAN_MASK;
    case FMT_JPEG: return CAN_RGB;
    case FMT_SGI: return CAN_RGB | CAN_ALPHA | CAN_MASK;
    case FMT_XPM: return CAN_INDEXED | CAN_MASK;
    case FMT_TIFF: return system_has(FMT_TIFF) ? CAN_INDEXED | CAN_RGB | CAN_ALPHA | CAN_MASK : 0;
    case FMT_PNM: return CAN_RGB | CAN_ALPHA | CAN_MASK;
    default: return 0;
    }
}

const char* format_ext(Format f)
{
    switch (f) {
    case FMT_PNG: return "png";
    case FMT_JPEG: return "jpg";
    case FMT_GIF: return "gif";
    case FMT_TIFF: return "tif";
    case FMT_BMP: return "bmp";
    case FMT_PNM: return "pnm";
    case FMT_SGI: return "rgb";
    case FMT_XPM: return "xpm";
    case FMT_ILBM: return "iff";
    case FMT_PCX: return "pcx";
    default: return "";
    }
}

Format format_of_name(const char* name)
{
    static const struct {
        const char* ext;
        Format f;
    } k_exts[] = {
        { "png", FMT_PNG }, { "jpg", FMT_JPEG }, { "jpeg", FMT_JPEG }, { "jpe", FMT_JPEG },
        { "gif", FMT_GIF }, { "tif", FMT_TIFF }, { "tiff", FMT_TIFF }, { "bmp", FMT_BMP },
        { "dib", FMT_BMP }, { "pnm", FMT_PNM }, { "ppm", FMT_PNM }, { "pgm", FMT_PNM },
        { "pam", FMT_PNM }, { "rgb", FMT_SGI }, { "rgba", FMT_SGI }, { "sgi", FMT_SGI },
        { "bw", FMT_SGI }, { "int", FMT_SGI }, { "inta", FMT_SGI }, { "xpm", FMT_XPM },
        { "iff", FMT_ILBM }, { "ilbm", FMT_ILBM }, { "lbm", FMT_ILBM }, { "pcx", FMT_PCX },
        { 0, FMT_UNKNOWN }
    };
    const char* dot = name ? strrchr(name, '.') : 0;
    if (!dot || strchr(dot, '/'))
        return FMT_UNKNOWN;
    for (int i = 0; k_exts[i].ext; i++) {
        const char* a = dot + 1;
        const char* b = k_exts[i].ext;
        while (*a && *b && (*a | 0x20) == *b) {
            a++;
            b++;
        }
        if (!*a && !*b)
            return k_exts[i].f;
    }
    return FMT_UNKNOWN;
}

bool encode(Format f, const Picture& pic, const EncodeOptions& opt, unsigned char** out,
            size_t* len, char* err, size_t errlen)
{
    *out = 0;
    *len = 0;
    if (err && errlen)
        err[0] = 0;
    Enc e;
    e.idx = 0;
    e.rgba = 0;
    e.opt = &opt;
    e.err = err;
    e.errlen = errlen;
    int caps = encode_caps(f);
    if (!caps)
        return efail(e, "ti cannot write %s files.", format_name(f));
    if (pic.idx.empty() && pic.rgba.empty())
        return efail(e, "There is no picture.");

    Indexed pal_pic;
    Image tr;
    if (pic.indexed()) {
        e.idx = &pic.idx;
        /* Formats without palettes, and palette formats that cannot hold
         * a palette's alpha but can hold alpha as RGBA. */
        bool to_rgb = !(caps & CAN_INDEXED) ||
                      (!pal_opaque(pic.idx.pal) && (caps & CAN_ALPHA) && f != FMT_PNG);
        if (to_rgb) {
            if (!pic.idx.to_rgba(&tr))
                return efail(e, "Out of memory.");
            e.idx = 0;
            e.rgba = &tr;
        }
    } else {
        e.rgba = &pic.rgba;
        if (!(caps & CAN_RGB)) {
            if (!exact_palette(pic.rgba, &pal_pic))
                return efail(e, "%s files hold at most 256 colours, and the picture has more.",
                             format_name(f));
            e.idx = &pal_pic;
            e.rgba = 0;
        }
    }
    if (e.rgba && !(caps & CAN_ALPHA) && !opaque(*e.rgba)) {
        if (e.rgba != &tr) {
            if (!tr.alloc(e.rgba->w, e.rgba->h))
                return efail(e, "Out of memory.");
            memcpy(tr.rgba, e.rgba->rgba, (size_t)tr.w * (size_t)tr.h * 4);
            e.rgba = &tr;
        }
        flatten(&tr, opt.bg);
    }
    int w = e.idx ? e.idx->w : e.rgba->w, h = e.idx ? e.idx->h : e.rgba->h;
    if (w > 65535 || h > 65535) {
        if (f == FMT_GIF || f == FMT_ILBM || f == FMT_PCX || f == FMT_SGI)
            return efail(e, "%s images are at most 65535 pixels on a side.", format_name(f));
    }

    bool ok;
    switch (f) {
    case FMT_PNG: ok = png_encode(e); break;
    case FMT_GIF: ok = gif_encode(e); break;
    case FMT_ILBM: ok = ilbm_encode(e); break;
    case FMT_PCX: ok = pcx_encode(e); break;
    case FMT_BMP: ok = bmp_encode(e); break;
    case FMT_JPEG: ok = jpeg_encode(e); break;
    case FMT_SGI: ok = sgi_encode(e); break;
    case FMT_XPM: ok = xpm_encode(e); break;
    case FMT_TIFF: ok = tiff_encode(e); break;
    case FMT_PNM: ok = pnm_encode(e); break;
    default: ok = efail(e, "ti cannot write %s files.", format_name(f)); break;
    }
    if (ok && e.out.failed)
        ok = efail(e, "Out of memory.");
    if (!ok)
        return efail(e, "The %s file could not be written.", format_name(f));
    *len = e.out.n;
    *out = e.out.release();
    return true;
}

} /* namespace ti */
