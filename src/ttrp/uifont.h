/* The painted UI's font (ttrp/DESIGN.md section 1): misc-fixed 6x10,
 * ASCII 32 to 126, built in (uifont.cpp, from tools/ttrp-uifont.py). */
#ifndef TTRP_UIFONT_H
#define TTRP_UIFONT_H

namespace ttrp {

enum {
    k_ui_font_w = 6,
    k_ui_font_h = 10,
    k_ui_font_ascent = 8
};

/* Glyph c - 32, one byte a row, the leftmost pixel in bit 7. */
extern const unsigned char k_ui_font[95][10];

} /* namespace ttrp */

#endif
