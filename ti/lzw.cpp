/*
 * GIF, ti's own: the reader decode_picture() uses (the first image, as
 * palette indices, on every build: IRIX has no giflib, and stb_image
 * expands the palette), and the writer. The LZW patents ran out in 2004.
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

/* The data sub-blocks of an image, read as one stream of bytes. */
struct Blocks {
    const unsigned char* d;
    size_t n, at;
    size_t left;        /* in the current sub-block */
    bool end;

    int next()
    {
        while (!left) {
            if (end || at >= n) {
                end = true;
                return -1;
            }
            left = d[at++];
            if (!left) {
                end = true;
                return -1;
            }
        }
        if (at >= n) {
            end = true;
            return -1;
        }
        left--;
        return d[at++];
    }

    /* Past the rest of the sub-blocks. */
    void skip()
    {
        if (end)
            return;
        at += left;
        left = 0;
        while (at < n) {
            size_t k = d[at++];
            if (!k)
                break;
            at += k;
        }
        end = true;
    }
};

/* Skip sub-blocks from d[at]; the position after the terminator. */
size_t skip_blocks(const unsigned char* d, size_t n, size_t at)
{
    while (at < n) {
        size_t k = d[at++];
        if (!k)
            break;
        at += k;
    }
    return at;
}

} /* namespace */

