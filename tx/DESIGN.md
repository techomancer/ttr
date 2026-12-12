# tx: Motif pieces every ttr program shares

tx holds the Motif user interface parts that more than one ttr program
uses, so they look and work the same everywhere. Each program still owns
its settings and its dialogs (AGENTS.md: no central control panel); tx
only gives them the same parts.

## The font chooser (`tx/fontchooser.h`)

Fonts are X server fonts in every ttr program, named by XLFD. Typing one
is unfriendly, and each program had its own way: ttrt a family and size
list, ttr a family list with fixed sizes and a Bold toggle, ttrcode a text
field. They now share ttrt's, the most complete:

- families listed once, sorted; scalable ones (Type1, TrueType: pixel
  size 0 in their XLFDs) marked `*`;
- the sizes a family comes in, and the usual sizes (8 to 36) for scalable
  ones; fixed-width families of one height in several widths show them
  ("13 (6x13)");
- among fonts of one family and size: Unicode first, then medium weight,
  then normal width;
- a preview, in colours and at a scale the program chooses.

Options for the program's needs: `FIXED` (fixed-width families only:
terminals, editors), `UNICODE` (ISO 10646 fonts as well as Latin-1),
`AUTOMATIC` (an entry for "the program decides", with its own label, such
as ttrcode's "Same as the editor"), `BOLD` (a toggle; the bold font of the
family and size is looked up, as families name their bold weights
differently). A font the lists do not have (an alias such as `9x15`, a
pattern the server resolves to another family) shows as "As set: ..." and
is kept unless changed. That entry names only the family and pixel size
(or a shortened name): a selected drop-down widens to its entry, and a
whole XLFD pushed the chooser out of a dialog at a big UI scale. Names the server resolves come back in mixed case
on IRIX (`-Adobe-Helvetica-Bold-R-...`) and are compared in lower case.

`tx_demo` shows the chooser in its configurations.

## The Settings dialog (`tx/pages.h`)

ttr's Settings dialog was the one users liked: the pages' names in a
list on the left, one page at a time on the right, and the buttons along
the bottom. `tx::PagedDialog` is that dialog, and ttr, ttrt and ttrcode
all build theirs with it, so they look and work alike:

- `create()` makes the dialog and an empty page per name; the page shown
  last is shown again when a program builds the dialog anew.
- A page is a column of `tx::frame()`s, a frame a column of `tx::row()`s,
  each row starting with a label of one width (`LABEL_WIDTH`), so the
  controls of every frame line up. `tx::radio()`, `tx::drop_down()`,
  `tx::note()`, `tx::choose()` and `tx::chosen()` fill them.
- `finish()` makes the page area as big as the biggest page, so switching
  pages does not resize the dialog. Where the screen is too small for
  that (a large UI scale), the page area scrolls: a window manager would
  otherwise squeeze the dialog to the screen, and Motif rows drop what no
  longer fits (ttrt's font chooser vanished). A page that grows later (a font
  chooser's preview in a larger font) grows the dialog with it, up to the
  same limit; a page area of fixed size squeezed the chooser to nothing. and adds a note (where the settings
  are saved, or that ttr restarts) and OK, Apply and Cancel as the
  program asks. The program decides what each button does.

Each program still owns its settings and what they mean. Appearance
(the UI scale and fonts) and colours have pages of those names in all
three, so they are where users expect them.

## Dock panes (`tx/dock.h`)

Panes in groups of tabs, the groups tiled in three areas (left, bottom,
right) around a centre the program fills, with sashes between them, a
right-click menu on each tab to move or close its pane, and the whole
layout as one line of text to save. Written for ttrcode (its design,
section 4.1, has the details and the layout syntax) and moved here for
ttrv, whose folders, preview and information are panes around the file
list. Xt cannot reparent a widget, so a program builds a pane's widgets
when the docks ask (`PaneBuilder`) and drops them when it is closed.
A dragged sash resizes the panes as it goes, but takes only the last
motion event queued, so a slow machine lays them out once per batch
rather than falling behind the pointer.

## The UI scale (`tx/scale.h`)

ttr scaled itself for high-resolution screens (`uiScale`,
`docs/wm-design.md`); ttrt and ttrcode stayed at 100%. The scaling moved
here from ttr's `x11/config.cpp`:

- `scale_font()`: an XLFD at a percent of its size, the nearest size the
  X server has, in the family asked for or a similar one.
- `scale_motif_resources()`: the pixel sizes Motif does not take from its
  fonts (shadows, focus highlights, combo box arrows).
- `apply_ui_scale()`: for every program but ttr, before their widgets
  are made: `ttr::set_ui_scale()`, the scroll bars (below, at every
  scale), and at other scales than 100% the program's Motif fonts and the
  above. At 100% the fonts are left alone, so X resources keep their say.

ttrt and ttrcode have a `uiScale` setting of their own. Empty, the
default, follows ttr's (`tx/ttr.h` reads ttr's settings file, for its
scale and its UI theme, which they follow the same way), so
one setting does for all three; `scale_drop_down()` is the choice in
their Settings dialogs. Their own pixel sizes go through `ttr::scaled()`.
The font they pick when none is set (`tt::pick_font()`) is scaled too; a
font the user chose stays the size chosen. ttrcode saves its docks'
sizes at 100% (`ttr::unscaled()`), so a layout keeps its proportions
when the scale changes.

