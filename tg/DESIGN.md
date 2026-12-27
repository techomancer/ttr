# tg: grid views

tg holds the views that ttr's programs draw on a TwGrid (tw/DESIGN.md)
and share. They began in ttrcode, and moved here when ttrm (the compare
and merge tool, ttrm/DESIGN.md) needed them too.

| | |
|---|---|
| `EditSource` (`tg/editsource.h`) | a `te::View` as a `tw::Source`: a line number gutter with marks, the view's cells in their syntax colours, the caret's line, a ruler, visible white space. Each frame lays out the rows on screen, compares them with the last frame's, and turns a change of the top line into a scroll, so typing redraws a row and scrolling copies the window. ttrcode's editor; ttrm's panes |
| `Editor` (`tg/editor.h`) | an EditSource on a TwGrid in a form with its scroll bar, and what the keys, the mouse and the X selections (PRIMARY, CLIPBOARD) do, with ttrcode's rules. Insert switches overwrite (`set_overwrite`), kept across `set_view`; EditSource draws the caret as a block while the view overwrites (an underline if the block is the usual shape). The host (`EditorHost`) sees each key first and hears of every change; it owns the document and view and hands them over with `set_view`. ttrn is this and its menus (ttrn/DESIGN.md); ttrcode's editor and ttrm's panes still do the same things their own way and can move onto it |
| `CellList` (`tg/celllist.h`) | rows in columns: a header row whose separators drag, rows that can be a tree (+ and -), a mark left of a row, a colour per cell, a cell edited in place. ttrcode's debugger windows (td/DESIGN.md section 8.2); ttrm's directory view |

The rules are ttr's: C++98 for MIPSpro 7.4 and `g++ -std=c++98
-pedantic`, no STL, exceptions or RTTI. CellList uses `ttr::Str` and
`ttr::Vector` from `src/core`, so a program that links `libtg.a` links
`core_str.o` too. Colours are the host's: it passes them in
(`EditColors`, `ListColors`), mostly from its th colour scheme.

ttrcode still calls them by their short names (`src/ttrcode/tgnames.h`).

For ttrm's panes (ttrm/DESIGN.md section 5), EditSource can take a
`RowSource`: rows that are a line of the document or a filler (opposite
lines only the other side has), each with its kind (changed, added,
removed, filler, ignored), the changed bytes of a changed line, and
whether it is in the current difference. It then scrolls by its own top
row (`set_top`), and draws the caret where the source puts the
cursor's line; the colours are `DiffColors`. Without a RowSource it
draws the view's lines one for one, as ttrcode's editor.
