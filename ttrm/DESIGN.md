# ttrm: compare and merge files and directories

Status, 2026-12-11:
- Milestone 1, the engine (E1, E2, E3, E5 and `make tv-bench`): done;
  tv/DESIGN.md has what it does and its numbers.
- Milestone 2, big files and the shared views: done. te reads a file
  into one buffer its lines point into, and keeps UTF-16 and byte order
  marks (te/DESIGN.md); EditSource and CellList are in tg (tg/DESIGN.md).
- Milestone 3, the two-way view, read-only: done (section 10 has what
  was built and measured, and where it differs from the plan).
- Milestone 4, two-way editing: done (section 11).
- Milestone 5, directories: done (section 12).
- Milestone 6, three-way: done (section 13).

ttrm compares two files or two directories side by side, or three files
for a merge, and lets the user edit and copy changes across. It does what
WinMerge, Meld and Beyond Compare do, in a Motif window, on Linux and
IRIX. It reuses tv (the diff), te (editing), tw (drawing) and tf (files).

The rules are ttr's (docs/wm-design.md section 2):

- C++98 that MIPSpro 7.4 and `g++ -std=c++98 -pedantic` accept.
- No STL, no exceptions, no RTTI.
- Motif 2.1 for menus, dialogs and settings.
- The panes are TwGrid widgets, drawn by our own code.
- Worker threads (POSIX, on both platforms) do the scanning, reading and
  comparing. Only the main thread touches Xt, Motif or X, as in ttrv.
- ttrm keeps its own settings in `~/.config/ttrm/`, as every ttr program
  does.

## 1. What "does not suck" means here

These are the failures of the tools we know. Each has a rule below that
prevents it.

| Failure elsewhere | ttrm's rule |
|---|---|
| The window freezes while a big file or a tree is compared | Comparing runs in worker threads; the window draws and scrolls the whole time (sections 4.5, 6.3) |
| "File too large", or minutes on an 80 MB log | A file is read into one buffer its lines point into; the diff is near linear for few changes (sections 3, 4.1) |
| A file with many changes shows as one red block | The diff never gives up on a whole region (section 3.2, E1) |
| Highlights inside lines look like confetti | Changes inside a line are cleaned up into words and runs (E3) |
| Lines of the two sides pair up wrongly in a changed block | Changed lines are paired by how similar they are (E3) |
| Panes drift apart when scrolling | Every pane draws from one shared list of rows; there is nothing to keep in step (section 5.1) |
| A merge step can't be undone, or undo loses the alignment | Copying a change is an edit like any other; undo restores the text, and the diff follows (section 5.4) |
| Editing makes the tool diff the whole file again | After an edit only the edited region is compared again (E8) |

## 2. Where the diff engine stands (tv)

tv is about 600 lines, in `tv/`. It has:

- Myers' O(ND) diff in linear space, run on line ids;
- an interner that gives lines their ids, optionally ignoring trailing
  space, changes in spacing, or all spacing;
- runs of changes slid to end on a blank line;
- unified output, checked against GNU diff and patch on 1,200 random
  pairs.

ttrcode's review of the agent's edits and ttra's edit previews use it.

### 2.1 Measured, 2026-12-10

I measured it on damage (this workstation) with an 80 MB text file of 2
million lines, against GNU diff 3.x:

| Case | tv | GNU diff |
|---|---|---|
| 1,000 scattered edits | split 0.21 s + diff 1.09 s; 1,000 hunks, exact | 0.80 s |
| Every 5th line changed (400,000 changes) | 0.71 s, but **one hunk: the whole file**, inexact | 1.50 s, the real 400,000 changes |
| Peak memory, dense case | 625 MB | 300 MB |

So for files with few changes tv is close to GNU diff already. For files
with many changes it is fast because it gives up: past the cost limit
(4,096 steps) the whole region becomes "all removed, all added". For a
viewer that is the worst possible answer. GNU diff avoids it with two
tricks that tv lacks, E1 below.

### 2.2 What a compare and merge tool needs that tv lacks

| | Missing | Needed for |
|---|---|---|
| E1 | A graceful cost limit | big files with many changes |
| E2 | Anchoring on unique lines (histogram diff) | moved or reordered code aligning sensibly |
| E3 | Changes inside a line, and pairing changed lines | the highlights in a changed line |
| E4 | Three-way comparison (diff3) | merging |
| E5 | More filters: case, blank lines, lines matching a pattern | WinMerge's line filters |
| E6 | Moved blocks | marking code that only moved |
| E7 | Leaner memory and parallel line splitting | files of gigabytes on Linux |
| E8 | Comparing one region again after an edit | editing in the diff view |

## 3. The engine work (tv)

All of it stays in tv. It stays free of X, so ttrc, ttrcode and ttra
get the improvements too.

### 3.1 E1: never give up on a whole region

Two steps, both from GNU diff:

- **Set aside lines that can't match.** Before the search, drop the
  lines that occur only on one side, and those that occur very often
  on one side and seldom on the other. GNU diff calls this
  `discard_confusing_lines`. Such lines are changes whatever the search
  finds. In the dense case above this removes every changed line, and
  what is left compares equal at once.