bool gif_decode(Ctx& c)
{
    const unsigned char* d = c.d;
    size_t n = c.n;
    if (n < 13)
        return fail(c, "GIF: the file ends early.");
    unsigned sw = le16(d + 6), sh = le16(d + 8);
    int packed = d[10], bg = d[11];
    size_t at = 13;
    Palette global;
    if (packed & 0x80) {
        int cn = 2 << (packed & 7);
        if (n - at < (size_t)cn * 3)
            return fail(c, "GIF: the file ends early.");
        global.n = cn;
        for (int i = 0; i < cn; i++) {
            memcpy(global.c[i], d + at + i * 3, 3);
            global.c[i][3] = 255;
        }
        at += (size_t)cn * 3;
    }
    int transparent = -1;
    while (at < n) {
        int b = d[at++];
        if (b == 0x3b)
            break;
        if (b == 0x21) {
            if (at >= n)
                break;
            int label = d[at++];
            if (label == 0xf9 && at + 5 <= n && d[at] >= 4) {
                if (d[at + 1] & 1)
                    transparent = d[at + 4];
                else
                    transparent = -1;
            }
            at = skip_blocks(d, n, at);
            continue;
        }
        if (b != 0x2c)
            return fail(c, "GIF: an unknown block (%d).", b);
        if (n - at < 10)
            return fail(c, "GIF: the file ends early.");
        unsigned fx = le16(d + at), fy = le16(d + at + 2);
        unsigned fw = le16(d + at + 4), fh = le16(d + at + 6);
        int fp = d[at + 8];
        at += 9;
        Palette pal = global;
        if (fp & 0x80) {
            int cn = 2 << (fp & 7);
            if (n - at < (size_t)cn * 3)
                return fail(c, "GIF: the file ends early.");
            pal.n = cn;
            for (int i = 0; i < cn; i++) {
                memcpy(pal.c[i], d + at + i * 3, 3);
                pal.c[i][3] = 255;
            }
            at += (size_t)cn * 3;
        }
        if (!pal.n) {
            /* No colour table at all: grey. */
            pal.n = 256;
            for (int i = 0; i < 256; i++) {
                pal.c[i][0] = pal.c[i][1] = pal.c[i][2] = (unsigned char)i;
                pal.c[i][3] = 255;
            }
        }
        if (sw == 0 || sh == 0) {
            sw = fx + fw;
            sh = fy + fh;
        }
        if (!check_size(c, (long)sw, (long)sh))
            return false;
        if (at >= n)
            return fail(c, "GIF: the file ends early.");
        int min = d[at++];
        if (min < 1 || min > 11)
            return fail(c, "GIF: an LZW code size of %d.", min);
        Indexed& ix = *c.idx;
        if (!ix.alloc((int)sw, (int)sh))
            return fail(c, "Out of memory.");
        /* Outside the image: the transparent colour if there is one,
         * else the background. */
        int fill = transparent >= 0 ? transparent : bg;
        memset(ix.px, fill, (size_t)sw * sh);

        /* LZW. */
        static const int k_max = 4096;
        unsigned short* prefix = (unsigned short*)malloc(k_max * sizeof(unsigned short));
        unsigned char* suffix = (unsigned char*)malloc(k_max);
        unsigned char* stack = (unsigned char*)malloc(k_max + 1);
        if (!prefix || !suffix || !stack) {
            free(prefix);
            free(suffix);
            free(stack);
            ix.clear();
            return fail(c, "Out of memory.");
        }
        int clear = 1 << min, eoi = clear + 1;
        int size = min + 1, next = clear + 2, old = -1;
        unsigned char first = 0;
        for (int i = 0; i < clear; i++) {
            prefix[i] = 0xffff;
            suffix[i] = (unsigned char)i;
        }
        Blocks bl;
        bl.d = d;
        bl.n = n;
        bl.at = at;
        bl.left = 0;
        bl.end = false;
        unsigned long bits = 0;
        int nbits = 0;
        unsigned long total = (unsigned long)fw * fh, done = 0;
        /* The row being written, in interlaced order if so. */
        unsigned x = 0, y = 0;
        int pass = 0;
        bool inter = (fp & 0x40) != 0;
        static const int k_start[4] = { 0, 4, 2, 1 }, k_step[4] = { 8, 8, 4, 2 };
        int maxv = 0;
        while (done < total) {
            while (nbits < size) {
                int byte = bl.next();
                if (byte < 0)
                    break;
                bits |= (unsigned long)byte << nbits;
                nbits += 8;
            }
            if (nbits < size)
                break;              /* the data ends early: keep what came */
            int code = (int)(bits & ((1UL << size) - 1));
            bits >>= size;
            nbits -= size;
            if (code == clear) {
                size = min + 1;
                next = clear + 2;
                old = -1;
                continue;
            }
            if (code == eoi)
                break;
            int sp = 0, cur = code;
            if (old < 0) {
                if (code >= clear)
                    break;          /* damaged */
                stack[sp++] = (unsigned char)code;
                first = (unsigned char)code;
            } else {
                if (code > next || (code == next && next >= k_max))
                    break;          /* damaged */
                if (code == next) {
                    stack[sp++] = first;
                    cur = old;
                }
                while (cur >= clear && sp < k_max) {
                    stack[sp++] = suffix[cur];
                    cur = prefix[cur];
                }
                stack[sp++] = (unsigned char)cur;
                first = (unsigned char)cur;
                if (next < k_max) {
                    prefix[next] = (unsigned short)old;
                    suffix[next] = first;
                    next++;
                    if (next == (1 << size) && size < 12)
                        size++;
                }
            }
            old = code;
            while (sp > 0 && done < total) {
                int v = stack[--sp];
                if (v > maxv)
                    maxv = v;
                unsigned px = fx + x, py = fy + y;
                if (px < sw && py < sh)
                    ix.px[(size_t)py * sw + px] = (unsigned char)v;
                done++;
                if (++x == fw) {
                    x = 0;
                    if (!inter) {
                        y++;
                    } else {
                        y += k_step[pass];
                        while (y >= fh && pass < 3) {
                            pass++;
                            y = k_start[pass];
                        }
                    }
                }
            }
        }
        free(prefix);
        free(suffix);
        free(stack);
        if (done == 0) {
            ix.clear();
            return fail(c, "GIF: the image has no data.");
        }
        if (fill > maxv)
            maxv = fill;
        if (transparent >= 0 && transparent > maxv)
            maxv = transparent;
        /* Every index must have an entry. */
        while (pal.n <= maxv && pal.n < 256) {
            memset(pal.c[pal.n], 0, 3);
            pal.c[pal.n][3] = 255;
            pal.n++;
        }
        if (transparent >= 0 && transparent < pal.n)
            pal.c[transparent][3] = 0;
        ix.pal = pal;
        return true;
    }
    return fail(c, "GIF: there is no image in the file.");
}

