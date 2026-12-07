# ttrpaint: the ttr pixel painter

ttrpaint (the program is `ttrp`) is a paint program for pixel art,
for IRIX and Linux. Its model is Deluxe Paint II to IV on the Amiga: the
picture fills the screen, every tool is one key, the brush is anything
you cut out of the picture, the magnifier sits beside the picture at its
real size, and the palette is something you work with (ranges, shading,
cycling), not a list of colours.

What it adds for 2026:

- True colour images with alpha, beside paletted ones.
- Sprite sheets: the image divided into cells, and a sprite view that
  shows one cell with chosen cells around it, to see how it tiles.
- Layers, few and simple.
- Selections by shape, colour and lasso, not only rectangles.
- Filters, built in and as external programs.
- Today's file formats beside the Amiga's and DOS's.

What it is not: Photoshop (no adjustment layers, no layer groups, no
16-bit channels, no colour management), and not an animation suite (no
timeline; a sheet's cells can be played as a preview, section 6.5).

| Module | Role in ttrp |
|---|---|
| [`ti/`](../ti/DESIGN.md) | reading and writing every format; new: paletted images kept paletted, ILBM, PCX, and the writers (section 9) |
| `tw/` | the visual, `ClientImage`, `PixelFormat` (moved from ttrv), the `TwCanvas` widget (section 8); BDF fonts for the text tool |
| `tf/` | file access, as in every ttr program |
| `tx/` | window helpers, Settings pages, app icon |
| `ui`, `uipaint` | the painted UI: menus, toolbox, palette, status line, and the drawing they share (section 1) |
| `paled` | the palette editor and the colour picker, painted (section 1) |
| Motif | the dialogs (files, text, new picture, questions), for now |

The rules are the rest of ttr's: C++98 for MIPSpro 7.4 and
`g++ -std=c++98 -pedantic`, no STL, no exceptions, Motif 2.1 as the
floor. ttrp is single-threaded, like ttr: painting touches a few
thousand pixels at a time, and the long jobs (filters) run as other
processes or in Xt work procedures with a progress bar.

---

## 1. The window

Full screen is the main mode. The window mode is the same layout in a
normal top-level window.

```
+--------------------------------------------------------------------+
| Project  Edit  Select  Brush  Mode  Picture  Layer  Prefs   name   |
+---+--------------------------------+-------------------------------+
|/ ~|                                |                               |
|[]#|                                |                               |
|O T|   the picture, at its zoom     |   the magnifier:              |
|A .|                                |   the same picture at         |
|...|                                |   8x, fat pixels, around      |
|FG |                                |   the pointer                 |
|BG |                                |                               |
|pal|                                |                               |
+---+--------------------------------+-------------------------------+
| 12,34  #17 C0 80 40   Freehand  Matte  1:1   64x64 cell 3,1         |
+--------------------------------------------------------------------+
```

- **The picture** takes the window; everything else lies over it.
- **The toolbox** is a narrow column on the left, for the right-handed
  (Prefs > Toolbox on the Left, or the `toolboxSide` resource, puts it
  on the right, where DPaint had it): the tools in pairs, the built-in
  brushes, the colours (FG over BG), and under them the palette as a
  grid of swatches. Left click sets FG, right click BG, a double click
  opens the palette editor on that entry, and a middle click a small
  colour picker for it (on FG or BG: for that colour).
- **The palette editor** is painted too, over the picture, so in a CI
  window it shares the picture's colormap and shows every entry exactly,
  and edits show live in the picture (by `XStoreColors` in CI). It is not
  modal: you can paint while it is open. The colour field and sliders
  need colours outside the palette: TrueColor shows them exactly; a CI
  window with an RGB picture dithers to its cube; a 12-bit CI window with
  an indexed picture keeps a 12-level cube of its own in entries 256 to
  1983 for them; an 8-bit one shows the nearest palette entries.
- **The menu bar** is on top and **the status line** at the bottom. The
  status line shows the pointer's position, the colour under it, the
  tool, the mode, the zoom, and the cell in sprite mode.
- **Dock panes** for the things DPaint did not have: Layers, Sheet (the
  sprite sheet as a whole, section 6), Preview (section 6.5). They are
  closed by default, and are painted like the rest.
- **`` ` ``** (the key under Esc, and F10 as in DPaint) hides and shows
  everything but the picture: menu bar, toolbox, status line and
  panes. They lie **over** the picture, in a window as in full screen,
  and the picture is fitted to the room they leave whether they are
  shown or not, so it does not move when they come and go. They fade
  out and in over four frames (about 60 ms), the first drawn on the key
  press itself, so the key feels immediate.
- **Alt+Enter** switches between full screen and a window, as in ttrv.
  Full screen is EWMH `_NET_WM_STATE_FULLSCREEN`, set before every map
  (ttrv's lesson), so it covers the taskbar.

**The painted UI** (decided 2026-12-02). As in DPaint, the menus and the
toolbox are drawn by the program in the picture's own screen mode, as
pixels, not with the toolkit's widgets:

- **Where:** `ui` draws into the canvas's frame after the picture and
  its overlays, so the UI is in the same window, visual and colormap as
  the picture. On IRIX that means the toolbox and the picture share the
  colour index window: the colormap no longer switches between them.
- **Pixels:** each UI pixel is u x u window pixels, u a whole number:
  the screen's height / 400 (2 on 1080p and on the Indy's 1280 x 1024,
  1 below 800 lines), or the `uiPixel` resource. The font is misc-fixed
  6x10 (public domain), built in (`uifont.cpp`, made by
  `tools/ttrp-uifont.py`); the icons are 15 x 11 one-bit pictures kept
  as text in `uiicons.cpp`, which replaces milestone 9's icon plan.
- **Colours:** a colour scheme, chosen in Prefs > Colour Scheme or with
  the `uiScheme` resource: **Stone** (light grey, bevelled, blue
  highlight), **Charcoal** (dark grey, bevelled, amber highlight), **Ink**
  (flat black with white lines). A scheme is seven colours (face,
  light, dark, ink, dim, highlight, highlight ink) plus the colour
  around the picture. They are overlays (section 8): exact in 12-bit
  CI and TrueColor, in 8-bit CI the palette's unused entries or else
  its nearest colours, as DPaint's menus took the picture's.
- **The fade:** in TrueColor each step blends the UI over the picture
  (a quarter more each frame). In colour index windows there is no
  alpha, so each step shows a quarter more of the UI's pixels through a
  4 x 4 ordered screen door: a dissolve. A GL renderer (milestone 9)
  makes the UI a texture with alpha and changes only this compositing.
- **Menus:** a click on a title opens it, a click on an item or a
  press, drag and release chooses it; Alt and the title's underlined
  letter or Shift+F10 open a menu from the keys, the arrows move, Enter
  chooses, Esc closes. Open menus show even while the UI is hidden.
  Toggles show a check, radio items a diamond, items that cannot be
  used now are dimmed, and Undo and Redo name the step.
- **Dialogs** (open, save, new picture, text, the number prompts,
  questions) stay Motif for now; painted requesters may follow.

**The scratch page.** Every picture has a scratch page beside it, which
is DPaint's spare page: same size, same mode, **same palette**. `Tab`
swaps between the picture and its scratch page. It is the place to try
a detail, keep a few brushes lying around, or draw a variant, and then
cut what works with `b` (or Ctrl+C) and swap back to paint it in. The
scratch page has a single layer and its own undo. Picture > Copy to
scratch puts the picture there (DPaint's `J`). Because the palette is
shared, a brush moves between the two without any remapping. The
scratch page is saved in ttrp files (section 9), and is empty for
pictures read from other formats.

A window can have several pictures open. The Picture menu lists them,
and Ctrl+Tab goes to the next one. Brushes belong to the program, not
to a picture, so a brush cut in one paints in another. Brush > Remap
maps it to the new palette.

## 2. Keys

**The left hand stays on the keyboard and the right on the mouse.**
Everything used every few seconds is in reach of the left hand without
moving it: the tools, the colours, undo, the magnifier, the scratch
page and the UI toggle. That means `` ` `` to `5`, `q` to `t`, `a` to
`g`, `z` to `b`, Tab, Esc, F1 to F4, and the modifiers.

The letters are DPaint's where DPaint's key was already on the left;
most of its tools were. DPaint's right-hand keys still work as
aliases, so DPaint fingers find their way. Shift gives a tool's other
form (filled shapes, or select by that shape). A tool's settings are
opened by a right click on its toolbox button, as in DPaint. Ctrl is
kept for the conventions every other program shares (Ctrl+S, Ctrl+Z,
Ctrl+C, Ctrl+V).

| Key (left hand) | Action | DPaint alias |
|---|---|---|
| `` ` `` | menus and tools hidden / shown | F10 |
| `Esc` | drop the shape being drawn, the selection, the cut brush | |
| `Tab` | picture / scratch page | `j` |
| `Shift+Tab` | colour cycling on and off | (DPaint's Tab) |
| `1` `2` | FG: the previous / next palette entry | `[` `]` |
| `Shift+1` `Shift+2` | BG: the previous / next palette entry | `{` `}` |
| `3` | pick a colour (left button FG, right BG) | `,` |
| `Shift+3` | the 1-pixel brush | `.` |
| `4` / `Shift+4` | the magnifier on and off / centre it on the pointer | `m` / `n` |
| `5` / `Shift+5` | magnifier zoom in / out | `>` `<` |
| `q` | curve | |
| `w` / `W` | polygon / filled | |
| `e` / `E` | ellipse / filled | |
| `r` / `R` | rectangle / filled | |
| `t` | text | |
| `a` | airbrush | |
| `s` / `S` | dotted freehand / select a rectangle | |
| `d` / `D` | freehand / select freehand (lasso) | |
| `f` / `F` | fill / select the connected colour (magic wand) | |
| `g` / `G` | snap to grid on and off / grid lines shown | |
| `z` / `Z` | brush: turn 90 degrees / rotate freely | |
| `x` / `X` | brush: flip left-right / top-bottom | `x` / `y` |
| `c` / `C` | circle / filled | |
| `v` | straight line | |
| `b` / `B` | brush: cut a rectangle (or the selection) / the previous brush | |
| `Ctrl+Z` / `Ctrl+Shift+Z` | undo / redo | `u` / `U` |
| `F1` to `F4` | mode: Matte, Color, Replace, Smear | |
| `Space` (held) | pan by dragging | |
| `Alt+Enter` | full screen / window | |

Less frequent actions are on the right hand or in the menus, where
DPaint had them:

| Key | Action |
|---|---|
| `F5` to `F8` | mode: Shade, Blend, Cycle, Smooth |
| `+` `-` (and Shift+wheel) | built-in brush larger, smaller |
| `h` / `H` | brush: half / double size |
| `o` | brush: outline in FG |
| `/` / `?` | symmetry on and off / its settings |
| `p` | palette editor |
| `k` | clear to BG (undoable) |
| wheel | zoom the view under the pointer |
| arrows | pan; with Ctrl, to the next cell in sprite mode |
| `PgUp` `PgDn` | sprite mode: the previous / next cell in reading order |
| `Ins` / `Del` | layer: new / delete; `Alt+Up` `Alt+Down` the layer above / below |

Keys are bound through one table, by key position on a US layout,
not by the character the key types. Later, a **left-handed mode** can
be one setting that mirrors the table to the right half of the
keyboard (`q` to `p`, `a` to `;`, `1` to `0`, `` ` `` to Backspace, and
so on), with the mouse in the left hand. Section 11 lists the DPaint
keys to check against the DPaint IV manual.