- **Split instead of giving up.** When a region's search passes the
  cost limit, take the diagonal that reached furthest as the split
  point, and keep comparing the two halves. The diff may be a little
  longer than the shortest, but each change is still its own hunk.
  `exact()` keeps its meaning: false means "not proven shortest".

Test: the dense case must give 400,000 hunks in under 2 s. Random cases
must still be checked against the slow longest-common-subsequence count
when they are under the limit.

### 3.2 E2: histogram diff

Git's histogram diff is patience diff extended to lines that are not
unique. It anchors on the rarest lines common to both sides and
compares the regions between the anchors again. On source code it pairs
functions with functions, where Myers can pair the closing braces of
different functions. It runs fast when lines are mostly distinct.

- It becomes the default for the viewer. The settings can choose
  Minimal (Myers) instead, as `git diff --minimal` does.
- Regions with no rare lines left fall back to Myers (with E1).

### 3.3 E3: inside a changed line

- **Pairing.** In a hunk of `an` removed and `bn` added lines, decide
  which old line became which new one. Score pairs by how many
  characters they share, and choose the pairs in order with a small
  dynamic programme, as WinMerge's "line matching" does.
  - Blocks larger than 300 x 300 lines are paired by position.
  - An unpaired line is purely added or removed: green or red, with no
    inner highlights.
- **The changes in a pair.** Run the same `Diff::compare` on the two
  lines, with words (identifiers, numbers, runs of punctuation, runs of
  blanks) as the elements. Then run on characters inside the words that
  changed.
- **Cleanup.** An equal run shorter than 3 characters between two
  changes is merged into them, as diff-match-patch's semantic cleanup
  does. When more than half of a line changed, the whole line is
  marked, not its pieces.
- This work is done for the rows on screen, on demand, and kept in a
  small cache. It is never done for the whole file up front.

### 3.4 E4: three-way comparison

The diff3 algorithm:

1. Compare base with left, and base with right.
2. Walk the two lists of hunks together.
3. Group hunks whose base ranges overlap or touch into a chunk.

Each chunk is one of:

- unchanged;
- changed on the left only;
- changed on the right only;
- changed the same way on both sides;
- a conflict.

What ttrm does with each kind is up to the view (section 5.3). tv also
writes the merged text, with conflict markers in git's diff3 style
(`<<<<<<<`, `|||||||`, `=======`, `>>>>>>>`), so ttrm can work as git's
mergetool. Test: compare with GNU `diff3 -m` on random triples, as
`unified()` was checked against GNU diff.

### 3.5 E5 to E8

- **E5, filters.** Ignore case. Ignore blank lines (as `diff -B`).
  Ignore lines matching a regular expression (POSIX `regcomp`, which
  IRIX has).
  - A filtered difference is still aligned and shown, but dimmed. It
    doesn't count as a difference and navigation skips it, as in
    WinMerge.
- **E6, moved blocks** (later). A removed run that equals an added run
  elsewhere, at least 3 lines that aren't blank, is marked as moved and
  drawn in its own colour, with a link to the other place.
- **E7, size.**
  - Ids become 32-bit inside tv; the API keeps `long`.
  - The interner's table is sized to the input.
  - On Linux the two sides are split into lines and hashed in two
    threads. That is about 0.2 s of the 1.3 s above.
  - The goal is peak memory under 2 x file size + 40 bytes per line.
- **E8, comparing again after an edit.**
  - An edit changes lines `[l0, l1)` on one side. Widen that region on
    both sides to the nearest unchanged runs of at least 8 lines.
  - Compare only the widened region, and splice its hunks into the
    list.
  - If the region grows past a budget (about 20,000 lines), mark the
    view "comparing...", and compare the whole file again in the
    worker.

## 4. Big files

### 4.1 The text store (te)

Done in milestone 2. `te::Document` used to copy every line into its own
`malloc`. Now the file is read into one buffer that the document keeps,
and each line points into it until it is edited and gets a copy of its
own. An 80 MB file of 2 million lines loads in 0.05 s (it took 0.25 s).
ttrcode and ttre get it too.

The scope first said to map big files with `mmap`. That was dropped,
for now: a mapped file that another program cuts short (a log rotated)
kills the process with SIGBUS, in ttrcode and ttre as much as in ttrm,
and splitting a file into lines reads every byte anyway, so mapping
saves memory but little time. If memory for files of gigabytes needs
it, mapping comes back with a SIGBUS handler around the reads.

### 4.2 Hazards

- **A file changed by another program** while it is shown: ttrm
  watches size and modification time and offers to reload (section
  5.4). Files are read, not mapped (4.1), so nothing crashes.
- **Very long lines** (minified JSON, logs of 50 MB lines):
  - te's layout of a row starts at column 0, so drawing a far-scrolled
    part of a long line costs O(line).
  - Lines over 64 KB keep a column index every 4 KB.
  - Intra-line diff (E3) is skipped for lines over 64 KB; such a line
    is marked whole.
- **Binary files.** A NUL byte in the first 8 KB means binary. Such
  files are compared byte by byte and reported as equal or different,
  with the offset of the first difference. A hex view comes later.
- **Encodings.**
  - UTF-8 and Latin-1 are shown as te shows them.
  - UTF-16 with a BOM is converted to UTF-8 on load (this copies), and
    written back as UTF-16 on save.
  - CRLF versus LF counts as no difference when "ignore line endings"
    is on, which is the default.

