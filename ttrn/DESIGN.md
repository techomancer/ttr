# ttrn: the To The Roots notepad

ttrn edits one text file in a Motif window, as Windows' Notepad does: a
menu bar, the text, a status line. It exists because ttrcode is too much
for a note or a config file and GNOME's editor is worse. ttre (ttre/DESIGN.md)
stays the terminal editor and `$EDITOR`; ttrn is its desktop sibling, and
neither starts the other.

```
ttrn [-fn font] [-renderer auto|core|soft|gl] [X toolkit options] [+LINE] [file]
```

## 1. What it is made of

Nothing in ttrn edits text. The pieces are shared:

| | |
|---|---|
| te | the document, its view (caret, selection, undo), the syntax colours, `load_file` and `save_file` (UTF-8, UTF-16 and byte order marks, line endings) |
| tg::Editor (tg/DESIGN.md) | the TwGrid, the scroll bar, the keys, the mouse and the X selections |
| th | the text colour schemes (ttrcode's and ttrt's) and the UI themes |
| tx | the UI scale, the scroll bars (`tx/scrollbar.h`), the settings dialog (`PagedDialog`), the font chooser, the window icon |
| tt | the automatic font (`pick_font`) and the folders of the fallback fonts |

`src/ttrn/app.cpp` is the window: menus, status line, title, the file
commands, the Find and Replace dialog, Go To Line, the settings dialog
and the settings file. `src/ttrn/main.cpp` reads the settings and the X
resources, applies the UI scale and theme, and makes the App.

## 2. Files

- One file per window. New Window starts another ttrn (a double fork, so
  no child is left to reap); windows share nothing.
- A name that does not exist is a new file, made when it is saved.
  `load_file` returning ENOENT means exactly that; other errors are shown
  and leave the window empty and untitled.
- ttrn remembers the file's modification time. Saving over a file that
  changed since then asks first. When the editor gets the focus and the
  file changed on disk, ttrn asks whether to reload. It asks once: after
  "Keep Mine" it is quiet until the file is saved or opened again.
- The window's title is `*name - ttrn`, the star while it is modified.
  Undoing back to the saved text counts as unmodified (te's rule).

## 3. Settings

`~/.config/ttrn/settings` (or `$XDG_CONFIG_HOME/ttrn/`), lines of X
resources of class `TTRn` merged under the command line and over
`~/.Xresources`, the same scheme as ttrv's and ttrcode's. Options >
Settings writes only what differs from the defaults: `font`, `tabWidth`,
`indentWidth`, `insertSpaces`, `autoIndent`, `lineNumbers`,
`showWhitespace`, `highlightLine`, `rulerColumn`, `syntaxColors`,
`statusBar`, `colorScheme`, `uiTheme`, `uiScale`, `textRendering`. The
View menu's toggles are saved too. `windowSize` (in characters) is
written when ttrn quits.

The UI scale, as in every ttr program, follows ttr's unless set, and
takes effect at the next start: it decides Motif's fonts and sizes
before the first widget is made. The font picked when none is set is
scaled with it; a chosen font is used as it is.
