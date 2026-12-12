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
| `Interner` | gives texts ids: equal texts, the same id |
| `split_lines()` | a text's lines, and whether the last had its line end |
| `unified()` | a unified diff (`diff -u`), with a limit on its length |

Hunks come in order, and equal elements always lie between two of them;
an empty `an` or `bn` is an addition or a removal before that index.

**What is the same line** can be loosened, as `diff -b` and `-w` do:
`IGNORE_TRAILING_SPACE` (blanks and a CR at the end, so CRLF and LF
files compare equal), `IGNORE_SPACE_CHANGE` (runs of blanks count as
one), `IGNORE_ALL_SPACE`.

## The algorithm

Myers' O(ND) diff ("An O(ND) Difference Algorithm and Its Variations",
1986), in its linear-space form, as GNU diff has it:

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
steps (4096 by default) is given as all taken out and all added: still a
correct diff, only longer, and `exact()` says so. The limit is per part,
so a few far-apart unrelated stretches in a big file do not make the
rest of it coarse.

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
- the white-space flags, the placing of runs, and the unified format
  byte for byte.

During development the unified output of 1,200 random file pairs was
applied with GNU `patch` and compared with GNU `diff -u`: every patch
applied, and every diff had the same number of changed lines.