### 4.3 Limits

| | Linux, 64-bit | IRIX, n32 (2 GB address space) |
|---|---|---|
| Comfortable | 1 GB, 20 million lines | 100 MB |
| Works | a few GB, memory permitting | about 300 MB |

### 4.4 Targets on a current Linux machine (Zen 3)

These are goals to measure against, not results yet:

| Case | Target |
|---|---|
| 80 MB, 2M lines, 1,000 edits | first screen 0.3 s, all differences 1.5 s |
| Same, 400,000 changes | all differences 3 s |
| Scrolling anywhere, any file | every frame, only changed cells drawn |
| Typing in a changed block | compared again in under 16 ms |
| Directory, 100,000 files, size and date | 2 s with a warm cache |

### 4.5 Order of work for one big file

1. Read both files (4.1).
2. In a worker, split them into lines and hash them.
3. Show the first screen with the text unaligned and "comparing..." in
   the status line.
4. Run the diff in a worker.
5. Install the row map when the diff is done.
6. Intra-line work happens per screen (E3).

The window draws and scrolls during all of it, and Esc cancels.

## 5. The file view

### 5.1 One row axis for every pane

A row map turns the hunks into the rows the view shows. Each row is one
of:

- a line on every side;
- a line on some sides and a filler on the others.

A hunk of `an` and `bn` lines takes `max(an, bn)` rows. The shorter side
gets filler rows, drawn hatched or grey as in WinMerge and Meld.

- The map is kept as runs, one per hunk and one per equal stretch, not
  as one entry per row. A binary search finds the run of a row. Its
  size depends on the number of differences, not on the file.
- Every pane draws from the same map, so they scroll together by
  construction.
- Line numbers in each pane's gutter are that side's own. Fillers have
  none.

### 5.2 Panes

Each pane is a TwGrid with a source that wraps ttrcode's `EditSource`:

- its cursor, selection, syntax colouring, visible white space and
  scroll copies;
- with the row map, which puts filler rows between the document's
  lines.

`EditSource` and `CellList` move from `src/ttrcode/` to a library both
programs link. Its working name is `tg`, for grid views.

The window, two-way:

```
+--------------------------------------------------------------+
| File  Edit  View  Merge  Options  Help                        |
| /src/a/view.cpp  [modified]     | /src/b/view.cpp             |
+-+------------------------------+-+-----------------------------+
|#| 41  int View::row(int y)     | | 41  int View::row(int y)    |
|#| 42  {                        |>| 42  {                       |
| | 43    long l = top_ + y;     |=| 43    long l = top_ + y + 1;|
| | ////////////////////////////  | 44    if (l < 0) return 0;  |
| | 44    if (l >= doc_->lines() | | 45    if (l >= doc_->lines()|
+-+------------------------------+-+-----------------------------+
| 3 of 12 differences   Histogram, ignore line endings          |
+--------------------------------------------------------------+
```

- **The overview bar** at the far left is the whole file as a column of
  coloured marks, one per difference. A click jumps there, as in
  WinMerge's location pane. It is drawn into a pixmap, which is redrawn
  only when the diff changes.
- **The strip between panes** shows each difference as a filled shape
  joining the two sides' ranges, as Meld does, but with straight edges
  in the Motif style.
  - Arrows on the strip copy that difference to the left or to the
    right.
  - It is drawn with Xlib polygons on an XmDrawingArea, only for the
    rows on screen.
- **Colours** come from the th theme, and work in the Indy's 8-bit
  visual:

  | Kind | Look |
  |---|---|
  | Changed line | light background; the changed parts in a stronger tone |
  | Added | green |
  | Removed | red, with a filler opposite |
  | Moved (E6) | its own tone |
  | Filtered (E5) | dimmed, not counted |
  | Conflict (3-way) | orange |
  | Resolved conflict | light grey with a mark in the gutter |
  | Current difference | a frame around it, in every pane |

### 5.3 Three-way

Panes: Left | Merged | Right, as Meld lays them out.

- The merged pane starts as the base. Changes from one side only, and
  changes made the same way on both sides, are applied at once. That is
  on by default and can be turned off.
- Conflicts remain, marked. For each conflict the user takes left,
  right, left then right, or right then left, with the strip's arrows
  or keys, or edits the merged text by hand.
- A View menu option shows the base as a fourth pane, read-only.
- The status line counts the conflicts left. Next and Previous
  Conflict skip ordinary differences.
- Git's mergetool: `ttrm --merge LOCAL BASE REMOTE -o MERGED`.
  - It exits with 0 when MERGED was saved with no conflicts left.
  - Otherwise it exits with 1, so git leaves the file unresolved.

### 5.4 Editing

- Every pane is a full te editor, with its own undo per document.
- Copying a difference across replaces lines in the target with
  `te::replace_lines`, as one undo step. Undo restores the text, and
  the diff follows (E8).
- **Copy All** copies every difference to one side, as one undo step.
- **Saving.**
  - Each side saves to its own file.
  - A modified side shows `[modified]` in its header.
  - Closing asks about unsaved sides.
- **Reloading.** A file that changed on disk is offered for reload,
  never reloaded silently.

**Keys.** These are WinMerge's, since that is the tool people know:

| Key | Command |
|---|---|
| Alt+Down, Alt+Up | next and previous difference |
| Ctrl+Alt+Down, Ctrl+Alt+Up | next and previous conflict (ttr switches desktops with them, so also Alt+Page Down, Alt+Page Up: section 13) |
| Alt+Right, Alt+Left | copy the current difference to the right or left |
| (menu only) | Merge > Copy All to Right, Copy All to Left; WinMerge's Ctrl+Alt+arrows switch desktops in ttr, and Alt+Shift+arrows move windows |
| Alt+Home, Alt+End | first and last difference |
| F5 | compare again |
| Ctrl+S | save the side with focus |
| Ctrl+Z, Ctrl+Y | undo and redo |
| Ctrl+F, F3 | find, find next |
| Ctrl+G | go to a line |

## 6. The directory view

### 6.1 Layout

There is one tree of the union of both sides' names, drawn as a CellList
grid tree like ttrcode's debugger windows. It is not an XmList, because
it needs colour per row and columns.

```
 Name                  Left size  Left date         Right size  Right date        Status
 - src                                                                           differs
   + core                                                                        same
   - ttrcode                                                                     differs
       app.cpp             41,210  2026-12-09 11:02     41,388  2026-12-10 09:15 differs
       notes.txt                                           120  2026-12-10 10:36 right only
       old.cpp              2,004  2026-11-02 14:20                              left only
```

- A directory's status sums up what is under it: "differs" if anything
  inside differs.
- **View > Show** filters the rows: identical, different, left only,
  right only, or all. Showing only differences is one key away.
- Rows are coloured by status, with the file view's colours.
- A single name column is enough, because a row's names are equal on
  both sides. Beyond Compare's two mirrored trees can come later as an
  option, if wanted.

### 6.2 What "same" means

The choice is in the settings, as in Beyond Compare:

| Method | How |
|---|---|
| Quick | size and modification time |
| Content (default) | if the sizes differ, the files differ, unless text filters are on. Otherwise compare the bytes in blocks of 1 MB, and stop at the first difference |
| Text | compare as text, with the file view's filters (white space, line endings) |

Other rules:

- Symbolic links compare their targets and are not followed, unless
  the settings say so.
- Devices and FIFOs are listed but never read.
- Unreadable entries show their error.

### 6.3 Speed

- **Scanning.** One thread per side reads the directories (`readdir` and
  `lstat`). Each scan posts batches to the main thread through a pipe
  watched with `XtAppAddInput`.
  - The tree fills while the scan runs. Rows not compared yet say
    "comparing...".
- **Comparing.** A pool of threads compares file contents:
  - one per core, at most 8, on Linux;
  - 1 or 2 on IRIX.
  - Rows visible on screen go to the front of the queue.
- **Memory.** Names are kept in one arena, and an entry is about 80
  bytes. A million files fit in under 200 MB.
- **Sorting** is by bytes, or ignoring case as a setting. Both sides
  are sorted and merged in one pass per directory.
- **Esc** stops the scan. F5 compares again.

### 6.4 Filters and actions

- **Exclude patterns** use `fnmatch`, which IRIX has too.
  - The defaults hide `.git`, `build`, `build-*` and `*.o`, as ttrcode
    does.
  - Named sets of patterns can be saved.
- **Actions:**
  - Enter or a double click opens a file pair in a file view.
  - Copy to the left or to the right, and delete, work through tf's
    jobs with ttrc's progress and overwrite questions.
  - Rename and touch come later.
- **Inside archives.** tf already reads tar, zip, gz and bz2, so one side
  can be an archive: compare a release tarball with a checkout,
  read-only.

## 7. The program

- **Command line:**
  - `ttrm A B` compares files or directories; ttrm detects which.
  - `ttrm A BASE B` is a three-way comparison.
  - `ttrm --merge ...` is git's mergetool (section 5.3).
  - `ttrm` alone opens the Compare dialog: two or three paths with
    Browse buttons, and recent pairs.
- **Tabs.** Each comparison is a tab, with a tab bar like ttrcode's. A
  file pair opened from a directory view opens in a new tab.
- **Other programs:**
  - ttrc's "compare files" on the two panels' cursors starts ttrm.
  - ttrcode gets "Compare with saved" and "Compare with...".
  - README shows the `git difftool` and `git mergetool` settings.
