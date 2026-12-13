/*
 * ttrf: what both painters share (paint.h): colour arithmetic, the
 * stroke font, bevelled squares.
 */
#include "paint.h"

#include <string.h>

namespace ttrf {

unsigned mix(unsigned a, unsigned b, int t)
{
    if (t <= 0)
        return a;
    if (t >= 255)
        return b;
    unsigned r = (((a >> 16) & 255) * (255 - t) + ((b >> 16) & 255) * t) / 255;
    unsigned g = (((a >> 8) & 255) * (255 - t) + ((b >> 8) & 255) * t) / 255;
    unsigned bl = ((a & 255) * (255 - t) + (b & 255) * t) / 255;
    return (r << 16) | (g << 8) | bl;
}

unsigned lighter(unsigned c, int t)
{
    return mix(c, 0xffffff, t);
}

unsigned darker(unsigned c, int t)
{
    return mix(c, 0x000000, t);
}

namespace {

/* The stroke font: each glyph is polylines on a grid 4 wide and 6 high
 * (y down), a point two digits "xy", polylines apart by spaces. */
struct Glyph {
    char c;
    const char* strokes;
};

const Glyph k_glyphs[] = {
    { 'A', "0602204246 0444" },
    { 'B', "003041423303 334445360600" },
    { 'C', "401001051646" },
    { 'D', "00304145360600" },
    { 'E', "40000646 0333" },
    { 'F', "400006 0333" },
    { 'G', "401001051636454323" },
    { 'H', "0006 4046 0343" },
    { 'I', "1030 2026 1636" },
    { 'J', "4045361605" },
    { 'K', "0006 4004 2246" },
    { 'L', "000646" },
    { 'M', "0600234046" },
    { 'N', "06004640" },
    { 'O', "103041453616050110" },
    { 'P', "06003041423303" },
    { 'Q', "103041453616050110 2446" },
    { 'R', "06003041423303 2346" },
    { 'S', "413010010213334445361605" },
    { 'T', "0040 2026" },
    { 'U', "000516364540" },
    { 'V', "002640" },
    { 'W', "0016233640" },
    { 'X', "0046 4006" },
    { 'Y', "002340 2326" },
    { 'Z', "00400646" },
    { '0', "103041453616050110 4105" },
    { '1', "112026 1636" },
    { '2', "01103041420646" },
    { '3', "01103041423313 334445361605" },
    { '4', "36300444" },
    { '5', "4000033344453606" },
    { '6', "40100105163645443303" },
    { '7', "004016" },
    { '8', "13020110304142331304051636454433" },
    { '9', "43130201103041453606" },
    { ':', "2122 2425" },
    { '.', "2526" },
    { ',', "2516" },
    { '-', "0343" },
    { '+', "0343 2125" },
    { '!', "2023 2526" },
    { '?', "011030414223 2526" },
    { '/', "4006" },
    { '%', "4006 0001 4546" },
    { '\'', "2021" },
    { '(', "30212536" },
    { ')', "10212516" },
    { '<', "300336" },
    { '>', "104316" },
    { '=', "0242 0444" },
    { '_', "0646" },
    { '*', "2024 0123 4103" },
    { 0, 0 }
};

const char* strokes_of(char c)
{
    if (c >= 'a' && c <= 'z')
        c = (char)(c - 'a' + 'A');
    for (int i = 0; k_glyphs[i].c; i++)
        if (k_glyphs[i].c == c)
            return k_glyphs[i].strokes;
    return 0;
}

} /* namespace */

int Painter::text_width(int h, const char* s)
{
    int n = (int)strlen(s);
    if (n == 0)
        return 0;
    /* 4 units a glyph and 2 between, a unit h/6. */
    return (n * 6 - 2) * h / 6;
}

void Painter::text(int x, int y, int h, const char* s, unsigned rgb, bool glow)
{
    int lw = h / 7;
    if (lw < 1)
        lw = 1;
    /* Small letters drown in their own glow. */
    if (h < 18)
        glow = false;
    for (int i = 0; s[i]; i++) {
        const char* st = strokes_of(s[i]);
        int gx = x + i * 6 * h / 6;
        if (!st)
            continue;
        int px = 0, py = 0;
        bool have = false;
        for (const char* p = st;; ) {
            if (*p == ' ' || *p == 0) {
                have = false;
                if (*p == 0)
                    break;
                p++;
                continue;
            }
            if (!p[1])
                break;
            int nx = gx + (p[0] - '0') * h / 6;
            int ny = y + (p[1] - '0') * h / 6;
            if (have) {
                if (glow)
                    glow_line(px, py, nx, ny, rgb, lw);
                else
                    line(px, py, nx, ny, rgb, lw);
            }
            px = nx;
            py = ny;
            have = true;
            p += 2;
        }
    }
}

void Painter::text_centered(int cx, int y, int h, const char* s, unsigned rgb, bool glow)
{
    text(cx - text_width(h, s) / 2, y, h, s, rgb, glow);
}

void Painter::bevel(int x, int y, int s, unsigned base, int alpha)
{
    int b = s / 6;
    if (b < 1)
        b = 1;
    unsigned light = lighter(base, 110), dark = darker(base, 100);
    if (alpha < 255) {
        fill_alpha(x, y, s, s, base, alpha);
        return;
    }
    int top[8] = { x, y, x + s, y, x + s - b, y + b, x + b, y + b };
    int left[8] = { x, y, x + b, y + b, x + b, y + s - b, x, y + s };
    int bottom[8] = { x, y + s, x + b, y + s - b, x + s - b, y + s - b, x + s, y + s };
    int right[8] = { x + s, y, x + s, y + s, x + s - b, y + s - b, x + s - b, y + b };
    polygon(top, 4, light);
    polygon(left, 4, lighter(base, 60));
    polygon(bottom, 4, dark);
    polygon(right, 4, darker(base, 50));
    if (fancy())
        gradient(x + b, y + b, s - 2 * b, s - 2 * b, lighter(base, 30), darker(base, 20));
    else
        fill(x + b, y + b, s - 2 * b, s - 2 * b, base);
}

void Painter::frame(int x, int y, int w, int h, unsigned rgb, int width)
{
    fill(x, y, w, width, rgb);
    fill(x, y + h - width, w, width, rgb);
    fill(x, y, width, h, rgb);
    fill(x + w - width, y, width, h, rgb);
}

} /* namespace ttrf */
