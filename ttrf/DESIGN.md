# ttrf: the ttr falling block game

ttrf is a falling block game: pieces of four blocks fall into a well ten
wide, you move and turn them, and full rows go. It plays by the rules the
modern games of the genre share (the Super Rotation System, the seven-bag,
the lock delay, the usual scores and versus garbage), and it runs on an
Indy with an 8-bit screen as well as on a Linux PC. Its name, colours,
pictures and words are its own.

```
ttrf [-fullscreen] [-renderer auto|x11|gl] [X toolkit options]
```

## 1. What it is made of

| File | |
|---|---|
| `src/ttrf/game.cpp` | the rules: one player's field, no X and no clock (section 2) |
| `src/ttrf/paint*.cpp` | the two painters, Xlib and OpenGL 1.1, and the stroke font (section 4) |
| `src/ttrf/view.cpp` | the picture: fields, numbers, effects, the screens between games (section 4) |
| `src/ttrf/app.cpp` | the Motif window, full screen, the clock, the keys, the screens' logic (section 5) |
| `src/ttrf/prefs.cpp`, `settingsdlg.cpp` | the settings, the high scores, the Settings dialog (section 6) |

The Motif rule of AGENTS.md holds the way it does for ttrp: the menu bar
and the Settings dialog are Motif; what happens inside the game's window
(the title menu, pause, game over, typing a name, the score tables) is
drawn by the game itself, because it has to work full screen, with
nothing else on the screen, from the keyboard alone.

## 2. The rules

`ttrf::Game` is one field. It takes key presses and releases
(`press(A_LEFT)`), milliseconds (`step(16)`) and, in versus, garbage
(`receive(4)`); it gives the field, the falling piece, the queue, the
numbers, and events (`poll()`): a piece locked, rows cleared (with what
the clear was worth), a hard drop, garbage that came in, a level, the
end. It reads no clock, so the tests (section 7) play it to the
millisecond, and two of them play each other.

- **The well** is 10 by 40, rows counted from the top; the bottom 20 are
  shown, and the two above them where pieces come in.
- **Pieces** come from a seven-bag: each run of seven has every piece
  once, shuffled by a xorshift generator from a seed. Both players of a
  versus game get the same seed, so the same pieces.
- **Coming in:** pieces appear in the two rows above the field, left of
  centre (I and O centred), and drop one row at once where there is room.
  A piece that cannot come in, or that locks wholly above the field,
  ends the game.
- **Turning** is the Super Rotation System: the four states of each piece
  in its box, and the five wall kicks tried in order (the I has its own
  table). The 180 turn, which SRS does not have, uses the six kicks most
  modern games give it.
- **Sideways repeat:** a press moves at once; held for DAS milliseconds
  it repeats every ARR (0: straight to the wall). The last sideways key
  pressed is in charge; letting it go hands over to the other if that is
  still held. A charged repeat carries over to the next piece.
- **Falling:** the usual curve, (0.8 - (level - 1) x 0.007)^(level - 1)
  seconds a row, flat from level 20. Soft drop is the soft drop factor
  times that, or at once (41).
- **Locking:** half a second on the ground. A move or turn that works
  starts it again, 15 times; reaching a lower row gives the 15 back. Out
  of them, the piece locks as soon as it is down.
- **Hold:** once a piece; the held piece comes back as if new.
- **T-spins:** a T whose last move was a turn, with three of the four
  corners round its middle taken (walls and floor count). Both corners on
  the side it points to, or the last kick of the table, make it a full
  T-spin; otherwise a mini.

### 2.1 Points

Points are the clear's value times the level:

| | none | single | double | triple | four |
|---|---|---|---|---|---|
| plain | 0 | 100 | 300 | 500 | 800 |
| T-spin mini | 100 | 200 | 400 | | |
| T-spin | 400 | 800 | 1200 | 1600 | |