- **Settings** are a Motif dialog of ttrm's own: algorithm, filters,
  directory method, colours and fonts (the editor's).

## 8. Milestones

Each milestone builds clean with MIPSpro, runs on the Indy, and is
measured on Linux against section 4.4.

1. **Engine:**
   - E1: the dense case gives its 400,000 hunks in under 2 s.
   - E2, E3 and E5, with tests.
   - A `tv-bench` target with the files of section 2.1.
2. **Big files:**
   - te's mapped mode, binary detection, UTF-16.
   - `EditSource` and `CellList` move to `tg`; ttrcode keeps working.
3. **Two-way view, read-only:**
   - the row map, panes, colours and intra-line highlights;
   - the overview bar and the strip;
   - navigation, the workers, and cancelling.
4. **Two-way editing:**
   - copying differences, editing with E8, undo;
   - saving and reloading on change.
5. **Directories:**
   - scan and compare threads, the tree, filters;
   - opening pairs, copy and delete through tf.
6. **Three-way:**
   - E4, the merged pane, conflicts;
   - `--merge` for git, output with markers.
7. **Polish:**
   - tabs, moved blocks (E6), archives in directory views;
   - ttrc and ttrcode links, a hex view of binary files.

Milestones 1 and 2 improve ttrcode and ttra on their own: better review
diffs, and big files in the editor.

## 9. Open questions

- **The name.** `ttrm` is a working name; it is free in the tree.
- **The directory view.** Settled in milestone 5: a single name column
  (section 12).
- **The default algorithm.** Histogram is the proposal. Myers is what
  ttrcode's review uses today, and it would switch too.

## 10. Milestone 3, as built

The two-way view, read-only, in `src/ttrm/`:

| File | |
|---|---|
| `rowmap.{h,cpp}` | the row map of 5.1, with tests (`make ttrm-test`) |
| `compare.{h,cpp}` | a comparison as a job of a worker thread |
| `app.{h,cpp}` | the window: panes, overview bar, strip, keys, menus, settings |
| `main.cpp` | the command line and resources |

**The row map.** A changed block's rows: tv::pair_lines finds the
lines alike enough to pair; they share a row. Between two pairs, the
remaining old and new lines go side by side in order (WinMerge and Meld
do the same), and only the longer side's extra lines get fillers. A
block of one line for one line skips pair_lines (it lands on one row
either way); without that, 400,000 such blocks took 1.7 s to map, now
0.06 s.

**tg.** `EditSource` takes an optional `tg::RowSource`: the rows then
come from it (a line, or a filler) with their kind, the changed bytes
of the line and whether it is in the current difference, and it scrolls
by its own top row. Without one it is ttrcode's editor as before.
`te::View` got `line_cells()` (any line's cells, for hosts that place
lines on rows) and `set_left()` (panes that scroll sideways together).

**The worker.** A job reads both files, posts "loaded" through a pipe
that Xt watches, compares, builds the row map, and posts "done". Between
the two the main thread shows the documents unaligned and only reads
them. The main thread frees a job once it has ended and is not the one
shown.

- Esc stops waiting, not the work: tv has no way to stop in the middle
  of a diff, so the thread runs to its end and its result is dropped.
  The window is live either way.
- F5 and every change of the options read the files again: reading is
  cheap (4.1), and it catches changes on disk.

**The empty line after a final line end** that te keeps is not compared
or shown. A file without a line end at its end says so in its header,
and two files that differ only in that are "identical but for the line
end at the end".

**The strip** is a band per difference from the rows of the left
side's lines to the rows of the right side's, a line where a side has
none. With fillers both sides take the same rows, so the band is
straight unless a block's lines are interleaved with fillers. The copy
arrows came with editing (section 11).

**Copy** (Ctrl+C) goes to the clipboard through `XmClipboard`.

**Measured** on the Zen 3 workstation, which had a load average of about
30 from other work at the time, so these are upper bounds:

| Case | Read | Compare | Map |
|---|---|---|---|
| 2M lines, 120 MB, 1,000 changes | 0.15 s | 1.3 s | 0 |
| 2M lines, a change every 5th line (400,000) | 0.15 s | 1.3 s | 0.06 s |

The window showed the text, "comparing...", in under 0.4 s.

On the Indy (R4400, IRIX 6.5, MIPSpro 7.4, in iris), 200,000 lines
(12 MB a side) with 91 differences compared in 2.9 s; the text was up,
"comparing...", within 4 s of starting. The 8-bit visual shows every
colour of the view. `make ttrm-test`, tv's and te's tests pass there.

Ignoring trailing white space (the default) made the diff three times
slower: every byte went through the general filter. tv now trims
trailing blanks and hashes and compares the bytes as they are when that
is the only filter.

**Left for later milestones:** editing, copying differences and saving
(4, section 11); directories (5); three-way (6). A hex view of binary files, and a
progress figure for a long comparison, are not done.

## 11. Milestone 4, as built

Both sides are editable, in `src/ttrm/`:

| File | |
|---|---|
| `rediff.{h,cpp}` | comparing again after an edit (E8), with tests in `make ttrm-test` |
| `compare.{h,cpp}` | a job reads a side from its file, or copies the text being edited |
| `app.{h,cpp}` | editing, copying differences, undo over both panes, saving, reloading |

**Who owns the documents.** In milestone 3 the documents were the
job's. Now they are the window's, and a job's thread only reads them:

- A job's lines point into the text as read. te never writes to that
  text, and only frees it with the document, so the window can edit a
  document while the thread that read it is still comparing.
- If the window lets go of a document before that thread ends (Compare
  Again twice, quickly), it hands the document back to the job, which
  frees it when it ends.
- A comparison of text being edited works on a copy, made on the main
  thread before the job starts (120 MB copies in about 0.05 s).
- When a job ends, its result is used only if neither document changed
  since it began. Otherwise the texts are compared again.

**E8 as built.**
- `te::Document::take_edits()` gives the first line an edit touched and
  how many lines at the end it did not.
- The region around the edit grows over the hunks it touches or is next
  to, then outwards to unchanged stretches of 8 lines, and keeps up to 8
  unchanged lines on each side.
- Where differences are dense (a stretch of 8 equal lines never comes),
  the region stops growing 200 lines past the edit. Any line between two
  hunks is a place where the old list can be cut.
- Past the budget of 40,000 lines (both sides together), the lines alike
  to the byte at both ends are left out first. After Copy All, that
  usually leaves nothing, so Copy All on 2 million lines is exact at
  once.
- Only what is left past the budget becomes one hunk (correct, but not
  the shortest), and a worker compares everything.
- The row map is built again after every edit, but the rows of the
  hunks the edit did not touch are copied from the old map, not laid
  out again (`Reuse`).
- The map keeps its arrays from build to build, and the window builds
  into a spare map that it swaps with the shown one. Fresh arrays cost
  most of the time: the kernel clears every new page.

**Undo** goes by the order of the changes over both panes: the window
keeps a list of (side, undo step) and Ctrl+Z undoes the last one,
whichever pane has focus. A step of one side never grows into the
other's: typing breaks te's merging when the last step was the other
side's. Each copy of a difference, and Copy All, is one step.

**The empty line after a final line end** has no row. The cursor never
rests on it (Ctrl+End stops at the end of the last line), and edits that
reach it are taken into account.

**Files.**
- Saving goes through `te::save_file` (a new file renamed over the old
  one).
- If the file changed on disk since it was read or saved (time and
  size), saving asks first.
- Every 2 seconds the window checks both files. A change it has not
  asked about is offered for reload, with a warning when there are
  unsaved changes. A deleted file is not mentioned; saving makes it
  again.
- Reloading reads that side and compares it with the other as it is.
- F5 reads again the sides that are not modified and compares the
  modified ones as they are. A change of options compares the texts as
  they are and reads nothing.

**Keys.** Tab now inserts a tab, so moving to the other pane is F6 or
Ctrl+Tab. The clipboard is now ttrcode's code (Xt selections, UTF-8 and
Latin-1), not XmClipboard.