The left button paints in FG and the right in BG, in every tool. With
a brush cut from the picture, the right button paints the brush's shape
in BG, as in DPaint. Shift while dragging keeps lines to 45 degrees
and shapes square or round.

## 3. The picture

### 3.1 Modes

Every picture is in one of two modes:

- **Indexed:** a palette of up to 256 entries, each RGBA, and pixels
  stored as two bytes, the index and its coverage (shown or clear). The
  coverage makes a layer's clear pixels independent of the palette, so
  an opaque GIF that uses index 0 everywhere still layers. A palette
  entry's alpha covers PNG's tRNS and GIF's transparent index: on
  loading, pixels of an entry with no alpha become clear; on saving,
  clear pixels take the first entry with no alpha, which is added if
  there is none and the palette has room. No index is special.
- **RGB:** 8-bit RGBA, alpha straight (not premultiplied). An RGB
  picture has a palette too, which serves as its swatches. Ranges,
  Shade and gradients work from it the same way.

Picture > Mode changes the mode. Indexed to RGB loses nothing. RGB to
indexed quantizes to N colours (Wu's quantizer), or maps to the current
palette, in both cases with a choice of dither: none, ordered, or
Floyd-Steinberg. 16 bits a channel and other colour spaces are not
supported; files that have them are reduced to 8 bits when read.

A picture also has a **pixel aspect** (width / height). ILBM's BMHD
carries it, since a 320x200 Amiga picture has tall pixels. View >
Correct aspect shows the pixels that shape, and is off by default.

### 3.2 Storage: tiles

Each layer is stored in 64 x 64 tiles. A tile that is entirely
transparent is not stored, and tiles are shared by reference count:

- A large sheet with a few sprites on it costs little memory. On the
  Indy (256 MB), eight layers of 4096 x 4096 RGBA would not fit stored
  flat.
- **Undo** is copy-on-write: a stroke copies only the tiles it changes,
  and the undo record keeps the old ones. Undo and redo swap tiles,
  and nothing is recomputed. Palette changes, layer changes, the grid
  and resizing are records of their own. Undo keeps steps until it
  reaches its memory budget (`undoMegabytes`), with no fixed count.
- The views keep **dirty rectangles**: a dab redraws only the window
  pixels it touched.

A picture can be up to 16384 pixels on a side and `ti::k_max_pixels`
(32 Mpixel) in all.

## 4. Painting

### 4.1 Brushes

A brush is a small image in the picture's mode, with a mask, and a
handle (its centre by default). There are two kinds:

- **Built-in brushes:** round and square in sizes 1 to 32 (`+` `-`),
  and a few dithered ones.
- **Cut brushes** (`b`): drag a rectangle, or use `b` with a selection
  (section 5) to take its exact shape. In Matte mode the BG colour
  becomes transparent, as in DPaint. Beyond that, a pixel's own alpha
  is respected in RGB pictures, and a palette entry's alpha in indexed
  ones.

Brush transforms (the Brush menu and the keys in section 2): flip,
turn, rotate by any angle, half, double, scale to a size, outline, and
trim the outline. Rotation and scaling keep pixel art clean with
RotSprite's method (scale up 8x with Scale2x, rotate by the nearest
pixel, scale down), and plain nearest-pixel is an option. Brush >
Remap maps a brush taken from another page to this page's palette.
Brushes can be saved and loaded as files in any format ttrp writes.

### 4.2 Modes (F1 to F8)

| Mode | What a dab does |
|---|---|
| Matte | the brush with its transparent pixels left out |
| Color | the brush's shape in FG (right button BG) |
| Replace | the whole rectangle, transparent pixels included |
| Smear | drags the picture's pixels along the stroke |
| Shade | each pixel one step up (left button) or down (right) the range FG is in |
| Blend | mixes the brush with the picture (RGB: by opacity; indexed: to the nearest entry in the range) |
| Cycle | each dab takes the next colour of the range |
| Smooth | averages each pixel with its neighbours (indexed: nearest entry in the range) |

