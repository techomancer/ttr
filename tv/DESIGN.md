# tv: versions of a text, and what changed between them

tv compares two sequences and says what changed: which runs of the
first were taken out and which runs of the second were added. Lines of
two versions of a file are the common case, but it compares anything
that can be given ids. It is a library of its own so that every program
that shows or applies changes uses the same engine: ttrcode's review of
its agent's edits, ttra's previews of the edits it is about to make, and
later anything else (a "compare files" in ttrc, merging).

Like the rest of ttr it is C++98 for MIPSpro 7.4 and
`g++ -std=c++98 -pedantic`, with no STL and no exceptions, and it needs
nothing but the C library.

## The interface (`tv/diff.h`)

| | |
|---|---|
| `Diff::compare(a, n, b, m)` | two sequences of ids (`long`); equal elements have equal ids |
| `Diff::compare_lines(a, n, b, m, flags)` | lines (`tv::Line`: a pointer and a length) |
| `Diff::count()`, `operator[]`, `take()` | the hunks: `a, an` of the first became `b, bn` of the second |
| `Diff::exact()` | false if some part was too costly to search to the end (below) |
| `Diff::set_algorithm()` | `MYERS` (the default, the shortest diff) or `HISTOGRAM` (below) |
| `Interner` | gives texts ids: equal texts, the same id |
| `split_lines()` | a text's lines, and whether the last had its line end |
| `unified()` | a unified diff (`diff -u`), with a limit on its length |
| `Diff::ignored(i)`, `set_filter()` | hunks of blank lines only (`IGNORE_BLANK_LINES`) or of lines the caller's filter passes |
| `pair_lines()` | in a changed block, which old line became which new one |
| `LineDiff` | which bytes of a pair of lines changed |

Hunks come in order, and equal elements always lie between two of them;
an empty `an` or `bn` is an addition or a removal before that index.

**What is the same line** can be loosened, as `diff -b` and `-w` do:
`IGNORE_TRAILING_SPACE` (blanks and a CR at the end, so CRLF and LF
files compare equal), `IGNORE_SPACE_CHANGE` (runs of blanks count as
one), `IGNORE_ALL_SPACE`; and `IGNORE_CASE` (ASCII letters). With
`IGNORE_TRAILING_SPACE` alone, a line's trailing blanks are trimmed and
the rest is hashed and compared byte by byte, as with no flags; the
general path, a character at a time, made it three times slower on big
files.

**Changes that don't count.** With `IGNORE_BLANK_LINES` (as `diff -B`)
a hunk whose lines are all blank, and with `set_filter()` a hunk whose
lines all pass the caller's test (a pattern, in ttrm), is still a hunk,
so the texts stay aligned, but `ignored()`: a viewer dims it and skips
it. tv has no pattern matching of its own. `unified()` does not use
these.

## Inside changed lines (`tv/inline.cpp`)

For a viewer that shows two versions side by side (ttrm):

- **`pair_lines()`** decides which old line of a changed block became
  which new one, so they share a row and the rest are added or taken
  out. Lines are alike by the character pairs they share (the Dice
  coefficient of their bigrams, blanks at the ends left out); pairs keep
  their order and are chosen to share the most (a longest common
  subsequence weighted by likeness), between lines at least 40% alike.
  Blocks over 300 x 300 lines pair by position.
- **`LineDiff`** compares a pair by tokens: words (letters, digits, `_`
  and the bytes of multibyte characters), runs of blanks, and single
  other characters. Each changed run is narrowed to the bytes that
  differ, never inside a character, and changes one or two bytes apart
  are joined, so a change reads as a few runs, not scattered letters.
  When more than half of the lines changed, `whole()` says so and the
  span is the line without the blanks at its ends. The flags apply, as
  to lines.

## The algorithm

Myers' O(ND) diff ("An O(ND) Difference Algorithm and Its Variations",
1986), in its linear-space form, as GNU diff has it:

0. Elements that occur only on one side are set aside first: they are
   changes whatever the search finds, and no shortest diff needs them
   (GNU diff does this too). In a text where every fifth line changed,
   this removes every changed line, and the search has nothing left to
   do.
1. The equal elements at both ends of a part are taken off.
2. If one side is empty, the other is all added or all taken out.
3. Otherwise two searches, one from the start and one from the end,
   take a step each in turn, keeping for each diagonal the furthest
   point reached, until they meet: the "middle snake". The parts before
   and after it are compared the same way (the first by recursion, the
   second in a loop; the depth is the log of the number of edits).

