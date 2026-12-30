# ttrn: the To The Roots notepad

ttrn edits a text file in a Motif window, as Windows' Notepad does: a
menu bar, the text, a status line. More files can be open in tabs, but
only when asked for: with one file there is no tab row. It exists because ttrcode is too much
for a note or a config file and GNOME's editor is worse. ttre (ttre/DESIGN.md)
stays the terminal editor and `$EDITOR`; ttrn is its desktop sibling, and
neither starts the other.

```
ttrn [-new] [-fn font] [-renderer auto|core|soft|gl] [X toolkit options] [[+LINE] file]...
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

- Each tab is a `Doc`: the text, its view and syntax, the path, the
  modification time and the tab's two widgets (a toggle button and an x
  push button in a RowColumn under the menu bar, ttrcode's tabs). One
  tg::Editor shows the current Doc; switching tabs is `set_view`.
- The tab row is managed only while there are two or more Docs; the
  editor's top is attached to it or to the menu bar. The window keeps its
  size: the text gets shorter by a row of tabs.
- New and Open replace the current tab's Doc (a new Doc in the same tab,
  so the undo history goes with the old text), as Notepad does. Tabs come
  only from New Tab, Open in New Tab and the command line; an untouched
  empty "Untitled" gives way to the file opened in a new tab. A file open
  already (the same name, or the same device and inode) is shown, not
  opened twice. Closing the last tab leaves an empty "Untitled" rather
  than quitting, so Ctrl+W never closes the window.
- The middle button on a tab closes it. Motif's toggle starts a drag on
  button 2 and grabs the pointer, so the tabs' translations are
  overridden with ttrn's own actions (an event handler never sees the
  release); ttrcode's tabs do the same.
- Dragging a tab with button 1 moves it: a motion handler on the toggle
  (which holds the pointer from the press) swaps it with the tab under
  the pointer, and `place_tabs` sets every tab's and close button's
  `XmNpositionIndex` (Motif 2.0) in the order of `docs_`. Alt+1 to Alt+8
  choose a tab, Alt+9 the last, as in browsers.
- New Window starts another ttrn with `-new` (a double fork, so no child
  is left to reap); windows share nothing.
- Quitting writes `session` next to the settings file: `ttrn session 1`,
  `current N`, then `LINE PATH` per tab with a file. ttrn started without
  a file and without `-new` opens them (skipping files gone since) when
  `reopenFiles` is on, the default. `-new` sets the resource
  `startEmpty`, not `reopenFiles`, so a New Window never saves the
  setting off. The last window to quit writes the session.
- A name that does not exist is a new file, made when it is saved.
  `load_file` returning ENOENT means exactly that; other errors are shown
  and leave the window empty and untitled.
- ttrn remembers the file's modification time. Saving over a file that
  changed since then asks first. When the editor gets the focus, or a
  tab is chosen, and its file changed on disk, ttrn asks whether to
  reload. It asks once: after
  "Keep Mine" it is quiet until the file is saved or opened again.
- The window's title is `*name - ttrn` for the current tab, the star
  while it is modified; a tab's label is `name *`.
  Undoing back to the saved text counts as unmodified (te's rule).

## 3. Settings

`~/.config/ttrn/settings` (or `$XDG_CONFIG_HOME/ttrn/`), lines of X
resources of class `TTRn` merged under the command line and over
`~/.Xresources`, the same scheme as ttrv's and ttrcode's. Options >
Settings writes only what differs from the defaults: `font`, `tabWidth`,
`indentWidth`, `insertSpaces`, `autoIndent`, `lineNumbers`,
`showWhitespace`, `highlightLine`, `rulerColumn`, `syntaxColors`,
`statusBar`, `colorScheme`, `uiTheme`, `uiScale`, `textRendering`,
`reopenFiles`. The
View menu's toggles are saved too. `windowSize` (in characters) is
written when ttrn quits.

The UI scale, as in every ttr program, follows ttr's unless set, and
takes effect at the next start: it decides Motif's fonts and sizes
before the first widget is made. The font picked when none is set is
scaled with it; a chosen font is used as it is.