## Scroll bars (`tx/scrollbar.h`)

Motif's scroll bar was too thin (11 pixels), its slider could shrink to
9 pixels in a long file, and nothing showed what the pointer was over.
SGI's, on IRIX, was the one users liked. Every program now has SGI's:

- `setup_scroll_bars()`, called by `apply_ui_scale()`: 19 pixels at 100%,
  scaled; ridges on the slider (`sliderMark`); on IRIX `*sgiMode` and
  `*useEnhancedSGILook`, so IRIS IM draws its own. These go in below the
  user's X resources (`XrmCombineDatabase` without override), so
  `*XmScrollBar.width` in `~/.Xresources` still wins. ttr sets its own
  (its scroll bar settings) and calls `sgi_scroll_bar_look()`.
- `sgi_scroll_bar_look()`, away from IRIX: Motif's `XmScrollBar` class
  record gets wrapped `expose`, `resize`, `set_values`, `initialize` and
  `destroy` before any scroll bar exists, so the scroll bars XmList,
  XmText and XmScrolledWindow make inside themselves are ours too. Each
  gets translations of its own for the buttons and the wheel.

What Motif keeps: the resources, the value and its limits, the callback
lists, the keys, and the trough's geometry (`slider_area_*`, arrows).
What is ours:

| | |
|---|---|
| Drawing | a sunken trough; arrows in raised buttons, sunken while pressed, dimmed at the end; the slider raised, a dark line at each end, three grooves (or the grip `sliderMark` asks for) |
| Lighting | the slider or arrow under the pointer drawn in the background colour halfway to white; the slider while dragged |
| Slider size and place | its share of the trough, at least twice the bar's thickness (at most half the trough); the value maps to the travel left. Written into Motif's `slider_*` fields after Motif has worked out its own |
| Buttons | button 1: arrows step and repeat (`initialDelay`, `repeatDelay`), the trough pages towards the pointer, the slider drags; Ctrl+button 1 to the ends; button 2 jumps and drags; the wheel three steps, a page with a modifier |
| Callbacks | as Motif's `ScrollCallback`: the reason's own list, or `valueChanged` when it is empty; `drag` while dragging, `valueChanged` at the end |

Motif keeps the slider's picture in a pixmap the size of the trough and
copies it to the window; we paint that pixmap. The copy uses a GC of our
own: Motif's are shared through `XtAllocateGC`, and another widget's clip
rectangle was found left in one, which cut the slider short. Motif binds
the wheel as `<Btn4Down>,<Btn4Up>` sequences, so ours are the same
sequences; a plain `<Btn4Down>` would leave Motif's to run as well.

Left to Motif: thermometers, flat sliders, the bar inside an `XmScale`,
and bars with a turned processing direction. After one of Motif's keys
moves the value, a zero timeout puts our slider back.

## Program icons (`tx/appicon.h`)

ttr, ttrt and ttrcode have SVG icons in `data/icons/`, drawn on a 48
pixel grid with plain rectangles so they stay sharp at 16, 32 and 48
pixels and nanosvg draws them exactly. `make install` puts them in the
hicolor theme, where ttr's Start menu and other desktops find them by
the name in the `.desktop` files.