**Measured.** The Zen 3 workstation had a load average of 3 to 6 from
other work. Edit means one character typed into a line, compared again
and the map rebuilt; the drawing is not counted.

| Case | Edit, mean | Edit, worst |
|---|---|---|
| 2M lines, 1,000 changes | 0.05 ms | 0.08 ms |
| 2M lines, a change every 5th line (400,000) | 23 ms | 66 ms (the first ones, while the spare map grows) |
| Copy All on 2M lines with 1,000 changes | exact at once | |

With 400,000 differences an edit still costs time in proportion to the
number of differences: the map's arrays are rewritten. That misses the
16 ms target, but only in this extreme case. Meeting it there would take
a map whose runs are relative to each other (a tree), which is left
until it is needed.

On the Indy (R4400, IRIX 6.5, MIPSpro 7.4, in iris), with 200,000 lines:

| Case | Edit, mean | Edit, worst |
|---|---|---|
| 100 changes | 2.3 ms | 22 ms (the first) |
| 40,000 changes | 56 ms | 69 ms |

Copying, typing, saving, the reload question and quitting were tried
by hand on the Indy's 8-bit display. `make ttrm-test` and te's tests
pass there. The tests and a scripted editing session (Compare Again in
quick succession while jobs run, typing while comparing, undo, reload)
are clean under AddressSanitizer on Linux.

**Find and go to line** (Ctrl+F, F3, Shift+F3, Ctrl+G) work in the pane
with focus, as in ttrcode; find ignores case.

**Not done:** a progress figure for a long comparison.

## 12. Milestone 5, as built

Two directories, in `src/ttrm/`:

| File | |
|---|---|
| `dirscan.{h,cpp}` | the tree of both sides and the threads that read and compare (no X), with tests in `make ttrm-test` |
| `dirwin.{h,cpp}` | the directory window: the rows, filters, copy and delete, file windows |
| `ui.{h,cpp}` | what the windows share: finding a widget's window, menus, questions |

**The tree.** One node per name found on either side, about 80 bytes:
the name (an offset into one block of names), the parent, the entries
(a directory's entries are contiguous in the node array, sorted:
folders first, then files, each in name order), each side's kind, size,
time and error, and for a folder the number of files under it still to
compare and that differ. A folder's status is worked out from those two
counts; a file's change walks up its folders to update them. The tree is
the main thread's alone.

**The threads.** One pool, one thread per core up to 8 on Linux, 2 on
IRIX (the design had one thread per side to read and a pool to compare;
one pool doing both is simpler and as fast). A thread takes, in this
order, a folder to read (both sides: `readdir` and `lstat`, sorted,
merged, each pair given a first status: size and time settle the quick
method, a size difference settles the content method, links compare
their targets), then a file on screen to compare, then the others in
order. Its result waits in a list; the first one into an empty list
writes a byte to a pipe that Xt watches. The window takes all results at
once and draws at most ten times a second.

**Esc** drops the queued work and cuts short what runs (a compare stops
at the next 1 MB block); the threads stay, so a copy or delete after it
is still compared. **F5** starts over and opens again the folders that
were open.

**The view** is not a CellList, as the plan said: CellList keeps a copy
of every row's text, which 100,000 rows changing while they are
compared cannot afford. The directory window draws its rows straight
from the tree on a TwGrid, in CellList's look (header, column lines,
+ and - for folders). The rows shown are a list of nodes, made again
when folders open or close or the tree grows.