There are also three toggles that work in every mode:

- **Pixel perfect** (freehand): no doubled corners in 1-pixel lines,
  which is Aseprite's idea. On by default for the 1-pixel brush.
- **Lock alpha:** paint only where the layer is already opaque.
- **Opacity** (RGB pictures): the dab's strength, 1 to 100%.

### 4.3 Fills

`f` fills the connected area of the colour clicked. The area is
taken from the layer, or from what is shown (all visible layers);
which one is a setting. `F` opens the fill settings:

- **Solid.**
- **Gradient:** through the range FG is in, horizontal, vertical, along
  a drawn line, or round from a point. It can follow the shape of the
  area (DPaint's contour fill). The dither is none, ordered (Bayer
  4 x 4 or 8 x 8), or random, as DPaint's dither slider did.
- **Pattern:** the current brush, tiled.

Filled shapes (`R`, `C`, `E`, `W`) use the same settings. With a brush
bigger than one pixel (a built-in one, a cut one, text) they also get
the unfilled shape's outline in that brush, over the fill, so the brush
is never ignored; a pattern fill already paints with the brush, so it
gets none.

### 4.4 Symmetry

`/` turns symmetry on, and `?` sets it:

- **Mirror:** left-right, top-bottom, or both. The axis is set by
  clicking, or by the picture's centre.
- **Point:** N copies around a centre (2 to 32), each optionally
  mirrored, as DPaint's Point symmetry did.
- **Tile:** every dab repeated at the grid's spacing (DPaint's Tile
  symmetry). With the sprite grid, a stroke in one cell paints the
  same place in every cell.

In sprite mode the centre is the cell's centre, so a face drawn in any
cell is mirrored within that cell.

### 4.5 Grid

`g` snaps to the grid, and `G` sets its spacing and offset. It is the
sprite grid when one is set. Pixel lines show at 8x and above, and
cell lines at every zoom (View > Grid lines).

### 4.6 Text

`t` types with a BDF font (`tw/bdf`, the reader ttrt uses; the fonts
in `data/` and any `.bdf` the user picks). The text becomes a brush,
so it can be placed, flipped or outlined like any other brush. No
anti-aliasing: these are pixel fonts.

## 5. Selections

A selection is a mask: one byte a pixel, so RGB pictures can have soft
edges, while in indexed pictures it is only on or off. It is shown with
marching ants. While there is a selection, painting stays inside it.

| Tool | Selects |
|---|---|
| rectangle `S` | a rectangle |
| ellipse (toolbox, Select menu) | an ellipse |
| lasso `D` | freehand; click by click for a polygon |
| magic wand `F` | the connected area of the colour clicked (RGB: within a tolerance) |
| by colour (Ctrl+click with the wand) | every pixel of that colour, connected or not (so with the wand the right button takes away, not Ctrl) |
| from layer | the layer's opaque pixels |

Shift adds to the selection, Ctrl takes away from it, and both
together keep only the overlap. The Select menu has all, none, invert,
grow and shrink by N pixels, and border.

What a selection is for:

- `b` cuts it to a brush, with its shape.
- Dragging inside it, with any select tool, moves its pixels, which
  float until dropped (Enter, or a click outside).
- Effects (section 7) apply inside it.
- Copy and paste go through the X CLIPBOARD as `image/png`, so pictures
  come and go to GIMP, browsers and other programs. Pasting gives a
  brush.

## 6. Sprite sheets

### 6.1 The grid

Sprite > Grid divides the picture into cells:
- cell width and height;
- offset of the first cell;
- gap between cells.

That covers the sheets games use. The grid is saved in ttrp's own
files, and as a tEXt chunk in PNG (`ttrp:grid 16x16+0+0 gap 0x0`), so
it survives a PNG round trip. A grid with cells of differing sizes is
not supported.

### 6.2 The sprite view

Sprite > Sprite view (`Ctrl+T`) shows one cell, the **current cell**,
in the middle of its eight neighbours, 3 x 3 cells.
Only the current cell can be painted. Each neighbour shows one of:

- **Sheet:** the cell next to it on the sheet. This is the default.
- **Self:** the current cell again, to see whether it tiles. In this
  arrangement, painting on a neighbour paints the current cell at the
  same position modulo the cell size, so a stroke can cross the seam
  and come back on the other side. This is how seamless tiles are made.
- **Chosen:** a cell picked for that place (click the neighbour, then a
  cell in the Sheet pane). This shows how grass meets water.

The arrangement is a property of the view, saved with the picture.
Neighbours are drawn dimmed (Sprite > Dim Neighbours, on). The cell lines
show the edges.

Ctrl+arrows move to the cell next to the current one. PgUp and PgDn go
through the cells in reading order, which is the order of animation
frames.

### 6.3 The magnifier in sprite mode

The two halves of the window are two views, and each has a kind
(picture or sprite view) and a zoom of its own. In sprite mode the
default is the arrangement at 4x on the left and the current cell at
the largest zoom that fits on the right. The magnifier then needs no
following of the pointer, because the cell fits. `m` and `<` `>` work
as everywhere.

### 6.4 Onion skin

Sprite > Onion skin shows the previous and next N cells under the
current one, faded or as a screen door, tinted red and blue. Only the
current cell is painted.

### 6.5 Preview

The Preview pane plays a run of cells (from, to, frames a second,
looping or back and forth), at its own zoom. It is not an editor. It
is also where colour cycling can be seen in a window that is not the
picture.

### 6.6 In and out

- **Import cells:** read several files into consecutive cells. The grid
  is set from the first file's size if there is none.
- **Export cells:** each cell to its own file (`name_%03d.png`), in any
  format ttrp writes.
- Layers cover the whole sheet, so an outline layer and a colour layer
  hold every sprite's outline and colour.

## 7. Layers

The Layers pane lists them top first, each with a small picture. A
layer has:
- a name;
- shown or hidden;
- locked (no painting);
- lock alpha;
- an opacity;
- a combine method.

| Combine | RGB pictures | Indexed pictures |
|---|---|---|
| Normal | alpha blending, with the opacity | the layer's opaque pixels cover what is below |
| Screen door | the opacity as an ordered dither: each pixel shows or doesn't | the same, and the result stays in the palette |
| Multiply, Screen, Overlay, Add, Lighten, Darken | as their usual formulas | not offered (the result would leave the palette) |

So an indexed picture always shows, and saves, colours of its own
palette. That is what makes palette cycling and exact palette files
possible with layers.

The Layer menu (and `Ins`/`Del`) has: new, duplicate, delete, merge
down, flatten, up, down, new from selection, and to a new page.
Layers are all the picture's size. There are no groups and no
adjustment layers.

Formats that keep layers: ttrp's own, and TIFF's pages. Every other
format gets the flattened picture, from the shown layers, and ttrp
says so when it saves.

## 8. Display

Display reuses ttrv's code, with what a paint program needs on top.

- **Moves from ttrv to tw** (ttrv unchanged in behaviour; as built,
  only `PixelFormat` moved, see milestone 3):
  - `PixelFormat` (`src/ttrv/pixels.*`): RGBA into any TrueColor or
    DirectColor layout, and the dithered colour cube for PseudoColor.
  - `render_view` (`src/ttrv/render.*`): a picture at any zoom and
    position into a window-sized frame.
  - The checkerboard, the EWMH full screen, and the settle delay for
    resizes.