bool gif_encode(Enc& e)
{
    const Indexed& ix = *e.idx;
    Out& o = e.out;
    int n = ix.pal.n > 0 ? ix.pal.n : 1;
    int bits = 1;
    while ((1 << bits) < n)
        bits++;
    /* One transparent index: the first entry under half alpha; the
     * pixels of any other such entry are written as it. */
    int transparent = -1;
    unsigned char remap[256];
    for (int i = 0; i < 256; i++)
        remap[i] = (unsigned char)i;
    for (int i = 0; i < ix.pal.n; i++)
        if (ix.pal.c[i][3] < 128) {
            if (transparent < 0)
                transparent = i;
            remap[i] = (unsigned char)transparent;
        }

    o.put(transparent >= 0 ? "GIF89a" : "GIF87a", 6);
    o.le16((unsigned long)ix.w);
    o.le16((unsigned long)ix.h);
    o.byte(0x80 | ((bits - 1) << 4) | (bits - 1));
    o.byte(0);
    o.byte(0);
    for (int i = 0; i < (1 << bits); i++) {
        if (i < ix.pal.n)
            o.put(ix.pal.c[i], 3);
        else
            o.put("\0\0\0", 3);
    }
    if (transparent >= 0) {
        unsigned char gce[8] = { 0x21, 0xf9, 4, 1, 0, 0, 0, 0 };
        gce[6] = (unsigned char)transparent;
        o.put(gce, 8);
    }
    o.byte(0x2c);
    o.le16(0);
    o.le16(0);
    o.le16((unsigned long)ix.w);
    o.le16((unsigned long)ix.h);
    o.byte(0);

    /* LZW, with a hash of (prefix code, byte) to code. */
    int min = bits < 2 ? 2 : bits;
    o.byte(min);
    static const int k_hash = 5003;
    int* hkey = (int*)malloc(k_hash * sizeof(int));
    short* hcode = (short*)malloc(k_hash * sizeof(short));
    if (!hkey || !hcode) {
        free(hkey);
        free(hcode);
        return efail(e, "Out of memory.");
    }
    for (int i = 0; i < k_hash; i++)
        hkey[i] = -1;
    int clear = 1 << min, eoi = clear + 1;
    int size = min + 1, next = clear + 2;
    unsigned char block[256];
    int bn = 0;
    unsigned long acc = 0;
    int nacc = 0;
#define TI_GIF_EMIT(code)                                                                         \
    do {                                                                                          \
        acc |= (unsigned long)(code) << nacc;                                                     \
        nacc += size;                                                                             \
        while (nacc >= 8) {                                                                       \
            block[1 + bn++] = (unsigned char)acc;                                                 \
            acc >>= 8;                                                                            \
            nacc -= 8;                                                                            \
            if (bn == 255) {                                                                      \
                block[0] = 255;                                                                   \
                o.put(block, 256);                                                                \
                bn = 0;                                                                           \
            }                                                                                     \
        }                                                                                         \
    } while (0)
    TI_GIF_EMIT(clear);
    int cur = -1;
    for (int y = 0; y < ix.h; y++) {
        const unsigned char* s = ix.row(y);
        for (int x = 0; x < ix.w; x++) {
            int v = remap[s[x]];
            if (cur < 0) {
                cur = v;
                continue;
            }
            int key = (cur << 8) | v;
            int h = (int)(((unsigned)key * 2654435761U) >> 8) % k_hash;
            while (hkey[h] >= 0 && hkey[h] != key)
                h = h + 1 == k_hash ? 0 : h + 1;
            if (hkey[h] == key) {
                cur = hcode[h];
                continue;
            }
            TI_GIF_EMIT(cur);
            if (next < 4096) {
                hkey[h] = key;
                hcode[h] = (short)next;
                /* The decoder widens its codes one code later than
                 * this table grows. */
                if (next == (1 << size))
                    size++;
                next++;
            } else {
                TI_GIF_EMIT(clear);
                for (int i = 0; i < k_hash; i++)
                    hkey[i] = -1;
                size = min + 1;
                next = clear + 2;
            }
            cur = v;
        }
    }
    if (cur >= 0)
        TI_GIF_EMIT(cur);
    TI_GIF_EMIT(eoi);
    if (nacc > 0) {
        block[1 + bn++] = (unsigned char)acc;
        if (bn == 255) {
            block[0] = 255;
            o.put(block, 256);
            bn = 0;
        }
    }
#undef TI_GIF_EMIT
    if (bn) {
        block[0] = (unsigned char)bn;
        o.put(block, (size_t)bn + 1);
    }
    o.byte(0);
    o.byte(0x3b);
    free(hkey);
    free(hcode);
    return true;
}

} /* namespace internal */
} /* namespace ti */