**Filters.** Show Identical, Different, Left Only and Right Only; a
folder that differs is shown while any of the last three is. Exclude
patterns go through `fnmatch` on names; the defaults also leave out
`.svn`, `CVS` and `*.obj`. Named sets of patterns were not done.

**Several windows.** A file pair opens in a file window (App) of its
own, in the same process (tabs come with milestone 7). For that the
file window lost its global pointer: callbacks find their window from
the widget (the shell at the root of its tree). Closing a file window
opened from the directory window deletes it after the event; a
comparison still running then ends in a small reaper that reads its
messages and frees it. Saving a side compares that row again.

**Copy and delete** are tf jobs, stepped on the main thread with a
progress dialog (its Stop button aborts the job). Instead of an
overwrite question per file, the copy asks once ("Its files replace
those of the same name there"); folders the target side lacks are made
first. Errors ask Retry, Skip or Stop. Deleting deletes; it does not
use the trash, which only Linux desktops look at. A file on one side
and a folder on the other is not copied over; it asks to delete one
first.

**Measured.** On the Zen 3 workstation, 100,000 files a side in about 1,360
folders, 1% different, warm cache, by the engine's test
(`ttrm_test_dirscan -bench`, `-cmp`) and in the window:

| Case | Time |
|---|---|
| 100,000 files, size and date | 0.08 s |
| 100,000 files, contents | 0.40 s (0.39 s in the window) |
| `/usr/include` with itself (65,922 files), size and date | 0.17 s |
| `/usr/include` with itself, contents (every byte read twice) | 1.3 s |
| Open every folder (100,000 rows) and go to the end | 0.34 s, keys sent and screen captured included |

The window's process took 51 MB with 100,000 files a side.

On the Indy (R4400, IRIX 6.5, MIPSpro 7.4, in iris), `/usr/include`
against itself (2,485 files): size and date in 1.3 s, where `ls -lR` of
one side takes 1.45 s; contents in 4.2 s. The window, a file pair
opened from it, closing that, and a copy were tried by hand on its
8-bit display. `make ttrm-test` passes there.

The engine's tests are clean under ThreadSanitizer and
AddressSanitizer; a scripted session of the window (Compare Again in
quick succession, Esc, opening and closing file windows while a
comparison restarts, copies and deletes) is clean under
AddressSanitizer, apart from leaks inside Motif's SVG icon loading.

**Not done:** archives as a side (milestone 7), named sets of exclude
patterns, sorting by a column, and renaming or touching files.

## 13. Milestone 6, as built

Three-way, in `tv/` and `src/ttrm/`:

| File | |
|---|---|
| `tv/merge.{h,cpp}` | E4: the chunks of a three-way comparison and the merged text, with or without markers |
| `src/ttrm/map3.{h,cpp}` | the rows of three comparisons on one axis (no X), tested in `make ttrm-test` |
| `src/ttrm/merge.{h,cpp}` | the merge window |

**E4.** `Merge3` interns the three texts with one interner, so equal
lines have one id everywhere, compares base with left and base with
right (Myers or histogram, the same options as two-way, blank lines
never ignored), and walks the two lists of hunks together in base order.
Hunks whose base ranges overlap or touch join one chunk, as in GNU diff3
and git; a chunk with hunks on both sides is a conflict unless both
sides' lines are equal. `merge_text()` writes the base with the chunks
applied and each conflict as the base had it, or between git's diff3
markers, or between GNU `diff3 -E` markers (no base part). `make
tv-test` merges 400 random triples with both ttrm and `diff3 -m -E` and
expects the same bytes (it skips this where there is no GNU diff3, as
on IRIX); the base lines are unique there, so that both tools find the
same two-way diffs and any difference is in the merging. Saved with
markers, a 200,000-line triple with 42 conflicts is byte for byte what
`git merge-file --diff3` writes.

**The rows.** The plan was to lay out the merge from diff3's chunks.
The window instead compares the merged text with each other (left,
right and base: three RowMaps, the other as LEFT and the merged text as
RIGHT), and `Map3` puts the three maps on one row axis: each merged line
is a row, and lines an other has where the merged text has none go side
by side in rows before the next merged line. Stretches where all three
maps are equal are worked out, as RowMap's equal runs (a new
`RowMap::equal_rows()` gives their length), so the size follows the
differences, not the files. A **group** is a stretch of rows where the
merged text differs from at least one other. That way the edited merged
text needs nothing more than two-way's E8: after an edit each of the
three maps is compared again around it, and Map3 is built again from
them.

**Conflicts** are found from the maps, not kept from the first merge: a
group is a conflict where the merged text differs from both the left
and the right, does not differ from the base, and the left's lines
there are not the right's. So a conflict stays one after undo, is
resolved by any take or by editing it by hand, and comes back if the
edit is undone. A conflict where the base's lines are the wanted result
cannot be marked resolved; edit it, or save it with markers.

