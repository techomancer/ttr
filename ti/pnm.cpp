/*
 * PNM: ti's reader of PAM (P7, which stb_image does not read) and the
 * writer of P6, or P7 with RGB_ALPHA when the picture has alpha. PAM is
 * also the pipe format of ttrp's external effects.
 */
#include "internal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace ti {
namespace internal {

bool is_pam(const unsigned char* d, size_t n)
{
    return n >= 3 && d[0] == 'P' && d[1] == '7' && (d[2] == '\n' || d[2] == '\r');
}

bool pam_decode(Ctx& c)
{
    const unsigned char* d = c.d;
    size_t n = c.n, at = 3;
    long w = -1, h = -1, depth = -1, maxval = -1;
    bool ended = false;
    while (at < n && !ended) {
        /* One header line. */
        char line[128];
        size_t k = 0;
        while (at < n && d[at] != '\n') {
            if (k + 1 < sizeof(line))
                line[k++] = (char)d[at];
            at++;
        }
        at++;
        line[k] = 0;
        if (line[0] == '#' || line[0] == 0)
            continue;
        if (strncmp(line, "ENDHDR", 6) == 0)
            ended = true;
        else if (strncmp(line, "WIDTH ", 6) == 0)
            w = atol(line + 6);
        else if (strncmp(line, "HEIGHT ", 7) == 0)
            h = atol(line + 7);
        else if (strncmp(line, "DEPTH ", 6) == 0)
            depth = atol(line + 6);
        else if (strncmp(line, "MAXVAL ", 7) == 0)
            maxval = atol(line + 7);
    }
    if (!ended)
        return fail(c, "PAM: the header has no end.");
    if (!check_size(c, w, h))
        return false;
    if (depth < 1 || depth > 4 || maxval < 1 || maxval > 65535)
        return fail(c, "PAM: depth %ld, maxval %ld.", depth, maxval);
    int bytes = maxval > 255 ? 2 : 1;
    size_t need = (size_t)w * (size_t)h * (size_t)depth * (size_t)bytes;
    if (at > n || n - at < need)
        return fail(c, "PAM: the file ends early.");
    if (!c.out->alloc((int)w, (int)h))
        return fail(c, "Out of memory.");
    const unsigned char* s = d + at;
    unsigned char* o = c.out->rgba;
    size_t np = (size_t)w * (size_t)h;
    for (size_t i = 0; i < np; i++, o += 4) {
        unsigned v[4];
        for (int k = 0; k < depth; k++) {
            unsigned long x = bytes == 2 ? ((unsigned long)s[0] << 8) | s[1] : s[0];
            s += bytes;
            v[k] = (unsigned)((x * 255 + (unsigned long)maxval / 2) / (unsigned long)maxval);
        }
        if (depth <= 2) {
            o[0] = o[1] = o[2] = (unsigned char)v[0];
            o[3] = depth == 2 ? (unsigned char)v[1] : 255;
        } else {
            o[0] = (unsigned char)v[0];
            o[1] = (unsigned char)v[1];
            o[2] = (unsigned char)v[2];
            o[3] = depth == 4 ? (unsigned char)v[3] : 255;
        }
    }
    return true;
}

bool pnm_encode(Enc& e)
{
    const Image& im = *e.rgba;
    size_t np = (size_t)im.w * (size_t)im.h;
    bool alpha = false;
    for (size_t i = 0; i < np && !alpha; i++)
        alpha = im.rgba[i * 4 + 3] != 255;
    char hdr[160];
    if (alpha)
        sprintf(hdr, "P7\nWIDTH %d\nHEIGHT %d\nDEPTH 4\nMAXVAL 255\nTUPLTYPE RGB_ALPHA\nENDHDR\n",
                im.w, im.h);
    else
        sprintf(hdr, "P6\n%d %d\n255\n", im.w, im.h);
    Out& o = e.out;
    o.put(hdr, strlen(hdr));
    if (alpha) {
        o.put(im.rgba, np * 4);
    } else if (o.grow(np * 3)) {
        for (size_t i = 0; i < np; i++) {
            memcpy(o.d + o.n, im.rgba + i * 4, 3);
            o.n += 3;
        }
    }
    return !o.failed || efail(e, "Out of memory.");
}

} /* namespace internal */
} /* namespace ti */
