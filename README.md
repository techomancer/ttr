# To The Roots (ttr)

A window manager and small desktop for X11, in the style of the late 1990s:
mwm-like window frames, a Windows 2000-like taskbar, and Motif for every
menu and dialog.

Modern desktops tend to put looks ahead of readability and consistency.
ttr goes the other way. Every window has a frame, buttons look like buttons,
menus look like menus, and things stay where you put them. It is one small
program, written in plain C++98, so that it also builds with old compilers
such as MIPSpro 7.4 on IRIX.

**Status:** usable day to day on Linux under X11. On IRIX 6.5 everything
builds with MIPSpro 7.4 (see "Building on IRIX") and runs: the
screenshots below are from IRIX 6.5.22 on an Indy (emulated), with ttr as
the window manager. A Wayland mode is planned for later (Linux only).

## Screenshots

All taken on IRIX 6.5, in SGI's default color scheme, which ttr and its
programs follow (see [Colors and themes](#colors-and-themes)).

**ttr**, the window manager and taskbar. On IRIX the Start menu is the
4Dwm toolchest, with the programs below in Desktop:

![ttr on IRIX: a ttrp window, the taskbar, and the Start menu open at Programs > Desktop](docs/screenshots/ttr.png)

**ttrc**, the file manager, in ttrt, the terminal:

![ttrc showing two folders side by side in a ttrt window](docs/screenshots/ttrc.png)

**ttre**, the text editor for terminals:

![ttre editing a C++ file in a ttrt window](docs/screenshots/ttre.png)

**ttrcode**, the code editor:

![ttrcode with a workspace, two files open, and its terminal pane](docs/screenshots/ttrcode.png)

**ttrv**, the image viewer:

![ttrv showing a folder of pictures as thumbnails, with a preview](docs/screenshots/ttrv.png)

**ttrp**, the pixel painter:

![ttrp with a picture and a few shapes painted on it](docs/screenshots/ttrp.png)

## Features

- **Window frames** in the Motif style: title bar, window menu, minimize and
  maximize buttons, resize handles. Double-click the window menu button to
  close a window, or the title bar to maximize it. A window that cannot be
  resized (Motif's window manager hints, or the same minimum and maximum
  size) gets a thin border and no Maximize; ttr's own settings dialogs are
  such windows.
- **Focus** by click or by following the mouse.
- **Alt+Tab** either Windows-style (a list of icons, most recently used
  first) or mwm/CDE-style (cycles through the stack).
- **Taskbar** with a Start menu, a task button per window, a quick launch
  bar, a notification area (system tray) and a clock. Drag the task
  buttons into any order, and ttr keeps it when it restarts.
- **Start menu** built from the installed applications (XDG `.desktop`
  files on Linux, toolchest files on IRIX), with icons (PNG, XPM, SVG).
- **Virtual desktops** (4 by default, up to 16).
- **Docking and snapping:** drag a window to a screen edge, or use the
  keyboard, to fill the left, center or right third (or half) of the screen,
  or the top or bottom half.
- **Shortcuts:** programs with an optional icon, a keyboard shortcut and a
  place on the quick launch bar.
- **Notification area indicators:** volume (PipeWire, PulseAudio or ALSA),
  network (addresses, traffic, Wi-Fi), and removable drives (mount, unmount,
  eject).
- **Desktop notifications** from applications (the freedesktop.org service
  on D-Bus), shown as small pop-ups above the taskbar.
- **Startup programs:** a list in Settings, an `autostart.sh` script, and
  optionally the desktop's XDG autostart entries.
- **UI scale** from 100% to 300%, for high-resolution screens.
- **Color themes:** ttr's own and the 30 IRIX desktop color schemes
  (Gotham, Potrero, Lascaux, ...), with your own colors on top, and mwm's
  color resources.
- **Settings dialog** (Start > Settings...) for all of the above, stored in
  a plain text file you can also edit by hand.
- **ttrt**, a terminal emulator in the same style (early; see "The
  terminal" below).
- **ttrc**, To The Roots Commander, a two-panel file manager for any
  terminal in the Norton Commander tradition (early; see "The file
  manager" below).
- **ttre**, a text editor for any terminal: ttrc's F4, and usable as your
  `$EDITOR` (see "The editor" below).
- **ttrcode**, a Motif code editor in the spirit of Visual Studio 6:
  a workspace tree, tabs, dockable panes, a terminal, and a debugger with
  VC6's keys (early; see "The code editor" below).
- **ttrv**, an image browser and viewer in the style of ACDSee 3: a folder
  tree, a file list with image sizes, thumbnails, a preview, zip files as
  folders, camera raw files, copy, move, rename and the trash (early; see
  "The image viewer" below).
- **ttrp**, ttrpaint, a pixel painter modelled on Deluxe Paint: full
  screen, every tool on one key for the left hand, the magnifier beside
  the picture, a scratch page, indexed and RGB pictures, layers, sprite
  sheets, effects, and any program as an effect (early; see "The pixel
  painter" below).
- **ttrm**, a compare tool in the spirit of WinMerge and Meld: two files
  side by side, lined up, with the changes inside lines marked, fast on
  files of millions of lines; copy differences across, edit either side
  and save; two directories as one tree, with files copied and deleted
  across; three-way merges, also as git's mergetool (see "The compare
  tool" below).
- **ttrn**, a notepad: a text file in a plain window with a menu bar,
  ttrcode's editor and nothing else, more files in tabs when you ask for
  them (see "The notepad" below).
- **ttrf**, the ttr falling block game: marathon, 40 lines and two-player
  versus on one keyboard, by the modern rules (SRS, the seven-bag, the
  usual scores), classic blocks or neon lines, in a window or full screen,
  on an 8-bit Indy or with OpenGL effects (see "The falling block game"
  below).

## Building

### What you need

- A C++98 compiler: gcc, clang, or MIPSpro on IRIX.
- Motif 2.1 or later (Open Motif 2.3 on Linux), Xt and Xlib.
- libXpm and libpng, for icons; libjpeg, giflib and libtiff for images in
  ttrc's viewer. Each but libXpm is optional (see below).
- libdbus-1, for desktop notifications. This is optional (see below).
- libraw, for camera raw files in ttrv (Linux). This is optional (see
  below).
- `make`: GNU make, BSD make and IRIX smake all work.

Package names on some distributions:

| Distribution | Packages |
|---|---|
| Gentoo | `x11-libs/motif x11-libs/libXt x11-libs/libXpm media-libs/libpng media-libs/libjpeg-turbo media-libs/giflib media-libs/tiff sys-apps/dbus media-libs/libraw` |
| Debian, Ubuntu | `libmotif-dev libxt-dev libxpm-dev libpng-dev libjpeg-dev libgif-dev libtiff-dev libdbus-1-dev libraw-dev` |
| Arch, CachyOS | `openmotif libxt libxpm libpng libjpeg-turbo giflib libtiff dbus libraw` |

### Build

SVG icon support comes from [nanosvg](https://github.com/memononen/nanosvg),
which is a git submodule:

```sh
git clone --recursive <repository URL>
cd ttr
make
```

In a checkout made without `--recursive`, run
`git submodule update --init` first (the submodules bring nanosvg and
ttrt's Unicode fonts, stb_image, ttr's built-in image decoder, and the
debugger's DWARF reader and x86-64 disassembler). The programs are `build/ttr`,
`build/ttrt` (the terminal), `build/ttrc` (the file manager), `build/ttre`
(the text editor), `build/ttrcode` (the code editor) with `build/ttra`
(its agent), `build/ttrv` (the image viewer), `build/ttrp` (the pixel
painter), `build/ttrm` (the compare tool), `build/ttrn` (the notepad)
and `build/ttrf` (the falling block game). `make ttrf-test` plays the
game's rules through their tests.

Other build options:

```sh
make CXX=clang++            # build with clang
make DBUS_CFLAGS="`pkg-config --cflags dbus-1`"
                            # if the D-Bus headers are not found
make asan                   # a debug build with AddressSanitizer: build-asan/ttr
make clean
```

To build without D-Bus (no desktop notifications from applications), remove
`-DTTR_HAVE_DBUS` from `CPPFLAGS` and `-ldbus-1` from `LIBS`. Similarly,
leave out `TTR_HAVE_XPM` or `TTR_HAVE_SVG` (and the matching library) to
drop an icon format. The image libraries are named by `TI_CPPFLAGS`
(`-DTTR_HAVE_PNG -DTTR_HAVE_JPEG -DTTR_HAVE_GIF -DTTR_HAVE_TIFF`) and
`TI_LIBS` (`-lpng -ljpeg -lgif -ltiff`); drop one and PNG, JPEG or GIF
are read by the built-in decoder instead, while TIFF is not read at all
(see [ti/DESIGN.md](ti/DESIGN.md)). `make ti-test` decodes the test
images with both. ttrv reads camera raw files through libraw
(`RAW_CPPFLAGS`, `RAW_LIBS`); `make RAW_CPPFLAGS= RAW_LIBS=` builds it
without, and only ttrv links libraw. The top of the
[Makefile](Makefile) has an example command line for IRIX with MIPSpro.

### Building on IRIX

On an IRIX 6.5 machine with MIPSpro 7.4, the Motif development files,
libXpm and libpng, in the source directory:

```sh
make B=build-irix CXX=CC WARNFLAGS= DBUS_CFLAGS= \
     CXXFLAGS="-n32 -O2 -LANG:exceptions=OFF -no_prelink -ptused -woff 3970" \
     CPPFLAGS="-Isrc -I/usr/Motif-2.1/include -DTTR_HAVE_XPM -DTTR_HAVE_SVG" \
     LDFLAGS=-L/usr/Motif-2.1/lib32 LIBS="-lXm -lXt -lXpm -lX11 -lm" \
     TI_CPPFLAGS="-DTTR_HAVE_PNG -DTTR_HAVE_JPEG -DTTR_HAVE_TIFF" \
     TI_LIBS="-lpng -ljpeg -ltiff -lz" STB_CFLAGS=-c99 RAW_CPPFLAGS= RAW_LIBS= \
     TP_SYS=build-irix/tp_sys_irix.o TF_SYS=build-irix/tf_sys_irix.o
```

`TP_SYS` and `TF_SYS` select the IRIX pseudo-terminal and file system
code that ttrt and ttrc need. IRIX has no libraw, hence the empty
`RAW_CPPFLAGS` and `RAW_LIBS`.

IRIX 6.5 installs Motif 1.2 as the default `Xm` headers and library; ttr
needs Motif 2.1 (the `motif21_dev` product), which lives in
`/usr/Motif-2.1`, hence the include and library paths. IRIX 6.5's own
libpng 1.2.5, libjpeg 6a and libtiff read images; it has no giflib, so
GIF goes to the built-in decoder, whose source needs C99 mode
(`STB_CFLAGS=-c99`). `-woff 3970` silences
MIPSpro's warning about the pointer cast inside every `XtSetArg`.
`B=build-irix` keeps the IRIX objects apart from a Linux build of the same
tree, which matters when the tree is shared over NFS. `-no_prelink
-ptused` makes MIPSpro instantiate templates in each object instead of
through its prelinker, whose `ii_files/` directory does not work on an
NFS mount.

`tools/irix-build.sh` runs exactly this build inside the iris Indy
emulator (see `tools/iris.sh` and the comments in both scripts): the
emulator exports the source tree over NFS, the guest builds it, and the
result appears in `build-irix/`.

### Installing

```sh
make
sudo make install           # to /usr; or: sudo make install PREFIX=/usr/local
```

This installs:

| File | What it is |
|---|---|
| `/usr/bin/ttr` | the window manager and desktop |
| `/usr/bin/ttrt` | the terminal |
| `/usr/bin/ttrc` | the file manager |
| `/usr/bin/ttre` | the text editor (ttrc's F4) |
| `/usr/bin/ttrcode` | the code editor |
| `/usr/bin/ttra` | the agent, ttrcode's and in a terminal |
| `/usr/bin/ttrv` | the image viewer |
| `/usr/bin/ttrp` | the pixel painter |
| `/usr/bin/ttrm` | the compare tool |
| `/usr/bin/ttrn` | the notepad |
| `/usr/bin/ttrf` | the falling block game |
| `/usr/share/ttrc/tc.sh`, `tc.csh` | the `tc` command for your shell (see "The file manager") |
| `/usr/share/ttr/fonts/` | ttrt's Unicode fonts (public domain misc-fixed BDF), also ttrp's text tool's |
| `/usr/share/ttr/ttrp/effects/` | ttrp's external effects (see "The pixel painter") |
| `/usr/share/terminfo/x/xterm-ttrt` | ttrt's terminfo entry, also named `ttrt` (`/usr/share/lib/terminfo` on IRIX; with `DESTDIR` it goes under `DESTDIR`, never into the system directory; `TERMINFO_DIR` names another place) |
| `/usr/bin/ttr-session` | starts a ttr session (see below) |
| `/usr/share/xsessions/ttr.desktop` | makes display managers offer "To The Roots" |
| `/usr/share/ttr/schemes/` | the color themes (`ttr`, `irix`) and text color schemes (`text`) |
| `/usr/share/icons/hicolor/scalable/apps/` | the programs' icons (`ttr.svg`, `ttrt.svg`, `ttrc.svg`, `ttre.svg`, `ttrcode.svg`, `ttra.svg`, `ttrv.svg`, `ttrp.svg`, `ttrm.svg`, `ttrn.svg`, `ttrf.svg`) |
| `/usr/share/applications/` | menu entries for every program but ttr (`ttrt.desktop` and so on), in ttr's Start menu and other desktops'. ttrv's and ttrp's are offered for opening images, ttrcode's, ttre's and ttrn's for text. ttrc, ttre and ttra run in a terminal: under ttr, Settings > Start Menu > Terminal command (`xterm -e` unless you change it). ttra starts in your home folder |

You can install while ttr is running: the old program is renamed to
`ttr.old` and keeps running, and Start > Restart ttr switches to the new
one. `sudo make uninstall` removes them again (with the same `PREFIX`). Build
with the `PREFIX` you install to (`make PREFIX=/usr/local`, then `sudo make
install PREFIX=/usr/local`): ttr looks for its themes under
`PREFIX/share/ttr`. Run from the source tree, it finds them in `data/`.
`DESTDIR` is supported for packaging. Most display managers only look in
`/usr/share/xsessions`, so keep `PREFIX=/usr` if you log in through one.

On **Arch Linux** (and CachyOS, Manjaro), build a package instead, so that
pacman tracks the files:

```sh
cd dist/arch
makepkg -si
```

On **IRIX**, build an inst package (a `.tardist`) and install it with `inst`
or Software Manager. `tools/irix-dist.sh` builds it in the IRIX test guest
(see "Building on IRIX"); the version defaults to today's date:

```sh
tools/irix-dist.sh                      # writes build-irix/ttr-VERSION.tardist
inst -f ttr-VERSION.tardist             # on IRIX, as root
inst -a -f ttr-VERSION.tardist -I ttr   # the same without questions, also over an older ttr
```

The package has seven subsystems:

- `ttr.sw.wm`: ttr and its themes.
- `ttr.sw.term`: ttrt and its fonts.
- `ttr.sw.commander`: ttrc and its editor ttre, with `/usr/bin/tc` as a
  link to ttrc, since IRIX has no other `tc`.
- `ttr.sw.code`: ttrcode, its agent ttra and its color schemes.
- `ttr.sw.viewer`: ttrv.
- `ttr.sw.paint`: ttrp and its external effects; its text tool uses the
  fonts of `ttr.sw.term`.
- `ttr.sw.compare`: ttrm.
- `ttr.sw.notepad`: ttrn.
- `ttr.sw.game`: ttrf, also on a Games page of the Icon Catalog (IRIX has
  none, so installing it adds one; removing it takes ttrf off again).

Each program but ttr has an entry in the toolchest's Desktop menu. ttrc,
ttre and ttra open in a `winterm`, the terminal chosen in the IRIX
desktop's settings.
Installing it compiles ttrt's terminfo entry into
`/usr/share/lib/terminfo` with `tic`, and removing it deletes the entry.

Every program gets its icon in the IRIX desktop (file manager and icon
catalog): filetype rules in `/usr/lib/filetype/install/` (where SGI puts
other vendors' rules; `local/` is the administrator's) match each
program's tag, and the icons are in `/usr/lib/filetype/install/iconlib/`.
They are made from the SVG icons in `data/icons/` by `tools/svg2fti.py`
(run it again after changing an SVG: `tools/svg2fti.py
data/icons/ttrt.svg > dist/irix/ttrt.fti`). Minimized ttrt and ttrcode
windows show the icon under 4Dwm as well, from the windows themselves, and
so do ttrv's and ttrp's. Dropping image files on ttrv's icon opens the first
of them; dropped on ttrp's, they are all opened. Two files or two
folders dropped on ttrm's icon are compared, and three are merged into
the middle one; one opens the Compare dialog with it filled in. A folder
dropped on ttrc's icon opens ttrc there (two: one in each panel). A file
dropped on ttre's icon is opened in ttre, and one dropped on ttrn's in
ttrn. A folder dropped on ttra's
starts ttra in it (a file: in its folder).

## Running

### Try it in a window first

`tools/nested.sh` starts a nested X server (Xephyr) on display `:5` and runs
ttr in it, so you can try ttr without leaving your current desktop:

```sh
tools/nested.sh                     # Xephyr on :5, 1024x768
DPY=:7 SIZE=1280x800 tools/nested.sh
tools/nested.sh xnest               # Xnest instead of Xephyr
```

Programs started from ttr's Start menu open inside the nested display. To
start one from a terminal outside, set `DISPLAY`, for example
`DISPLAY=:5 xterm &`. Ctrl+C in the terminal running `nested.sh` stops
both ttr and the nested server.

### As your desktop

After `make install`, log out. Your display manager (SDDM, LightDM, GDM,
...) now lists **To The Roots** among its sessions.

With `startx`, put this in `~/.xinitrc`:

```sh
#!/bin/sh
exec ttr-session
```

`ttr-session` sets `XDG_CURRENT_DESKTOP=TTR` (unless the display manager has
already set it) and runs ttr. Desktop notifications and single-instance
programs need a D-Bus session bus. When there is none, which is common
without systemd, `ttr-session` starts one for the session with
`dbus-run-session`. Running plain `ttr` works too, but without that help.

On **IRIX**, the login screen runs `~/.xsession` instead of the usual
4Dwm session whenever that file exists (`/var/X11/xdm/Xsession` decides).
This one starts ttr in place of 4Dwm:

```sh
#!/bin/sh

# The standard login environment (PATH and the rest).
if [ -x /usr/bin/X11/userenv ]; then
    eval `/usr/bin/X11/userenv`
fi

# Your X resources, if you have them.
if [ -r $HOME/.Xresources ]; then
    xrdb -merge $HOME/.Xresources
elif [ -r $HOME/.Xdefaults ]; then
    xrdb -merge $HOME/.Xdefaults
fi

# Programs to start with the session go here, in the background:
#/usr/bin/X11/xterm -geometry 80x24+0+0 &

# The window manager last: the session ends when it exits (Restart ttr
# in the Start menu does not end it: ttr replaces itself in place).
exec /usr/bin/ttr
```

`chmod +x ~/.xsession` is customary (without it, the file is run with
`/bin/sh`). To go back to 4Dwm, remove or rename the file.

ttr does not replace a window manager that is already running. It prints
"another window manager is already running" and exits.

When ttr exits or crashes, your programs keep running. Their windows go
back to the plain root window, and a new ttr picks them up again.
"Restart ttr" in the Start menu restarts ttr in place, keeping every
window. Pressing OK in Settings does the same.

### Command line

| Option | Meaning |
|---|---|
| `-focus click` / `-focus pointer` | focus policy, overriding the settings file |
| `-switch windows` / `-switch stack` | Alt+Tab style |
| `-xrm 'Ttr*name: value'` | set any setting for this run |
| `-display host:n` | the X display to manage |
| `ttr -notify SUMMARY [BODY]` | show a notification in the running ttr, then exit |

## Using it

### Keyboard

| Keys | Action |
|---|---|
| Alt+Tab, Alt+Shift+Tab | switch windows |
| Alt+Esc, Alt+Shift+Esc | circulate the window stack |
| Alt+Space, Shift+Esc | window menu |
| Ctrl+Esc, Windows key | Start menu |
| Super+R | Run: type a command to start (Start > Run...) |
| Alt+F3 / F4 | lower / close the window |
| Alt+F5 | restore (and undock) |
| Alt+F7 / F8 | move / resize with the keyboard |
| Alt+F9 / F10 | minimize / maximize |
| Ctrl+Alt+Left / Right | previous / next desktop |
| Alt+Shift+Left / Right | take the active window to the previous / next desktop |
| Super+1 / 2 / 3 | dock left / center / right (again: restore) |
| Super+Left / Right | dock left / right |
| Super+Up / Down | snap to the top / bottom half |
| Ctrl+Super+Left / Right | move the active window's taskbar button one place |
| Ctrl+Super+Home | move the active window's taskbar button to the start |
| Super+D | show the desktop: minimize all windows; again brings them back |
| Super+M / Super+Shift+M | minimize all windows / bring them back |

The Alt+function keys are mwm's and CDE's. The docking keys use the Windows
(Super) key, which CDE never used, so the two sets do not collide. You can
add keys of your own to start programs in Settings > Start Menu > Edit
Shortcuts....

Text fields in every ttr program, the Motif ones in ttr, ttrcode, ttrv
and ttrp and the input lines of ttrc's and ttre's dialogs, work alike, as
in Windows. A field that opens with text in it, or that you reach with
Tab, has its text selected: typing, Backspace or Delete replaces it.
Home and End, or Left and Right, drop the selection and put the cursor at
the start or the end. A click puts the cursor where you click. Where a
program selects part of the text (Rename in ttrv selects the name without
its extension), that part stays selected.

### Settings

Start > Settings... opens the Settings dialog. Pick a category on the left:

- **Windows:** focus, Alt+Tab style, docked width.
- **Desktops:** the number of virtual desktops.
- **Appearance:** UI scale, scroll bars, and fonts for window titles,
  menus and the taskbar.
- **Colors:** the color theme, with a preview, and your own colors for the
  background, text and window frames.
- **Taskbar:** clock format, how long notifications stay up.
- **Start Menu:** where programs come from, the terminal to use, shortcuts.
- **Startup:** programs to start with ttr, and the startup script.
- **XDG Autostart:** the desktop's autostart entries, off by default.

OK saves the settings and restarts ttr in place.

### Files

ttr keeps its files in `~/.config/ttr/`, or in `$XDG_CONFIG_HOME/ttr/` if
that variable is set:

| File | Contents |
|---|---|
| `settings` | one `name: value` per line; comments start with `#` |
| `shortcuts` | programs for the quick launch bar and keyboard shortcuts |
| `startup` | programs started with ttr |
| `autostart.sh` | a shell script run when ttr starts |
| `themes/` | your own color themes, `<Name>.ad` (see [Colors and themes](#colors-and-themes)) |

All of them are plain text. The Settings dialog keeps comments and lines it
does not know in `settings`. It rewrites `shortcuts` and `startup` when it
saves them, so comments added to those two by hand are lost. The settings
are also X resources (for example `Ttr*focusPolicy: pointer` in
`~/.Xresources`). The command line overrides the settings file, and the
settings file overrides `~/.Xresources`.
[docs/wm-design.md §5.2](docs/wm-design.md) lists every setting.

### Colors and themes

Settings > Colors picks the color theme. The preview shows an inactive
window, the active one and the taskbar, drawn the way ttr draws them. The
themes are:

- **System**, the default: the system's colors. On IRIX that is the color
  scheme chosen in Toolchest > Desktop > Customize > Color Schemes (kept
  in `~/.Sgiresources` as `*scheme:`), or SGI's default (Indigo Magic)
  when none was chosen; any scheme in `/usr/lib/X11/schemes` works. On
  Linux it is Classic, in the `*background` and `*foreground` of your X
  resources (`xrdb`) if you set them. A program started after the scheme
  changes uses the new one, as SGI's own programs do.

  ![ttrv in IRIX's Potrero color scheme](docs/screenshots/ttrv-potrero.png)

- **Classic**, ttr's own: grey widgets, blue active frames.
- **Emerald** (green and blue), **Windows 2000** and **CDE**, also ttr's.
- **The 30 IRIX desktop color schemes**: Gotham, Potrero, Lascaux (SGI's
  default), Base (the Indigo Magic look) and the rest.
- Your own, from `~/.config/ttr/themes/<Name>.ad`.

A theme colors Motif's widgets (buttons, text fields, lists, scroll bars,
toggles), menus, the taskbar, notifications and window frames.

Under **Your colors** you can replace six of the theme's colors with your
own: the background, text, and the active and inactive title bars and
title text. Click a color to open the color picker. It has sliders for
red, green and blue, a field for a hex value such as `#2344d9` (the `#` may
be left out), and a row of basic colors. **Theme** next to a color goes
back to the theme's. Your colors stay when you pick another theme. In the
settings file they are `colorBackground`, `colorForeground`, `colorActive`,
`colorActiveText`, `colorInactive` and `colorInactiveText`.

**Theme files** are X resource files, one color per role. See
[data/schemes/irix/README.md](data/schemes/irix/README.md) for the roles
and [data/schemes/ttr/README.md](data/schemes/ttr/README.md) for ttr's own
format. Copying one of `data/schemes/ttr/*.ad` into `~/.config/ttr/themes`
and changing it is the easiest way to start. On IRIX, ttr uses each
scheme's colors for the system gamma (`gamma` command) when the scheme
has them, as SGI's desktop does.

**mwm's resources.** With the Classic theme, `Mwm*activeBackground`,
`Mwm*activeForeground`, `Mwm*background` and `Mwm*foreground` from
`~/.Xresources` color the window frames, as they would under mwm. A theme
you choose wins over them. A line for every program, such as
`*background: grey`, does not count as one of these.

### Starting programs with ttr

When ttr starts, it starts these, in order:

1. The XDG autostart entries in `~/.config/autostart` and
   `/etc/xdg/autostart`, if turned on in Settings > XDG Autostart. They are
   off by default, because they usually include sound servers and applets
   your setup may already start some other way.
2. The programs on Settings > Startup.
3. `~/.config/ttr/autostart.sh`, run with `sh`. End lines that start
   long-running programs with `&`.

None of these run again when ttr restarts in place.

### The Start menu on IRIX

On IRIX the Start menu is the 4Dwm toolchest, read the way 4Dwm reads it:
`~/.chestrc` if you have one, otherwise `/usr/lib/X11/system.chestrc`;
then the additions in `/usr/lib/X11/app-chests/*.chest`, which installed
software puts there; then your own `~/.auxchestrc`. A menu named again in
a later file adds its entries to the earlier one, so an `.auxchestrc`
with `Menu ToolChest { ... }` adds folders to the top of the menu rather
than replacing it. Entries whose program is not installed (`f.checkexec`)
are left out. A few entries talk to 4Dwm or the IRIX desktop and do
nothing under ttr, such as Restart Window Manager (`tellwm`).

The list of files is Settings > Start Menu > Toolchest files (the
`toolchestFiles` setting): separated by `:`, with `a|b` for "the first
of these that exists" and a directory for the `.chest` files in it.

### The terminal (ttrt)

`ttrt` is ttr's terminal emulator: xterm-compatible, with scrollback that
re-wraps when the window is resized, and fast on an 8-bit Indy display.
It is early work. Unicode text works everywhere: where the X server's
fonts lack a character (IRIX servers have only Latin-1 fonts), ttrt draws
it from the bundled misc-fixed fonts, which cover Latin, Greek, Cyrillic,
Hebrew, Thai, many symbols, and combining accents. Chinese, Japanese and
Korean characters are not in them and show as boxes. Box drawing and
block characters always work; ttrt draws them itself. To make it the terminal
ttr starts, set Settings > Start Menu > Terminal command to `ttrt -e`.

```sh
ttrt                        # your shell, 80x24
ttrt -geometry 120x40 -fn 9x15 -fg wheat -bg '#202020'
ttrt -ls                    # as a login shell
ttrt -e top                 # run a program instead of the shell
```

| Option | Meaning |
|---|---|
| `-geometry COLSxROWS+X+Y` | size in characters and position |
| `-fn FONT` | font (an X font name); default: the best fixed-width font the server has. The bundled Unicode fonts are matched to its character size |
| `-fg COLOR`, `-bg COLOR`, `-cr COLOR` | text, background and cursor colours |
| `-sl LINES` | lines of scrollback (default 2000) |
| `-ls`, `+ls` | start the shell as a login shell, or not |
| `-nomenu` | no menu bar |
| `-vb` | flash the window instead of beeping |
| `-title TEXT` | window title (programs can change it, in UTF-8, and restore it with the xterm title stack) |
| `-renderer NAME` | how text is drawn: `core` (X11 server drawing, the default and fastest on an Indy), `soft` (a TrueColor framebuffer, through MIT-SHM on a local display), `gl` (OpenGL) or `auto` |
| `-dynbg NAME` | an animated background behind the text: `night`, `sunset`, `ocean`, `aurora`, `embers` or `static` (needs OpenGL; `auto` then picks it) |
| `-text sharp\|smooth\|auto` | text drawn with the font's own pixels, or smoothed (antialiased; needs OpenGL; `auto` then picks it), or smooth for scalable fonts of 18 pixels and more |
| `-xrm 'ttrt.NAME: VALUE'` | any setting below, for this window |
| `-e PROGRAM ARGS...` | run a program instead of the shell; must come last |

ttrt has its own settings and does not need ttr: use it under any window
manager, and use any terminal under ttr. Terminal > Settings... (or
Ctrl+right click in the window, which works with the menu bar hidden)
has three pages, as ttr's Settings: Terminal (scrollback, login shell,
menu bar, Backspace key and bell), Appearance (UI scale, font and
drawing) and Colors (the UI theme of the menus, scroll bar and dialogs,
and the text's colors). OK and Apply change the window you opened it from
right away, except scrollback, the login shell, the renderer and the UI
scale, which apply to new windows. They
are saved in `~/.config/ttrt/settings` (or `$XDG_CONFIG_HOME/ttrt/`),
which you can also edit by hand:

```
font: 9x15
foreground: wheat
bell: visual
```

| Setting | Values | Default |
|---|---|---|
| `font` | an X font name | the best fixed-width font the server has |
| `foreground`, `background`, `cursorColor` | X color names or `#rrggbb` | `gray90`, `black`, the text color |
| `saveLines` | lines of scrollback | `2000` |
| `loginShell`, `menuBar` | `true`, `false` | `false`, `true` |
| `boldIsBright` | `true`: bold text in the 8 basic colors uses the bright ones | `true` |
| `backspace` | `del` or `bs`: what Backspace sends | `del` |
| `bell` | `audible`, `visual` (flash), `off` | `audible` |
| `colorScheme` | a text color scheme, shared with ttrcode (see "The code editor"): its text, background, cursor and 16 terminal colors; text, background and cursor colors set apart from their defaults still win | none: xterm's colors |
| `renderer` | `auto`, `core`, `soft`, `gl` (new windows) | `auto`: core, or gl for a background |
| `dynamicBackground` | `night`, `sunset`, `ocean`, `aurora`, `embers`, `static`, or empty | none |
| `textRendering` | `sharp`, `smooth`, `auto` (see below) | `auto` |
| `uiScale` | 100 to 300 (percent): menus, dialogs, scroll bars and the automatic font (see "High-resolution screens") | ttr's |
| `uiTheme` | a UI theme's name, as in ttr and ttrcode: the menus, scroll bar and dialogs | ttr's |

**Smooth text.** With the OpenGL renderer, ttrt can draw text smoothed:
each character's outline comes from the same font drawn four times
larger (scalable fonts: TrueType, Type1) and its edges are antialiased.
At larger sizes this looks much better than the font's own pixels; at
small sizes the font's hinted pixels are sharper, so `auto` smooths
scalable fonts of 18 pixels and more and leaves the rest sharp. `smooth`
also makes the `auto` renderer pick OpenGL. Boards that texture in
software (the Indy) always draw sharp text. Settings > Appearance >
Drawing > Text sets it.

The same names work as X resources of class `TTRt` (`TTRt*saveLines:
5000`). The settings file wins over X resources, and the command line wins
over both. The Settings dialog saves only what you change in it, and
removes a line when you set it back to the default, so your X resources
and command line options stay in charge of the rest. ttrt's menus and dialogs default
to Helvetica and ttr's scroll bars (see "Scroll bars"); X resources such as
`TTRt*XmScrollBar.width` change them.

Keys: Shift+PageUp and Shift+PageDown scroll back and forth, and so does
the mouse wheel (in full-screen programs the wheel sends arrow keys
instead). Typing scrolls back to the bottom. Backspace sends DEL unless
set to BS.

Selecting and pasting works as in xterm:

| Do this | To |
|---|---|
| Drag with button 1 | select text (dragging past the top or bottom scrolls) |
| Double-click, triple-click | select a word, a whole line |
| Click button 3 | extend the selection to there |
| Click button 2, or Shift+Insert | paste the selection (PRIMARY) |
| Ctrl+Shift+C, Edit > Copy | copy the selection to the clipboard |
| Ctrl+Shift+V, Edit > Paste | paste the clipboard |

Selections offer UTF-8 and Latin-1 text, so they paste into IRIX's own
programs (winterm, Motif text fields) and back. When a program in the
terminal uses the mouse itself (vim with `mouse=a`, mc, htop), hold
Shift to select instead. The Edit menu also has Select All; the
Terminal menu has Clear Scrollback and Reset.

Reset puts the terminal itself back in order (colours, modes, character
sets). When typing no longer shows and Ctrl+C does nothing, a program
has left the tty raw, which is a setting of the system's terminal driver,
not of ttrt: use **Reset with Vengeance**. It also puts back the tty
modes the shell started with, and if the shell is waiting at its prompt
it runs ` stty sane` there, because the shell would otherwise restore
its own copy of the broken modes. If you use it while a command runs,
the fix takes when that command ends normally; if you then interrupt it
with Ctrl+C, the shell brings the broken modes back, so use it once
more at the prompt.

ttrt sets `TERM` to `xterm-ttrt` when its terminfo entry is installed.
The name starts with `xterm-`, as kitty's and Ghostty's do, because shell
startup files and programs such as mc only set the window title (and
often mouse and colours) for names they know; an entry installed by an
older ttrt is called only `ttrt` and is used until it is replaced. `make
install` compiles `data/ttrt.ti` with `tic` into the system's terminfo
directory, where every user's programs find it (`/usr/share/lib/terminfo`
on IRIX, `/usr/share/terminfo` on Linux). Without root, one user can
install it with `tic -o ~/.terminfo data/ttrt.ti` (ncurses) or
`TERMINFO=$HOME/.terminfo tic data/ttrt.ti` (IRIX, where ttrt then sets
`TERMINFO` for its shell, since IRIX's curses does not look in
`~/.terminfo` by itself).
Otherwise it uses the best entry the system has: `xterm-256color` on
Linux, `xterm` on IRIX 6.5, whose old entry knows only 8 colours.
Either way it sets `TERM_PROGRAM=ttrt`.

**Images.** ttrt shows sixel graphics, as xterm and a VT340 do, and
images sent with kitty's graphics protocol. For sixels try `img2sixel`
(libsixel), `chafa -f sixel` or ImageMagick's `convert picture.png
sixel:-`; for kitty's, `kitten icat picture.png` or `chafa -f kitty`.
ttrc's viewer uses kitty's protocol in ttrt by itself. An image scrolls
with the text and into the scrollback, and text written over it
replaces it (in kitty itself images lie over the text). It is drawn
with every renderer; on an 8-bit display it is dithered to 216 colours.
Programs can ask for the cell size in pixels (`CSI 16 t`, and the pty's
size reports it); sixel modes 80 (display mode) and 8452 (cursor right
of the image) are there. Of kitty's protocol, ttrt has direct
transmission of RGB, RGBA and PNG (also zlib-compressed), placements
with a source rectangle and a box of cells, and deletion; not file or
shared-memory transmission (programs then fall back to direct),
z-index, animation or Unicode placeholders. Images are kept in memory
up to 256 MB (32 MB on IRIX); past that the oldest ones disappear.

**Keyboard.** Programs that ask for kitty's keyboard protocol (level 1,
"disambiguate escape codes") can tell keys apart that xterm's encoding
merges: Shift+Enter and Ctrl+Enter from Enter, Ctrl+I from Tab, Escape
from the start of a sequence, and Ctrl or Alt with any key. Programs
that don't ask get the usual xterm bytes. The protocol's other levels
(key releases, alternate keys, reporting every key) are not there yet.
Programs that use xterm's modifyOtherKeys instead, such as Vim and
Emacs, get that too (modes 1 and 2).

Programs in ttrt get Alt+letter and F10: the menu bar has no keyboard
shortcuts of its own, so file managers and editors that use those keys
work as they do in xterm. Open the menus with the mouse.

### The file manager (ttrc)

`ttrc`, To The Roots Commander, is a file manager with two panels, a
command line and a function key bar, in the line of Norton Commander and
Midnight Commander. It runs in any terminal: ttrt, xterm, the Linux
console, winterm and xwsh on IRIX, a vt100 on a serial line. It does not
need ttr or X. Its design is in [ttrc/DESIGN.md](ttrc/DESIGN.md).

```sh
ttrc                        # this directory, the other panel where it was
ttrc ~/src                  # ~/src, the other panel where it was
ttrc ~/src /usr/share       # left and right panel
```

As in Midnight Commander, the panel that had the cursor when you quit has
it again and opens in the current directory (or the one you give); the
other panel opens where it was. Options > Configuration > Remember the
other panel's directory turns that off: both panels then open here.

To get `tc`, which starts ttrc and leaves your shell in the directory you
were in when you quit it, add this to your shell's startup file:

```sh
. /usr/share/ttrc/tc.sh             # sh, ksh, bash, zsh (~/.profile, ~/.bashrc)
source /usr/share/ttrc/tc.csh       # csh, tcsh (~/.cshrc)
```

On Linux the function hides iproute2's `/sbin/tc` in your interactive
shell; call that one by its full path.

**The shell.** The command line under the panels runs commands in your
own shell (`$SHELL`), which ttrc starts once and keeps: its aliases,
variables and history stay. ttrc changes nothing in the shell (no prompt
or rc file tricks), so any shell works, including IRIX's sh, ksh, csh and
tcsh. It knows when a command has finished and which directory the shell
is in by asking the system, not the shell. After a command, the panels
come back; Ctrl+O switches between the panels and the shell at any time,
also while a program such as vi runs in it. If you `cd` in the shell, the
panel follows; if you move the panel elsewhere, ttrc sends the shell a
`cd` before your next command (you will see it in the shell's history).

**The window title** shows the active panel's directory as mc does,
`ttrc [user@host]:/usr/share`, in terminals that have a title: xterm and
compatible ones (ttrt among them) and IRIX's xwsh and winterm. When ttrc
exits, an xterm-like terminal gets back the title it had; xwsh keeps
ttrc's until something else sets one.

**The screen when ttrc (or ttre) exits.** A terminal with an alternate
screen (xterm, ttrt and most others) shows again what was there before:
your commands and their output. xwsh, winterm and the Linux console have
none, so nothing can bring the old screen back; there ttrc and ttre
scroll it up into the terminal's history when they start, instead of
clearing it, and leave a clear screen with the prompt at the top when they
exit. Scroll back to see what came before.

**Archives** open like directories: Enter on a `.tar`, `.tar.gz`,
`.tgz`, `.tar.bz2`, `.tar.Z`, `.zip` or `.jar` file goes into it, and a
single `.gz`, `.bz2` or `.Z` file shows the file it holds. The panel's
title uses Midnight Commander's notation, `file.tar.gz/utar://dir`, and
`cd` on the command line accepts it. Archives are read-only: copy files
out of them with F5, view them with F3.

A plain `.tar` or `.zip` is read where it is. Compressed archives are
unpacked when you enter them, into memory up to 8 MB and beyond that into
a temporary file in `$TMPDIR` (or `/tmp`), which is deleted as soon as it
is created, so nothing is left behind even if ttrc is killed. A progress
dialog shows while this takes time; Esc stops it. ttrc checks that
`$TMPDIR` has room first (gzip records the unpacked size; bzip2 and
compress do not, so for those it checks as it goes) and keeps 64 MB, or a
twentieth of a small file system, free. If there is not room, set
`TMPDIR` to a bigger place. When F3 or F4 run your own pager or editor on
a file in an archive, the copy they get is in `$TMPDIR/ttrc.<pid>`,
which ttrc removes when it quits.

**Viewer and editor.** F3 shows a file in ttrc's viewer (text, wrapped
or not, or hex; F7 or `/` searches for text or, with Hex bytes chosen,
for bytes such as `de ad be ef`; `n` finds the next; F5 or `g` goes to a
line, or in hex to a file offset such as `0x1f40`, `1f40h` or `8000`;
`q` quits); it also reads files inside archives. Its top line shows the
file's full path, shortened from the left when it does not fit.

Images (PNG, JPEG, GIF, TIFF, BMP, PNM, SGI `.rgb`, XPM, IFF ILBM and PCX)
show as pictures,
fitted to the screen: through kitty's graphics protocol in kitty,
ghostty and ttrt, iTerm2's in iTerm2 and WezTerm, sixels in foot, mlterm, konsole
and Windows Terminal, and in half blocks (two coloured pixels a cell)
everywhere else, including inside tmux. F4 or `h` shows the bytes and F6
or `i` the picture again. Options > Appearance > "Images in the viewer"
picks the way, or Off to open them as bytes (F6 still shows the
picture, in the way the terminal supports); ttrc's settings call it
`viewerImages` (`auto`, `blocks`, `kitty`, `sixel`, `iterm`, `off`).

F4 edits the file in ttre, ttr's editor
(see "The editor (ttre)" below), and Shift+F4 asks for the name of a new
file to edit. A file in an archive is edited as a temporary copy. Options
> Configuration switches F3 and F4 to your `$PAGER` and `$EDITOR` (or
`$VISUAL`, or `vi`) instead.

| Key | Does |
|---|---|
| Up, Down, PgUp, PgDn, Home, End | move in the panel |
| Left, Right | move between columns in the brief listing |
| Enter | open the directory or archive under the cursor (`..` goes up), run a program, or open a file with its association |
| Ctrl+PgUp, Ctrl+PgDn | go up, go into |
| Tab | switch panels |
| Insert, Ctrl+T | mark a file and move down |
| `+`, `-`, `*` | mark files matching a pattern, unmark them, invert the marks (on an empty command line) |
| F1 | help |
| F2 | the user menu |
| F3, F4 | view, edit (Shift+F4: a new file) |
| F5, F6 | copy, rename or move (the marked files or the one under the cursor) |
| F7, F8 | make a directory, delete |
| F9 | the menu bar |
| F10, Esc then 0 | quit (after asking; Options > Configuration can turn the question off) |
| Ctrl+X then c, o, s, d | chmod, chown, symbolic link, compare the panels' directories |
| Ctrl+\ | the directory hotlist |
| Alt+? | find file |
| Alt+T | full or brief listing |
| Alt+. | show or hide files starting with a dot |
| Alt+O | show the directory under the cursor in the other panel (on a file or `..`: this panel's parent) |
| Ctrl+F3, F4, F5, F6 | sort by name, extension, time, size (again: reverse) |
| Ctrl+S, Alt+S | search by typing the start of a name |
| Alt+letter | jump to the next name starting with it |
| Ctrl+O | show the shell; again: back to the panels |
| Alt+Enter | put the file name on the command line |
| Ctrl+A, Alt+A | put the panel's directory on the command line (Alt+A as in mc; Options > Configuration or the setting `altADirectory: false` turns it off, and Alt+A then searches for A like the other letters) |
| Alt+P, Alt+N | previous and next command |
| Ctrl+Up, Ctrl+Down | make the panels shorter or taller, to see the shell's output |
| Ctrl+U | swap the panels |
| Ctrl+R | read the directory again |
| Ctrl+L | redraw the screen |
| Ctrl+Z | suspend to the shell (`fg` comes back) |

Typing goes to the command line under the panels; `cd DIR` there changes
the panel's directory, and the shell follows the active panel wherever it
goes, so the prompt there shows its directory. Esc then a digit works as the function key of that
number on terminals without them. The mouse selects files (double-click
opens), scrolls, opens menus and presses buttons. Copies, moves and
deletes show their progress and can be stopped with Esc (after a
delete the cursor moves to the next file still there, or to the one before when the
deleted files were the last); when a file
exists, ttrc asks whether to overwrite it, all of them, none, or only
older ones.

**Find file** (Alt+?) searches below a directory for names matching a
pattern, optionally containing some text, and lists what it finds while
it searches. In the list, Enter (Go to) changes the panel to the file's
directory with the cursor on it, F3 views the file and comes back to the
list, and F4 goes to the file and edits it. Panelize puts the whole list
into the active panel, as if the files were one directory (the title
says "Found in ..."): view, edit, copy, move and delete work on them as
usual, Ctrl+R looks at them again, and `..` goes back to the directory
the search started in. When the search was for text, F3 and F4 on a
found file, from the list or the panel, open it at the first match, and
searching again (`n` in the viewer, Shift+F7 in ttre) goes on with that
text.

ttrc uses what the terminal offers: true colour and Unicode lines in ttrt
and modern Linux terminals, 256 or 8 colours elsewhere, ASCII frames
where the terminal has no line drawing (xwsh and winterm on a stock
IRIX), and bold and reverse on a vt100. It reads terminfo itself, with no
curses library. Options > Appearance picks the theme (classic, midnight,
dark, mono) and can override what the terminal is taken to be.

Options > Appearance > Show also hides the menu bar and the function key
bar (settings `menuBar` and `keyBar`, `true` or `false`), and the panels
get their rows. The keys still work: F9 shows the menu bar over the top
of the panels while a menu is open.

ttrc keeps its files in `~/.config/ttrc/` (or `$XDG_CONFIG_HOME/ttrc/`):

| File | Contents |
|---|---|
| `settings` | Options > Configuration and Appearance, and where the panels were |
| `hotlist` | the directory hotlist, one directory per line |
| `menu` | the F2 user menu (below) |
| `assoc` | what Enter does with files (below) |

The user menu has an entry per line, a key and a title, with the
commands under it, indented. Without a `menu` file ttrc offers a few
examples:

```
t Pack the marked files into archive.tar
    tar cf archive.tar %s
c Compare the current file with the other panel's
    diff %f %F | more
```

`assoc` has lines of patterns and a command:

```
*.tar.gz *.tgz: tar tzvf %f | more
*.html: lynx %f
*.c *.h: vi %f
```

In both, `%f` is the file under the cursor, `%F` the other panel's, `%d`
and `%D` the panels' directories, `%s` the marked files (or the one under
the cursor) and `%t` only the marked ones, all quoted for your shell;
`%%` is a percent sign.

### The editor (ttre)

ttre edits one file in a terminal, with the editing, syntax colors and
options of ttrcode's editor and the keys of mc's. ttrc's F4 runs it,
and you can make it your `$EDITOR`:

```sh
ttre notes.txt
ttre +120 src/main.c        # at line 120
ttre -s needle src/main.c   # at the first "needle" (case matters)
export EDITOR=ttre VISUAL=ttre
```

| Key | Does |
|---|---|
| F2, Shift+F2 (Ctrl+S) | save, save under another name |
| F3 | start a block; F3 again marks it (Shift+arrows select too); it stays put while you move |
| F5, F6, F8 | copy the block to the cursor, move it there, delete it |
| Tab, Shift+Tab | indent; with a block or selected lines, indent or outdent them |
| F7, Shift+F7, F4 | search (Match case, Whole words, Backwards), search again, replace all |
| Alt+L (Ctrl+L) | go to a line |
| Ctrl+U (Ctrl+Z), Alt+R | undo, redo |
| Ctrl+Y | delete the line |
| Ctrl+arrows, Home, End | word left or right; Home goes to the first non-blank, then column 0 |
| Ctrl+Insert, Shift+Delete, Shift+Insert | copy, cut, paste |
| Insert | overwrite on or off: typing replaces the characters under the cursor; OVR in the status line, and the cursor changes shape |
| F9 | the menu: File, Edit, Search, Options |
| F1 | the keys |
| F10, Esc | quit (asks about unsaved changes) |

The mouse places the cursor, selects by dragging, selects a word with a
double click, and scrolls with the wheel. Undoing back to the saved text
counts as unchanged. A file with a UTF-8 byte order mark, or in UTF-16
(with its mark), is edited as UTF-8 and saved as it was.

F9 > Options > Editor sets:
- the tab width, how far Tab indents, and whether it inserts spaces;
- whether Enter keeps the indentation;
- line numbers, the current line, and visible spaces and tabs;
- the column marker (80; 0 for none);
- the cursor's shape, blinking and color;
- the colors: ttrc's themes for the bars and dialogs, and the text
  either in the theme's colors or in one of the color schemes ttrcode
  and ttrt use.

They are saved in `~/.config/ttre/settings` (or
`$XDG_CONFIG_HOME/ttre/`). C, C++, Python, shell scripts and makefiles get
syntax colors, as in ttrcode.

### The notepad (ttrn)

ttrn is a notepad for the desktop: a text file in a window with a menu
bar and a status line, edited with ttrcode's editor (the same keys,
mouse, syntax colors and fonts) and nothing more. It is a program of its
own, so ttre stays your terminal `$EDITOR`.

```sh
ttrn notes.txt
ttrn +120 src/main.c        # at line 120
ttrn a.txt b.txt            # in two tabs
ttrn                        # the files open when you last quit
ttrn -new                   # an empty "Untitled"
```

A file that does not exist yet is made when you save it. New and Open
work in the file you see, as in Notepad. To keep more files open, use
File > New Tab, File > Open in New Tab, or name several files on the
command line: the tabs appear under the menu bar, and go away again when
only one file is left. Opening a file that is open already shows its tab.
A tab's x button, or a middle click on the tab, closes it; closing the
last one leaves an empty "Untitled". Drag a tab to move it among the
others. File > New Window (Ctrl+Shift+N) opens another ttrn, empty.

Started without a file, ttrn reopens the files that were open when it
last quit, each at its line, with the same tab in front (Options >
Settings > Editor turns this off). Untitled text is not kept, and with
several windows the last one to quit wins.

| Key | Does |
|---|---|
| Ctrl+N, Ctrl+T, Ctrl+Shift+N | a new file here, in a new tab, in a new window |
| Ctrl+O, Ctrl+Shift+O | open here, open in a new tab |
| Ctrl+S, Ctrl+Shift+S | save, save under another name |
| Ctrl+W, Ctrl+F4 | close the tab (asks about unsaved changes) |
| Ctrl+Tab, Ctrl+Shift+Tab | the next tab, the previous one |
| Alt+1 to Alt+8, Alt+9 | that tab, the last tab |
| Ctrl+Q | quit (asks about each file with unsaved changes) |
| Ctrl+Z, Ctrl+Y | undo, redo |
| Ctrl+X, Ctrl+C, Ctrl+V, Ctrl+A | cut, copy, paste, select all |
| Ctrl+F, F3, Shift+F3 | find (Match case, Whole words), find the next, the previous |
| Ctrl+H | replace |
| Ctrl+G | go to a line |
| F5 | insert the time and date |

The rest of the editing keys are ttrcode's. Saving over a file another
program changed since ttrn read it asks first, and when the file changes
on disk while you are elsewhere, ttrn offers to reload it when you come
back to its window or its tab (File > Reload does it by hand). The status line shows the cursor's line and
column, the language, the encoding and the line endings, and OVR while
Insert has typing overwrite the text; View turns it
off, and turns on line numbers, syntax colors and visible spaces and
tabs.

Options > Settings has two pages:
- **Editor**: the tab width, how far Tab indents and whether it inserts
  spaces, whether Enter keeps the indentation, line numbers, the current
  line, visible spaces and tabs, syntax colors, the column marker, and
  whether ttrn started without a file reopens last time's files;
- **Appearance**: the UI scale (menus, dialogs, scroll bars and the
  automatic font; ttr's unless you pick one, from the next start), the
  font and its rendering, the text color scheme (ttrcode's and ttrt's)
  and the UI theme.

They are saved in `~/.config/ttrn/settings` (or `$XDG_CONFIG_HOME/ttrn/`),
lines of X resources of class `TTRn`, with the window's size in
characters (`windowSize: 90x32`) as you left it. The open files are
kept in `session` next to it.

### The code editor (ttrcode)

ttrcode is a code editor for X in the manner of Visual Studio 6.0: it
starts at once, never makes you wait while typing, and every key always
does the same thing. Its text is drawn by ttrt's renderer, its editing is
the same core (te) as ttrc's editor, and its terminal pane is a ttrt
terminal.

```sh
ttrcode                     # the current directory as the workspace
ttrcode ~/src/project main.c util.c
ttrcode -fn 9x15 file.txt
ttrcode -renderer gl -dynbg night    # OpenGL, stars behind the terminal pane
```

The window has the workspace tree on the left (Enter or a double click
opens a directory or a file), tabs over the editor, a terminal running
your shell in the workspace below, and the line, column and line ends in
the status bar. The editor takes all the room the side panes leave.

The tool panes (Workspace, Terminal, Find Results, and the debugger's
Program, Watch, Variables, Registers, Memory, Call Stack and Threads) sit
in three areas around the editor: left,
bottom and right. An area holds groups of tabs, one over another at the
sides and side by side at the bottom. Right-click a pane's tab to move it
to another area, into one of the groups there or a new one of its own,
or to close it; the View menu and the keys below open a pane again where
it was. Drag the dividers to resize areas and groups. ttrcode remembers
the layout. A tab's x button (or a middle click on the tab) closes the file. File >
Open Workspace... switches the tree to another directory (the box opens in
the current workspace: OK keeps it, a directory in the list goes there);
open files stay open, and the terminal's shell changes to the new
directory too if it is at its prompt, not when a command is running. Names
starting with a dot and build output directories (`build`, `build-*`)
are not shown in the tree.

| Key | Does |
|---|---|
| arrows, Home, End, PgUp, PgDn | move (Shift selects); Home goes to the first non-blank, then column 0 |
| Ctrl+Left, Ctrl+Right | a word left or right |
| Ctrl+Home, Ctrl+End | start, end of the file |
| Ctrl+Up, Ctrl+Down | scroll without moving the caret |
| Tab, Shift+Tab | indent; with lines selected, indent or outdent them |
| Ctrl+Z, Ctrl+Y | undo, redo (also Alt+Backspace and Ctrl+Shift+Z) |
| Ctrl+X, Ctrl+C, Ctrl+V | cut, copy, paste (also Shift+Del, Ctrl+Ins, Shift+Ins) |
| Insert | overwrite on or off: typing replaces the text under the caret (a block caret, OVR in the status bar) |
| Ctrl+A | select all |
| Ctrl+L, Ctrl+Shift+L | cut the line, delete the line |
| Ctrl+Backspace, Ctrl+Del | delete a word left, right |
| Ctrl+F, F3, Shift+F3 | find, find next, find previous (Match case, Whole words) |
| Ctrl+H | replace |
| Ctrl+Shift+F, Ctrl+Shift+H | find, replace in all the workspace's files |
| F7, Ctrl+Break | build, stop the build |
| F4, Shift+F4 | the next, previous build error or warning, or Find in Files result (whichever list was used last) |
| Ctrl+G | go to line |
| Ctrl+N, Ctrl+O, Ctrl+S | new, open, save |
| Ctrl+W, Ctrl+F4 | close the file (asks about unsaved changes) |
| Ctrl+Tab, Ctrl+Shift+Tab | next, previous file |
| Alt+0, Alt+2 | show or hide the workspace, the bottom area |
| Alt+3, Alt+4, Alt+5, Alt+6, Alt+7, Alt+8 | Watch, Variables, Registers, Memory, Call Stack, Disassembly (VC6's keys) |
| Ctrl+` | to the terminal and back |
| Ctrl+Shift+A | the Agent pane (Enter sends, Shift+Enter a new line, Up for earlier requests, Esc stops the agent) |
| F8, Shift+F8 | the next, previous change the agent made |
| Ctrl+Shift+Enter, Ctrl+Shift+Backspace | accept, revert the agent's change at the caret |
| Shift+Alt+Enter | full screen with only the text (again, Esc or F11 to come back); on window managers without full-screen support, such as 4Dwm and mwm, the window drops its frame and covers the screen |
| F5, Shift+F5, Ctrl+Shift+F5 | debug: go or continue, stop, restart |
| F9 | set or clear a breakpoint on the caret's line |
| Shift+F9 | QuickWatch: the selection or the word at the caret |
| F10, F11, Shift+F11, Ctrl+F10 | step over, step into, step out, run to the caret |

With the mouse: click to place the caret, drag to select (past the edge
scrolls), double-click selects a word, triple-click or a click in the line
numbers selects the line, Shift+click extends, the middle button pastes
the X selection, and the wheel scrolls.

In the terminal pane every key goes to the shell except Shift+Alt+Enter,
Alt+0, Alt+2 to Alt+8, Ctrl+` and Ctrl+Tab; the menus' Alt+letter keys are off while it
has the focus. When the shell ends, Enter starts a new one.

Files are saved through a new file that replaces the old one, so a full
disk never leaves half a file; the file's permissions are kept, and a
symbolic link is written through. Files with CRLF line ends stay that
way, and so do files with a UTF-8 byte order mark and UTF-16 files (with
their mark), which are edited as UTF-8; the status bar names such an
encoding. When a file changes on disk and has no unsaved changes, ttrcode
reloads it when its window gets the focus again.

**Syntax colors** for C, C++, Python, shell scripts and makefiles, chosen
by the file's name (`.c`, `.cpp`, `.h`, `.py`, `.sh`, `Makefile`, ...) or
its `#!` line; the status bar shows the language. The colors come from the
color scheme (`comment`, `keyword`, `string`, `number`, `preprocessor`).

**Colors.** Tools > Settings > Colors > Color scheme colors the editor
and the terminal pane:
Light (the default, black on white) and Dark are built in, and Amber,
Classic Blue, Green Screen, Solarized Light and Solarized Dark come in
`share/ttr/schemes/text`. ttrt can use the same schemes. To make your
own, put a file such as `~/.config/ttr/schemes/Mine.scheme` there with
`key: #rrggbb` lines; the keys are listed in
[data/schemes/text/README.md](data/schemes/text/README.md), and anything
left out is derived. UI theme, on the same page, colors the menus, panes
and dialogs
with ttr's themes and the 30 IRIX color schemes, at once and without a
restart. Its default, "Same as ttr", follows the theme chosen in ttr's
Settings; any other choice is ttrcode's own.

**Debugging.** Debug > Settings names the program to debug, its
arguments and its working directory (the workspace if empty); a relative
program is in the workspace. F9 puts a breakpoint (a red dot in the
margin) on the caret's line; F5 starts the program, which then runs in
the Program pane with its own terminal, and stops at a breakpoint with a
yellow arrow on its line. F10, F11 and Shift+F11 step over, into and out
of functions, Ctrl+F10 runs to the caret, F5 continues, Debug > Break
stops a running program and Shift+F5 ends debugging. F10 or F11 before
the program has started runs it to the start of `main`. While debugging,
the window switches to its debugging layout, with Visual C++ 6's windows:

- **Variables** (Alt+4): the variables of a frame, chosen in Context:
  Auto shows those the current line and the one before use, Locals all
  in scope.
- **Watch** (Alt+3): expressions. Type on the empty last row to add one,
  on a watch (or F2) to change it, Delete removes it. They are C
  expressions: `p->next->name`, `arr[i] * 2`, `*(ip + 3)`, `(char)c`,
  `sizeof(Point)`, registers as `$sp` or `@rip`; `x,x` shows a value in
  hex and `p,10` what p points to as 10 elements.
- In both, structs, arrays and pointers open as trees (click the `+`, or
  Right and Left), and what is open stays open from step to step. Values
  that changed since the last stop are red.
- **Memory** (Alt+6): type an address or an expression (`&g_pt`, `p`)
  and Enter; Format shows bytes with their characters, shorts, longs,
  quads, ASCII or floats. Up, Down, Page Up and Page Down move through
  memory, and bytes that changed are red.
- **Registers** (Alt+5), with those that changed in red.
- **Call Stack** (Alt+7): double-click a frame to show its line, with a
  green arrow, and its variables.
- **Disassembly** (Alt+8): the machine code of the frame's function,
  each source line followed by its instructions, with the yellow arrow
  at the current instruction, a green one where a caller's call returns,
  and red dots at breakpoints. Calls and jumps name what they go to
  (`call square (0x401136)`, `call printf@plt (0x401030)`); on IRIX the
  loads of what `jalr` calls say what it is (`; printf (0x...)`). With
  it focused F11 and F10 step one instruction (F10 over calls), Ctrl+F10
  runs to the selected instruction and F9 sets or clears a breakpoint on
  it; Enter or a double click shows its source line. A stop where there
  is no source (a crash in a library) opens it. x86-64 is shown in
  Intel syntax, MIPS as IRIX's `dis` shows it.
- **Threads**: every thread of the program and where it is; the current
  one has the yellow arrow. Double-click one to switch to it: its call
  stack, variables and registers, and the steps (F10, F11) step it.
  All threads stop when one does, and run again together; a step runs
  only the current one. The status bar says which thread stopped.
- **QuickWatch** (Shift+F9): one expression in a dialog, as a tree; Add
  Watch moves it to Watch.
- **DataTips**: rest the mouse on a variable in the editor and its value
  shows in a small yellow box (`count = 42`), for the frame shown; over
  a member it is the whole expression (`p->next->val`), over a selection
  the selection.

Debug > Breakpoints lists every breakpoint. "Break at" adds one on a
line (`watch.c:24`) or a function (`main`), and "Break when this
expression changes" adds a data breakpoint: the program stops when the
value of a variable, a member or an element (`g_count`, `p->len`,
`arr[3]`) changes, and the status bar says from what to what. Writing
the same value again does not stop it. A data breakpoint on a local
variable lasts until its function returns. Remove, Remove All, and Go
To Code (or a double click) work on the selected one. Linux watches up
to 32 bytes at once, in at most four aligned pieces (the processor's
debug registers); IRIX has no such limit, but the program runs slower
while a variable is watched.

Debug > Attach to Process lists your processes (the newest last):
Attach, or a double-click, stops the chosen one with all its threads and
shows where it is, with the breakpoints set. Shift+F5 then lets it go on
(it is detached, not killed). Restart starts Debug > Settings' program
instead.

C++ functions show as the source names them (`geo::Rect::area() const`,
`Counter::operator+=(int)`), and breakpoints take those names: Break at
`geo::Rect::area`, `geo::scale(int, int)` for one overload, `twice` or
`twice<int>`, or just `area`. Both compilers' names are read: GCC's and
Clang's on Linux, MIPSpro's on IRIX.

Debug > Open Core File shows a program that crashed, from its core
file: where it stopped, its call stack, variables, memory and registers.
It does not run: F5 and the steps say so, and Shift+F5 closes it. On
Linux the core file names its program; for an IRIX core file, Debug >
Settings names it. (Linux writes core files when `ulimit -c` allows
them, and where `/proc/sys/kernel/core_pattern` says.)

Breakpoints, data breakpoints and Watch's expressions are kept in the
settings (`debugBreakpoints`, `debugDataBreakpoints`, `debugWatch`),
and the debugging layout separately from the other (`debugLayout`). The
debugger is td, shared with ttrdb (`td/DESIGN.md`).

**Find and replace in files.** Search > Find in Files (Ctrl+Shift+F)
searches every text file of the workspace, or of another folder, for a
text, with Match case, Whole words and file types such as `*.c *.h`.
Hidden files, build directories, binary files and files over 16 MB are
left out. The matches fill the Find Results pane as
`file(line): text`; Enter or a double click opens one with the match
selected, and F4 and Shift+F4 step through them. Replace in Files
(Ctrl+Shift+H) shows how many matches it will replace in how many files
and asks first. Open files are changed in the editor, unsaved changes
included, and Ctrl+Z takes it back. Other files are saved at once,
through a new file that replaces the old one.

**Building.** Build > Build (F7) saves the open files and runs the
build command (`make` unless Settings > Build says otherwise) in the
workspace, through `/bin/sh`, with its output in the Build pane. Lines
that name a place in a file are links: GCC's and Clang's
`file:line:col: error: ...`, MIPSpro's `File = file, Line = n`, a
linker's `file:line:`, and Python's `File "file", line n`, with make's
"Entering directory" followed for paths in other directories. F4 and
Shift+F4 go to the next and previous error or warning (Enter or a double
click on a line goes to that one), with the message in the status bar;
the status bar also gives the result, such as "Build failed (exit status
2): 1 error, 1 warning". Build > Stop Build (Ctrl+Break) stops the build
and everything it started.

**The agent.** View > Agent (Ctrl+Shift+A) opens a conversation with
ttra (see "The agent (ttra)" below) in a pane on the right: type a
request at the `>` under the conversation and press Enter (Shift+Enter
starts a new line; Up and Down bring back earlier requests). The file in
front goes with it, as the one the request is about, and so does its
selection, if it has one (the pane says which lines). The agent starts
the first time, in the workspace, and the pane shows its answer, every
file it reads and every command it runs, and the lines an edit changes
(`-` before, `+` after). Before an edit or a command it asks, over the
`>` line, with numbered answers (this once, from now on, or no): press
the number in the pane. It does not ask when the drop-down says
Automatic; Read only lets it change nothing. Esc in the pane, the Stop
button or Tools > Stop the Agent ends the turn, a running command
included; New (or Tools > New Agent Conversation) starts over.

The conversation and the request you type are one text grid, drawn as
a terminal is, in the Terminal pane's fixed-width font and colours, as
ttra draws it in a terminal: the files it reads and the
commands it runs on lines of their own (`*`, coloured by kind), an
edit's lines in red and green, what fails in red, code in the answer in
a colour of its own, `**bold**` in bold, and the model's thinking, for
models that send it, dimmed and in italics. Lines wrap at the pane's width
and wrap again when it changes. Select with the mouse to copy (Ctrl+C
or Ctrl+Shift+C copies to the clipboard), scroll with the wheel or
Shift+PgUp. In the request, Left and Right move by characters (Ctrl: by
words), Home and End to the ends of the line (Ctrl: of the request),
Ctrl+Backspace or Ctrl+W deletes a word, Ctrl+U and Ctrl+K the line
before and after the caret; Ctrl+V, Ctrl+Shift+V, Shift+Insert and the
middle button paste into it. The request stays when the pane is closed.

The agent sees the files as the editor has them: an open file's text,
saved or not. An edit changes the file in the editor as one step, which
Ctrl+Z takes back, and saves it, so that the commands the agent runs
next build what it wrote; a file that was not open opens in a tab of its
own behind the one in front.

**Reviewing the agent's changes.** The lines the agent changed are
marked at the right edge of the line numbers until you accept or revert
them: green for lines it added, blue for lines it changed, red where it
took lines out. F8 and Shift+F8 go to the next and the previous change,
in every open file. Ctrl+Shift+Enter accepts the change at the caret (it
stays and is no longer marked); Ctrl+Shift+Backspace reverts it (the
lines from before come back, as one step Ctrl+Z takes back; a file that
had no unsaved changes is saved again). Tools has the same, and Accept
All Changes and Revert All Changes; the Agent pane says how many changes
there are and has Next, Accept All and Revert All buttons. What you type
yourself is never taken for the agent's, except inside a marked change,
where it becomes part of it. Undoing the agent's edit takes its marks
away with it.

Commands run in the Agent Commands pane, a terminal of their own beside
the Terminal pane: you see them as they run and can type into one that
asks for input. Pagers are turned off there (`PAGER=cat`).

The agent can also build: its `build` tool is your F7, in the Build
pane, with the same command and settings, and it gets back the errors
and warnings the Build pane finds. So it can change the code, build,
read the errors and go on until the build is clean. In Ask mode it asks
before each build until you answer "Always allow"; Stop stops the build
as well.

It can debug too. Its `debug` tool runs the program of Debug > Settings
as your F5, F10, F11 and Shift+F11 do, in the same windows (the yellow
arrow, Call Stack, Variables), and gets back why it stopped, the call
stack, the variables of the frame shown and what the program printed.
It can add breakpoints of its own (by file and line, or a function) for
that run; they are not added to yours, which apply as well. If it names
a program and arguments, they become Debug > Settings'. A run that has
not stopped after 20 seconds (or the timeout it asks for) is
interrupted, and Stop interrupts it too. Its `debug_eval` tool reads an
expression at the stop, as QuickWatch does, and never asks. The Agent
pane, if it is open, stays open in the debugging layout.

ttrcode runs the `ttra` installed beside it (or the one in `PATH`), and
tells it the model server and the model of Settings > Agent; left empty,
ttra's own settings (`~/.config/ttra/settings`) apply.

**Settings.** Tools > Settings... has five pages, as ttr's and ttrt's
Settings:
- Editor: the tab width, how far Tab indents, and whether it inserts
  spaces; whether Enter keeps the indentation of the line above; whether
  to show line numbers, the current line, and spaces and tabs (as `·` and
  `»`); a column marker line (column 80 unless you change it; 0 for
  none); the cursor's shape (bar, block or underline), its blinking and
  its color.
- Appearance: the UI scale (see "High-resolution screens"; it takes
  effect at the next start); the editor's font and the terminal pane's
  (the same as the editor's unless you choose another), and for each
  whether text is sharp or smooth (as ttrt's: smooth needs OpenGL); the
  renderer for the editor and the terminal pane (Automatic, Core X11,
  Software or OpenGL, as ttrt's; it takes effect at the next start).
- Colors: the color scheme and the UI theme (see "Colors" above).
- Build: the build command, the directory it runs in (empty: the
  workspace), and whether F7 saves the open files first.
- Agent: the ttra program, the model server and the model to give it,
  and the mode a conversation starts in. A change to the program, the
  server or the model ends the running agent, and the next prompt
  starts a new conversation with the new settings; the mode applies
  from the next conversation. Follow the agent: the editor shows each file the agent
  reads or changes, at the line it is at (off unless you turn it on).

**Settings** are saved in `~/.config/ttrcode/settings` (or
`$XDG_CONFIG_HOME/ttrcode/`) as you change them in Tools > Settings, the
View menu or by dragging a divider. The same names work as X resources (`TTRcode*tabWidth: 4`), and
the file wins over them:

| Setting | Values | Default |
|---|---|---|
| `colorScheme` | a scheme's name | `Light` |
| `uiTheme` | a theme's name; left out: the same as ttr | |
| `uiScale` | 100 to 300 (percent): menus, dialogs, panes and the automatic fonts | ttr's |
| `font` | an X font name | the best fixed-width font the server has |
| `terminalFont` | the terminal pane's font; left out: the editor's | |
| `renderer` | `auto`, `core`, `soft`, `gl`; `auto` uses OpenGL when the text is smooth or the terminal has an animated background, else core (`-renderer` sets it for one run) | `auto` |
| `textRendering`, `terminalTextRendering` | the editor's and the terminal's text: `sharp`, `smooth`, `auto`, as ttrt's (`-text` sets the editor's) | `auto` |
| `tabWidth` | columns a tab character shows as | `8` |
| `indentWidth` | columns Tab indents by with spaces | `4` |
| `insertSpaces` | `true`: Tab inserts spaces; `false`: a tab | `true` |
| `autoIndent` | `true`: Enter keeps the indentation of the line above | `true` |
| `lineNumbers`, `highlightLine`, `showWhitespace` | `true`, `false` | `true`, `true`, `false` |
| `rulerColumn` | the column marker's column; `0`: none | `80` |
| `cursorShape` | `bar`, `block`, `underline` | `bar` |
| `cursorBlink` | `true`, `false` | `true` |
| `cursorColor` | `#rrggbb`; left out: the color scheme's | |
| `layout` | where the tool panes are: `left:220=workspace;bottom:220=terminal,results;right:240=` (each area's size in pixels at 100% scale, its groups split by `\|`, a group's panes by `,`, a group's size after `@`); older `treeWidth` and `bottomHeight` set the first one | |
| `debugLayout` | the same while debugging | |
| `debugProgram`, `debugArgs`, `debugDir` | Debug > Settings: the program, its arguments, its directory | |
| `debugBreakpoints`, `debugDataBreakpoints`, `debugWatch` | the breakpoints (`file:line` or a function), the data breakpoints' and Watch's expressions, each list separated by `;` | |
| `renderer` | `auto`, `core`, `soft`, `gl`, as for ttrt (`-renderer`) | `auto` |
| `terminalBackground` | an animated background for the terminal pane, as ttrt's (`-dynbg`) | none |
| `buildCommand` | what F7 runs, through `/bin/sh` | `make` |
| `buildDirectory` | where it runs; left out: the workspace | |
| `buildSaveFiles` | F7 saves the open files first | `true` |
| `agentProgram` | the agent's program; left out: the `ttra` beside ttrcode, else `ttra` in `PATH` | |
| `agentEndpoint`, `agentModel` | the model server (`http://host:port/v1`) and the model ttra is given; left out: ttra's own settings | |
| `agentMode` | `ask`, `auto`, `read`: the mode a conversation starts in | `ask` |
| `agentFollow` | the editor shows the files the agent reads and changes | `false` |

The plan is in [ttrcode/DESIGN.md](ttrcode/DESIGN.md).

### The image viewer (ttrv)

ttrv browses folders of images the way ACDSee 3 did on Windows 95. It is
young: the browser, thumbnails, the viewer, EXIF, OpenGL drawing, raw
photographs, the basic file operations, the toolbar and the Settings
dialog work (the plan is in [ttrv/DESIGN.md](ttrv/DESIGN.md)).

```sh
ttrv                    # the current folder
ttrv ~/pictures         # a folder
ttrv photo.jpg          # the image alone, full screen; Enter: its folder, Esc: quit
ttrv album.zip          # a zip (or tar.gz, ...) as a folder
ttrv -renderer soft .   # the viewer without OpenGL (auto, gl or soft)
ttrv -wallpaper         # set the last wallpaper again (for a session's start)
```

Without a folder or an image, ttrv opens the current folder, or the one
Tools > Settings > Browser > Start in says: the last folder ttrv showed,
or a folder of your choice. A folder opens with the cursor on its first
image, so the preview shows it straight away.

ttrv starts maximized. Untick Settings > Browser > At start: Maximized to
start at the size the window had when you last closed it instead;
`-geometry` on the command line wins over both. Under window managers
without EWMH (mwm, 4Dwm), "maximized" means a window that fills the
screen.

ttrv keeps the folder it shows up to date: files that are added, removed
or renamed, and images saved again in place, show within two seconds (on
NFS, once the client's attribute cache expires: up to about 15 seconds). The cursor,
the marks and the scroll position stay. If the folder itself goes away,
ttrv moves to the nearest folder above it that still exists. It checks
by polling, so it works the same on Linux and IRIX; Settings > Browser >
Changes turns it off.

The window has the folder tree on the left, the files in the middle (name,
size, image size and depth, type, date; click a column title to sort,
again to reverse), and the preview and the file's information at the
bottom. They are panes: right-click a pane's tab to move or close it, and
View brings it back; ttrv remembers the layout. Zip files and the other
archives ttrc opens are folders. The formats are ttrc's viewer's: PNG,
JPEG, GIF, TIFF, BMP (RLE ones too), PNM and PAM, SGI, XPM, the Amiga's
IFF ILBM (HAM and Extra Half-Brite included) and PCX, and on Linux
camera raw files.

The toolbar has Back, Forward, Up and Refresh; Details and Thumbnails;
View and Full Screen for the file under the cursor; Cut, Copy, Paste and
Delete; and Settings. While the viewer is in the window it has the
viewer's buttons instead: back to the browser, previous and next, zoom
in and out, actual size (1), fit (Z), turn left and right, full screen, the
information line, and Delete. A button says what it does, and its key,
in the status bar while the pointer is on it. View > Toolbar hides it, and View > Status Bar (B in the viewer) the status bar.

| Key | Does |
|---|---|
| Arrows, PgUp/PgDn, Home/End | move the cursor |
| Typing | the next name that starts with what was typed |
| Enter | open the folder or archive |
| Backspace, Alt+Up | the folder above, the cursor on the one you left |
| Alt+Left / Alt+Right | back / forward |
| Space, `\`, Ctrl+click | mark a file |
| Ctrl+A | mark all files |
| Ctrl+I | mark all images |
| F5 | read the folder again (and drop the decoded images) |
| Ctrl+L | type a folder in the location bar |
| Ctrl+1 / Ctrl+2 | details / thumbnails (View has the thumbnail sizes, 64 to 192) |
| Enter on an image | the viewer, in the window |
| Alt+Enter on an image | the viewer, full screen |
| F2, Alt+R | rename the file under the cursor |
| Del | move the marked files (or the one under the cursor) to the trash, after asking |
| Shift+Del | delete them for good, after asking |
| Ctrl+C / Ctrl+X | copy / cut them, for Ctrl+V |
| Ctrl+V | copy or move them here |
| Alt+C / Alt+M | copy / move them to a folder you choose (below) |
| Ctrl+Shift+N | a new folder |
| Ctrl+Alt+W / Ctrl+Shift+W | the image as the desktop's wallpaper, filling the screen / tiled |
| Alt+W | the wallpaper before |
| Ctrl+W | exit |

The viewer shows one image, fitted to the window, and steps through the
folder in the browser's order. Fitting shows the whole image (Z), or
fills the window with no bars, cutting off the edges that do not fit
(X); the choice stays from image to image and is remembered
(Settings > Viewer > Fit). Images smaller than the window are shown
at their size, unless Settings > Viewer > Small images says to enlarge
them. Each new image shows its name, size and place in the folder at
the bottom for a moment (Settings > Viewer > New image turns that off);
I keeps that line up. The next two images in
the direction you are going, and the one behind, are decoded ahead, so
Space shows the next one at once.

Full screen covers the taskbar too. F leaves it for the viewer in the
window, Esc for the browser.

| Key in the viewer | Does |
|---|---|
| Space, PgDn, Right, Ctrl+Right | the next image (Right pans instead when zoomed in) |
| Backspace, PgUp, Left, Ctrl+Left | the previous image |
| Home / End | the first / last image |
| Ctrl+Down / Ctrl+Up | the first image of the next / previous folder |
| Enter, Esc | back to the browser, on this image (Esc quits when ttrv was started on the image and you have not left it yet) |
| F, Alt+Enter, double click | full screen on / off |
| `+` / `-`, the wheel | zoom in / out (the wheel zooms around the pointer) |
| 1, `*` or `/` | actual size |
| 2 | twice the size |
| Z, 0 or `.` | fit: the whole image in the window |
| X | fill: the window covered, the edges cut off (arrows and dragging show them) |
| Alt+Right / Alt+Down | fit the width (from the top) / the height (from the left) |
| Alt+`\` | lock the zoom: the next images keep it |
| Pause | slide show on / off: the next image every few seconds (Settings > Viewer), round to the first |
| Arrows, dragging | move a zoomed or filled image bigger than the window |
| `[` / `]` | turn left / right (not saved) |
| I | the file's name, size, zoom and place in the folder, kept up (I again hides it) |
| B | the status bar on / off |
| Del, Shift+Del, F2, Ctrl+C / Ctrl+X, Alt+C / Alt+M | as in the browser, for the image shown; Del and Alt+M then show the next one |
| Ctrl+Alt+W, Ctrl+Shift+W, Alt+W, Ctrl+W | as in the browser, for the image shown |

**Copy and Move to Folder.** Edit > Copy to Folder (Alt+C) and Move to
Folder (Alt+M) ask where the marked files, or the one under the cursor,
or the image shown, should go. The dialog lists the last 12 folders
used, the latest first and already chosen, so Enter sends the files
where the last ones went; 1 to 9 send them to that folder at once. That
makes sorting a folder of photos a key or two per picture: look at it,
Alt+M, a digit, and the viewer shows the next one. You can type a
folder instead (`~` is your home folder, a name without `/` is in the
folder shown), find one with Browse, or make one with New Folder; a
folder that does not exist yet is made after asking. Remove from List
forgets one. The list is kept in ttrv's settings file as
`recentFolder1`, `recentFolder2` and so on.

The keys follow ACDSee 3's where ttrv has the feature. Its Ctrl+Alt+Left
and Right (turn the image) are ttr's keys for changing desktops, so
`[` and `]` turn it.

**Wallpaper.** Tools > Wallpaper (or Ctrl+Alt+W, Ctrl+Shift+W) makes
the image the desktop's background, filling the screen or tiled, and
Alt+W puts the one before back. It stays after ttrv exits, until the X
server stops: put `ttrv -wallpaper` in the session's start (ttr's
autostart, or `~/.xsession`) to set it again. Programs that look for the
background (`_XROOTPMAP_ID`, such as terminals with see-through
backgrounds) find it. On IRIX the picture goes under the desktop's
icons as the Background panel's do, but 4Dwm forgets it when you change
desks (it says so in a notice) and the Background panel or `xsetroot`
replaces it.

In the folder tree, moving the selection opens that folder after a
moment; Right or Enter opens a branch, Left closes it or goes up.

Photographs are shown upright by their EXIF orientation (Settings >
Viewer > Photos turns that off for the preview and the viewer; the
thumbnails stay upright, as other programs make them), and the
Information pane lists what the camera wrote: camera
and lens, when it was taken, exposure, aperture, ISO, focal length,
flash, GPS position. The viewer's I line adds the exposure.

Thumbnails are ACDSee's grid: each picture in a square with its size and
depth under it and its name below; the arrows move by cell and by row.
The ones in sight are made first, then the next screen's, so paging
down shows them at once. They are kept on disk where other programs
look for them too (the freedesktop.org thumbnail spec): in
`~/.cache/thumbnails` on Linux (`$XDG_CACHE_HOME/thumbnails` if set),
and in `~/.ttrv/thumbnails` on IRIX. One that is older than its picture
is made again. Pictures inside archives get thumbnails only for as long
as ttrv runs.

Images are read and decoded in threads (one per processor, less one, and
at least one), so the window answers while a big JPEG decodes; the
previews of the files next to the cursor are decoded ahead. The preview
uses the screen's deepest TrueColor visual: on an Indy with a 24-bit
board that is 24 bits beside the 8-bit desktop. `TTRv*imageVisual:
default` uses the desktop's own visual instead, dithered to a colour
cube on an 8-bit screen.

The viewer draws with OpenGL where that is fast: textures in hardware
and direct rendering, as on a PC with a GPU, an Octane or an Onyx with
VPro, or an O2. The image goes up to the board once, so zooming and
moving a zoomed image cost nothing more; enlarging is bicubic where the
board has shaders (Linux). Elsewhere (no GL, a software renderer such as
llvmpipe, an Indy, an IMPACT with its few megabytes of texture memory)
it draws in software, the same pixels a little slower. `-renderer gl` or
`TTRv*renderer: gl` uses GL even then, `soft` never; About ttrv says
which it uses, and `TTRV_VERBOSE=1` prints it. An image larger than
`TTRv*textureMegabytes` (by default 256 on Linux, and four times a
VPro's memory, which pages them) goes up reduced, and zooming in past
that is drawn in software. A 12-megapixel photograph takes about a
second to go up on a 600 MHz Octane, and then pans at 60 frames a
second.

The file operations are on the Edit menu too. Del moves files to the
trash every Linux desktop shares (the freedesktop.org trash, in
`~/.local/share/Trash`, or a `.Trash-<uid>` folder at the top of another
disk), so a file manager can put them back; where there is none, ttrv
asks whether to delete them for good. On IRIX, Del deletes for good,
after asking. Copying and moving show their progress when they take
longer than a moment, ask before replacing a file (Replace, Skip, or
either for all), and can be stopped. Pasting a copy into its own folder
names it "photo copy.jpg". Files inside archives can be copied out but
not changed.

Camera raw files (CR2, CR3, NEF, ARW, RAF, RW2, ORF, DNG, PEF and the
rest libraw knows) are shown on Linux when ttrv is built with libraw.
Thumbnails, the preview and the viewer's first look use the JPEG preview
the camera put in the file, which takes a few tens of milliseconds;
zooming in to actual size develops the raw data itself (a second or two
for 24 megapixels), with the camera's white balance. The list shows the
sensor's size and bits, and the Information pane what the camera wrote.

How big an image ttrv opens depends on the machine's memory: one image
may take a quarter of it once decoded (4 bytes a pixel), at least 64 MB
and at most 2 GB (512 MB on IRIX and other 32-bit systems). That is
16 megapixels (4096 x 4096) on a 256 MB Indy, 64 on a 1 GB Octane, 128
on bigger SGIs and 512 (about 22000 x 22000) on a Linux machine with 8
GB or more; a file may be as large as that budget. A bigger image says
"The image is too big". A JPEG over the limit still shows: its
thumbnail, the preview and the viewer's fitted view are decoded reduced,
and only zooming in to actual size fails. All the decodes running at
once share the same budget, so a big image waits its turn rather than
running the machine out of memory.

Tools > Settings has ttrv's settings in four pages:

| Page | Settings |
|---|---|
| Browser | where to start (the current folder, the last one, or a folder you choose), details or thumbnails and their size, the sort, hidden files, following changes to the folder, the list's font, the toolbar, starting maximized |
| Viewer | the background colour, fit or fill, enlarging small images, the name of each new image, the slide show's pace, turning photographs upright, the renderer (Automatic, OpenGL or Software) |
| Memory | the cache of decoded images (by default a quarter of the memory, at most 512 MB), OpenGL's texture memory |
| Appearance | the UI scale and the UI theme (by default ttr's) |

The UI scale covers the file list too: its rows, icons, and its font
unless you chose one (Browser > the list's font).

OK and Apply change the window at once, except for the renderer, the
texture memory, the UI scale and starting maximized, which take effect
the next time ttrv starts. Everything is saved in `~/.config/ttrv/settings` with the names
of ttrv's X resources (`startFolder`, `viewMode`, `thumbnailSize`,
`sortKey`, `showHidden`, `watchFolder`, `listFont`, `toolbar`,
`startMaximized`, `statusBar`, `viewerBackground`, `fillWindow`, `enlargeSmall`, `showName`,
`slideShowSeconds`, `autoRotate`,
`renderer`, `cacheMegabytes`, `textureMegabytes`, `uiScale`, `uiTheme`),
along with the pane layout, the last folder and the window's size when
it is not maximized (`windowSize`) and the wallpaper (`wallpaper`,
`wallpaperMode`, and the one before, `previousWallpaper`...). A setting left at its default is not written, so
`TTRv*name` in `~/.Xresources` still applies to it.

### The pixel painter (ttrp)

ttrp (ttrpaint) paints pixel art the way Deluxe Paint did on the Amiga:
the picture fills the screen, every tool is one key under the left hand,
the brush is anything you cut out of the picture, and the magnifier sits
beside the picture. It is young: painting, the tools, the magnifier, the
scratch page, layers and the Layers pane, transparency, selections, the
clipboard, text, the palette editor with colour ranges and cycling,
changing a picture between indexed and RGB, sprite sheets (the sprite
view, onion skin, a preview, importing and exporting cells), effects
(built in, and any program as one), and opening and saving work, in
ttrp's own format too (the plan is in [ttrp/DESIGN.md](ttrp/DESIGN.md)).

```sh
ttrp                        # a new 320x200 picture, full screen
ttrp sprite.png level.gif   # open pictures (Ctrl+Tab goes from one to the next)
ttrp -window                # in a window instead of full screen
ttrp -size 64x64 -rgb       # a new picture of that size, true colour
ttrp -visual truecolor      # how the picture is drawn: auto, ci, truecolor, default
```

It reads every format ttrv and ttrc do and saves PNG, GIF, IFF ILBM, PCX,
BMP, TIFF, SGI RGB, XPM, JPEG, PNM and PAM, chosen by the file name's
extension (`.png`, `.gif`, `.iff` and so on). Indexed pictures keep their
palette and are saved as indexed files where the format has palettes; an
RGB picture goes to GIF, IFF or XPM only if it has at most 256 colours. A
picture with several layers is saved flattened (the shown layers), and
ttrp says so. ttrp's own format, `.ttrp`, keeps everything: the layers
and their settings, the palette with its alpha and ranges, the sprite
grid and view, the scratch page and where you were looking; Save As
offers it for a new picture with layers. PNG files keep the sprite grid
too (a `ttrp:grid` text chunk). It is an IFF file (`FORM TTRP`, described in
[src/ttrp/ttrpfile.h](src/ttrp/ttrpfile.h)).

The left button paints in FG, the right button in BG, in every tool.
Shift while dragging keeps lines to 45 degrees and shapes square or
round. The mouse wheel zooms where the pointer is, Space or the middle
button drags the picture around (in the magnifier, what it shows), and
Home fits it in the window again.

| Key | What it does |
|---|---|
| `` ` `` or `F10` | hide or show the menus, tools and status line (they fade out and in over the picture, which stays where it is) |
| `Alt`+letter, `Shift+F10` | open a menu (the arrows move, Enter chooses, Esc closes) |
| `Alt+Enter` | full screen or a window |
| `Tab` | the picture or its scratch page (same size and palette; try things there and cut them as a brush) |
| `Esc` | drop the shape being drawn (a moved selection goes back), else the selection, else the cut brush |
| `1` `2` | FG: the previous or next palette entry (`Shift+1` `Shift+2` for BG; also `[` `]`) |
| `p` | the palette editor (below; also Picture > Palette) |
| `Shift+Tab` | colour cycling on and off (Picture > Colour Cycling) |
| `3` | pick a colour from the picture (left FG, right BG) |
| `Shift+3` | the 1-pixel brush |
| `4` / `Shift+4` | the magnifier on and off / move it to the pointer; `5` `Shift+5` zoom it |
| `d` `s` | freehand / dotted freehand |
| `v` `q` | straight line / curve (drag the line, then move to bend it and click) |
| `r` `R` | rectangle / filled rectangle (a filled shape with a brush bigger than one pixel gets its outline in that brush, over the fill, except with a pattern fill) |
| `c` `C` `e` `E` | circle, filled circle, ellipse, filled ellipse |
| `w` `W` | polygon / filled polygon (click the corners, then the first one again, or double-click, or Enter) |
| `f` | flood fill |
| `a` | airbrush |
| `b` / `Shift+B` | cut a brush (drag a rectangle; with the right button the area is cleared to BG; with a selection, the selection at once, in its shape) / back to the built-in brush |
| `Shift+S` `Shift+D` `Shift+F` | select a rectangle, freehand (lasso), the connected colour (magic wand); the ellipse is in the toolbox and the Select menu |
| `t` | text: type it, choose a font, and it becomes the brush, in FG |
| `x` `Shift+X` `z` `Shift+Z` | brush: flip left-right, flip top-bottom, turn 90 degrees, rotate by any angle |
| `h` `Shift+H` `o` | brush: half size, double size, outline in FG |
| `+` `-` | built-in brush larger, smaller (also Shift+wheel) |
| `g` / `Shift+G` | snap to the grid (the sprite grid, else 8x8) / show it |
| `/` / `Shift+/` | symmetry on and off / the next kind (mirrors and point symmetry around the picture's centre; Prefs > Symmetry Kind) |
| `F1` to `F8` | drawing mode: Matte, Color, Replace, Smear, Shade, Blend, Cycle, Smooth |
| `k` | clear the layer to BG (with a clear BG: erase it) |
| `l` | the Layers pane (below; also Layer > Layers Pane) |
| `Ctrl+T` | the sprite view on and off (below; Sprite > Sprite View) |
| `Ctrl`+arrows, `PgUp` `PgDn` | the cell left, right, above, below / the previous, next cell in reading order |
| `Ctrl+F` | the last effect again, as it was set (Effects > Repeat) |
| `Ctrl+Z` `Ctrl+Shift+Z` | undo, redo (also `u` `Shift+U`) |
| `Ins` `Del` `Alt+Up` `Alt+Down` | layer: new, delete, the one above, the one below |
| `Alt+Shift+Up` `Alt+Shift+Down` | move the layer up or down |
| `Ctrl+A` `Ctrl+Shift+A` `Ctrl+I` | select all, nothing, the rest |
| `Ctrl+C` `Ctrl+X` | copy the selection (all of the picture if nothing is selected) / cut it from the layer |
| `Ctrl+V` `Ctrl+Shift+V` | paste as the brush / as a new picture |
| `Ctrl+N` `Ctrl+O` `Ctrl+S` `Ctrl+Shift+S` `Ctrl+W` `Ctrl+Q` | new, open, save, save as, close, quit |

Keys are read as the key, not the character it types: `Shift+1` is the
`1` key with Shift, not `!`. In Matte mode a cut brush's BG
colour is transparent, as in DPaint; Replace paints it too, and Color
paints the brush's shape in FG. The toolbox's lower part has the built-in
brushes, FG over BG (click it to swap them), the clear swatch beside them
and the palette (left click FG, right click BG).

Transparency works the same in indexed and RGB pictures. The clear swatch
(the checkerboard beside FG and BG) makes FG clear with a left click and
BG with a right click: painting with a clear colour erases, in every tool,
so with a clear BG the right button is an eraser. In RGB the brush's
strength erases partly, keeping the colour. Picking a clear pixel picks
clear. A palette entry whose alpha is 0 paints clear too, as GIF and PNG
files load it, and the palette shows such entries half checkered. Clear
pixels show the checkerboard. New pictures start in BG, or clear with
"Clear (transparent)" in the New dialog (on by default when BG is clear).

`p`, or a double click on a swatch, opens the palette editor over the
picture; edits show at once, in the picture too. Click an entry to edit
it (and make it FG; right click: BG), Shift+click another to select the
entries between, and click past the last entry to add entries. RGB and HSV switch
the sliders between red, green, blue and hue, saturation, value; A is
alpha (an entry with alpha 0 is the transparent colour GIF and PNG files
save). The square sets saturation and value, the strip beside it the
hue. Click the `#hex` or decimal field to type a colour (`#F80`,
`#FF8800`, `#FF880080`, `255 136 0`; Enter sets it). Ramp fills the
selection with a gradient from its first entry to its last, HSV Ramp goes
round the colour wheel instead, Copy gives the whole selection the
entry's colour and Swap exchanges its two ends. OK (Enter) keeps the edits as
one undo step, Cancel (Esc) puts the palette back, Reset starts over;
drag the title bar to move the editor. RGB pictures have a palette too,
as their swatches.

Ranges are runs of entries, as in DPaint: Shade, Cycle, Blend, Smooth
and gradient fills work in the range FG is in, and colour cycling turns
each range's colours round. Underlines in the editor show them (the
edited entry's range darker). Set Range makes the selected entries a
range, in place of any it overlaps; Unset removes the edited entry's
range. Off, `<<` and `>>` set its direction (still, down, up), Speed how
many steps a second it moves (up to 60), and Cycle turns cycling on and
off. Cycling only shows the colours moving: the palette and the pixels
stay as they are, and are saved so. Ranges are saved in IFF files
(`CRNG`); the default palette has one range for each 16 entries, not
moving.

Picture > To RGB makes an indexed picture true colour, keeping every
colour. Picture > To Indexed makes an RGB one indexed, with a palette of
its own colours (at most as many as you say, 256 by default, chosen by
Wu's quantizer; exactly its colours if they fit) or the palette it has
(its swatches), and a dither: none, ordered (Bayer 8x8) or
Floyd-Steinberg. Pixels under half alpha become clear. The scratch page
changes with the picture, and undo takes the change back.

A middle click on a swatch opens a small picker for that entry, and on
FG or BG for that colour (in an RGB picture, the colour itself, alpha
too): the square, hue and alpha, and `#hex`. A click outside keeps the
colour; Esc puts it back.

The menus, toolbox and status line are drawn by ttrp itself, in pixels,
as DPaint drew them, so they look the same on every system and share the
picture's colours on IRIX. Prefs > Colour Scheme picks Stone (light
grey), Charcoal (dark grey) or Ink (black with white lines), and Prefs >
Toolbox on the Left moves the toolbox to the right and back. To keep a
choice, set it as a resource: `TTRp*uiScheme: charcoal`,
`TTRp*toolboxSide: right`. `TTRp*uiPixel: 3` makes every UI pixel 3x3
screen pixels; by default it is the screen's height / 400 (2 on a 1080p
screen). The open, save and text dialogs are still Motif ones.

`l` opens the Layers pane on the side away from the toolbox (the picture
makes room). It lists the layers, top first, each with an eye (shown or
hidden), a small picture, its name, its opacity and combine method, and a
lock (no painting on it). Click a layer to paint on it, drag it up or
down to restack it, double-click its name to rename it, and use the
wheel to scroll a long list. At the top: the current layer's opacity
(drag the bar), its combine method (in RGB: Normal, Screen door,
Multiply, Screen, Overlay, Add, Lighten, Darken; click for the next,
right click for the one before), Lock A (paint only where the layer
already has pixels), and New, Copy, Del, Merge (down), Up and Down. In an
indexed picture a layer below 100% shows through a screen door (an
ordered dither), so the picture keeps to its palette. Every change in
the pane is an undo step. The Layer menu has the same, and New from
Selection (the current layer's selected pixels as a new layer above),
Hidden, Flatten and To New Picture (the layer as a picture of its own).

Sprite sheets: Sprite > Grid sets the sheet's cells (their width and
height, where the first one starts, and the gap between them).
`Ctrl+T` then shows the sprite view: the current cell in the middle of
its eight neighbours, at a zoom of its own. Only the current cell is
painted; the neighbours are dimmed (Sprite > Dim Neighbours). They show
the cells next to it on the sheet, or, with Sprite > Neighbours: Itself
(Tiles), the cell again on every side: painting wraps around its edges,
so a stroke that leaves on the right comes back on the left, which is
how seamless tiles are made. With Neighbours: Chosen, click a neighbour
and then a cell in the Sheet pane to show that cell there (grass next to
water; a right click there puts back the sheet's own). `Ctrl`+arrows and
PgUp/PgDn go to other cells, keeping the view where it was. The
magnifier (`4`) shows the whole current cell, as large as it fits.
Sprite > Onion Skin shows the 1 to 3 cells before the current one (in
red) and after it (in blue) where the current cell is clear. Symmetry
mirrors about the cell's centre in the sprite view.

Sprite > Sheet Pane shows the whole sheet under the Layers pane: click a
cell to make it current. Sprite > Preview Pane plays the cells as an
animation, from and to the cells you set, 1 to 60 frames a second,
looping or back and forth (Stop holds a frame); colour cycling shows
there too. Sprite > Import Cells reads a file and the numbered files
after it (`walk_000.png`, `walk_001.png` ...) into the cells from the
current one; with no grid the first file's size sets it, and in a new,
untouched picture it makes a sheet for all of them, up to 16 across.
Export Cells writes every cell to its own file, `walk_000.png` on, in
the format of the name you give.

The Effects menu changes the selection, else the sprite view's cell,
else the whole current layer, as one undo step. Built in:

- colours: Invert, Hue, Saturation, Lightness, Brightness, Contrast,
  Posterize, Threshold (dark and light pixels to FG and BG), Desaturate,
  Replace Colour (FG with BG, or with clear; with a tolerance in RGB),
  Dither to Palette (an RGB picture to its swatches, or to FG's range,
  with or without a dither);
- pixel art: Outline (a line round the painted pixels in FG, outside or
  inside, with or without corners), Drop Shadow, Remove Lone Pixels
  (each pixel no neighbour matches takes its neighbours' commonest
  colour), Scale2x and Scale3x (the pixel art scalers: the selection
  grows from its top left), RotSprite (turns pixel art by any angle
  without blurring it, about the selection's centre);
- filters: Blur and Sharpen.

An effect with settings opens a dialog, and shows what it does in the
picture as you change them (Preview); OK keeps it, Cancel takes it back,
Defaults puts back its first settings. ttrp remembers each effect's
settings while it runs, and `Ctrl+F` repeats the last one. In an indexed
picture the effects that compare pixels (Outline, Scale2x, ...) keep the
palette's indices; the ones that make new colours (Blur, Hue, ...) work
in RGB and map the result back to the palette, to the nearest entries or
with a dither chosen in the dialog, and the pixels they did not change
keep their index. Soft selections in RGB pictures blend the effect in.

Any program that reads a picture and writes one can be an effect. A file
`NAME.effect` in `~/.config/ttrp/effects` describes one, for example:

```
# Oil paint, by ImageMagick.
name: Oil Paint (ImageMagick)
command: magick pam:- -paint $RADIUS pam:-
needs: magick
param: RADIUS int 1 8 2 Radius
```

The command is a `/bin/sh` command line, so it can be a pipeline
(`a | b | c`). The selection goes to its standard input as PAM (`P7`,
RGBA), and what it writes on its standard output comes back in any
format ttrp reads (PAM, PNM, PNG, ...); output of another size goes at
the selection's top left, or its centre with `anchor: centre`. `needs`
names a program that must be on `PATH`, or the effect is not listed.
Each `param` line adds a setting to the effect's dialog, which reaches
the command as an environment variable, so as `$NAME`:

| `param:` | the value |
|---|---|
| `NAME int MIN MAX DEFAULT Label` | a whole number |
| `NAME number MIN MAX DEFAULT Label` | a number with two decimals |
| `NAME toggle DEFAULT Label` | 0 or 1 |
| `NAME choice a\|b\|c DEFAULT Label` | the word chosen (DEFAULT is its number, from 0) |
| `NAME colour fg\|bg\|clear Label` | `#rrggbb` (`#rrggbbaa` when not opaque) |

The command also gets `TTRP_WIDTH` and `TTRP_HEIGHT` (the selection's
size) and `TTRP_FG` and `TTRP_BG`. Effects > External lists them;
Effects > Edit External Effects shows every effect file, ttrp's own and
yours, to change, try on the picture (Try), save (into
`~/.config/ttrp/effects`; a changed copy of one of ttrp's takes its
place) or delete, and Reload External Effects reads the folder again
after you edit files there by hand. ttrp comes with a few, which need
ImageMagick: Oil Paint, Swirl, Emboss, Charcoal, Wave, Pixelate and
Vignette. Effects > Filter Through Command runs a command line once,
without a file. If it fails, ttrp shows the last line of its error
output.

An effect that takes longer than a moment shows a progress dialog with
Stop (or Esc in it). For a built-in effect the bar fills as it works,
and Stop leaves the picture as it was. For a program, the bar shows the
picture being sent to it; then a block moves along the bar each time
data comes back, with how much has come; Stop kills the program. The
rest of the window waits meanwhile. A setting changed while a preview is
being made stops it and starts again with the new value.

While something is selected (marching ants show it), painting stays
inside it. With the select tools, Shift adds to the selection, Ctrl or
the right button takes away, and Shift+Ctrl keeps the overlap; the
ellipse is dragged from its centre; a click without a drag selects
nothing. The lasso follows a drag, or, after a single click, takes
corners click by click until the first one again (or a double click,
or Enter). The wand takes the connected pixels of the colour clicked;
with Ctrl, that colour everywhere. Select > Grow, Shrink and Border
change the selection by some pixels, and From Layer selects what the
layer has painted.

Dragging inside the selection with a select tool lifts its pixels from
the layer and moves them; they float, and can be dragged again or moved
a pixel at a time with the arrow keys, until Enter or a click outside
puts them down. On the bottom layer they leave BG behind, on the layers
above, clear pixels. Undo while they float puts them back; once they are
down, undo takes the move back, selection and all. The selection is not
part of undo otherwise, and the part of it moved off the picture is
lost.

The clipboard goes between ttrp and other programs as `image/png`
(Ctrl+C in ttrp, paste in GIMP or a browser; copy an image there and
Ctrl+V in ttrp). A paste becomes the brush, in the picture's palette
when it is indexed (each colour the nearest entry, half-clear pixels
clear); Ctrl+Shift+V makes it a picture of its own instead. Brush >
Load Brush and Save Brush do the same with files, in any format ttrp
reads and writes, and Remap to Palette takes a brush cut on another
picture to this one's nearest colours. Brush > Scale sets a brush's
size, and Trim Outline takes its edge away.

The text tool (`t`, or Brush > Text) uses BDF bitmap fonts: the
misc-fixed fonts installed with ttr (in `share/ttr/fonts`), any other
`.bdf` chosen with Font File, or a directory of them set with the
`TTRp*fontDir` resource. Text is drawn without smoothing, as pixel
fonts are, in FG, and becomes the brush.

On IRIX, ttrp draws indexed pictures in a colour index window of 12 bits
where the graphics board has one (8 bits otherwise), with a colormap of
its own even on a TrueColor desktop, so the palette is exact; the window
manager switches to it while the pointer is over the picture, as IRIX
programs do. RGB pictures there are dithered smoothly to 4096 colours.
On Linux it draws in TrueColor. `-visual` (or the `TTRp*pictureVisual`
resource) chooses: `ci`, `truecolor`, or `default` for the screen's own
visual.

### The compare tool (ttrm)

ttrm compares two files side by side, or two directories, as WinMerge
and Meld do, and merges three files:

```
ttrm old.c new.c
ttrm src/view.cpp ../other/src     # a directory: the file of the same name in it
ttrm release-1.0 release-1.1       # two directories
ttrm mine.c base.c theirs.c -o merged.c   # a three-way merge
ttrm                               # the Compare dialog
```

Started without two paths (from the Start menu, a toolchest, or with one
file dropped on its icon), ttrm opens its **Compare dialog**. It has a
field and a Browse button for Left and Right, and for Base and Output for
a merge. To pick a folder with Browse, go into it and press OK with no
file selected. A path given on the command line fills Left. Above the
fields is the list of recent comparisons: click one to fill the fields
in, or double-click it (or press Return) to compare it again. ttrm keeps
the last 12 comparisons, from the dialog and the command line alike, in
`~/.config/ttrm/recent`; `--merge` runs are not kept.

Both sides of a file comparison can be edited: copy a difference from
one side to the other, or type into either pane, and save. A three-way
merge is described under "Three files" below.

**What it shows.**
- Both files scroll together. Lines that only one side has get grey
  filler rows on the other side, so equal lines stay side by side.
- In a changed block, lines that are alike share a row, and what changed
  inside them is in a stronger tone.
- Colours: changed lines light blue, lines only the left file has red,
  lines only the right file has green. The current difference has an
  orange bar in the gutter. Options > Settings has other colour sets
  (see "Appearance" below).
- The bar at the far left is the whole file, with a mark for each
  difference and a frame around the part on screen. Click or drag in it
  to go there.
- The strip between the panes joins each difference's lines on the two
  sides. Its buttons copy the difference across: the button on the left
  copies the left side's lines over the right side's, and the other way.
  Hold Shift and they become red crosses, as in Meld: the cross on a
  side deletes that side's lines of the difference.
- The header over each pane shows the path, and also `[modified]`,
  `(does not exist)`, `(UTF-16 LE)`, `CRLF` or `(no line end at the end)`
  when they apply.
- The status line counts the differences, and says which algorithm and
  filters are in use and how long the comparison took.
- Binary files (a 0 byte in the first 8,000 bytes) are reported as
  identical or as differing from a given byte.

**Editing.**
- Copy the current difference with Alt+Right or Alt+Left, or with the
  strip's buttons. Merge > Copy All to Right (or Left) copies every
  difference at once.
- Delete one side's lines of the current difference with Alt+Shift+Left
  or Alt+Shift+Right, or Shift+click that side's button in the strip.
- Each pane is an editor as in ttrcode: typing, Enter, Tab, Backspace,
  Delete, cut, copy and paste, the selection with Shift and the mouse,
  the middle button pastes the primary selection. Insert switches
  overwrite on and off in every pane (OVR in the status line).
- What you change is compared again at once, around the change, so the
  differences stay up to date as you type.
- Undo (Ctrl+Z) and redo (Ctrl+Y) go back through the changes of both
  panes in the order they were made: after copying a difference to the
  right, Ctrl+Z in either pane undoes the copy.
- Ctrl+S saves the side with focus; File > Save Left and Save Right save
  one side. A file that does not exist yet is made when it is saved.
  Saving over a file that another program changed since ttrm read it
  asks first.
- Quitting with unsaved changes asks whether to save each side.
- When another program changes one of the files, ttrm asks whether to
  reload it (and says so if your changes to it would be lost). It never
  reloads by itself.
- Binary files, and files that could not be read, cannot be edited.

**Big files.** Both files are read and compared in a worker thread. The
window shows the text as soon as it is read and stays live while the
comparison runs; Esc stops waiting and shows the files as they are. On a
current PC, two files of 2 million lines (120 MB) with a thousand changes
are compared in about 1.5 s, and typing in them is compared again in
well under a millisecond. Copying all the differences across is compared
again at once too; an edit of more than 40,000 lines that are not alike
at its ends is compared in the worker, and the window says
"Comparing..." until it is done.

**Keys** (WinMerge's):

| Key | |
|---|---|
| Alt+Down, Alt+Up | next and previous difference |
| Alt+Home, Alt+End | first and last difference |
| Alt+Right, Alt+Left | copy the current difference to the right or left |
| Alt+Shift+Left, Alt+Shift+Right | delete the left or right side's lines of the current difference |
| arrows, Page Up/Down, Home, End, Ctrl+Home/End | move in the pane with focus (with Shift: select) |
| Ctrl+Up, Ctrl+Down | scroll a line |
| F6, Ctrl+Tab | the other pane (Tab inserts a tab) |
| Ctrl+Z, Ctrl+Y (or Ctrl+Shift+Z) | undo and redo, over both panes |
| Ctrl+X, Ctrl+C, Ctrl+V | cut, copy and paste |
| Ctrl+A | select all |
| Ctrl+F, F3, Shift+F3 | find (ignoring case), find next, find previous, in the pane with focus |
| Ctrl+G | go to a line of the pane with focus |
| Ctrl+S | save the side with focus |
| F5 | compare again: files not edited are read again, edited ones are compared as they are |
| Esc | stop comparing |
| Ctrl+Q | quit (asking about unsaved changes) |

Shift and the mouse wheel scroll sideways; both panes scroll sideways
together.

**Options** (the Options menu, saved at once):
- White space: compare all of it, ignore it at line ends (the default),
  ignore changes in it, or ignore all of it.
- Ignore case, and ignore blank lines (a change of only blank lines is
  shown dimmed and not counted).
- The algorithm: Histogram (the default, git's; it lines code up by its
  rarer lines, such as function headers, rather than by braces) or the
  shortest diff (Myers).

**Appearance** (Options > Settings, in every ttrm window; applied to all
of them at once):
- UI scale: menus, dialogs, the bars and the automatic font, from the
  next start. "Same as ttr" unless you choose one.
- Font and rendering: Automatic picks the best fixed-width font the
  server has, at the UI scale; a font you choose is used at its own
  size. The strip's buttons grow with the font.
- Color scheme: the text's, shared with ttrcode and ttrt.
- Differences: the colours of changed, added and removed lines. Soft
  (the default), Vivid, Classic (yellow for a change) and High contrast,
  each in light tones on a light scheme and deep ones on a dark scheme.
- UI theme: menus and dialogs.

A window never opens bigger than the screen: with a big font or UI
scale it opens as large as fits, and the panes show fewer columns.

**Settings** are in `~/.config/ttrm/settings` (or under
`$XDG_CONFIG_HOME`), one `name: value` per line:

| Setting | Default | |
|---|---|---|
| `algorithm` | `histogram` | or `myers` |
| `ignoreSpace` | `trailing` | `none`, `trailing`, `change` or `all` |
| `ignoreCase` | `false` | |
| `ignoreBlankLines` | `false` | |
| `lineNumbers` | `true` | View > Line Numbers |
| `showWhitespace` | `false` | View > White Space |
| `tabWidth` | `8` | |
| `font` | the best fixed-width font the server has | an X font name, as in ttrcode; also `-fn` |
| `colorScheme` | `Light` | a text color scheme, as in ttrcode; `Dark` gives deep tones for the changes |
| `diffColors` | `Soft` | `Soft`, `Vivid`, `Classic` or `High contrast` |
| `renderer`, `textRendering`, `uiTheme`, `uiScale` | | as in ttrcode |
| `dirMethod` | `content` | directories: `quick` (size and date), `content` or `text` |
| `exclude` | `.git .svn CVS build build-* *.o *.obj` | directories: names to leave out, shell patterns separated by spaces |
| `followLinks` | `false` | directories: compare what symbolic links point to |
| `sortIgnoreCase` | `false` | directories: sort names ignoring case |
| `showIdentical`, `showDifferent`, `showLeftOnly`, `showRightOnly` | `true` | directories: which rows are shown |

#### Three files

`ttrm LEFT BASE RIGHT [-o OUTPUT]` merges two files that were both
changed from a common base. The window has three panes, Left | Merged |
Right; the merged text is saved to OUTPUT, or over BASE when there is no
`-o`.

- The merged text starts as the base with every change that does not
  conflict already in it: what only one side changed, and what both
  changed the same way. Options > Merge Non-Conflicting Changes turns
  that off (the merged text is then the base, and every change has to be
  taken by hand); it takes effect at once, starting the merge over.
- A conflict, where the two sides changed the same lines differently, is
  orange in all three panes and keeps the base's lines in the merged
  text until it is resolved. Changes are grouped as diff3 and git group
  them: changes on lines next to each other are one conflict.
- Resolve a conflict with the strips' buttons or the keys: Alt+Right
  takes the left's lines, Alt+Left the right's, Alt+] the left's and
  then the right's, Alt+[ the right's and then the left's (also in the
  Merge menu; Shift with a click on a button takes both, that side
  first). The same takes any other difference too. Or edit the merged
  text by hand: once it no longer holds the base's lines there, the
  conflict counts as resolved.
- Only the merged pane can be edited; it has undo and redo (Ctrl+Z,
  Ctrl+Y) as in a file comparison, and the differences follow every
  edit at once. Left and right are compared with the merged text, so a
  side's changed lines are light blue and the parts that differ inside
  them are in a stronger tone; lines a side has that the merged text
  lacks are green.
- View > Base shows the base as a fourth pane on the right, read-only.
- The status line says how many conflicts are left and how many
  differences there are. Alt+Page Down and Alt+Page Up (or Ctrl+Alt+Down
  and Ctrl+Alt+Up) go to the next and previous conflict; Alt+Down,
  Alt+Up, Alt+Home and Alt+End go through all differences.
- Ctrl+S saves the merged text. With conflicts left, it asks, and writes
  them between markers in git's diff3 style (`<<<<<<<`, `|||||||` with
  the base's lines, `=======`, `>>>>>>>`), the same text `git merge-file
  --diff3` writes. F5 (File > Merge Again) reads the three files again
  and starts the merge over. Quitting asks whether to save the merged
  text if it has not been saved.
- Files of 200,000 lines merge in under a second, and typing in the
  merged text is compared again in under a millisecond.

**As git's mergetool.** `ttrm --merge LOCAL BASE REMOTE -o MERGED` exits
with 0 only when MERGED was saved with no conflicts left, and with 1
otherwise, so git keeps the file unresolved:

```sh
git config --global mergetool.ttrm.cmd 'ttrm --merge "$LOCAL" "$BASE" "$REMOTE" -o "$MERGED"'
git config --global mergetool.ttrm.trustExitCode true
git config --global merge.tool ttrm
git mergetool
```

The two settings of the merge window:

| Setting | Default | |
|---|---|---|
| `autoMerge` | `true` | Options > Merge Non-Conflicting Changes |
| `showBase` | `false` | View > Base |

#### Two directories

`ttrm DIR1 DIR2` shows one tree of the names found on either side:

```
 Name              Left size  Left date         Right size  Right date        Status
 - src/                                                                       differs
   + core/                                                                    same
     app.cpp          41,210  2026-12-09 11:02      41,388  2026-12-10 09:15  differs
     notes.txt                                         120  2026-12-10 10:36  right only
```

- Folders come first, then files, each in name order. Rows are coloured
  as in the file view: different light blue, left only red, right only
  green. A folder says "differs" if anything under it does.
- The tree fills while the directories are read, and files are compared
  in worker threads (one per core, up to 8; 2 on IRIX). Files not
  compared yet say "comparing...", and the ones on screen are compared
  first. The status line counts the files that differ, are on one side
  only, or could not be read, and says how long it took. On a current PC
  two trees of 100,000 files are compared in about 0.4 s (by contents,
  warm cache).
- A file on one side and a folder (or a link) on the other says so
  ("file, folder"). Symbolic links are compared by where they point,
  unless Options > Follow Symbolic Links is on. Devices and FIFOs are
  listed but never read. A folder or file that cannot be read shows the
  error.
- Enter or a double click on a file opens the pair in a file window of
  its own, where it can be edited; when a side is saved there, its row
  is compared again. On a folder, Enter opens or closes it.
- Edit > Copy to Right (Alt+Right) and Copy to Left (Alt+Left) copy the
  selected file or folder across, after asking. Files on the other side
  are replaced, and folders the other side lacks are made. Edit > Delete
  Left and Delete Right delete it on one side, after asking; it is
  deleted, not moved to a trash. Copies keep the files' times and
  permissions. A dialog shows how far a long copy is, and Stop ends it.
- View > Differences Only (Ctrl+D) hides identical rows; Show
  Identical, Different, Left Only and Right Only choose each kind.
- Options > Compare Size and Date, Compare Contents (the default) or
  Compare as Text: by contents, files of different sizes differ and
  the others are compared byte by byte; as text, they are compared line
  by line with the white space, case and blank line options of the
  Options menu (as in the file view), and line ends do not matter
  while trailing white space is ignored.
- Options > Exclude... sets the names to leave out (shell patterns,
  separated by spaces).

Keys of the directory window:

| Key | |
|---|---|
| Up, Down, Page Up/Down, Home, End | move |
| Right, Left (or +, -) | open and close a folder; Left on a file goes to its folder |
| `*` | open every folder |
| Enter, double click | open a file pair, or a folder |
| Alt+Down, Alt+Up | next and previous difference (opening folders on the way) |
| Alt+Right, Alt+Left | copy the selected file or folder to the right or left |
| Ctrl+D | differences only, or everything again |
| F5 | compare again (open folders stay open) |
| Esc | stop comparing |
| Ctrl+Q | quit (asking about unsaved changes in the file windows) |

Closing a file window opened from the directory window closes only that
window.

### The falling block game (ttrf)

ttrf is a falling block game: pieces of four blocks fall into a well,
and full rows go. It follows the rules today's games of the kind share:
the Super Rotation System with its wall kicks, pieces from a shuffled
bag of all seven, half a second of lock delay that moves and turns
restart (15 times), hold, five pieces of preview, a ghost piece, T-spins,
back-to-back clears, combos and perfect clears.

```sh
ttrf                        # in a window
ttrf -fullscreen            # nothing on the screen but the game
ttrf -renderer x11          # never OpenGL (or: gl, auto)
```

The title menu (arrow keys and Enter) has:
- **Marathon**: from a start level (Left and Right on the menu, 1 to 15)
  up a level each 10 rows, until the stack reaches the top; scored by
  points;
- **40 Lines**: 40 rows as fast as you can; scored by time;
- **Versus**: two players on one keyboard, each with keys of their own.
  Clears send rows of garbage to the other side (a double 1, a triple 2,
  four rows 4, T-spins more, back-to-back and combos extra); what you
  clear first cancels what is coming at you; it speeds up every minute.
  The wins are counted until you go back to the menu;
- **High Scores**, the ten best marathons and 40 lines, kept in
  `~/.config/ttrf/scores`. A game that makes the table asks for a name;
- **Settings**, **Full Screen** and **Quit**.

Points are the usual ones: 100, 300, 500 and 800 for one to four rows,
400 to 1600 for T-spins, half as much again back-to-back, 50 a combo
step, all times the level, plus 800 to 3200 for emptying the field, one
a row for soft drops and two for hard drops.

| Key | One player | Versus: player 1 | Versus: player 2 |
|---|---|---|---|
| move left, right | Left, Right | A, D | keypad 4, 6 or Left, Right |
| soft drop | Down | S | keypad 5 or Down |
| hard drop | Space | Space | keypad 0 or Up |
| turn right | Up or X | W | keypad 8 or Return |
| turn left | Z or Left Ctrl | Q | keypad 7 or Right Ctrl |
| turn around | A | R | keypad + |
| hold | C or Left Shift | E or Left Shift | keypad 9 or Right Shift |
| pause | Escape (also Pause, F1) | | |
| full screen | F11 or Alt+Enter | | |
| quit | Ctrl+Q | | |

Options > Settings (or Settings on the title menu) has four pages:
- **Game**: how long a sideways key is held before it repeats (DAS, 167
  ms), how fast it repeats (ARR, 33 ms; 0 goes straight to the wall), how
  much faster a soft drop falls (20 times; 41 drops at once), and the
  ghost piece;
- **Keys: one player** and **Keys: versus**: two keys for each action.
  Click one and press the key you want; Escape leaves it as it was,
  Backspace clears it;
- **Appearance**: the style (**classic blocks**, bevelled, or **neon
  lines**, glowing outlines on black), the effects (flashing rows, sparks,
  shaking), the drawing (automatic, X11 or OpenGL), the UI scale and the
  UI theme.

It draws with plain X on any screen, the Indy's 8-bit one included, and
with OpenGL where the hardware draws it (IMPACT, VPro, a PC's graphics
card); automatic picks OpenGL there, and with it come glowing lines,
shaded blocks, sparks that fade and a floor of lines running off to the
horizon behind neon. The settings are kept in `~/.config/ttrf/settings`
(or `$XDG_CONFIG_HOME/ttrf/`); [ttrf/DESIGN.md](ttrf/DESIGN.md) lists
them.

### The agent (ttra)

ttra is a coding agent for the terminal: a conversation with a language
model that can read, search and change the files of the directory it is
started in, and run commands there. It talks to a model server on your
own network (radiance, llama.cpp's llama-server, LM Studio: anything
that serves `/v1/chat/completions` over plain HTTP), and it runs on IRIX
as well as on Linux. It is built and installed with ttrcode, which runs
it in its Agent pane (see "The code editor (ttrcode)"); `make ttra`
builds it alone ([ta/DESIGN.md](ta/DESIGN.md)).

```sh
build/ttra -e http://192.168.86.3:1234/v1 -m qwen3.5-4b     # a conversation
build/ttra "why does make fail here?"                       # one turn
build/ttra -c                                               # go on with the last one
```

| Option | |
|---|---|
| `-e ENDPOINT` | the server, `http://host:port/v1` |
| `-m MODEL` | the model; without it, the server's own choice |
| `-c` | continue the last conversation that was started in this directory |
| `--mode ask` / `auto` / `read` | see below |
| `-t` | show the model's thinking |
| `--models`, `--context` | list the server's models; print the model's context size |
| `--acp` | serve an editor: the [Agent Client Protocol](https://agentclientprotocol.com) on standard input and output (below) |

The model has six tools: `read`, `list`, `search` (regular expressions
over the files), `edit` (replace one piece of a file), `write` (a whole
file) and `run` (a command line with `/bin/sh`, without a terminal, stopped
after two minutes unless the model asks for longer). A file read or a command's output
that would take more than an eighth of the model's context is cut, the
start and end of the output kept, and `read` says where to read on.

What it may do without asking depends on the mode:

| Mode | Reading and searching | Edits | Commands |
|---|---|---|---|
| `ask` (the default) | yes | asks, showing the change (as a unified diff) | asks, showing the command |
| `auto` | yes | yes | yes |
| `read` | yes | never | never |

Anything outside the directory ttra was started in asks first in every
mode, reading too. A question is answered with `y` (this once), `a`
(from now on: every edit in this conversation, or every command that
starts with the same word and has no `;`, `|`, `$` and the like in it) or
`n`. When there is nobody to ask (a single turn with its input
redirected), what would ask is refused.
In `read` mode the model is not offered the tools that change files or
run commands at all.

On a terminal the conversation is in colour: tool calls coloured by
kind, an edit's diff in red and green, failures in red, code in the
answer in cyan. `NO_COLOR=1` (or output that is not a terminal) turns
that off.

In a conversation, Ctrl+C stops the turn, a command that is running
included; Ctrl+D or `/quit` leaves. A line that ends in `\` goes on on
the next. `/new` starts over, `/mode` changes the mode, `/compact`
replaces the conversation by the model's summary of it (ttra does that by
itself when three quarters of the model's context are in use; a model
that will not stop working to write it is asked again, with the
conversation as text and no tools), `/status`
shows the model, the conversation's file and the context in use.

If the directory has an `AGENTS.md`, the model gets it as the project's
instructions.

ttra keeps its files in `~/.config/ttra/` (or `$XDG_CONFIG_HOME/ttra/`):
`settings`, and `sessions/`, where every conversation is saved as it
goes, one JSON object per line. The settings are "name: value" lines:

| Setting | Default | |
|---|---|---|
| `endpoint` | `http://127.0.0.1:8000/v1` | the server; `$TTRA_ENDPOINT` and `-e` go before it |
| `model` | the server's | `$TTRA_MODEL`, `-m` |
| `apiKey` | none | sent as a bearer token; `$TTRA_API_KEY` |
| `mode` | `ask` | `--mode` |
| `contextSize` | asked from the server | tokens; set it where the server does not say |
| `commandTimeout` | `120` | seconds a command may run |
| `temperature`, `topP`, `topK`, `minP` | the server's | sampling; left out, the server's settings for the model apply |
| `reasoningEffort` | the server's | how hard the model thinks, in the model's own words (`low`, `high`, ...) |
| `sendThinking` | `true` | the model's thinking goes back with its messages, and the model's chat template decides whether it sees it again; `false` leaves it out |

Any of the last six can be set for one model alone with
`model.NAME.setting`, for example `model.qwen/qwen4-35b-a3b.topK: 20`;
the name is the server's (`ttra --models`), in any case. Such a line wins
over the plain setting, and an empty value takes it back to the server's.

The same tool call made a third time in one turn with the same result is
answered with a note telling the model to try another way or stop. When
the model writes a tool call as text and the server does not turn it into
a call, nothing runs and ttra says so: the server's tool-call parser or
chat template for that model is missing or out of date.

There is no TLS: the server must be reachable over `http://`.

`ttra --acp` is the same agent for a program instead of a person: an
editor that speaks the Agent Client Protocol, version 1, starts it and
sends prompts; the answer, the tool calls and the permission questions
come back as messages. Where the editor offers them, files are read and
written through it (so the model sees unsaved text, and its edits land in
open documents) and commands run in the editor's terminal. Sessions can
be loaded again (`session/load`), and the three modes are the protocol's
session modes. There is no MCP, no images and no authentication.

### High-resolution screens

Settings > Appearance > UI scale makes everything ttr draws larger: window
frames, the taskbar, menus, dialogs, notifications and icons. Pick 100,
125, 150, 175, 200, 250 or 300%. The setting is `uiScale` in the settings
file, and any whole number from 100 to 300 works there.

You choose fonts at their normal size, and ttr scales them. X bitmap fonts
exist only in some sizes, so ttr uses the nearest size that is installed.
If text stays small, the fonts are missing: see [Fonts](#fonts).

ttrt, ttrcode, ttrn and ttrv follow ttr's scale unless you set their own:
Settings > Appearance > UI scale in each, where "Same as ttr" is the
default. It scales their menus, dialogs (their buttons too) and scroll
bars, and the font they pick when you have not chosen one; a font you
choose stays the size you chose. A new scale applies to new ttrt windows
and the next start of the others.

Other programs have their own settings. For most of them, put this in
`~/.Xresources` (192 is 200% of the usual 96):

```
Xft.dpi: 192
Xcursor.size: 48
```

GTK 3 programs also read `GDK_SCALE=2`, and Qt programs read
`QT_SCALE_FACTOR=2`. Set these in `~/.xprofile` or in the script that
starts your session.

### Scroll bars

Every ttr program (ttr, ttrt, ttrcode, ttrm, ttrn, ttrv, ttrp) has the same
scroll bars, SGI's. On IRIX they are IRIS IM's own: the programs turn on
SGI's enhanced look (`*sgiMode`, `*useEnhancedSGILook`). Elsewhere ttr
draws Motif's scroll bars the same way:

- **Wide:** 19 pixels at 100%, as IRIX's are (Motif's are 11), growing
  with the UI scale. Sliders such as the volume control are as thick.
- **A slider to grab:** raised, with three grooves across its middle, and
  never shorter than twice the bar's width, however long the text.
- **Lit under the pointer:** the slider and the arrows light up when the
  pointer is over them; the slider stays lit while dragged. An arrow that
  cannot go further is dimmed.
- **Mouse:** button 1 on an arrow steps (held, it repeats); in the trough
  it pages towards the pointer until the slider is under it; on the
  slider it drags. Button 2 puts the slider's middle under the pointer
  and drags it. Ctrl+button 1 goes to the start or the end. The wheel
  over a scroll bar moves three steps, a page with Shift, Ctrl or Alt.

X resources still count: `*XmScrollBar.width: 15` makes them narrower in
every program, `TTRt*XmScrollBar.width` in one.

Settings > Appearance > Scroll bars sets two more things for ttr's own
menus and dialogs:

- **Arrows** at both ends, as Motif usually has them, or **together** at
  the bottom (or right) end, as on NeXT and Mac OS X.
- **Slider grip:** none, a line, ridges (the default, like SGI's) or a dot,
  on scroll bars and on sliders such as the volume control.

These need Motif 2.2 or later (Open Motif 2.3 and Motif 2.5 on Linux have
them); on IRIX SGI's look decides.

### Fonts

ttr uses the X server's own fonts (core fonts), as mwm does. Menus,
dialogs, window titles and the taskbar therefore all render the same way,
on Linux and on IRIX. Both bitmap fonts and scalable ones work:

- **Bitmap fonts** (the default Helvetica) come in fixed sizes. ttr uses
  the nearest size that is installed.
- **Scalable fonts**, Type1 and TrueType, are drawn by the X server at
  exactly the size asked for, which suits a large UI scale best. They are
  marked with `*` in the font lists on Settings > Appearance.

Every ttr program chooses fonts the same way: a family (with `*` for
scalable ones), a size from the sizes that family comes in (any for a
scalable one), Bold where it makes sense, and a preview. ttrt and
ttrcode list only fixed-width families.

If a font is not installed, ttr picks the nearest one that is, and says so
on its standard error. With only the X server's built-in `fixed` font,
text cannot get larger with the UI scale.

**What to install.** The classic bitmap fonts have Helvetica up to 34
pixels, which is enough for 250%:

| Distribution | Packages |
|---|---|
| Arch, CachyOS | `xorg-fonts-75dpi xorg-fonts-100dpi xorg-fonts-misc xorg-mkfontscale` (the `dist/arch` package depends on these) |
| Debian, Ubuntu | `xfonts-75dpi xfonts-100dpi xfonts-base` |
| Gentoo | `media-fonts/font-adobe-75dpi media-fonts/font-adobe-100dpi media-fonts/font-misc-misc` |

Good scalable fonts that look like Helvetica are Nimbus Sans (the URW
Type1 fonts: `gsfonts` on Arch, `fonts-urw-base35` on Debian,
`media-fonts/urw-fonts` on Gentoo), Liberation Sans and DejaVu Sans.

**Installed fonts and their index.** The X server never looks at font
files directly. In each font folder it reads a `fonts.dir` file that lists
the fonts there and their names, and a folder without that index is
useless to it. `mkfontscale` and `mkfontdir` write the index. Programs such
as Firefox and GTK or Qt applications do not need it, because they use
fontconfig, which reads the font files itself. That is why a TrueType font
can work in every other program but not in ttr.

When ttr starts, it adds every font folder that has an index to the X
server's font path, like `xset fp+`. It looks under `/usr/share/fonts`,
`/usr/share/X11/fonts`, `/usr/lib/X11/fonts` (IRIX),
`/usr/local/share/fonts`, `~/.local/share/fonts` and `~/.fonts`, and it
reports which folders it added. It also reports the folders that hold
fonts but have no index ("N font folders without fonts.dir"). This
matters because the X server only reads its font folders when it starts.
It leaves out the ones that were missing or empty then, and it never sees
folders nobody told it about, such as `/usr/share/fonts/dejavu`.

To index every font folder once, then use Start > Restart ttr:

```sh
for d in /usr/share/fonts/*/; do sudo mkfontscale "$d"; sudo mkfontdir "$d"; done
```

On Arch, `xorg-mkfontscale` indexes folders by itself when font packages
are installed, but not the ones that were installed before it.

**Font folders** in Settings > Appearance (the `fontPath` setting, folders
separated by colons) is only for fonts outside the folders listed above,
for example `/opt/myfonts`. Those folders need an index too.

**IRIX.** The X server in IRIX 6.5 has Type1 fonts in
`/usr/lib/X11/fonts/Type1`. If your release can also use TrueType fonts,
add their folder under Font folders.

`xset q` shows the font path, and `xlsfonts` lists the fonts (it is in
`xorg-xlsfonts` on Arch).

### Optional helper programs

The notification area uses common tools when they are installed:

- **Volume:** `wpctl` (PipeWire), `pactl` (PulseAudio) or `amixer` (ALSA).
  The volume menu also offers sound panels it finds, such as `pavucontrol`.
- **Removable drives:** `udisksctl` (udisks2), or `pmount`, or `udevil`, to
  mount drives without root. `eject` is used to eject drives.
- **Network:** network configuration programs it finds (for example
  `nm-connection-editor`), for the network menu.

## For developers

- [docs/wm-design.md](docs/wm-design.md) records the design decisions,
  including the C++ dialect: C++98 with no exceptions, RTTI, STL or iostreams.
- [AGENTS.md](AGENTS.md) holds the project principles.
- Builds must stay free of warnings with
  `g++ -std=c++98 -pedantic -Wall -Wextra` and with clang.
- Each object file has an explicit rule in the [Makefile](Makefile), so
  that every make works. A new source file needs an entry in `OBJS` and a
  rule.
- Third-party code lives in `third_party/` as pinned git submodules and is
  never edited in place.
- `tl/` is the terminal emulation library for the coming `ttrt` terminal
  emulator ([tl/DESIGN.md](tl/DESIGN.md)), `tp/` its pty and process
  layer and `tw/` its drawing engine ([tw/DESIGN.md](tw/DESIGN.md)); `tt/`
  puts the three together as a terminal pane any Motif program can embed
  ([tt/DESIGN.md](tt/DESIGN.md)). The application, `src/ttrt/`, is
  described in [ttrt/DESIGN.md](ttrt/DESIGN.md). `make
  tl-test tp-test` builds and runs their tests; `tools/irix-test.sh` does
  the same on the IRIX guest. tp has one implementation file per system:
  Linux and BSD use the default, IRIX builds with
  `TP_SYS=build-irix/tp_sys_irix.o` (the IRIX scripts pass it).
  `tl/unicode_data.cpp` is generated by `tools/gen_unicode.py` from the
  Unicode Character Database.
- `tv/` compares versions of a text: Myers' diff in linear space over
  lines or any sequence, white space ignored if asked, and the unified
  format ([tv/DESIGN.md](tv/DESIGN.md)). te, ta and ttrcode use it;
  `make tv-test` runs its tests.
- `ta/` is the agent library and `ttra` the agent
  ([ta/DESIGN.md](ta/DESIGN.md)); neither needs X. `make ttra` builds
  it and `make ta-test` runs the tests, which need no model server: the
  model's side is a recording, a script, and for the protocol a small
  HTTP server the test starts. `ta/client.h` is what a host links to run
  ttra: it never blocks, and hands a descriptor to the host's event loop.
- `td/` is the debugger library and `ttrdb` its command line, a
  prototype for now ([td/DESIGN.md](td/DESIGN.md)); the real debugger
  will be in ttrcode. `make ttrdb` builds it (it needs the libdwarf
  submodule), and `make td-test` runs its tests, ttrdb scripts in
  `td/test/` against small programs. Linux uses ptrace; IRIX builds with
  `TD_SYS=build-irix/td_target_irix.o` (`tools/irix-build.sh` passes it).

  ```sh
  build/ttrdb build/td_demo        # b main, r, n, s, f, bt, regs, help
  ```

  `p EXPR` prints a value (a C expression, as ttrcode's Watch takes it),
  `locals` the frame's variables, `e EXPR` a value's members or
  elements, `pt EXPR` its type, and `fr N` chooses the frame they look
  in. `w EXPR` stops when a value changes (a watchpoint; `d N` removes
  it, as a breakpoint).

  `ttrdb -c core [program]` reads a core file instead: the stack and
  values of a crashed program. Linux core files name their program;
  ttrdb reads IRIX core files on Linux too, given the program.
  `ttrdb -p PID` attaches to a running process; `detach` lets it go on.

  `t` lists the threads (the current one with `*`) and where each is,
  `t N` switches to thread N; a stop in another thread says so
  (`[Thread 2 (12345)]`). `b` takes C++ names as ttrcode's Break at does.
  On IRIX the threads are the kernel's: its libpthread can run several
  pthreads on one, and one waiting for its turn is not listed.

  `di` shows the frame's function as machine code, with its source
  lines and `=>` at the pc; `di FUNCTION` another function, `di ADDR
  [N]` N instructions from an address. `si` steps one instruction, `ni`
  one too but over calls.

  It reads the shared objects a program loads (`mods` lists them), so
  breakpoints, lines and backtraces work in libraries too; a breakpoint
  in a library not yet loaded waits for it. `dir DIR` says where to look
  for sources that are no longer where they were compiled.

- `src/ttrp/` is the pixel painter ([ttrp/DESIGN.md](ttrp/DESIGN.md)).
  `make ttrp-test` runs its core tests. `make build/ttrp_bench` builds a
  benchmark of its drawing (it needs a display; `ttrp_bench put` also
  puts each frame on the screen, `ttrp_bench check` prints hashes to
  compare two builds' output and checks the shape tools' damage).
  `TTRP_TRACE=1 ttrp` prints a line for every drag in the picture: the
  events handled, the time spent, the pixels drawn and how far behind
  the pointer ttrp was at the release.

When you add or change a feature that people use, update this README too.

## License

BSD 3-Clause. See [LICENSE](LICENSE).

ttrdb includes libdwarf (`third_party/libdwarf`,
https://github.com/davea42/libdwarf-code), which is under the GNU Lesser
General Public License 2.1; see its `COPYING`. On Linux it also includes
Zydis (`third_party/zydis` and `third_party/zycore`,
https://github.com/zyantific/zydis), its x86-64 disassembler, under the
MIT License; see their `LICENSE` files.

ttrcode includes libdwarf, Zydis (on Linux) and stb_image (MIT License
or public domain), and uses the system's Motif, X libraries, libpng,
libjpeg, giflib and libtiff; Help > About ttrcode lists them with their
licenses.