Memory is two arrays over the diagonals and a flag per element: linear
in the lengths. Time is O((N+M)D) for D edits. Lines are compared by id,
so each comparison is one integer compare; the interner hashes each line
once.

**The cost limit.** Two texts with little in common make D large, and
the search slow. A part whose search takes more than `set_max_cost()`
steps is split where one of the two searches got furthest from its
corner, and both halves are compared on, as GNU diff does. The result is
still correct and every change is still its own hunk, but it may be a
little longer than the shortest; `exact()` says so. Only a part that
cannot be split at all becomes all taken out and all added.

The limit is, by default, the square root of the input's length, and at
least 256, as git's is. A search of cost C takes about C x C steps, so a
fixed 4096 made each split of an unrelated text cost 16 million steps:
20,000 shuffled lines took 22 s on the Indy. With the scaled limit they
take 1 s, and the diffs grow by about 1%. Texts whose changes are
apart never meet the limit and stay the shortest.

`make tv-bench` (`tv/test/bench_tv.cpp`) makes its texts itself and
times them; `build/tv_bench LINES` for fewer lines. 2026-12-10:

| Case | Ryzen 7, 2M lines | Indy (emulated R4400), 200k lines |
|---|---|---|
| 1,000 scattered changes, Myers | 0.20 s to split, 0.76 s to compare | 0.33 s + 2.1 s |
| Every fifth line changed | 0.18 s + 0.79 s, all hunks, shortest | 0.27 s + 1.2 s |
| A tenth as many lines of 30 distinct values, unrelated | 0.60 s | 1.4 s |
| A tenth as many distinct lines, shuffled: Myers / histogram | 0.36 s / 0.06 s | 0.96 s / 0.26 s |

GNU diff takes 0.80 s on the first case and 1.50 s on the second.

**Histogram** (`set_algorithm(HISTOGRAM)`), as git's: in each region,
find the line both sides have that is rarest on the first side (at most
64 times), extend it to the run of equal lines around it, keep that run,
and compare the regions before and after it the same way. A region whose
common lines are all more frequent goes to Myers, and one with no line
in common is all changed. Code then lines up by its functions: where
Myers pairs the braces of a removed function with those of an added one,
histogram shows one removal and one addition (the test has the example
from Nugroho et al., 2019). It is not always the shortest diff. Regions
wait on a stack, not in recursion, and if the anchoring work grows past
40 times the input (a file reversed peels a line at a time), the rest
goes to Myers. It needs ids close together, as lines' ids are; other
ids get Myers.

**Placing runs.** A run of added (or taken-out) lines that could sit a
line higher or lower, because the line before it is the same as its last
line, is ambiguous; any place is as short as any other. tv moves it down
as far as it goes (as GNU diff does), then back up to a place where it
ends with a blank line, if there is one: a new function added after
another comes out as the function and the blank line after it, not as
the end of the one before and the start of the new one.

## The unified format

`unified()` writes what `diff -u` writes, without the time stamps:
`---`/`+++` names if given, `@@ -a,n +b,m @@` headers, context lines
(three by default) and hunks whose contexts touch merged into one, and
`\ No newline at end of file` where a last line has no line end. A last
line without its line end is a different line from the same text with
one. `max_lines` cuts the output after so many changed lines and says
how many more there were (ttra's previews).

## Tests

`make tv-test` (`tv/test/test_tv.cpp`):

- hunks of small cases, and of letters rather than lines;
- random sequences: the hunks turn one into the other, and the diff is
  as short as the longest common subsequence (computed the slow way)
  allows; with a cost of 2, still correct;
- 200,000 elements with 100 changes; 20,000 with nothing in common, under
  the cost limit, quickly;
- 100,000 elements with every fifth changed: 20,000 hunks, shortest
  (the limit at its default);
  20,000 random elements of 30 values past the limit: split, still
  correct; ids far apart (not counted);
- histogram: correct on random sequences; the functions example line
  for line;
- changes inside lines (a word, a character of two bytes, words a
  byte apart, most of a line), and the pairing of a changed block;
- ignoring case, blank lines, and lines a filter passes;
- the white-space flags, the placing of runs, and the unified format
  byte for byte.

During development the unified output of 1,200 random file pairs was
applied with GNU `patch` and compared with GNU `diff -u`: every patch
applied, and every diff had the same number of changed lines.