A four or a T-spin that clears rows is "difficult"; a difficult clear
after another one (other clears in between break the run, T-spins
without rows do not) is back-to-back and worth half as much again. Clears
in a row are a combo: 50 times the combo count. A clear that empties the
field adds 800, 1200, 1800 or 2000 (3200 for a back-to-back four). Soft
drops score one point a row and hard drops two, not times the level.

### 2.2 Versus

Clears send garbage rows: double 1, triple 2, four 4, T-spin single,
double and triple 2, 4 and 6, mini double 1, one more for back-to-back,
the combo table 0 0 1 1 1 2 2 3 3 4 4 4 5, and 10 for a perfect clear.
What a clear sends first cancels what is waiting to come in; the rest
goes across. Waiting garbage comes in when a piece locks without
clearing, at most 8 rows a lock, each attack's rows with one hole in the
same column (a new column for the next attack). Rows pushed out of the
top end the game. The speed goes up a level a minute, so games end.

## 3. Modes

- **Marathon:** from a start level (1 to 15, chosen on the title menu)
  up a level each 10 rows, until the stack reaches the top. The high
  scores are by points.
- **40 lines:** 40 rows as fast as you can, at level 1's speed. The high
  scores are by time.
- **Versus:** two players on one keyboard, each with a key set of their
  own, until one tops out; the wins are counted until the menu.

Every game starts with 3, 2, 1. Escape (or Pause, or F1) pauses one
player's game and a versus game alike, and so does the window losing the
focus. Keys held when it lost the focus are let go.

## 4. Drawing

Two painters behind one interface (`paint.h`), picked per window:

- **XPainter** draws with Xlib into a pixmap and copies up what changed
  (below).
  On TrueColor it computes pixels; on PseudoColor (the Indy's 8 bits) it
  allocates the colours it uses, about 40, once each in a small cache, and
  takes the nearest the colormap has when it is full. It cannot blend:
  a see-through fill is mixed with a "backdrop" colour the view names,
  in four steps on a colormap so that fades do not use it up, and the
  view leaves out overlays that would cover what is under them.
- **GLPainter** is OpenGL 1.1 in immediate mode: rectangles, polygons
  with colours at their corners, smoothed lines, blending, additive light.
  No textures, which is what IMPACT and VPro draw fastest and what every
  Mesa has.

`-renderer auto` (the default) uses GL where the renderer is direct and
not on a list of slow ones (Mesa's software rasterizers, the Indy's
Newport), else X. `gl` asks for it anyway; `x11` never uses it.

Text is a stroke font of our own (`paint.cpp`): capitals, digits and a
little punctuation as polylines on a 4 by 6 grid, drawn with lines, so it
looks the same in both painters at any size and fits the neon look.

The view (`view.cpp`) has two styles:

- **Classic blocks:** bevelled squares lit from the top left, a grey well
  with a faint grid. With GL the blocks get a gradient and the window a
  dark gradient behind.
- **Neon lines:** black, every edge between a block and anything else
  drawn as a line in the piece's colour, the well's walls in blue. With
  GL the lines glow (three wide, faint, additive passes under a white-hot
  middle) and a floor of lines runs off to a horizon behind the game.

Effects, both painters unless said: rows flash as they clear; with GL,
glowing sparks fly from the cleared blocks and fade; a hard drop leaves a
streak and bumps the well down; garbage coming in shakes it sideways;
with GL, a piece flashes as it locks and darkens while its lock delay
runs out; words for T-spins, back-to-back, combos, levels and perfect clears appear
under the numbers and fade. Settings > Appearance turns the effects off.

Without GL, every pixel sent costs, and an Indy's X server that is sent
a whole window every 15 ms falls behind and stalls every other client.
So on X the view draws only what changed. It keeps a key (a hash) of
everything round the game (screen, size, style, menu, texts, countdown);
when that changes, all is drawn. While playing, each player's side is cut
into zones (hold, next, numbers, words, the well), each with a hash of
what it shows: the cells, the piece, its ghost, the effects' stage, the
clock to a tenth of a second. A zone whose hash changed is filled and
drawn again inside a clip rectangle, and only those rectangles are copied
to the window. `end()` waits for the server (`XSync`), so frames never
queue up faster than they are drawn. Sparks and the title's drifting
pieces are GL-only for the same reason. With GL every frame is drawn
whole.

Layout follows the window: the cell size is the largest that fits 24 by
25 cells (47 by 25 for two players), so the game fills a window or a
screen of any shape.

## 5. The window

The main window is a menu bar (Game, View, Options) over a drawing area.
Full screen is a second shell the size of the screen with no decorations
(and EWMH's `_NET_WM_STATE_FULLSCREEN` for the window managers that know
it), with a drawing area of its own; the game draws in whichever is
shown. F11 or Alt+Enter switches, from any screen.

With GL the drawing area gets a child window in the GLX visual, as in
ttrv, and the window manager is told about its colormap
(`WM_COLORMAP_WINDOWS`).

The clock is an Xt timeout every 15 ms. Each tick steps the games by the
time that really passed (at most 100 ms: a stall is not lost time),
passes garbage across, feeds the events to the view, and draws when
anything changed or moves; the view then decides how much to draw
(section 4). An expose, a switch to or from full screen, or a key in a
menu draws everything.

Keys: X sends a held key's repeats as a release and a press with the
same time stamp. ttrf looks at the next event when a key is released and
drops such pairs, so the game sees one press and one release, and does
its own repeating (DAS and ARR). Keys are matched by keysym, both the
key's unshifted symbol and its second one, so the keypad's digits work
with Num Lock on or off. Escape, Pause, F1, F11 and Ctrl+Q cannot be
bound.

## 6. Settings and scores

`~/.config/ttrf/settings` (or `$XDG_CONFIG_HOME/ttrf/`), a ttr settings
file written by the Settings dialog with only what differs from the
defaults:

| Setting | |
|---|---|
| `das`, `arr`, `softDrop` | the handling (167, 33, 20) |
| `style` | `classic` or `neon` |
| `renderer` | `auto`, `x11` or `gl` |
| `effects`, `ghost` | `true` or `false` |
| `startLevel` | marathon's start level |
| `uiScale`, `uiTheme` | the menus' and dialogs' scale and theme, as in the other programs |
| `playerName` | the name the last high score got |
| `singleLeft`, `player1HardDrop`, ... | keys: set (`single`, `player1`, `player2`) and action (`Left`, `Right`, `SoftDrop`, `HardDrop`, `TurnRight`, `TurnLeft`, `Turn180`, `Hold`), up to two keysym names, or `none` |

The default keys:

| | one player | versus, player 1 | versus, player 2 |
|---|---|---|---|
| left, right | Left, Right | A, D | keypad 4, 6 (or Left, Right) |
| soft drop | Down | S | keypad 5 (or Down) |
| hard drop | Space | Space | keypad 0 (or Up) |
| turn right | Up, X | W | keypad 8 (or Return) |
| turn left | Z, Left Ctrl | Q | keypad 7 (or Right Ctrl) |
| turn around | A | R | keypad + |
| hold | C, Left Shift | E, Left Shift | keypad 9 (or Right Shift) |

The Settings dialog (Options > Settings, or SETTINGS on the title) has
the handling and the ghost piece; the keys of one player; the keys of
the two versus players side by side; and the style, the effects, the
renderer, the UI scale and the UI theme. A key is set by clicking it and
pressing the key: Escape leaves it as it was, Backspace clears it, and a
key already used for another action in the same set moves.

`~/.config/ttrf/scores` keeps the ten best of each single player mode,
one line each: `marathon 123456 lines level ms date name`. A game that
makes the table asks for a name in the game window (it starts as the
last one given).

## 7. Testing

`make ttrf-test` builds `src/ttrf/test/test_game.cpp` against game.cpp
alone and plays: the bag and its seed, where pieces come in, hard drop
points, a T-spin double and a mini in the same slot, an I kicked off the
wall, fours, back-to-back, combos and perfect clears and their points,
the lock delay and its 15 resets, DAS and ARR to the millisecond,
garbage sent, cancelled, and coming in with one hole, and topping out.