**Taking.** Left, right, left then right, right then left: the group's
merged lines are replaced with `te::replace_lines` from the other
documents, as one undo step. Keys: Alt+Right and Alt+Left take the left
and the right (the arrows point at the merged pane), Alt+] and Alt+[
both in either order (Shift+Alt+arrows move windows in ttr), and a
click on a strip's arrow, with Shift for both. Next and Previous
Conflict are Alt+Page Down and Alt+Page Up, as Ctrl+Alt+Down and Up
switch desktops in ttr (they work where a window manager lets them
through).

**The window** (`MergeWin`, a class of its own beside App) has four
panes, Left | Merged | Right | Base, with Base hidden unless View > Base
is on; two strips with take arrows, the overview bar and one scroll bar.
Only the merged text is edited, so its undo is te's own. Each other
pane colours its rows against the merged text: changed lines with the
changed parts in the stronger tone, lines the merged text lacks green;
the merged pane is light blue where it differs from the left or right.
Conflicts are orange (a new `tg::ROW_CONFLICT` and
`DiffColors::conflict`). App's key text and clipboard conversions, and
its colours, moved to `ui.cpp` and `pane_colors()` so both windows use
them.

**Reading** is done on the main thread, with no worker: the three files
are read, merged and compared at once. On the Zen 3 workstation a
triple of 200,000 lines (11 MB each) with 387 differences takes 0.89 s
to open (git merge-file: 0.17 s), five diffs in all; typing in it is
compared again in 0.8 ms. A worker as in two-way can come when
somebody merges files of millions of lines.

**git.** `ttrm --merge LOCAL BASE REMOTE -o MERGED` exits with 0 only
when MERGED was last saved with no conflicts left; quitting without
saving gives 1. Tried with `git mergetool` and `trustExitCode`: the
file was staged as resolved. `ttrm LEFT BASE RIGHT` saves over BASE
unless `-o` says where. The markers' labels are the paths as given on
the command line.

**Checked.** `make tv-test` and `make ttrm-test` (Map3: 2,000 random
triples of maps, each pane's lines once each and in order, each other's
pairs with the merged text those of its map, rows outside groups equal
everywhere) pass on Linux and on the Indy; MIPSpro builds it all without
a warning. A scripted session (takes, undo and redo, typing, cut and
paste, the base pane, Merge Again, the auto-merge option, saving with
markers, quitting) is clean under AddressSanitizer and UBSan, apart
from the leaks inside Motif's SVG icon loading. On the Indy's 8-bit
display the window was tried by hand: takes, save and quit.

**Not done:** the file view's "resolved conflict" look (a resolved
conflict looks like any other difference), editing the left and right
panes, reading in a worker, a merge opened from the directory view, and
watching the files for changes by other programs (the merged file is
the only one saved, and git's inputs are temporary files).

## 14. The Compare dialog and the desktop, as built

`ttrm` with fewer than two paths opens the Compare dialog of section 7
(`opendlg.cpp`). It runs before any window exists, in an application
shell of its own, and returns the paths; `main()` then goes on as if
they had been typed. One path given fills Left. Base and Output turn the
comparison into a merge, as on the command line.

The recent list is `~/.config/ttrm/recent`: one comparison per line,
its four paths made absolute and separated by tabs, newest first, at
most 12. Every comparison is put there, from the dialog or the command
line, except `--merge` runs (git's temporary files).

ttrm has a menu entry (`dist/applications/ttrm.desktop`, `Exec=ttrm
%F`), an entry in the IRIX toolchest's Desktop menu, and an IRIX
filetype rule on its tag (`TTRM`, 0x5454524d) with the icon converted
by `tools/svg2fti.py`. Files dropped on the icon are its arguments.

**Not done:** the dialog does not offer the pair under ttrc's two
cursors (that comes with the ttrc link of milestone 7), and the recent
list cannot be edited except by editing the file.

## 15. Appearance and the strips' buttons, as built

**Options > Settings** (`look.{h,cpp}`) is one page, Appearance, in every
window's Options menu: UI scale, font and rendering, the text's colour
scheme, the difference colours and the UI theme, with tx's PagedDialog
and FontChooser as in ttrcode and ttrn. They live in one `Look` that
`main()` fills from the settings; the windows read the font and colours
from it rather than from `AppOptions`, so a change reaches every window:
OK and Apply call `Win::look_changed()` on each (new font and rendering
on the grids, colours again, the strip's width) and save the settings.
The UI scale applies from the next start, as in every ttr program.

**Difference colours** are a theme (`diffColors`): Soft (the first
colours), Vivid, Classic (yellow for a change) and High contrast. Each has
the panes' tones for a light and for a dark colour scheme, and the strong
colours of the overview bar and the strips; the directory view takes its
row colours from the same theme.

**The strips** are wider and their copy arrows are buttons: a raised
square about a row high (`strip_button_size`, at least 15 pixels at
100%), lit under the pointer. The strip is two buttons and a gap wide
(`strip_width`, at least 46 pixels), so a big font gets big buttons and
a wider strip, reset when the font changes. The overview bar's width
follows the UI scale.

**Shift turns the copy buttons into delete buttons**, as in Meld: while
Shift is down (seen by the panes' key events and by the pointer's state
over the strip) each button that has lines on its side shows a red
cross, and a click deletes that side's lines of the difference, one undo
step like a copy. Alt+Shift+Left and Alt+Shift+Right do the same from the
keyboard, and the Merge menu has them. The merge window keeps Shift for
"take both" (section 13), since only its merged pane can be edited.

**Windows fit the screen.** The panes ask for 64 columns each (44 in a
merge, 130 for the directory list); with a big font or UI scale that is
wider than a laptop's screen, so `fit_screen` makes a new window no
bigger than 94% by 88% of the screen before it is realized.