A window's own icon must not depend on an installation, so ttrt and
ttrcode carry their SVG: the Makefile turns it into a C string
(`$(B)/icon_ttrt.h`, with sed, which works the same on IRIX), and
`tx::set_app_icon()` draws it with nanosvg (`x11/svg.cpp`) when the
window is realized. It sets `_NET_WM_ICON` at 16, 32 and 48 pixels (ttr's
taskbar, EWMH window managers) and a 48 pixel icon pixmap with a mask in
`WM_HINTS`, which mwm and 4Dwm show for a minimized window. On a screen
with a colormap (8 bit IRIX) the pixmap's few colours are allocated in
the default colormap.

## Toolbars (`tx/toolbar.h`, `tx/pixmap.h`)

A toolbar as Windows 2000 has it: flat buttons in a row that raise
under the pointer, separators between groups, and toggles (XmToggleButton
without an indicator) that stay pressed while on. A flat button keeps its
shadow thickness and paints its shadows in its own colour, so raising one
moves nothing. The program says what a toggle shows (`set_on`); a click
only asks.

The icons are SVG text drawn on a 16 pixel grid with rectangles
(`data/icons/tool/`, drawn by `tools/toolicons.py`, which adds the
outlines), built into the program as C strings like the program icons.
They are rendered at 16 times the UI scale rounded to a whole number
(16, 32 or 48 pixels), so every square of the pixel art stays whole,
onto the button's own colour, with a greyed copy as the insensitive
pixmap. A theme change draws them again (`recolor`).

A button's tip goes to the program while the pointer is on it (ttrv puts
it in its status bar) and is also the button's tool tip where Motif has
them (2.3; IRIX's 2.1 has not).

`tx/pixmap` turns 0xRRGGBB into pixels and pixmaps on any visual: by the
masks on true colour, and on a colormap screen by allocating each colour
once, or taking the nearest one the colormap has when it is full. The
program icons use it too.

## Main windows (`tx/window.h`)

`start_maximized(shell)` goes between `XtRealizeWidget` (with
`XtSetMappedWhenManaged(shell, False)`) and `XtMapWidget`. Where the
window manager lists `_NET_WM_STATE_MAXIMIZED_VERT` in `_NET_SUPPORTED`
(ttr, the modern ones) it sets `_NET_WM_STATE` to both maximized atoms,
and the shell's own size stays the one to restore to. mwm and 4Dwm have
no maximized state: there the window asks for the screen less their
frame (about 6 pixels of border and 24 of title) at 0,0, which they
place as the frame's corner. `is_maximized(shell)` reads `_NET_WM_STATE`
back, for a program that saves its size only when it is not. ttrv uses
both; `wm_supports(dpy, atom)` is the `_NET_SUPPORTED` check on its own.

## Text fields (`tx/textfield.h`)

Every single-line text field (XmTextField, or XmText in single-line
mode) goes through `tx::edit_field`, or `tx::edit_fields` for Motif's
own dialogs (prompt, selection, file selection), so that they all work as
Windows' do:

- Getting the focus from the keyboard (Tab, or a dialog opening) selects
  the text, so typing replaces it (Motif's pendingDelete). A selection the
  program made first is kept (ttrv's Rename selects the name without its
  extension).
- A click puts the cursor where it lands. A click and Tab both reach the
  focus callback as a FocusIn, so the field notes the times of its
  button presses and releases: when the last event with a time was one of
  those, the focus came from a click.
- The focus coming back to the window (a FocusOut before) keeps the
  cursor; leaving by Tab or a click elsewhere, the dialog closing (its
  dialog shell unmapped) or the program setting the text selects again
  next time.
- Stock Motif keeps the selection when End or Right does not move the
  cursor, which it does not after selecting all (the cursor is at the
  end), so typing would still replace everything. The fields' own
  tx-left(), tx-right() and tx-end() actions (for unmodified osfLeft,
  osfRight, osfEndLine) drop a selection and put the cursor at its start
  or end; without one they call Motif's actions. Home already drops it.

The text-mode dialogs of ttrc and ttre (tu::InputLine) do the same, with
the selected text drawn in reverse.