- **New in render_view:**
  - A **nearest** filter for every zoom of 1 or more. Pixel art must
    stay sharp, so it never uses bilinear. Below 1:1 there is a choice
    between averaging and nearest.
  - Rendering a **rectangle** of the frame only, for the dirty
    rectangles.
  - A **checkerboard** behind transparency.
  - Pixel and cell lines.
- **Colour index (CI) windows.** A window's visual does not have to
  be the desktop's. When the server offers a PseudoColor visual, the
  picture's views use the deepest one, even on a TrueColor desktop.
  IRIX servers offer them on SGI's boards. 12-bit CI (4096 entries) is
  used where the board has it, else 8-bit. Each view window gets a
  colormap of its own, named on `WM_COLORMAP_WINDOWS`; the painted UI
  is drawn in the same window (section 1), and only Motif's dialogs
  stay on the default visual. The picture's colours are right while the
  pointer is in its window, which is how IRIX programs have always
  behaved.
  - **12-bit CI** gives 16 banks of 256 entries:
    - bank 0 is the picture's palette, exact, and the scratch page
      shares it;
    - one bank holds the palette dimmed, for the sprite view's
      neighbours;
    - two hold it tinted red and blue, for the onion skin;
    - one holds the checkerboard, the pixel and cell lines, the
      selection's ants, the magnifier's frame and the UI's colour
      scheme.

    Every view is drawn in indices plus a bank's offset, with nothing
    computed per pixel. Colour cycling is `XStoreColors` on the
    range's entries in each bank, so the hardware does it for free, as
    on the Amiga.
  - **8-bit CI:** the palette fills the colormap. Entries the picture
    does not use carry the overlay colours; when all 256 are used, the
    overlays take the nearest entries. The sprite view's neighbours are
    dimmed with a screen door instead of a bank. Cycling is
    `XStoreColors`, as in 12-bit.
  - **RGB pictures in a CI window** are ordered-dithered to a colour
    cube: 16 x 16 x 16 in 12-bit, which is nearly smooth, or ttrv's
    cube in 8-bit.
- **TrueColor only** (Linux: Xorg offers no PseudoColor visuals today).
  The composite of an indexed picture stays in indices (section 7 makes
  that possible), and an index-to-pixel table turns it into the frame.
  The sprite view's dimmed and tinted cells are more tables. Colour
  cycling changes the tables and converts the visible frame again,
  without compositing anything.
- **Checked with `xdpyinfo`:** the Octane VPro (Odyssey, VPRO/B/32)
  runs a 24-bit TrueColor default visual and offers ten 12-bit
  PseudoColor visuals beside 8, 12, 15, 24 and 30-bit TrueColor; ttrp's
  picture and swatches there are 12-bit PseudoColor windows in a 24-bit
  window, with exact palette colours (checked 2026-12-02). The Indy
  guest (as iris emulates it) offers 12-bit PseudoColor (4096 entries)
  and 24-bit TrueColor beside its 8-bit PseudoColor default. The
  Indigo2 High IMPACT is still to be checked.
- **Keeping up with the pointer** (milestone 4c). Drawing costs window
  pixels, painting costs picture pixels, and on an Indy getting pixels
  to the server costs most of all; so as little as possible is drawn
  and put, and never more often than the screen can show it.
  - **Exact damage for shapes.** A shape being dragged is painted as an
    undo step and taken back at the next motion. Before taking it back
    the layer's tile pointers are kept (tiles are shared, so this is
    free); after the new shape is painted, each tile is compared with
    its old self in bands of 16 rows, and only what differs is damaged.
    A rectangle dragged out one pixel damages two thin strips, not the
    rectangle.
  - **One frame for a burst of events.** The window is drawn once the
    events queued are handled (an Xt work procedure), or at once when
    the last frame is 30 ms old, so a flood of motion still shows
    progress. Damage rectangles join when they overlap or lie side by
    side; when the list (16) is full, a new one joins the rectangle
    that grows least.
  - **Motion coalescing by tool.** Where only the latest position
    counts (shapes, rectangles, moving a selection, panning, the pointer
    without a drag), a motion event followed by another in the same
    window is dropped for it. Freehand, dots, the airbrush and the lasso
    get every point. Only the head of the queue is looked at, so a
    release is never moved before a motion.
  - **The renderer** works out each picture pixel's window pixel once
    and fills its run of window columns, writing straight into the
    frame (per window pixel only where the CI dither or the
    checkerboard needs it). Compositing walks tile spans instead of
    looking pixels up one by one. Solid fills write whole spans and
    leave tiles that do not change alone.
  - **Measuring.** `TTRP_TRACE=1` prints a line for each drag: events
    handled, the time spent on them and waiting for the server, the
    slowest, the window pixels drawn and how far ttrp was behind the
    pointer at the release. `make build/ttrp_bench` builds a benchmark
    of whole frames and shape drags (`put`: to a window too), and
    `ttrp_bench check` compares two builds' output and checks that the
    damage of every shape tool is exact.
- **GL** (`src/ttrv/glpaint`): later (section 10). Painting needs
  `glTexSubImage2D` for the dirty tiles, which every GL has. The soft
  path is the floor, and it is fast enough when only dirty rectangles
  are redrawn.

## 9. Files

ttrp's own format is an **IFF** file, `FORM TTRP`, which is Electronic
Arts' container from 1985 and DPaint's own family:

- `THDR`: size, mode, aspect.
- `CMAP`: the palette, RGBA (four bytes an entry, unlike ILBM's).
- `CRNG`: ranges, ILBM's chunk as is.
- `GRID`: the sprite grid.
- `VIEW`: the zoom and the magnifier.
- `SPRT`: the sprite view (section 6): on or off, the current cell, the
  arrangement and chosen cells, the onion skin, the preview, and the
  zoom of the other kind of view.
- `SCRT`: the scratch page, as a body of its own (`THDR`, `VIEW`,
  `SPRT`, `LAYR`s), since it can have layers too.
- One `LAYR` chunk per layer: its properties, then its tiles,
  deflated.

Unknown chunks are skipped, so later versions can add to it. As built,
each tile is its own deflate stream (a tile at a time in memory), by
`ti::deflate`, the compressor ti's PNG writer already had (stb's), so no
new wrapper was needed. The byte layout is in `src/ttrp/ttrpfile.h`.

Other formats are read and written through ti. ti gains the
**paletted image** (indices plus a palette of up to 256 RGBA entries),
and its decoders hand it over for paletted files instead of expanding
them. Where a library cannot do that, ti reads the palette itself (as
for GIF without giflib).

| Format | Read | Write | Notes |
|---|---|---|---|
| ttrp (`.ttrp`) | yes | yes | everything: layers, palette, ranges, grid, views |
| PNG | indexed 1 to 8 bits with tRNS, grey, RGB(A) | indexed (bits as needed), RGB, RGBA | the grid as tEXt; libpng 1.2.5 on IRIX is enough for the classic API |
| GIF | first frame, transparent index | indexed, one transparent index | ti's own LZW writer |
| IFF ILBM | 1 to 8 planes, ByteRun1, mask plane, EHB, HAM6 and HAM8 (as RGB), 24-bit deep ILBM, `CRNG`/`CCRT` ranges, BMHD aspect; also DPaint IIe's chunky `PBM ` | indexed 1 to 8 planes, ByteRun1, `CRNG` | ti's own |
| PCX | 1, 4, 8 bits indexed, 24-bit, RLE | 8-bit indexed with the VGA palette, 24-bit | ti's own |
| BMP | 1, 4, 8 bits (RLE4, RLE8), 16, 24, 32 with bitfields and alpha | 8-bit indexed, 24-bit, 32-bit with alpha (V5 header) | ti's own |
| JPEG | RGB, grey, CMYK | RGB (quality); alpha put over BG, with a warning | libjpeg |
| SGI (`.rgb`, `.rgba`, `.bw`) | 1 to 4 channels, RLE | RGB, RGBA, RLE; indexed as RGB | ti's own |
| XPM | XPM 3 | indexed, transparent as `None`; RGB only up to 256 colours | ti's own |
| TIFF | indexed, grey, RGB(A); pages as layers | indexed, RGB, RGBA; PackBits, LZW, Deflate | libtiff 3.4 (IRIX) to 4 |
| PNM / PAM | P1 to P6, P7 | P6, P7 (RGBA) | P7 is also the external filters' pipe format |
| Palettes | JASC `.pal`, GIMP `.gpl`, `.act`, hex lists, any image's palette | JASC, GIMP, `.act`, hex | Palette menu |

