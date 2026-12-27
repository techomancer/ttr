# te: the text editing core

te is the editor without a screen. ttrc's F4 editor draws it with tu in a
terminal; ttrcode draws it with tw in a Motif window. Both get the same
editing behaviour from one place, and only the drawing, the keys and the
file handling differ between them.

Like the rest of ttr's portable code, it is C++98 for MIPSpro 7.4 and
`g++ -std=c++98 -pedantic`, with no STL, exceptions or RTTI.

## Document (`te/document.h`)

- The text is an array of lines of bytes. te never rejects bytes. UTF-8
  is decoded where columns matter, and a byte that is not valid UTF-8
  counts as one character.
- Line ends are `\n`, or `\r\n` when every line in the file has it. The
  file is saved the way it was loaded.
- A loaded text stays in one buffer, and each line points into it until
  it is edited, when it gets a copy of its own (`adopt_text()`). Loading
  costs one read and a 24-byte record per line, not an allocation per
  line: an 80 MB file of 2 million lines loads in 0.05 s (it took
  0.25 s), in less memory. The loaded text is never written to, and undo
  works as before.
- `insert`, `erase` and `get` work between `Pos{line, byte}` positions.
- Undo and redo work in groups. `begin_group()` and `end_group()` nest,
  so a command made of several edits (replace all, moving a block, Enter
  with its indentation) is undone in one step. Consecutive typing merges
  into one step until the cursor jumps or a line ends. `join_group()`
  adds to the last step instead, which is how a run of overtyping
  (several erase-and-insert groups) undoes at once; it starts a new step
  after a save.
- `modified()` compares the current undo state with the saved one, so
  undoing back to the saved text counts as unmodified.
- `version()` changes with every edit, undo and redo. Renderers use it
  to know when to redraw, and views use it to know whether their marks
  are still valid.
- `take_edits(&first, &tail)` says which lines changed since it was last
  asked: every change lies between line `first` and the last `tail`
  lines, which were not touched. ttrm compares only that region again
  after an edit. `undo_step()` names the undo step the text is at, so
  that a host with several documents can keep one undo order over all of
  them (ttrm undoes a difference copied into the other pane).
- Search runs within a line and wraps around. It can match case or not,
  and can match whole words only (not inside a longer word). Replace all
  is one undo step.

## View (`te/view.h`)

A view is one window onto a document. A document can have several views
(split panes in ttrcode).

- The cursor and the selection: the selection runs from the anchor to the
  cursor. `extend` keeps the anchor, as Shift does.
- Moves: characters, words, Home (to the first non-blank, then to column
  0, as in Visual Studio), End, pages, and the start and end of the
  document. Up and Down keep the wanted column.
- Commands: typing (replaces the selection; with `overwrite` set, the
  Insert key's mode, it replaces one character after the cursor per
  character typed, but never the line's end, so the line grows there;
  Enter, Tab and paste always insert), Enter with auto-indent,
  Backspace, Delete, Tab (with several lines selected, Tab indents them
  and Shift+Tab outdents them), delete line, copy, cut, paste, find,
  replace all, go to line, undo and redo, and selecting the word at a
  position (a double click).
- `show_whitespace` makes `row()` show spaces as `·` and the first cell
  of a tab as `»`, with `Cell::ws` set so hosts can dim them. Both are
  Latin-1, so IRIX's server fonts have them.
- Settings: `tab_width` (the columns a tab character shows as),
  `indent_width` (how far Tab indents with spaces; 0 means the tab
  width), `insert_spaces` and `auto_indent`.
- mc's blocks: `mark_block()` turns the selection into a block that stays
  where it is while the cursor moves. Tab and Shift+Tab indent and
  outdent the block's lines, and it stays marked. F5 and F6 copy or move the block to
  the cursor, and the copy becomes the new block. Any other edit drops
  the block.
- The last search hit is shown (`CELL_FOUND`) while the cursor moves
  away from it, until the document changes: any edit, from any view,
  drops it, so it never sits on text that slid under it.
- Layout: `row(y, cells)` gives one screen row as cells. Each cell has a
  code point, a width (1, 2, or 0 for the right half of a wide
  character) and a kind (text, selected, control character, search hit,
  block). Tabs are expanded, and control characters are shown as `^X`.
  The host picks the colours for each kind.
- `follow()` scrolls the cursor into view. Hosts call it after commands.

The host owns everything else: the clipboard, key bindings, dialogs and
drawing. `te/file.h` loads a document from a file and saves it through a
new file renamed over the old one, for the hosts that edit local files:
ttre and ttrcode. A UTF-8 byte order mark is taken off on loading and
written again on saving; UTF-16 with its mark (either byte order) is
edited as UTF-8 and saved as UTF-16 (`Document::encoding()`).
`read_file()` and `looks_binary()` (a 0 byte in the first 8,000, as git
and GNU diff decide) are there for ttrm, which compares binary files by
their bytes.

## Diff (`te/diff.h`)

`diff_lines` gives the hunks that turn one document into another; the
diff is tv's (tv/DESIGN.md), given the documents' lines. `replace_lines`
puts a run of one document's lines in place of another run, as ordinary
edits. ttrcode applies its agent's writes and reviews its changes with
them (ta/DESIGN.md section 7). Anything that links te's diff links
`libtv.a` too.

## Syntax (`te/syntax.h`)

Syntax colouring gives each byte of a line a class: comment, keyword,
type, string, number or preprocessor. Languages are C, C++, Python,
shell and make, chosen from the file name or the `#!` line.
- Lexing is per line, starting from the state the previous line ended in:
  inside a block comment, a triple-quoted string, a quoted shell string,
  or a continued preprocessor line.
- `Syntax` caches the state at the start of every line. The document
  reports the first line changed since the last look
  (`Document::take_changed`), and the cache is dropped from there on.
- `View::row()` puts the classes in `Cell::syn`; hosts map them to
  colours.

## Tests

`make te-test` runs the tests for the document and the view. ttrc's
`editor.drive` and `block.drive` scripts test the tu frontend.

## Later

Syntax colouring as a per-line state that the host feeds into `row()`,
word wrap, and rectangular blocks. The line array, its lines pointing
into the loaded text, holds files of hundreds of megabytes; a gap
buffer or piece table is not needed for them.
