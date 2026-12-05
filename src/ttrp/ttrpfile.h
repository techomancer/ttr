/*
 * ttrp's own files (ttrp/DESIGN.md section 9): an IFF FORM TTRP holding
 * all of a picture: its size, mode and aspect, the palette, the ranges,
 * the sprite grid, the view, every layer with its properties and tiles,
 * and the scratch page. Big-endian, chunks padded to even lengths, and
 * unknown chunks skipped, so later versions can add to it:
 *
 *   THDR  u16 version (1), u32 width, u32 height, u8 mode (0 indexed,
 *         1 RGB), u8 0, u16 aspect x, u16 aspect y, u16 layers,
 *         u16 current layer
 *   CMAP  the palette, 4 bytes an entry: R G B A
 *   CRNG  a range, as ILBM has it: u16 0, u16 rate (16384: 60 steps a
 *         second), u16 flags (1 active, 2 reverse), u8 low, u8 high
 *   GRID  u16 cell width, height, x, y, gap x, gap y
 *   VIEW  s32 zoom num, den, x, y, magnifier zoom, its centre x, y,
 *         placed (1: moved by the user)
 *   LAYR  one a layer, bottom first: u8 flags (1 shown, 2 locked, 4
 *         alpha locked, 8 screen door), u8 opacity, u8 blend, u8 name
 *         length, the name, then each tile that is not all clear: u32
 *         its index (row by row), u32 length, the tile's k_tile x k_tile
 *         pixels deflated (zlib), 2 bytes a pixel (index, coverage) or 4
 *         (R G B A)
 *   SPRT  the sprite view (section 6.2): u8 flags (1 on, 2 neighbours
 *         dimmed, 4 the preview goes back and forth, 8 the other view
 *         placed), u8 arrangement (0 sheet, 1 self, 2 chosen), u8 onion
 *         skin depth, u8 the preview's frames a second, u16 the current
 *         cell's column, row, s32 the preview's first and last cell (-1:
 *         the last), s32 the other view's (the picture's while the sprite
 *         view is on) zoom num, den, x, y, then for each of the 9 slots
 *         s16 its chosen cell's column, row (-1: the sheet's)
 *   SCRT  the scratch page: THDR, VIEW, SPRT and LAYR chunks as above
 *         (the palette is the picture's)
 */
#ifndef TTRP_TTRPFILE_H
#define TTRP_TTRPFILE_H

#include <stddef.h>

namespace ttrp {

class Picture;

/* A page's sprite view as the file keeps it (SpriteView's numbers). */
struct FileSprite {
    bool have, on, dim, bounce, placed;
    int arrange, onion, fps, col, row, from, to, num, den, ox, oy;
    int chosen_col[9], chosen_row[9];
    FileSprite()
        : have(false), on(false), dim(true), bounce(false), placed(false), arrange(0), onion(0),
          fps(8), col(0), row(0), from(0), to(-1), num(1), den(1), ox(0), oy(0)
    {
        for (int i = 0; i < 9; i++)
            chosen_col[i] = chosen_row[i] = -1;
    }
};

/* A page's view as the file keeps it (PageView's numbers). */
struct FileView {
    int num, den, ox, oy, mag_num, mag_cx, mag_cy;
    bool placed, have;
    FileSprite sprite;
    FileView() : num(1), den(1), ox(0), oy(0), mag_num(8), mag_cx(0), mag_cy(0), placed(false),
                 have(false) {}
};

/* Whether data starts as a ttrp file. */
bool is_ttrp(const unsigned char* data, size_t len);

/* The picture (and its scratch page and views, if any; 0 for none) as a
 * ttrp file: malloc'd, its length in *len. */
bool save_ttrp(const Picture& pic, const FileView* view, const Picture* scratch,
               const FileView* scratch_view, unsigned char** out, size_t* len, char* err,
               size_t errlen);

/* A ttrp file into pic, and its scratch page into scratch (*has_scratch
 * says whether it had one; scratch may be 0 to skip it). Views are
 * filled when the file has them (FileView::have). */
bool load_ttrp(const unsigned char* data, size_t len, Picture* pic, FileView* view,
               Picture* scratch, FileView* scratch_view, bool* has_scratch, char* err,
               size_t errlen);

} /* namespace ttrp */

#endif