Writing a format that cannot hold the picture asks what to do first:
RGB to a paletted-only format means quantizing (the dialog of section
3.1); partial alpha to GIF or XPM means a threshold; layers anywhere but
ttrp and TIFF mean flattening.

Later, if wanted: OpenRaster (`.ora`) for layers to and from Krita and
GIMP, and reading Aseprite files.

## 10. Effects (filters)

The Effects menu applies to the selection, or to the whole layer. Every
effect is an undoable step.

**Built in:**
- invert;
- hue, saturation and lightness;
- brightness and contrast;
- posterize;
- threshold;
- desaturate;
- replace colour;
- outline (a 1-pixel line around opaque pixels in FG, outside or
  inside);
- drop shadow;
- remove lone pixels;
- Scale2x and Scale3x;
- RotSprite rotation;
- blur and sharpen (RGB only);
- dither to the palette.

**The interface.** An effect is a C++ class with a name, a list of
parameters (integer, number, toggle, choice, colour; each with a range
and a default), and `apply()` on a region of pixels in RGB or indexed
form. The dialog is built from the parameter list, with a live preview
in the picture, so a new effect is one file and one line in a table.
Effects that only work in RGB still run on indexed pictures: they work
on an RGB copy, and the result is mapped back to the palette with the
dither chosen in the dialog.

**External effects.** Any program can be one. A file in
`~/.config/ttrp/effects/` (or ttr's data directory,
`/usr/share/ttr/ttrp/effects/`) gives a name, a command line, and
parameters in the same terms. ttrp runs the
command with the region on its standard input as PAM (P7 RGBA) and
reads PAM back from its standard output. The child is watched with
`XtAppAddInput`, so the window keeps answering, and Esc stops it.
Parameters reach the command as `$NAME` in its command line. For
example, ImageMagick works as an effect library:
`magick pam:- -modulate 100,$SAT pam:-`. Processes avoid `dlopen` and
the C++ ABI troubles between MIPSpro and gcc. They work the same on
IRIX and Linux, and an effect can be written in any language.

## 11. Open questions

- DPaint's keys: the letters and aliases in section 2 are from memory
  of DPaint II to IV. Check them against the DPaint IV manual (and
  stef.be's DPaint.js) before building the keys. Where they disagree,
  keep DPaint's key, unless the left-hand rule moves it.
- Left-handed mode (section 2): a future setting. The bindings table is
  built by key position from the start, so it stays one mirror map.
- DPaint IV's perspective mode for brushes: later, if at all.
- HAM and EHB writing: no, unless someone asks.
- Animation beyond the preview (DPaint III's anim brushes, ANIM
  files): no, by the decision of 2026-12-01.
- Scripting (Lua or the like): no. External effects cover filters.
- GL drawing (section 8): where it pays. On a modern GPU, an indexed
  picture as a texture at 1:1 with the palette looked up in a shader
  (upload only the dirty tiles at picture size, zoom and the UI's fade
  for nothing, colour cycling as a 256-entry update). On IMPACT and
  VPro, `glDrawPixels` with `glPixelZoom` (the board zooms, so a 4:1
  view sends a sixteenth of the pixels) and `glCopyPixels` for panning.
  On the Indy (Newport) GL does not reduce what crosses the bus, so the
  X11 path stays, with the colormap for colour cycling.
- A reference image pane (a picture to look at and pick colours from):
  likely, as a dock pane, after milestone 7.

## 12. Milestones

1. **Groundwork.**
   - Move `PixelFormat` and `render_view` to tw, with the nearest
     filter and rectangle rendering, and keep ttrv unchanged.
   - ti: the paletted image; paletted decoding for PNG, GIF, BMP, TIFF
     and XPM; ILBM and PCX readers; writers for every format in section
     9.
   - Round-trip tests on every format, and the fuzz tests ti already
     runs.

   As built (2026-12-01): the ti part is done (ti/DESIGN.md sections 6
   and 7), tested on Linux and on the Indy. Moving the display code
   waits for milestone 3, which will show what the painter needs from
   it.
2. **The core, without a window.**
   - Tiled layers, palette, undo.
   - The brush engine (dabs along lines and curves, the eight modes),
     shapes, fills, symmetry, selections.
   - `ttrp_test` with drive scripts, as ttrc's tests have.

   As built (2026-12-01), in `src/ttrp/` with no X: `layer` (tiles),
   `undo`, `picture` (layers, compositing, loading and flattening
   through ti), `mask` (selections and the shapes they share with
   filled shapes), `brush`, `paint` (the Painter: dabs in the eight
   modes, symmetry, lines, freehand with pixel perfect, rectangles,
   ellipses, polygons, curves, airbrush, flood fills, solid, gradient
   and pattern fills, lock alpha, the selection). `make ttrp-test` runs
   `build/ttrp_test`: C++ checks of undo's tile sharing, blending and
   files, and scripts (`src/ttrp/test/core/*.t`) that paint and compare
   the picture with its pixels drawn as text. 143 checks pass on Linux
   (also under ASan and UBSan) and on the Indy with MIPSpro.

   Measured, 1024 x 1024, Linux desktop / the emulated Indy: a full fill
   35 ms / 1.6 s, a flood fill 54 ms / 3.1 s, compositing the whole
   picture 8 ms / 0.6 s, a freehand stroke with a 9-pixel brush 0.02 ms /
   0.9 ms a point, undo under 2 ms. Strokes are interactive on the Indy;
   whole-picture fills on large pictures are slow there, and the pixel
   access (one call a pixel) can go row by row when milestone 3 shows
   where it matters.
3. **The window.** This is the first usable painter:
   - full screen and window, the toolbox, the palette strip, the menus,
     the keys;
   - the magnifier, the UI toggle, the scratch page;
   - opening and saving.

   On Linux (TrueColor tables) and on IRIX (CI windows, 8 and 12-bit).

   As built (2026-12-02):
   - **tw** has `tw::PixelFormat` (moved from ttrv, which wraps it for
     `ti::Image`) and `TwCanvas` (`tw/canvas_widget`), a bare XmPrimitive
     in a visual and colormap of its own that hands every key (Tab and
     the arrows too), button, motion and expose to a callback and puts
     itself on WM_COLORMAP_WINDOWS. `render_view` stays in ttrv: ttrp
     renders indices, not RGB, with a renderer of its own.
   - **ttrp's display:** `xcolors` (ViewColors: the visual, the CI
     colormap or the TrueColor tables, the overlay colours), `render`
     (a picture rectangle through a view's zoom into the window frame:
     whole zooms 1:1 to 32:1 and 1:2 to 1:8, nearest always, the
     checkerboard behind clear pixels, grid lines), `canvas` (the main
     view and the magnifier beside it with its frame, damage gathered
     and drawn once an event, the brush under the pointer drawn as the
     mode paints it, the cut rectangle). The visual is chosen once, by
     the first picture: an RGB picture opened later in a CI window is
     dithered.
   - **The window:** `app` (pictures with scratch pages, menus, the key
     table, full screen by EWMH or, under mwm and 4Dwm, the screen's
     geometry without decorations, the UI toggle, open, save, the New,
     Rotate and unsaved-changes dialogs), `tools` (the tools of section 2
     as press, drag and release; shapes are shown while dragged by
     painting them as an undo step and undoing it at the next motion,
     `Undo::top()` telling whether the step is still the shape's), and
     `swatches` (the built-in brushes, FG over BG and the palette, in
     the view visual). The tool buttons are text until milestone 9's
     icons.
   - **Checked** in Xephyr (24-bit TrueColor, and 8-bit PseudoColor for
     the 8-bit CI path), under ASan and UBSan, and on the Indy guest
     with MIPSpro and 4Dwm: 12-bit CI for indexed and dithered RGB
     pictures, the 8-bit default visual with ttrp's own colormap, and
     full screen. The Indy guest's server (as iris emulates it) offers
     12-bit PseudoColor and 24-bit TrueColor beside its 8-bit default.
     On the Octane (24-bit default visual) the picture and the swatches
     get 12-bit CI windows, for indexed and RGB pictures alike; the
     Indigo2 is still to be checked.
   - **Measured** on the emulated Indy, a whole 1280 x 1024 frame drawn
     again (a pan or a zoom): an indexed picture 50 to 140 ms, an RGB
     one about 200 ms in 12-bit CI and 80 to 200 ms in 24-bit
     TrueColor. Painting draws only what it changed.
   - **Not yet, as planned for later milestones:** the palette editor
     and cycling (5, since done), selections and text (4), sprite mode (7), the tools' settings
     on a right click, settings files (9). The Picture menu does not list
     the pictures open; Ctrl+Tab goes round them. Keys are bound by the
     keysym of the key without Shift (`XLookupKeysym(ev, 0)`), which is
     the key's position on a US layout only; binding by key code for
     other layouts comes with the left-handed mode. In 8-bit CI the
     overlays use the palette's unused entries only when it has fewer
     than 250 (`Palette::n`), else the nearest colours; counting the
     entries a picture really uses would free them in padded palettes.
4. **Brushes and selections:** cutting, the transforms, lasso and wand,
   move, the clipboard, text.

   As built (2026-12-02):
   - **Core:** `Mask::translate`; `Brush::blank`, `pixel`, `convert`
     (between modes and palettes: indexed pixels to the nearest entry of
     the other palette, each colour looked up once) and `to_picture` (a
     brush as a one-layer picture, so files and the clipboard go through
     `Picture::flatten` like a saved picture); `Painter::erase_mask` and
     `stamp`, which a moved selection paints with: exact pixels, no
     mode, no symmetry, not kept to the selection. Tested by
     `test/core/move.t`.
   - **Select tools** in `tools`: rectangle, ellipse (from its centre,
     like the ellipse tool), lasso (a drag, or click by click after a
     single click) and wand (the fill's tolerance and its layer-or-shown
     setting). Shapes show as a dashed outline through the pixels'
     centres while dragged (`Canvas::set_path`; the rectangle uses the
     cut marquee). Shift adds, Ctrl or the right button takes away,
     Shift+Ctrl intersects; the wand's Ctrl is by colour. A click
     without a drag selects nothing.
   - **Moving:** a plain press inside the selection lifts the layer's
     pixels into a brush; each move takes back the last preview step and
     paints the hole (BG on the bottom layer, clear above) and the
     stamp as one step, as shapes are previewed. The selection's mask
     moves with it. Enter, a click outside, another tool, another page,
     saving or quitting put it down; Esc or undo while it floats put it
     back. App remembers the last move put down, so undoing or redoing
     that step moves the selection too.
   - **Marching ants** (`Canvas::set_selection`): the window pixels
     that show a selected picture pixel next to an unselected one, so
     the line is one window pixel wide at every zoom. A 160 ms timer
     redraws only those pixels (their places listed once after each
     change of selection or view) and puts them in bands of 32 rows,
     with the brush, marquee and outline drawn over them again.
   - **The clipboard** (`app_edit`): Ctrl+C owns CLIPBOARD with Xt
     (TARGETS and `image/png`, Xt doing INCR for large ones) and keeps
     the brush and its palette, so pasting what ttrp copied is exact;
     other programs' clipboards are asked for TARGETS and then the
     first of PNG, GIF, BMP, TIFF, XPM, PCX, ILBM and JPEG they offer.
   - **Text** (`app_edit`): a dialog with the text (several lines), the
     BDF fonts of the font directory (the `fontDir` resource, else
     `DATADIR/fonts` where ttr installs misc-fixed, else
     `../third_party/misc-misc` beside a build tree's binary) and a
     Font File button; drawn with `tw::BdfFont` in FG into a brush.
   - **Brush menu:** Text, Scale (a prompt for W x H, nearest pixel),
     Trim Outline, Remap to Palette (the palette the brush was cut or
     pasted with is kept), Load and Save Brush (any format ti reads and
     writes). RotSprite rotation is not done: rotate and scale are
     nearest pixel.
   - **Not yet:** the selection is not part of undo (only the last
     move's is); a selection moved off the picture loses that part;
     soft selection edges are kept in RGB masks but no tool makes them
     yet (feathering would); Copy takes what the picture shows and Cut
     takes the layer, with no choice of the other yet.
4b. **The painted UI** (section 1), asked for after milestone 4: the
   Motif menu bar, toolbox and status line made the UI toggle move the
   picture and did not look like the pixel art they frame.

   As built (2026-12-02):
   - `ui` (menus from App's tables, the toolbox, the swatches, the
     status line, the fade, input), `uifont` and `uiicons`; the canvas
     calls it as a `CanvasOverlay` after everything else it draws, for
     every rectangle it puts on the screen, so the UI is never painted
     over. Below full strength a part is drawn into scratch memory and
     mixed once (`ViewColors::mix`: a blend in TrueColor, the screen
     door in CI), so overlapping bevels do not mix twice.
   - The schemes' colours are overlays (`OV_UI_*`), set by
     `set_overlay_rgb`. A scheme or toolbox side chosen in Prefs lasts
     until ttrp quits; settings files come with milestone 9.
   - Removed: `swatches` (now in `ui`) and Motif's menu bar, toolbox and
     status label. Motif still makes the dialogs.
   - Checked in Xephyr (24-bit, and 8-bit with the nearest palette
     colours and the dissolve), under ASan and UBSan, and on the Indy
     with MIPSpro and 4Dwm (12-bit CI, exact scheme colours, 2x pixels;
     drawn only, without input, as before).
4c. **Drawing speed** (section 8, "Keeping up with the pointer"),
   asked for after 4b: dragging a filled rectangle or circle lagged,
   even on a 32-core desktop, because every motion event painted the
   whole shape and drew all of it to the screen.

   As built (2026-12-02): `Layer::span`, `tile_diff`; `Tools::preview`
   damages what changed; `Tools::every_point` and the coalescing in
   `App::canvas_input`; `Canvas::flush_soon`; the renderer by runs;
   `Painter::fill_span`; `TTRP_TRACE`; `ttrp_bench`. Fixed on the way:
   a redraw that began in the middle of a zoomed picture column drew a
   grid line at its left edge.

   Measured, Xephyr on the Linux desktop, 320 x 200 at 5:1 full screen,
   a filled rectangle dragged for a second by a 1000 Hz mouse: before,
   1.6 s of work and 0.7 s behind the pointer at the release (756 M
   window pixels drawn); after, 0.4 s and level with the pointer (16 M
   pixels). `ttrp_bench`, a step of a filled shape dragged out, Linux /
   the emulated Indy (12-bit CI, 1024 x 768): a 320 x 200 rectangle at
   4:1 0.12 ms / 6 ms (was 0.9 ms / 23 ms), a 640 x 400 rectangle at
   2:1 0.4 ms / 15 ms (was 2.6 ms / 85 ms), a filled circle 640 x 400
   1.2 ms / 52 ms (was about 5 ms / 170 ms). Putting a whole 1024 x 768
   frame to the emulated Indy's server takes 65 to 400 ms, so a pan or
   a zoom still costs that there.
5. **The palette:**
   - the editor and ranges;
   - cycling, including the PseudoColor colormap;
   - Shade, Blend, Cycle, Smear and Smooth;
   - gradients with dither;
   - mode changes and quantizing.

   As built so far (2026-12-02): the editor and the picker (`paled`),
   asked for as: every entry editable, ramps, RGB and HSV sliders, a
   colour field, alpha, `#hex` and decimal, the palette in RGB pictures
   too, a picker on a middle click. `uipaint` holds the drawing the
   painted UI and the editor share; `ViewColors::any_pixel` shows any
   colour in any visual (the pick cube in 12-bit CI). The editor's
   selection (a Shift+click) is for Ramp, Copy, Swap and Set Range.
   Checked in Xephyr at 24 and 8 bits and under ASan and UBSan; built
   with MIPSpro, and the pick cube checked in the Indy guest's colormap
   (the editor itself was not opened there: no input is sent to the
   Indy).

   Ranges and cycling (2026-12-03): the editor's Set Range, Unset, the
   direction (Off, `<<`, `>>`), Speed (squared, so slow speeds are fine;
   shown in steps a second) and Cycle; underlines mark the ranges.
   `Colors::cycle_steps` and `cycled` (tested in `ttrp_test`) give each
   range's step from the time since cycling began and the palette it
   shows; `ViewColors::show_entries` puts only the palette's entries on
   the screen: `XStoreColors` in CI, with nothing drawn again, or the
   TrueColor table and a redraw of the frame. The timer wakes when the
   next range is due to step. Cycling never changes the picture's
   palette, so painting, undo and saving go on as usual while it runs;
   the editor's swatches and the toolbox's cycle with it. Measured in
   Xephyr, 1280 x 900, one range at 15 steps a second: 1% of a core in
   8-bit CI, 9% in 24-bit (the whole frame each step; converting only
   the pixels of cycled entries would cut that). In 8-bit CI with a
   palette of 250 entries or more the overlays share the nearest
   entries, so the UI's colours can cycle too.

   Mode changes (2026-12-03): Picture > To RGB and To Indexed (a Motif
   dialog: the picture's colours, at most N, or the palette as it is;
   no dither, ordered or Floyd-Steinberg). ti got the pieces, so ttrc
   can use them too (`ti/quant.cpp`, tested in `ti_test`):
   `ti::Quantizer` (Wu's, with moments in doubles, since `long` is 32
   bits on IRIX n32; the colours themselves when they fit, and then no
   dither), `ti::Nearest` (the palette's own colours exactly, others
   from a cache of 6 bits a channel, searched from the cell's middle)
   and `ti::Remapper` (rows, with the ordered spread from the palette's
   mean nearest-neighbour distance, and serpentine Floyd-Steinberg).
   `Picture::quantize` and `change_mode` (tested in `ttrp_test`) make
   new layers of the other size; undo's layer snapshot keeps the mode,
   so one step undoes it. Both pages change, each with its own step;
   Tab brings the other page to the same mode if undo set them apart.
   Partial alpha does not survive to indexed (under 128 is clear).
   `ttrp_bench mode` times it; Linux / the emulated Indy, 320 x 200 to
   256 colours: quantize 1 / 71 ms, Floyd-Steinberg 10 / 239 ms; 1024 x
   1024: 7 / 306 ms and 78 ms / 2.3 s. Built with MIPSpro without new
   warnings; `ttrp_test` and `ti_test` pass on IRIX.
6. **Layers:** the pane, the combine methods, the ttrp format.
   As built (2026-12-03): the layer core (tiles, properties, the
   combine methods, compositing, undo of the list) was there from
   milestone 2; this milestone added what you see and keep:
   - **The Layers pane** (`layerspane.cpp`), the first dock pane:
     painted, on the side away from the toolbox, fading with the UI;
     the free area shrinks for it. The current layer's opacity (a bar,
     shown live while dragged, one undo step on release), its combine
     method (RGB: Normal, Screen door, the six blend modes, one choice
     made of `blend` and `screendoor`; indexed pictures dither any
     opacity below 100%), Lock A, and New, Copy, Del, Merge, Up, Down;
     then the layers, top first: eye, a thumbnail sampled from the tiles
     at draw time (no cache: a few thousand lookups a layer), name,
     opacity and combine, lock. Click selects, a drag restacks, a double
     click renames (a Motif prompt). Every property change is an undo
     step: undo's layer snapshot restores all properties anyway, so an
     unrecorded change would be lost to an unrelated undo. Which layer
     is current is not a step (Layer Above and Below no longer make
     one).
   - **The Layer menu** gained Layers Pane (`l`), New from Selection,
     Rename, Hidden, To New Picture (section 7's "to a new page": a
     picture of its own sharing the tiles), Move Up and Move Down
     (`Alt+Shift+Up`/`Down`).
   - **Transparency:** FG and BG can be **clear** (`Colour::clear`, the
     clear swatch beside FG/BG in the toolbox): painting a clear colour
     erases in every tool, by the strength in RGB (alpha only, the
     colour kept), under an alpha lock not at all. In indexed pictures
     an entry with alpha 0 paints clear too, which matches loading
     (section 3.1). Picking a clear pixel picks clear; New can start
     clear.
   - **The ttrp format** (`ttrpfile.cpp`, section 9), with the scratch
     page and both views; tested in `ttrp_test` (a round trip of every
     field, and every truncation of the file under ASan), on Linux and
     on the Indy (big-endian).
   Not done: TIFF pages as layers (section 7), and asking before
   flattening (ttrp says so after the save instead).
7. **Sprites:** the grid, the sprite view and its arrangements, wrap
   painting, onion skin, the preview, importing and exporting cells.

   As built (2026-12-03):
   - Sprite > Grid (a Motif dialog) sets the picture's grid; grid snap
     and grid lines use it (8 x 8 without one). It is kept in `GRID`
     and in PNG as `tEXt ttrp:grid` (`16x16+0+0 gap 0x0`), which ttrp
     reads back itself (ti does not read text chunks).
   - The sprite view (`SpriteView` in the page's view, `canvas.h`) is a
     view space of its own: the current cell where it is on the sheet,
     the eight slots around it a cell away (no gaps), each drawn from
     its source cell by `render` with a shifted geometry. Tools work in
     that space; the canvas maps it back where a pixel is read (pick,
     the status line). Damage of a sheet area goes to every slot that
     shows it. Each kind of view (picture, sprite) keeps its own zoom
     and place; changing cells keeps the view where it was.
   - Painting is kept to the cell by `PaintState::clip`; `wrap` (the
     Itself arrangement) adds each dab again a cell's width and height
     away each way, fills wrap their mask into the cell, and a flood
     started past an edge starts at the cell's pixel there, and stays
     in the cell (`mask_similar` takes a rectangle). Symmetry mirrors
     about the cell's centre.
   - Chosen: a click on a neighbour (instead of painting there)
     highlights it; a click on a cell in the Sheet pane gives it that
     cell, a right click the sheet's own, Esc nothing.
   - Dimming and the onion skin use `ViewColors::mix`: blended in
     TrueColor, a screen door in colour index windows. The onion skin
     shows, where the current cell is clear, the nearest of the 1 to 3
     cells before (red) and after (blue) that has a pixel there,
     fainter the further away; it is computed once per cell change or
     damage to those cells.
   - Section 6.3 is simpler than planned: both halves show the sprite
     view; the magnifier fits the current cell when it is turned on in
     the sprite view (or the view is turned on with it), and moves with
     the cells.
   - The Sheet and Preview panes share the dock column with Layers
     (`UiPane`, `uipane.h`, the base the three share): Preview keeps
     its height at the bottom, Layers and Sheet split the rest. The
     Preview's controls are -/+ buttons (from, to, frames a second),
     Loop/Bounce and Play/Stop.
   - Import Cells takes the file chosen and the numbered files after it
     in its directory; a blank new picture gives way to a sheet made
     for them (up to 16 across), otherwise they fill the cells from the
     current one, cropped to the cell, and what does not fit is left
     out (ttrp cannot grow a picture yet). Export Cells writes every
     cell, composited, as `name_000.ext` on.
   - Tested in `ttrp_test` (clip and wrap painting, the bounded flood,
     the grid's text form, `SPRT` in the round trip) and by hand in
     Xephyr at 24 and 8 bits.
   Not done: onion skin as a screen door choice (it is the tint only),
   the preview at a zoom of its own (it fits the pane), import into a
   sheet too small for the files (no picture resize yet).
8. **Effects:** the built-in ones and external effects.

   As built (2026-12-04):
   - The core (`effect.h`, no X): an `Effect` has parameters (int,
     number, toggle, choice, colour as FG, BG or clear), says whether it
     works on indices as they are (`indexed()`: outline, drop shadow,
     lone pixels, threshold, replace colour, Scale2x/3x, RotSprite) or on
     RGBA, how far past the region it reads (`margin`: blur), and
     whether its output has another size (`resizes`: Scale2x, RotSprite;
     anchored top left or centred). `FxRun` does the rest for every
     effect: the region is the selection's bounds, else the sprite view's
     cell (`PaintState::clip`), else the layer; the input is taken with
     the margin (inside the cell), and the output goes back as one undo
     step through `Layer::put`, inside the selection (soft masks blend
     in RGB, indexed ones cut at half), under the alpha lock, refused on
     a locked layer. RGBA output in an indexed picture is mapped back by
     `ti::Remapper` (nearest, ordered or Floyd-Steinberg, chosen in the
     dialog), and pixels the effect left as they were keep their index.
     Output of another size lifts the selected pixels and goes over
     what is left, clipped to the cell or the layer.
   - Built in (`fx_colour.cpp`, `fx_pixel.cpp`, `fx_filter.cpp`): the
     list above. Scale2x and Scale3x treat the outside as clear when the
     area's edge has clear pixels (a sprite), else repeat the edge (an
     opaque picture), so neither gets corners eaten. RotSprite is
     Scale2x three times (fewer above 16M pixels), turned and sampled
     back at the pixels' centres, with the bounding box of the turned
     area; not the smarter neighbour choice of Xenowhirl's original.
     Blur is three box blurs (close to a Gaussian) on premultiplied
     alpha, the edge repeated; Sharpen an unsharp mask on it.
   - The dialog (`app_effects.cpp`, Motif) is built from the parameters
     each time: scales, toggles, radio boxes, the dither row for RGB
     effects in indexed pictures, and Preview. It is application modal,
     so nothing else changes the picture while it is open, and it opens
     at the screen's top right. The preview is the effect applied as an
     undo step, undone (if still the top step) and applied again on each
     change; OK keeps it, Cancel undoes it. Each effect's settings are
     kept for the session; Ctrl+F (Effects > Repeat) runs the last one
     with them. The Effects menu is built at start, the external effects
     in a submenu, mnemonics given by first free letter.
   - External effects (`extfx.h`): the file format there; parameters
     reach the command as environment variables (so `$NAME` in a `/bin/sh`
     command line, pipelines and all), with `TTRP_WIDTH`, `TTRP_HEIGHT`,
     `TTRP_FG`, `TTRP_BG`. `needs:` hides an effect whose program is not
     on `PATH`. The child gets its own process group; its three pipes are
     non-blocking and watched by `XtAppAddInput` (the PAM written as it
     takes it, its output read as it comes, the last 4 KB of its errors
     kept); when both outputs close it is reaped (polled with `WNOHANG`).
     Its output is decoded by ti (any format; ti's PAM reader takes 16-bit
     and grey PAM, which ImageMagick writes). While one runs for the
     picture (not a preview), canvas input and commands wait, Esc sends
     SIGTERM to the group, then SIGKILL after 200 ms. Failures show the
     last line of its error output. Filter Through Command runs a typed
     command line the same way.
   - Effects > Edit External Effects: a list of every effect file (yours,
     then ttrp's), its text in an editor, New, Save (checked by the
     parser first; into `~/.config/ttrp/effects`, a new one named after
     its `name:`), Delete (yours only, asked first), Try (runs the text
     in the editor without saving). ttrp comes with seven ImageMagick
     effects in `data/ttrp/effects`, installed to
     `$(DATADIR)/ttrp/effects`.
   - Tested in `ttrp_test` (`effects.t`: each pixel effect on indices,
     the selection, the cell, the alpha lock, undo; C++ checks of blur
     and soft selections in RGB, HSL, RGB-only refusal, the locked layer,
     the file parser and environment, PAM round trip, the shipped files),
     under ASan and UBSan, and by hand in Xephyr (every dialog kind,
     preview and Cancel, mapping back in an indexed picture, ImageMagick
     effects with preview, a slow command stopped with Esc and reaped,
     a missing command's error, the editor's New, Save, Try and Delete),
     also with an ASan build of ttrp.
   - Progress and Stop (added the same day): `FxProgress`, which
     `FxEnv::tick` calls a row at a time (blur by line within each of its
     six passes, RotSprite by its Scale2x passes and the turn; commit's
     mapping to the palette too). The window's `FxProgress` handles the X
     events every 50 ms while the effect runs (not the timers: the effect
     may run from a scale's callback, whose repeat timer would step it on;
     and events queued before the dialog's grab are handled first, or a
     scale's button release would be lost), and shows an application
     modal dialog (Motif's working dialog, a drawn bar, Stop) after
     0.3 s. Stop ends the effect before commit, so nothing changes and no
     undo step is made. The effect dialog's previews start from a 20 ms
     timer, not inside the widgets' callbacks; a value changed while one
     is made stops it and starts it again; OK or Cancel pressed then is
     acted on when it ends (Cancel stops it). For a program: the bytes of
     the PAM sent fill the bar, then a block moves a step on each read of
     its output, with the bytes received and the seconds so far; Stop
     kills its process group. Blur divides by a reciprocal multiply now.
     On a 1024 x 1024 layer blur takes 0.3 s and RotSprite 0.2 to 0.4 s
     on a Ryzen; on the emulated Indy blur takes 17 to 21 s (25 before
     the multiply), RotSprite 12 to 18 s, Scale2x 4 s, outline 0.6 s.
   Not done: a faster blur on IRIX (the vertical passes walk the image
   down its columns, which an R4400's caches do not like: rows of column
   sums would be better);
   colour parameters beyond FG, BG and clear; keeping effect settings
   between sessions (milestone 9's settings file).
9. **The rest:**
   - Settings (`~/.config/ttrp/settings`, `tx::PagedDialog`);
   - the IRIX tardist entry and desktop icon;
   - GL drawing.

Each milestone is tested on Linux and on the Indy guest. The Octane
tests the GL renderer and a 24-bit visual on IRIX.
