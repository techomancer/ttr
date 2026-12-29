# To The Roots - portable Makefile.
#
# Plain make only: no pattern rules, no conditionals, no functions, no
# automatic variables except $@. Works with GNU make, BSD make and IRIX smake.
#
# Defaults are for Linux with gcc. Override on the command line, e.g.
#
#   make CXX=clang++
#   make B=build-irix CXX=CC WARNFLAGS= DBUS_CFLAGS= \
#        CXXFLAGS="-n32 -O2 -LANG:exceptions=OFF -no_prelink -ptused -woff 3970" \
#        CPPFLAGS="-Isrc -I/usr/Motif-2.1/include -DTTR_HAVE_XPM -DTTR_HAVE_SVG" \
#        LDFLAGS=-L/usr/Motif-2.1/lib32 LIBS="-lXm -lXt -lXpm -lX11 -lm" \
#        TP_SYS=build-irix/tp_sys_irix.o TF_SYS=build-irix/tf_sys_irix.o \
#        RAW_CPPFLAGS= RAW_LIBS= CC=cc CFLAGS=-n32
#                                     (IRIX 6.5, MIPSpro; see README "Building on IRIX")
#
# TTR_HAVE_XPM and TTR_HAVE_SVG enable icon files in those formats; drop
# the define (and library) to build without one. SVG uses the nanosvg
# submodule: git submodule update --init. PNG icons and the viewer's
# images go through ti, whose libraries are TI_CPPFLAGS and TI_LIBS.
#
# Every object has an explicit rule. When you add a source file, add its
# object to OBJS and give it a rule listing the headers it includes.

CXX = g++
CXXFLAGS = -std=c++98 -O2 -g -fno-exceptions -fno-rtti
# For the C sources of third-party libraries (zlib, bzip2).
CC = cc
CFLAGS = -O2 -g
WARNFLAGS = -pedantic -Wall -Wextra
CPPFLAGS = -Isrc -DTTR_HAVE_XPM -DTTR_HAVE_SVG -DTTR_HAVE_DBUS
# libdbus-1 for desktop notifications. Its include directories differ per
# distribution: make DBUS_CFLAGS="`pkg-config --cflags dbus-1`" if these
# are wrong, or drop -DTTR_HAVE_DBUS and -ldbus-1 to build without it.
DBUS_CFLAGS = -I/usr/include/dbus-1.0 -I/usr/lib64/dbus-1.0/include \
	-I/usr/lib/dbus-1.0/include -I/usr/lib/x86_64-linux-gnu/dbus-1.0/include
LDFLAGS =
LIBS = -lXm -lXt -lXpm -ldbus-1 -lX11 -lm
# tw's renderers: the soft one uses MIT-SHM (libXext), the GL one OpenGL
# 1.1 through GLX. Without OpenGL: make GL_CPPFLAGS= GL_LIBS= (the gl
# renderer is then absent and -renderer gl falls back to soft).
GL_CPPFLAGS = -DTTR_HAVE_GL
GL_LIBS = -lGL
TW_LIBS = -lXext $(GL_LIBS)

# make install: the program and the session launcher go to BINDIR, the
# session file to XSESSIONDIR, where display managers look for sessions,
# the color themes to DATADIR/schemes, the icons to ICONDIR (the hicolor
# theme every desktop falls back to) and the programs' menu entries to
# APPDIR. DESTDIR is prepended to all of them, for packaging.
PREFIX = /usr
BINDIR = $(PREFIX)/bin
XSESSIONDIR = $(PREFIX)/share/xsessions
DATADIR = $(PREFIX)/share/ttr
ICONDIR = $(PREFIX)/share/icons/hicolor/scalable/apps
APPDIR = $(PREFIX)/share/applications
# ttrc's own files (the tc shell function); ttrc does not need ttr.
TTRC_DATADIR = $(PREFIX)/share/ttrc
# Where tic puts ttrt's compiled terminfo entry. Empty: tic's own default,
# the system directory every user's curses reads (/usr/share/lib/terminfo
# on IRIX, /usr/share/terminfo with ncurses). With DESTDIR it is never the
# system's: TERMINFO_DIR under DESTDIR, or DESTDIR/PREFIX/share/terminfo
# when it is empty (IRIX packages name /usr/share/lib/terminfo). The
# directory goes to tic as -o: ncurses built to ignore TERMINFO for root
# (Arch's) would write the system directory under makepkg's fakeroot. IRIX's
# tic has no -o and gets TERMINFO.
TERMINFO_DIR =
DESTDIR =

B = build
COMPILE = $(CXX) $(CPPFLAGS) $(CXXFLAGS) $(WARNFLAGS)

OBJS = $(B)/main.o \
	$(B)/core_apps.o \
	$(B)/core_audio.o \
	$(B)/core_color.o \
	$(B)/core_frame.o \
	$(B)/core_geom.o \
	$(B)/core_icon.o \
	$(B)/core_launch.o \
	$(B)/core_net.o \
	$(B)/core_painter.o \
	$(B)/core_scale.o \
	$(B)/core_settings.o \
	$(B)/core_shortcuts.o \
	$(B)/core_startup.o \
	$(B)/core_storage.o \
	$(B)/core_str.o \
	$(B)/core_switcher.o \
	$(B)/core_text.o \
	$(B)/core_theme.o \
	$(B)/core_xdgautostart.o \
	$(B)/shell_colorpicker.o \
	$(B)/shell_colorspage.o \
	$(B)/shell_netstatus.o \
	$(B)/shell_notifier.o \
	$(B)/shell_notifysrc.o \
	$(B)/shell_pickers.o \
	$(B)/shell_quicklaunch.o \
	$(B)/shell_runcmd.o \
	$(B)/shell_settings.o \
	$(B)/shell_shell.o \
	$(B)/shell_shortcutsdlg.o \
	$(B)/shell_startmenu.o \
	$(B)/shell_startuppage.o \
	$(B)/shell_storagemenu.o \
	$(B)/shell_taskbar.o \
	$(B)/shell_tray.o \
	$(B)/shell_volume.o \
	$(B)/shell_winmenu.o \
	$(B)/x11_config.o \
	$(B)/x11_hints.o \
	$(B)/x11_iconload.o \
	$(B)/x11_keys.o \
	$(B)/x11_svg.o \
	$(B)/x11_wm.o \
	$(B)/x11_xpainter.o

# The shared core's headers; defined before any rule lists them (make
# expands prerequisites as it reads them).
CORE_H = $(TH_H) src/core/port.h src/core/vector.h src/core/str.h src/core/geom.h \
	src/core/color.h src/core/painter.h src/core/frame.h src/core/wmlink.h \
	src/core/text.h src/core/icon.h src/core/apps.h src/core/switcher.h \
	src/core/settings.h src/core/shortcuts.h src/core/launch.h \
	src/core/startup.h src/core/xdgautostart.h src/core/scale.h \
	src/core/theme.h \
	src/core/audio.h src/core/net.h src/core/storage.h src/core/notify.h

all: $(B)/ttr $(B)/ttrt $(B)/ttrc $(B)/ttre $(B)/ttrcode $(B)/ttrv $(B)/ttrp $(B)/ttrm $(B)/ttrn \
	$(B)/ttrf

$(B)/ttr: $(OBJS) $(B)/libth.a $(B)/libti.a $(B)/libtx.a
	$(CXX) $(CXXFLAGS) $(LDFLAGS) -o $@ $(OBJS) $(B)/libth.a $(B)/libti.a $(B)/libtx.a $(TI_LIBS) \
		$(LIBS)

$(B)/.dir:
	mkdir -p $(B)
	touch $@

# tl, the terminal emulation library (tl/DESIGN.md): libtl.a and its tests.
# "make tl-test" builds and runs the tests; "make $(B)/tl_test" only
# builds them (on IRIX the binary must be copied off the NFS share to run).
TL_OBJS = $(B)/tl_charset.o \
	$(B)/tl_grid.o \
	$(B)/tl_image.o \
	$(B)/tl_input.o \
	$(B)/tl_kitty.o \
	$(B)/tl_parser.o \
	$(B)/tl_prompt.o \
	$(B)/tl_selection.o \
	$(B)/tl_style.o \
	$(B)/tl_terminal.o \
	$(B)/tl_unicode.o \
	$(B)/tl_unicode_data.o \
	$(B)/tl_view.o
TL_TEST_OBJS = $(B)/tl_test_main.o \
	$(B)/tl_test_image.o \
	$(B)/tl_test_parser.o \
	$(B)/tl_test_prompt.o \
	$(B)/tl_test_terminal.o \
	$(B)/tl_test_unicode.o \
	$(B)/tl_test_view.o \
	$(B)/tl_test_vterm.o
TL_TERMINAL_H = tl/terminal.h tl/buffer.h tl/charset.h tl/grid.h tl/host.h tl/image.h \
	tl/input.h tl/parser.h tl/prompt.h tl/style.h tl/unicode.h tl/view.h tl/port.h
AR = ar

$(B)/libtl.a: $(TL_OBJS)
	rm -f $@
	$(AR) rc $@ $(TL_OBJS)

$(B)/tl_test: $(B)/libtl.a $(TL_TEST_OBJS)
	$(CXX) $(CXXFLAGS) $(LDFLAGS) -o $@ $(TL_TEST_OBJS) $(B)/libtl.a

tl-test: $(B)/tl_test
	$(B)/tl_test -d tl/test/data -v third_party/libvterm/t

# tp, ptys and child processes (ttrt/DESIGN.md section 4). TP_SYS is the
# per-system implementation: tp_sys_posix.o (Linux, BSD) or tp_sys_irix.o
# (IRIX: make TP_SYS=$(B)/tp_sys_irix.o). "make tp-test" builds and runs
# the tests.
TP_SYS = $(B)/tp_sys_posix.o
TP_OBJS = $(B)/tp_pty.o \
	$(B)/tp_process.o \
	$(TP_SYS)

$(B)/libtp.a: $(TP_OBJS)
	rm -f $@
	$(AR) rc $@ $(TP_OBJS)

$(B)/tp_test: $(B)/libtp.a $(B)/tp_test_tp.o
	$(CXX) $(CXXFLAGS) $(LDFLAGS) -o $@ $(B)/tp_test_tp.o $(B)/libtp.a

tp-test: $(B)/tp_test
	$(B)/tp_test

$(B)/tp_pty.o: $(B)/.dir tp/pty.cpp tp/tp.h tp/sys.h
	$(COMPILE) -c tp/pty.cpp -o $@
$(B)/tp_process.o: $(B)/.dir tp/process.cpp tp/tp.h tp/sys.h
	$(COMPILE) -c tp/process.cpp -o $@
$(B)/tp_sys_posix.o: $(B)/.dir tp/sys_posix.cpp tp/sys.h
	$(COMPILE) -c tp/sys_posix.cpp -o $@
$(B)/tp_sys_irix.o: $(B)/.dir tp/sys_irix.cpp tp/sys.h
	$(COMPILE) -c tp/sys_irix.cpp -o $@
$(B)/tp_test_tp.o: $(B)/.dir tp/test/test_tp.cpp tp/tp.h
	$(COMPILE) -c tp/test/test_tp.cpp -o $@

# tw, the text window drawing engine and its TwGrid widget (tw/DESIGN.md).
TW_OBJS = $(B)/tw_backgrounds.o \
	$(B)/tw_bdf.o \
	$(B)/tw_canvas_widget.o \
	$(B)/tw_core_render.o \
	$(B)/tw_fonts.o \
	$(B)/tw_gl_render.o \
	$(B)/tw_glyphs.o \
	$(B)/tw_grid_widget.o \
	$(B)/tw_palette.o \
	$(B)/tw_pixelformat.o \
	$(B)/tw_sdf.o \
	$(B)/tw_soft_render.o \
	$(B)/tw_ximage.o \
	$(B)/tw_surface.o \
	$(B)/tw_visual.o
TW_H = tw/tw.h tw/ximage.h tw/bdf.h tw/fonts.h tw/glyphs.h tw/renderer.h tw/palette.h tw/surface.h \
	tw/backgrounds.h tw/sdf.h tw/pixelformat.h

$(B)/libtw.a: $(TW_OBJS)
	rm -f $@
	$(AR) rc $@ $(TW_OBJS)

$(B)/tw_bdf.o: $(B)/.dir tw/bdf.cpp tw/bdf.h tw/tw.h
	$(COMPILE) -c tw/bdf.cpp -o $@
$(B)/tw_sdf.o: $(B)/.dir tw/sdf.cpp $(TW_H)
	$(COMPILE) -c tw/sdf.cpp -o $@
$(B)/tw_glyphs.o: $(B)/.dir tw/glyphs.cpp $(TW_H)
	$(COMPILE) -c tw/glyphs.cpp -o $@
$(B)/tw_core_render.o: $(B)/.dir tw/core_render.cpp $(TW_H)
	$(COMPILE) -c tw/core_render.cpp -o $@
$(B)/tw_fonts.o: $(B)/.dir tw/fonts.cpp tw/fonts.h tw/bdf.h tw/tw.h
	$(COMPILE) -c tw/fonts.cpp -o $@
$(B)/tw_canvas_widget.o: $(B)/.dir tw/canvas_widget.cpp tw/canvas_widget.h
	$(COMPILE) -c tw/canvas_widget.cpp -o $@
$(B)/tw_grid_widget.o: $(B)/.dir tw/grid_widget.cpp tw/grid_widget.h $(TW_H)
	$(COMPILE) -c tw/grid_widget.cpp -o $@
$(B)/tw_palette.o: $(B)/.dir tw/palette.cpp tw/palette.h tw/tw.h
	$(COMPILE) -c tw/palette.cpp -o $@
$(B)/tw_pixelformat.o: $(B)/.dir tw/pixelformat.cpp $(TW_H)
	$(COMPILE) -c tw/pixelformat.cpp -o $@
$(B)/tw_surface.o: $(B)/.dir tw/surface.cpp $(TW_H)
	$(COMPILE) -c tw/surface.cpp -o $@
$(B)/tw_soft_render.o: $(B)/.dir tw/soft_render.cpp $(TW_H)
	$(COMPILE) -c tw/soft_render.cpp -o $@
$(B)/tw_ximage.o: $(B)/.dir tw/ximage.cpp $(TW_H)
	$(COMPILE) -c tw/ximage.cpp -o $@
$(B)/tw_gl_render.o: $(B)/.dir tw/gl_render.cpp $(TW_H)
	$(COMPILE) $(GL_CPPFLAGS) -c tw/gl_render.cpp -o $@
$(B)/tw_backgrounds.o: $(B)/.dir tw/backgrounds.cpp $(TW_H)
	$(COMPILE) $(GL_CPPFLAGS) -c tw/backgrounds.cpp -o $@
$(B)/tw_visual.o: $(B)/.dir tw/visual.cpp $(TW_H)
	$(COMPILE) -c tw/visual.cpp -o $@

# The Unicode fonts ttrt draws with where the X server has none (IRIX): the
# public domain X.org misc-fixed fonts in their ISO 10646 BDF form.
TW_FONTS = third_party/misc-misc/6x13.bdf third_party/misc-misc/6x13B.bdf \
	third_party/misc-misc/7x13.bdf third_party/misc-misc/7x13B.bdf \
	third_party/misc-misc/7x14.bdf third_party/misc-misc/7x14B.bdf \
	third_party/misc-misc/8x13.bdf third_party/misc-misc/8x13B.bdf \
	third_party/misc-misc/9x15.bdf third_party/misc-misc/9x15B.bdf \
	third_party/misc-misc/9x18.bdf third_party/misc-misc/9x18B.bdf \
	third_party/misc-misc/10x20.bdf third_party/misc-misc/6x12.bdf \
	third_party/misc-misc/6x10.bdf third_party/misc-misc/6x9.bdf \
	third_party/misc-misc/5x8.bdf third_party/misc-misc/5x7.bdf

# Print the font list (for packaging scripts).
tw-fonts:
	@echo $(TW_FONTS)

# tw tests that need no display: "make tw-test".
TW_TEST_OBJS = $(B)/tw_bdf.o $(B)/tw_fonts.o $(B)/tw_glyphs.o $(B)/tw_test_tw.o

$(B)/tw_test: $(TW_TEST_OBJS)
	$(CXX) $(CXXFLAGS) $(LDFLAGS) -o $@ $(TW_TEST_OBJS) -lX11

tw-test: $(B)/tw_test
	$(B)/tw_test third_party/misc-misc

$(B)/tw_test_tw.o: $(B)/.dir tw/test/test_tw.cpp $(TW_H)
	$(COMPILE) -c tw/test/test_tw.cpp -o $@

# tw_bench: a renderer's frames per second on a synthetic screen (needs a
# display; tw/test/bench_tw.cpp says how to run it).
$(B)/tw_bench: $(B)/tw_bench_tw.o $(B)/libtw.a
	$(CXX) $(CXXFLAGS) $(LDFLAGS) -o $@ $(B)/tw_bench_tw.o $(B)/libtw.a $(TW_LIBS) -lX11 -lm

$(B)/tw_bench_tw.o: $(B)/.dir tw/test/bench_tw.cpp $(TW_H)
	$(COMPILE) $(GL_CPPFLAGS) -c tw/test/bench_tw.cpp -o $@

# sdf_lab: the same text drawn 1-bit, box-filtered and from distance
# fields, for comparing (tw/DESIGN.md section 4.6; needs a display).
$(B)/sdf_lab: $(B)/.dir tw/test/sdf_lab.cpp
	$(CXX) $(CXXFLAGS) $(WARNFLAGS) -o $@ tw/test/sdf_lab.cpp $(LDFLAGS) -lX11 -lm

# tu, the terminal UI library (ttrc/DESIGN.md section 3): libtu.a and its
# tests. It reads terminfo itself; no curses. "make tu-test" runs them.
TU_OBJS = $(B)/tu_capnames.o \
	$(B)/tu_input.o \
	$(B)/tu_widgets.o \
	$(B)/tu_screen.o \
	$(B)/tu_term.o \
	$(B)/tu_terminfo.o \
	$(B)/tu_theme.o \
	$(B)/tu_tparm.o
TU_H = tu/tu.h tu/capnames.h tu/input.h tu/screen.h tu/term.h tu/terminfo.h \
	tu/tparm.h tu/widgets.h tu/theme.h tl/port.h

$(B)/libtu.a: $(TU_OBJS)
	rm -f $@
	$(AR) rc $@ $(TU_OBJS)

$(B)/tu_capnames.o: $(B)/.dir tu/capnames.cpp tu/capnames.h
	$(COMPILE) -c tu/capnames.cpp -o $@
$(B)/tu_widgets.o: $(B)/.dir tu/widgets.cpp $(TU_H)
	$(COMPILE) -c tu/widgets.cpp -o $@
$(B)/tu_input.o: $(B)/.dir tu/input.cpp $(TU_H)
	$(COMPILE) -c tu/input.cpp -o $@
$(B)/tu_screen.o: $(B)/.dir tu/screen.cpp $(TU_H) tl/unicode.h
	$(COMPILE) -c tu/screen.cpp -o $@
$(B)/tu_term.o: $(B)/.dir tu/term.cpp $(TU_H)
	$(COMPILE) -c tu/term.cpp -o $@
$(B)/tu_terminfo.o: $(B)/.dir tu/terminfo.cpp $(TU_H)
	$(COMPILE) -c tu/terminfo.cpp -o $@
$(B)/tu_theme.o: $(B)/.dir tu/theme.cpp $(TU_H)
	$(COMPILE) -c tu/theme.cpp -o $@
$(B)/tu_tparm.o: $(B)/.dir tu/tparm.cpp tu/tparm.h
	$(COMPILE) -c tu/tparm.cpp -o $@

$(B)/tu_test: $(B)/tu_test_tu.o $(B)/libtu.a $(B)/libtl.a
	$(CXX) $(CXXFLAGS) $(LDFLAGS) -o $@ $(B)/tu_test_tu.o $(B)/libtu.a $(B)/libtl.a

tu-test: $(B)/tu_test
	$(B)/tu_test

$(B)/tu_test_tu.o: $(B)/.dir tu/test/test_tu.cpp $(TU_H) $(TL_TERMINAL_H)
	$(COMPILE) -c tu/test/test_tu.cpp -o $@

# tv, the differences between versions of a text (tv/DESIGN.md):
# libtv.a and its tests. "make tv-test" runs them.
TV_OBJS = $(B)/tv_diff.o \
	$(B)/tv_inline.o \
	$(B)/tv_merge.o \
	$(B)/tv_text.o
TV_H = tv/diff.h tv/merge.h

$(B)/libtv.a: $(TV_OBJS)
	rm -f $@
	$(AR) rc $@ $(TV_OBJS)

$(B)/tv_diff.o: $(B)/.dir tv/diff.cpp $(TV_H)
	$(COMPILE) -c tv/diff.cpp -o $@
$(B)/tv_inline.o: $(B)/.dir tv/inline.cpp $(TV_H)
	$(COMPILE) -c tv/inline.cpp -o $@
$(B)/tv_merge.o: $(B)/.dir tv/merge.cpp $(TV_H)
	$(COMPILE) -c tv/merge.cpp -o $@
$(B)/tv_text.o: $(B)/.dir tv/text.cpp $(TV_H)
	$(COMPILE) -c tv/text.cpp -o $@

$(B)/tv_test: $(B)/tv_test_tv.o $(B)/libtv.a
	$(CXX) $(CXXFLAGS) $(LDFLAGS) -o $@ $(B)/tv_test_tv.o $(B)/libtv.a

tv-test: $(B)/tv_test
	$(B)/tv_test

$(B)/tv_test_tv.o: $(B)/.dir tv/test/test_tv.cpp $(TV_H)
	$(COMPILE) -c tv/test/test_tv.cpp -o $@

# "make tv-bench": tv on big texts (ttrm/DESIGN.md section 4.4).
$(B)/tv_bench: $(B)/tv_bench_tv.o $(B)/libtv.a
	$(CXX) $(CXXFLAGS) $(LDFLAGS) -o $@ $(B)/tv_bench_tv.o $(B)/libtv.a

tv-bench: $(B)/tv_bench
	$(B)/tv_bench

$(B)/tv_bench_tv.o: $(B)/.dir tv/test/bench_tv.cpp $(TV_H)
	$(COMPILE) -c tv/test/bench_tv.cpp -o $@

# te, the text editing core shared by ttrc's editor and ttrcode
# (te/DESIGN.md): libte.a and its tests. "make te-test" runs them.
TE_OBJS = $(B)/te_diff.o \
	$(B)/te_document.o \
	$(B)/te_file.o \
	$(B)/te_syntax.o \
	$(B)/te_view.o
TE_H = $(TV_H) te/diff.h te/document.h te/file.h te/syntax.h te/view.h tl/port.h

$(B)/libte.a: $(TE_OBJS)
	rm -f $@
	$(AR) rc $@ $(TE_OBJS)

$(B)/te_diff.o: $(B)/.dir te/diff.cpp $(TE_H)
	$(COMPILE) -c te/diff.cpp -o $@
$(B)/te_document.o: $(B)/.dir te/document.cpp $(TE_H)
	$(COMPILE) -c te/document.cpp -o $@
$(B)/te_file.o: $(B)/.dir te/file.cpp $(TE_H)
	$(COMPILE) -c te/file.cpp -o $@
$(B)/te_syntax.o: $(B)/.dir te/syntax.cpp $(TE_H)
	$(COMPILE) -c te/syntax.cpp -o $@
$(B)/te_view.o: $(B)/.dir te/view.cpp $(TE_H) tl/unicode.h
	$(COMPILE) -c te/view.cpp -o $@

$(B)/te_test: $(B)/te_test_te.o $(B)/libte.a $(B)/libtv.a $(B)/libtl.a
	$(CXX) $(CXXFLAGS) $(LDFLAGS) -o $@ $(B)/te_test_te.o $(B)/libte.a $(B)/libtv.a \
		$(B)/libtl.a

te-test: $(B)/te_test
	$(B)/te_test

$(B)/te_test_te.o: $(B)/.dir te/test/test_te.cpp $(TE_H)
	$(COMPILE) -c te/test/test_te.cpp -o $@

# tx, Motif pieces every ttr program shares (tx/DESIGN.md): the font
# chooser, Settings pages, dock panes.
TX_OBJS = $(B)/tx_appicon.o \
	$(B)/tx_dock.o \
	$(B)/tx_fontchooser.o \
	$(B)/tx_pages.o \
	$(B)/tx_pixmap.o \
	$(B)/tx_scale.o \
	$(B)/tx_scrollbar.o \
	$(B)/tx_textfield.o \
	$(B)/tx_toolbar.o \
	$(B)/tx_ttr.o \
	$(B)/tx_window.o
TX_H = tx/appicon.h tx/dock.h tx/fontchooser.h tx/dialog.h tx/pages.h tx/pixmap.h tx/scale.h tx/scrollbar.h \
	tx/textfield.h tx/toolbar.h tx/ttr.h tx/window.h src/core/str.h src/core/vector.h

$(B)/libtx.a: $(TX_OBJS)
	rm -f $@
	$(AR) rc $@ $(TX_OBJS)

$(B)/tx_dock.o: $(B)/.dir tx/dock.cpp $(TX_H) src/core/scale.h
	$(COMPILE) -c tx/dock.cpp -o $@
$(B)/tx_fontchooser.o: $(B)/.dir tx/fontchooser.cpp $(TX_H)
	$(COMPILE) -c tx/fontchooser.cpp -o $@
$(B)/tx_pages.o: $(B)/.dir tx/pages.cpp $(TX_H) src/core/scale.h
	$(COMPILE) -c tx/pages.cpp -o $@
$(B)/tx_scale.o: $(B)/.dir tx/scale.cpp $(TX_H) src/core/scale.h
	$(COMPILE) -c tx/scale.cpp -o $@
$(B)/tx_scrollbar.o: $(B)/.dir tx/scrollbar.cpp $(TX_H) src/core/scale.h
	$(COMPILE) -c tx/scrollbar.cpp -o $@

$(B)/tx_textfield.o: $(B)/.dir tx/textfield.cpp $(TX_H)
	$(COMPILE) -c tx/textfield.cpp -o $@
$(B)/tx_ttr.o: $(B)/.dir tx/ttr.cpp $(TX_H) src/core/scale.h src/core/settings.h
	$(COMPILE) -c tx/ttr.cpp -o $@
$(B)/tx_appicon.o: $(B)/.dir tx/appicon.cpp $(TX_H) src/x11/svg.h src/core/port.h
	$(COMPILE) -c tx/appicon.cpp -o $@
$(B)/tx_pixmap.o: $(B)/.dir tx/pixmap.cpp $(TX_H) src/core/port.h
	$(COMPILE) -c tx/pixmap.cpp -o $@
$(B)/tx_toolbar.o: $(B)/.dir tx/toolbar.cpp $(TX_H) src/x11/svg.h src/core/port.h src/core/scale.h
	$(COMPILE) -c tx/toolbar.cpp -o $@
$(B)/tx_window.o: $(B)/.dir tx/window.cpp $(TX_H)
	$(COMPILE) -c tx/window.cpp -o $@

# The programs' icons (data/icons/) built in as C strings, for
# tx::set_app_icon: $(B)/icon_<name>.h defines k_icon_<name>.
$(B)/icon_ttrt.h: $(B)/.dir data/icons/ttrt.svg
	{ echo 'static const char k_icon_ttrt[] ='; \
	  sed -e 's/\\/\\\\/g' -e 's/"/\\"/g' -e 's/^/"/' -e 's/$$/\\n"/' data/icons/ttrt.svg; \
	  echo ';'; } > $@
$(B)/icon_ttrcode.h: $(B)/.dir data/icons/ttrcode.svg
	{ echo 'static const char k_icon_ttrcode[] ='; \
	  sed -e 's/\\/\\\\/g' -e 's/"/\\"/g' -e 's/^/"/' -e 's/$$/\\n"/' data/icons/ttrcode.svg; \
	  echo ';'; } > $@
$(B)/icon_ttrm.h: $(B)/.dir data/icons/ttrm.svg
	{ echo 'static const char k_icon_ttrm[] ='; \
	  sed -e 's/\\/\\\\/g' -e 's/"/\\"/g' -e 's/^/"/' -e 's/$$/\\n"/' data/icons/ttrm.svg; \
	  echo ';'; } > $@
$(B)/icon_ttrn.h: $(B)/.dir data/icons/ttrn.svg
	{ echo 'static const char k_icon_ttrn[] ='; \
	  sed -e 's/\\/\\\\/g' -e 's/"/\\"/g' -e 's/^/"/' -e 's/$$/\\n"/' data/icons/ttrn.svg; \
	  echo ';'; } > $@
$(B)/icon_ttrf.h: $(B)/.dir data/icons/ttrf.svg
	{ echo 'static const char k_icon_ttrf[] ='; \
	  sed -e 's/\\/\\\\/g' -e 's/"/\\"/g' -e 's/^/"/' -e 's/$$/\\n"/' data/icons/ttrf.svg; \
	  echo ';'; } > $@
$(B)/icon_ttrv.h: $(B)/.dir data/icons/ttrv.svg
	{ echo 'static const char k_icon_ttrv[] ='; \
	  sed -e 's/\\/\\\\/g' -e 's/"/\\"/g' -e 's/^/"/' -e 's/$$/\\n"/' data/icons/ttrv.svg; \
	  echo ';'; } > $@
$(B)/icon_ttrp.h: $(B)/.dir data/icons/ttrp.svg
	{ echo 'static const char k_icon_ttrp[] ='; \
	  sed -e 's/\\/\\\\/g' -e 's/"/\\"/g' -e 's/^/"/' -e 's/$$/\\n"/' data/icons/ttrp.svg; \
	  echo ';'; } > $@

# The toolbar icons (data/icons/tool/, drawn by tools/toolicons.py) as
# C strings: $(B)/icons_tool.h defines k_tool_<name> for each.
TOOL_ICONS = data/icons/tool/actual.svg data/icons/tool/back.svg data/icons/tool/copy.svg \
	data/icons/tool/cut.svg data/icons/tool/delete.svg data/icons/tool/details.svg \
	data/icons/tool/fit.svg data/icons/tool/forward.svg data/icons/tool/fullscreen.svg \
	data/icons/tool/info.svg data/icons/tool/next.svg data/icons/tool/paste.svg \
	data/icons/tool/previous.svg data/icons/tool/refresh.svg data/icons/tool/rotleft.svg \
	data/icons/tool/rotright.svg data/icons/tool/settings.svg data/icons/tool/thumbnails.svg \
	data/icons/tool/up.svg data/icons/tool/view.svg data/icons/tool/zoomin.svg \
	data/icons/tool/zoomout.svg
$(B)/icons_tool.h: $(B)/.dir $(TOOL_ICONS)
	rm -f $@
	for f in $(TOOL_ICONS); do \
	  n=`basename $$f .svg`; \
	  { echo "static const char k_tool_$$n[] ="; \
	    sed -e 's/\\/\\\\/g' -e 's/"/\\"/g' -e 's/^/"/' -e 's/$$/\\n"/' $$f; \
	    echo ';'; } >> $@; \
	done

# tx_demo shows the font chooser (needs a display).
$(B)/tx_demo: $(B)/tx_demo.o $(B)/libtx.a $(B)/core_str.o
	$(CXX) $(CXXFLAGS) $(LDFLAGS) -o $@ $(B)/tx_demo.o $(B)/libtx.a $(B)/core_str.o $(LIBS)

$(B)/tx_demo.o: $(B)/.dir tx/test/demo.cpp $(TX_H)
	$(COMPILE) -c tx/test/demo.cpp -o $@

# th, ttr's colours for every ttr program (th/DESIGN.md): UI themes, text
# colour schemes, and their Motif glue (th_motif.o). "make th-test" runs
# its tests.
TH_OBJS = $(B)/th_th.o \
	$(B)/th_theme.o \
	$(B)/th_scheme.o \
	$(B)/th_motif.o
TH_H = th/th.h th/theme.h th/scheme.h th/motif.h th/internal.h

$(B)/libth.a: $(TH_OBJS)
	rm -f $@
	$(AR) rc $@ $(TH_OBJS)

$(B)/th_th.o: $(B)/.dir th/th.cpp $(TH_H)
	$(COMPILE) -DTTR_DATADIR=\"$(DATADIR)\" -c th/th.cpp -o $@
$(B)/th_theme.o: $(B)/.dir th/theme.cpp $(TH_H)
	$(COMPILE) -c th/theme.cpp -o $@
$(B)/th_scheme.o: $(B)/.dir th/scheme.cpp $(TH_H)
	$(COMPILE) -c th/scheme.cpp -o $@
$(B)/th_motif.o: $(B)/.dir th/motif.cpp $(TH_H)
	$(COMPILE) -c th/motif.cpp -o $@

$(B)/th_test: $(B)/th_test_th.o $(B)/libth.a
	$(CXX) $(CXXFLAGS) $(LDFLAGS) -o $@ $(B)/th_test_th.o $(B)/libth.a

th-test: $(B)/th_test
	$(B)/th_test

$(B)/th_test_th.o: $(B)/.dir th/test/test_th.cpp $(TH_H)
	$(COMPILE) -c th/test/test_th.cpp -o $@

# ti, ttr's images (ti/DESIGN.md): decoders and terminal encodings.
# TI_CPPFLAGS names the image libraries the build has and TI_LIBS links
# them; a format without its library uses the built-in decoder
# (stb_image, third_party/stb), and TIFF has none. STB_CFLAGS: extra C
# flags for stb_image (-fwrapv: its IDCT overflows on damaged files;
# IRIX: STB_CFLAGS=-c99). "make ti-test" runs its tests.
TI_CPPFLAGS = -DTTR_HAVE_PNG -DTTR_HAVE_JPEG -DTTR_HAVE_GIF -DTTR_HAVE_TIFF
TI_LIBS = -lpng -ljpeg -lgif -ltiff
STB_CFLAGS = -fwrapv
# Camera raw files through libraw: ti_raw.o, outside libti.a so only the
# programs that want them (ttrv) link RAW_LIBS. Without libraw (IRIX):
# make RAW_CPPFLAGS= RAW_LIBS=. libraw.h declares its C++ class too,
# which throws: -fexceptions for this one file (ti calls the C API).
RAW_CPPFLAGS = -DTTR_HAVE_RAW -fexceptions
RAW_LIBS = -lraw_r
# Threads, for the programs that decode in several (ttrv) and ti's test.
THREAD_LIBS = -lpthread
TI_OBJS = $(B)/ti_image.o \
	$(B)/ti_png.o \
	$(B)/ti_jpeg.o \
	$(B)/ti_gif.o \
	$(B)/ti_tiff.o \
	$(B)/ti_sgi.o \
	$(B)/ti_probe.o \
	$(B)/ti_xpm.o \
	$(B)/ti_builtin.o \
	$(B)/ti_stb_image.o \
	$(B)/ti_stb_image_write.o \
	$(B)/ti_encode.o \
	$(B)/ti_exif.o \
	$(B)/ti_term.o \
	$(B)/ti_indexed.o \
	$(B)/ti_quant.o \
	$(B)/ti_write.o \
	$(B)/ti_lzw.o \
	$(B)/ti_ilbm.o \
	$(B)/ti_pcx.o \
	$(B)/ti_bmp.o \
	$(B)/ti_pnm.o
TI_H = ti/ti.h ti/term.h ti/internal.h

$(B)/libti.a: $(TI_OBJS)
	rm -f $@
	$(AR) rc $@ $(TI_OBJS)

$(B)/ti_image.o: $(B)/.dir ti/image.cpp $(TI_H)
	$(COMPILE) $(TI_CPPFLAGS) -c ti/image.cpp -o $@
$(B)/ti_png.o: $(B)/.dir ti/png.cpp $(TI_H)
	$(COMPILE) $(TI_CPPFLAGS) -c ti/png.cpp -o $@
$(B)/ti_jpeg.o: $(B)/.dir ti/jpeg.cpp $(TI_H)
	$(COMPILE) $(TI_CPPFLAGS) -c ti/jpeg.cpp -o $@
$(B)/ti_gif.o: $(B)/.dir ti/gif.cpp $(TI_H)
	$(COMPILE) $(TI_CPPFLAGS) -c ti/gif.cpp -o $@
$(B)/ti_raw.o: $(B)/.dir ti/raw.cpp $(TI_H)
	$(COMPILE) $(RAW_CPPFLAGS) -c ti/raw.cpp -o $@
$(B)/ti_tiff.o: $(B)/.dir ti/tiff.cpp $(TI_H)
	$(COMPILE) $(TI_CPPFLAGS) -c ti/tiff.cpp -o $@
$(B)/ti_sgi.o: $(B)/.dir ti/sgi.cpp $(TI_H)
	$(COMPILE) -c ti/sgi.cpp -o $@
$(B)/ti_probe.o: $(B)/.dir ti/probe.cpp $(TI_H)
	$(COMPILE) -c ti/probe.cpp -o $@
$(B)/ti_xpm.o: $(B)/.dir ti/xpm.cpp $(TI_H)
	$(COMPILE) -c ti/xpm.cpp -o $@
$(B)/ti_builtin.o: $(B)/.dir ti/builtin.cpp $(TI_H)
	$(COMPILE) -c ti/builtin.cpp -o $@
$(B)/ti_stb_image.o: $(B)/.dir ti/third/stb_image.c third_party/stb/stb_image.h
	$(CC) $(CFLAGS) $(STB_CFLAGS) -c ti/third/stb_image.c -o $@
$(B)/ti_stb_image_write.o: $(B)/.dir ti/third/stb_image_write.c third_party/stb/stb_image_write.h
	$(CC) $(CFLAGS) $(STB_CFLAGS) -c ti/third/stb_image_write.c -o $@
$(B)/ti_exif.o: $(B)/.dir ti/exif.cpp $(TI_H)
	$(COMPILE) -c ti/exif.cpp -o $@
$(B)/ti_encode.o: $(B)/.dir ti/encode.cpp $(TI_H)
	$(COMPILE) -c ti/encode.cpp -o $@
$(B)/ti_term.o: $(B)/.dir ti/term.cpp $(TI_H)
	$(COMPILE) -c ti/term.cpp -o $@
$(B)/ti_indexed.o: $(B)/.dir ti/indexed.cpp $(TI_H)
	$(COMPILE) -c ti/indexed.cpp -o $@
$(B)/ti_quant.o: $(B)/.dir ti/quant.cpp $(TI_H)
	$(COMPILE) -c ti/quant.cpp -o $@
$(B)/ti_write.o: $(B)/.dir ti/write.cpp $(TI_H)
	$(COMPILE) -c ti/write.cpp -o $@
$(B)/ti_lzw.o: $(B)/.dir ti/lzw.cpp $(TI_H)
	$(COMPILE) -c ti/lzw.cpp -o $@
$(B)/ti_ilbm.o: $(B)/.dir ti/ilbm.cpp $(TI_H)
	$(COMPILE) -c ti/ilbm.cpp -o $@
$(B)/ti_pcx.o: $(B)/.dir ti/pcx.cpp $(TI_H)
	$(COMPILE) -c ti/pcx.cpp -o $@
$(B)/ti_bmp.o: $(B)/.dir ti/bmp.cpp $(TI_H)
	$(COMPILE) -c ti/bmp.cpp -o $@
$(B)/ti_pnm.o: $(B)/.dir ti/pnm.cpp $(TI_H)
	$(COMPILE) -c ti/pnm.cpp -o $@

$(B)/ti_test: $(B)/ti_test_ti.o $(B)/libti.a
	$(CXX) $(CXXFLAGS) $(LDFLAGS) -o $@ $(B)/ti_test_ti.o $(B)/libti.a $(TI_LIBS) -lm $(THREAD_LIBS)

ti-test: $(B)/ti_test
	$(B)/ti_test

$(B)/ti_test_ti.o: $(B)/.dir ti/test/test_ti.cpp $(TI_H)
	$(COMPILE) -c ti/test/test_ti.cpp -o $@

# tf, ttrc's file systems (ttrc/DESIGN.md section 5): libtf.a and its
# tests. TF_SYS is the per-system part: tf_sys_linux.o or tf_sys_irix.o
# (IRIX: make TF_SYS=$(B)/tf_sys_irix.o).
TF_SYS = $(B)/tf_sys_linux.o
TF_OBJS = $(B)/tf_archive.o \
	$(B)/tf_local.o \
	$(B)/tf_ops.o \
	$(B)/tf_path.o \
	$(B)/tf_trash.o \
	$(B)/tf_vfs.o \
	$(B)/tf_zlib.o \
	$(B)/tf_zlib_inflate.o \
	$(B)/tf_zlib_inffast.o \
	$(B)/tf_zlib_inftrees.o \
	$(B)/tf_bzip2.o \
	$(TF_SYS)
TF_H = tf/tf.h tf/archive.h tf/ops.h tf/path.h tf/sys.h tf/trash.h tf/vfs.h tl/port.h

$(B)/libtf.a: $(TF_OBJS)
	rm -f $@
	$(AR) rc $@ $(TF_OBJS)

$(B)/tf_local.o: $(B)/.dir tf/local.cpp $(TF_H)
	$(COMPILE) -c tf/local.cpp -o $@
$(B)/tf_archive.o: $(B)/.dir tf/archive.cpp $(TF_H)
	$(COMPILE) -c tf/archive.cpp -o $@
$(B)/tf_vfs.o: $(B)/.dir tf/vfs.cpp $(TF_H)
	$(COMPILE) -c tf/vfs.cpp -o $@
# zlib and bzip2 (third_party, pinned) through their wrappers in tf/third.
$(B)/tf_zlib.o: $(B)/.dir tf/third/zlib.c
	$(CC) $(CFLAGS) -c tf/third/zlib.c -o $@
$(B)/tf_zlib_inflate.o: $(B)/.dir tf/third/zlib_inflate.c
	$(CC) $(CFLAGS) -c tf/third/zlib_inflate.c -o $@
$(B)/tf_zlib_inffast.o: $(B)/.dir tf/third/zlib_inffast.c
	$(CC) $(CFLAGS) -c tf/third/zlib_inffast.c -o $@
$(B)/tf_zlib_inftrees.o: $(B)/.dir tf/third/zlib_inftrees.c
	$(CC) $(CFLAGS) -c tf/third/zlib_inftrees.c -o $@
$(B)/tf_bzip2.o: $(B)/.dir tf/third/bzip2.c
	$(CC) $(CFLAGS) -c tf/third/bzip2.c -o $@
$(B)/tf_ops.o: $(B)/.dir tf/ops.cpp $(TF_H)
	$(COMPILE) -c tf/ops.cpp -o $@
$(B)/tf_path.o: $(B)/.dir tf/path.cpp $(TF_H)
	$(COMPILE) -c tf/path.cpp -o $@
$(B)/tf_trash.o: $(B)/.dir tf/trash.cpp $(TF_H)
	$(COMPILE) -c tf/trash.cpp -o $@
$(B)/tf_sys_linux.o: $(B)/.dir tf/sys_linux.cpp $(TF_H)
	$(COMPILE) -c tf/sys_linux.cpp -o $@
$(B)/tf_sys_irix.o: $(B)/.dir tf/sys_irix.cpp $(TF_H)
	$(COMPILE) -c tf/sys_irix.cpp -o $@

$(B)/tf_test: $(B)/tf_test_tf.o $(B)/libtf.a
	$(CXX) $(CXXFLAGS) $(LDFLAGS) -o $@ $(B)/tf_test_tf.o $(B)/libtf.a

tf-test: $(B)/tf_test
	$(B)/tf_test tf/test/data

$(B)/tf_test_tf.o: $(B)/.dir tf/test/test_tf.cpp $(TF_H)
	$(COMPILE) -c tf/test/test_tf.cpp -o $@

# ta, agents (ta/DESIGN.md), and ttra, the agent. Neither needs X.
# "make ta-test" builds and runs the tests.
TA_H = $(TV_H) ta/buf.h ta/json.h ta/http.h ta/message.h ta/provider.h ta/tools.h \
	ta/session.h ta/agent.h ta/settings.h ta/rpc.h ta/acp.h ta/client.h \
	ta/render.h
TA_OBJS = $(B)/ta_buf.o \
	$(B)/ta_json.o \
	$(B)/ta_http.o \
	$(B)/ta_message.o \
	$(B)/ta_provider.o \
	$(B)/ta_tools.o \
	$(B)/ta_session.o \
	$(B)/ta_agent.o \
	$(B)/ta_settings.o \
	$(B)/ta_rpc.o \
	$(B)/ta_acp.o \
	$(B)/ta_client.o \
	$(B)/ta_render.o

$(B)/libta.a: $(TA_OBJS)
	rm -f $@
	$(AR) rc $@ $(TA_OBJS)

$(B)/ta_buf.o: $(B)/.dir ta/buf.cpp $(TA_H)
	$(COMPILE) -c ta/buf.cpp -o $@
$(B)/ta_json.o: $(B)/.dir ta/json.cpp $(TA_H)
	$(COMPILE) -c ta/json.cpp -o $@
$(B)/ta_http.o: $(B)/.dir ta/http.cpp $(TA_H)
	$(COMPILE) -c ta/http.cpp -o $@
$(B)/ta_message.o: $(B)/.dir ta/message.cpp $(TA_H)
	$(COMPILE) -c ta/message.cpp -o $@
$(B)/ta_provider.o: $(B)/.dir ta/provider.cpp $(TA_H)
	$(COMPILE) -c ta/provider.cpp -o $@
$(B)/ta_tools.o: $(B)/.dir ta/tools.cpp $(TA_H)
	$(COMPILE) -c ta/tools.cpp -o $@
$(B)/ta_session.o: $(B)/.dir ta/session.cpp $(TA_H)
	$(COMPILE) -c ta/session.cpp -o $@
$(B)/ta_agent.o: $(B)/.dir ta/agent.cpp $(TA_H)
	$(COMPILE) -c ta/agent.cpp -o $@
$(B)/ta_settings.o: $(B)/.dir ta/settings.cpp $(TA_H)
	$(COMPILE) -c ta/settings.cpp -o $@
$(B)/ta_rpc.o: $(B)/.dir ta/rpc.cpp $(TA_H)
	$(COMPILE) -c ta/rpc.cpp -o $@
$(B)/ta_acp.o: $(B)/.dir ta/acp.cpp $(TA_H)
	$(COMPILE) -c ta/acp.cpp -o $@
$(B)/ta_client.o: $(B)/.dir ta/client.cpp $(TA_H)
	$(COMPILE) -c ta/client.cpp -o $@
$(B)/ta_render.o: $(B)/.dir ta/render.cpp $(TA_H)
	$(COMPILE) -c ta/render.cpp -o $@
$(B)/ta_test_ta.o: $(B)/.dir ta/test/test_ta.cpp $(TA_H)
	$(COMPILE) -c ta/test/test_ta.cpp -o $@

$(B)/ta_test: $(B)/libta.a $(B)/libtv.a $(B)/ta_test_ta.o
	$(CXX) $(CXXFLAGS) $(LDFLAGS) -o $@ $(B)/ta_test_ta.o $(B)/libta.a $(B)/libtv.a -lm

$(B)/ta_test_acp.o: $(B)/.dir ta/test/test_acp.cpp $(TA_H)
	$(COMPILE) -c ta/test/test_acp.cpp -o $@
$(B)/ta_acp_test: $(B)/libta.a $(B)/libtv.a $(B)/ta_test_acp.o
	$(CXX) $(CXXFLAGS) $(LDFLAGS) -o $@ $(B)/ta_test_acp.o $(B)/libta.a $(B)/libtv.a -lm

ta-test: $(B)/ta_test $(B)/ta_acp_test $(B)/ttra
	$(B)/ta_test -d ta/test/data
	$(B)/ta_acp_test $(B)/ttra

ttra: $(B)/ttra
$(B)/ttra: $(B)/ttra_main.o $(B)/libta.a $(B)/libtv.a
	$(CXX) $(CXXFLAGS) $(LDFLAGS) -o $@ $(B)/ttra_main.o $(B)/libta.a $(B)/libtv.a -lm
$(B)/ttra_main.o: $(B)/.dir src/ttra/main.cpp $(TA_H)
	$(COMPILE) -c src/ttra/main.cpp -o $@

# td, the debugger library (td/DESIGN.md), and ttrdb, its command line.
# DWARF through libdwarf (third_party/libdwarf, pinned, LGPL 2.1), built
# with td/third/libdwarf/config.h. Its sources cannot share one wrapper
# (their headers have no include guards), so the rule compiles each in a
# loop; dwarf_line.c and dwarf_print_lines.c go through wrappers in
# td/third. LIBDWARF_CFLAGS: -c99 for MIPSpro.
# TD_SYS: td_target_linux.o (ptrace) or td_target_irix.o (/proc).
# TD_X86: x86-64 instructions through Zydis (third_party/zydis and
# third_party/zycore, pinned, MIT, C99, built through td/third/zydis*.c);
# IRIX has no use for them: TD_X86=build-irix/td_disasm_nox86.o.
LIBDWARF_CFLAGS =
# For td/module.cpp, which includes libdwarf's C header: its 64-bit types
# are long long, which g++ -pedantic warns about in C++98. Empty for
# MIPSpro.
TD_DWARF_FLAGS = -Wno-long-long
LIBDWARF_DIR = third_party/libdwarf/src/lib/libdwarf
LIBDWARF_SRC = \
	third_party/libdwarf/src/lib/libdwarf/dwarf_64machoread.c \
	third_party/libdwarf/src/lib/libdwarf/dwarf_abbrev.c \
	third_party/libdwarf/src/lib/libdwarf/dwarf_alloc.c \
	third_party/libdwarf/src/lib/libdwarf/dwarf_arange.c \
	third_party/libdwarf/src/lib/libdwarf/dwarf_crc32.c \
	third_party/libdwarf/src/lib/libdwarf/dwarf_crc.c \
	third_party/libdwarf/src/lib/libdwarf/dwarf_debugaddr.c \
	third_party/libdwarf/src/lib/libdwarf/dwarf_debuglink.c \
	third_party/libdwarf/src/lib/libdwarf/dwarf_debugnames.c \
	third_party/libdwarf/src/lib/libdwarf/dwarf_debug_sup.c \
	third_party/libdwarf/src/lib/libdwarf/dwarf_die_deliv.c \
	third_party/libdwarf/src/lib/libdwarf/dwarf_dsc.c \
	third_party/libdwarf/src/lib/libdwarf/dwarf_elf_load_headers.c \
	third_party/libdwarf/src/lib/libdwarf/dwarf_elfread.c \
	third_party/libdwarf/src/lib/libdwarf/dwarf_elf_rel_detector.c \
	third_party/libdwarf/src/lib/libdwarf/dwarf_error.c \
	third_party/libdwarf/src/lib/libdwarf/dwarf_fill_in_attr_form.c \
	third_party/libdwarf/src/lib/libdwarf/dwarf_find_sigref.c \
	third_party/libdwarf/src/lib/libdwarf/dwarf_fission_to_cu.c \
	third_party/libdwarf/src/lib/libdwarf/dwarf_form.c \
	third_party/libdwarf/src/lib/libdwarf/dwarf_form_class_names.c \
	third_party/libdwarf/src/lib/libdwarf/dwarf_frame2.c \
	third_party/libdwarf/src/lib/libdwarf/dwarf_frame.c \
	third_party/libdwarf/src/lib/libdwarf/dwarf_frame_cfa_read.c \
	third_party/libdwarf/src/lib/libdwarf/dwarf_frame_iter.c \
	third_party/libdwarf/src/lib/libdwarf/dwarf_gdbindex.c \
	third_party/libdwarf/src/lib/libdwarf/dwarf_generic_init.c \
	third_party/libdwarf/src/lib/libdwarf/dwarf_global.c \
	third_party/libdwarf/src/lib/libdwarf/dwarf_gnu_index.c \
	third_party/libdwarf/src/lib/libdwarf/dwarf_groups.c \
	third_party/libdwarf/src/lib/libdwarf/dwarf_harmless.c \
	third_party/libdwarf/src/lib/libdwarf/dwarf_init_finish.c \
	third_party/libdwarf/src/lib/libdwarf/dwarf_leb.c \
	third_party/libdwarf/src/lib/libdwarf/dwarf_lname_version.c \
	third_party/libdwarf/src/lib/libdwarf/dwarf_local_malloc.c \
	third_party/libdwarf/src/lib/libdwarf/dwarf_locationop_read.c \
	third_party/libdwarf/src/lib/libdwarf/dwarf_loc.c \
	third_party/libdwarf/src/lib/libdwarf/dwarf_loclists.c \
	third_party/libdwarf/src/lib/libdwarf/dwarf_lvn_name.c \
	third_party/libdwarf/src/lib/libdwarf/dwarf_machoread.c \
	third_party/libdwarf/src/lib/libdwarf/dwarf_macro5.c \
	third_party/libdwarf/src/lib/libdwarf/dwarf_macro.c \
	third_party/libdwarf/src/lib/libdwarf/dwarf_memcpy_swap.c \
	third_party/libdwarf/src/lib/libdwarf/dwarf_names.c \
	third_party/libdwarf/src/lib/libdwarf/dwarf_object_detector.c \
	third_party/libdwarf/src/lib/libdwarf/dwarf_object_read_common.c \
	third_party/libdwarf/src/lib/libdwarf/dwarf_peread.c \
	third_party/libdwarf/src/lib/libdwarf/dwarf_query.c \
	third_party/libdwarf/src/lib/libdwarf/dwarf_ranges.c \
	third_party/libdwarf/src/lib/libdwarf/dwarf_rnglists.c \
	third_party/libdwarf/src/lib/libdwarf/dwarf_safe_arithmetic.c \
	third_party/libdwarf/src/lib/libdwarf/dwarf_safe_strcpy.c \
	third_party/libdwarf/src/lib/libdwarf/dwarf_secname_ck.c \
	third_party/libdwarf/src/lib/libdwarf/dwarf_seekr.c \
	third_party/libdwarf/src/lib/libdwarf/dwarf_setup_sections.c \
	third_party/libdwarf/src/lib/libdwarf/dwarf_string.c \
	third_party/libdwarf/src/lib/libdwarf/dwarf_stringsection.c \
	third_party/libdwarf/src/lib/libdwarf/dwarf_str_offsets.c \
	third_party/libdwarf/src/lib/libdwarf/dwarf_tied.c \
	third_party/libdwarf/src/lib/libdwarf/dwarf_tsearchhash.c \
	third_party/libdwarf/src/lib/libdwarf/dwarf_util.c \
	third_party/libdwarf/src/lib/libdwarf/dwarf_xu_index.c \
	td/third/libdwarf_line.c td/third/libdwarf_print_lines.c

$(B)/libdwarf.a: $(B)/.dir td/third/libdwarf/config.h
	rm -rf $(B)/libdwarf && mkdir -p $(B)/libdwarf
	top=`pwd`; for f in $(LIBDWARF_SRC); do \
		o=$(B)/libdwarf/`basename $$f .c`.o; \
		echo "  CC $$f"; \
		$(CC) $(CFLAGS) $(LIBDWARF_CFLAGS) -I$$top/td/third/libdwarf \
			-I$$top/$(LIBDWARF_DIR) -c $$top/$$f -o $$o || exit 1; \
	done
	rm -f $@
	$(AR) rc $@ $(B)/libdwarf/*.o

TD_SYS = $(B)/td_target_linux.o
TD_X86 = $(B)/td_disasm_x86.o $(B)/td_zydis.o $(B)/td_zydis_att.o $(B)/td_zydis_intel.o
TD_OBJS = $(B)/td_arch.o $(B)/td_core.o $(B)/td_demangle.o $(B)/td_disasm.o \
	$(B)/td_disasm_mips.o $(B)/td_elf.o $(B)/td_expr.o $(B)/td_info.o \
	$(B)/td_module.o $(B)/td_session.o $(B)/td_source.o $(B)/td_text.o $(B)/td_value.o \
	$(B)/td_watch.o $(TD_SYS) $(TD_X86)
TD_H = td/td.h td/target.h td/core.h td/demangle.h td/disasm.h td/elf.h td/info.h td/module.h \
	td/session.h \
	td/source.h td/value.h src/core/str.h src/core/vector.h src/core/port.h

$(B)/libtd.a: $(TD_OBJS)
	rm -f $@
	$(AR) rc $@ $(TD_OBJS)

$(B)/td_arch.o: $(B)/.dir td/arch.cpp $(TD_H)
	$(COMPILE) -c td/arch.cpp -o $@
$(B)/td_core.o: $(B)/.dir td/core.cpp $(TD_H)
	$(COMPILE) -c td/core.cpp -o $@
$(B)/td_demangle.o: $(B)/.dir td/demangle.cpp $(TD_H)
	$(COMPILE) -c td/demangle.cpp -o $@
$(B)/td_disasm.o: $(B)/.dir td/disasm.cpp $(TD_H)
	$(COMPILE) -c td/disasm.cpp -o $@
$(B)/td_disasm_mips.o: $(B)/.dir td/disasm_mips.cpp $(TD_H)
	$(COMPILE) -c td/disasm_mips.cpp -o $@
$(B)/td_disasm_nox86.o: $(B)/.dir td/disasm_nox86.cpp $(TD_H)
	$(COMPILE) -c td/disasm_nox86.cpp -o $@
ZYDIS_INC = -Ithird_party/zydis/include -Ithird_party/zycore/include -Ithird_party/zydis/src
$(B)/td_disasm_x86.o: $(B)/.dir td/disasm_x86.cpp $(TD_H)
	$(COMPILE) -isystem third_party/zydis/include -isystem third_party/zycore/include \
		-c td/disasm_x86.cpp -o $@
$(B)/td_zydis.o: $(B)/.dir td/third/zydis.c td/third/zydis_config.h
	$(CC) $(CFLAGS) $(ZYDIS_INC) -c td/third/zydis.c -o $@
$(B)/td_zydis_att.o: $(B)/.dir td/third/zydis_att.c td/third/zydis_config.h
	$(CC) $(CFLAGS) $(ZYDIS_INC) -c td/third/zydis_att.c -o $@
$(B)/td_zydis_intel.o: $(B)/.dir td/third/zydis_intel.c td/third/zydis_config.h
	$(CC) $(CFLAGS) $(ZYDIS_INC) -c td/third/zydis_intel.c -o $@
$(B)/td_elf.o: $(B)/.dir td/elf.cpp $(TD_H)
	$(COMPILE) -c td/elf.cpp -o $@
$(B)/td_module.o: $(B)/.dir td/module.cpp $(TD_H) $(B)/libdwarf.a
	$(COMPILE) $(TD_DWARF_FLAGS) -I$(LIBDWARF_DIR) -c td/module.cpp -o $@
$(B)/td_info.o: $(B)/.dir td/info.cpp $(TD_H) $(B)/libdwarf.a
	$(COMPILE) $(TD_DWARF_FLAGS) -I$(LIBDWARF_DIR) -c td/info.cpp -o $@
$(B)/td_value.o: $(B)/.dir td/value.cpp $(TD_H) $(B)/libdwarf.a
	$(COMPILE) $(TD_DWARF_FLAGS) -I$(LIBDWARF_DIR) -c td/value.cpp -o $@
$(B)/td_expr.o: $(B)/.dir td/expr.cpp $(TD_H)
	$(COMPILE) -c td/expr.cpp -o $@
$(B)/td_text.o: $(B)/.dir td/text.cpp $(TD_H)
	$(COMPILE) -c td/text.cpp -o $@
$(B)/td_session.o: $(B)/.dir td/session.cpp $(TD_H)
	$(COMPILE) -c td/session.cpp -o $@
$(B)/td_watch.o: $(B)/.dir td/watch.cpp $(TD_H)
	$(COMPILE) -c td/watch.cpp -o $@
$(B)/td_source.o: $(B)/.dir td/source.cpp $(TD_H)
	$(COMPILE) -c td/source.cpp -o $@
$(B)/td_target_linux.o: $(B)/.dir td/target_linux.cpp $(TD_H)
	$(COMPILE) -c td/target_linux.cpp -o $@
$(B)/td_target_irix.o: $(B)/.dir td/target_irix.cpp $(TD_H)
	$(COMPILE) -c td/target_irix.cpp -o $@

ttrdb: $(B)/ttrdb
$(B)/ttrdb: $(B)/ttrdb_main.o $(B)/libtd.a $(B)/libdwarf.a $(B)/core_str.o
	$(CXX) $(CXXFLAGS) $(LDFLAGS) -o $@ $(B)/ttrdb_main.o $(B)/libtd.a $(B)/libdwarf.a \
		$(B)/core_str.o
$(B)/ttrdb_main.o: $(B)/.dir src/ttrdb/main.cpp $(TD_H)
	$(COMPILE) -c src/ttrdb/main.cpp -o $@

# The programs the tests debug, built with debug information and no
# optimisation (TD_TEST_CFLAGS), and the scripts in td/test.
TD_TEST_CFLAGS = -g -O0
# The test shared library: position-independent code (MIPSpro's is
# already) and its soname (IRIX: TD_TEST_SONAME="-soname libtdshlib.so").
TD_TEST_PIC = -fPIC
TD_TEST_SONAME = -Wl,-soname,libtdshlib.so
# dlopen's library (IRIX: in libc, TD_TEST_DLLIBS=).
TD_TEST_DLLIBS = -ldl
$(B)/td_demo: $(B)/td_demo.o $(B)/td_demo_util.o
	$(CC) $(TD_TEST_CFLAGS) -o $@ $(B)/td_demo.o $(B)/td_demo_util.o
$(B)/td_demo.o: $(B)/.dir td/test/progs/demo.c
	$(CC) $(TD_TEST_CFLAGS) -c td/test/progs/demo.c -o $@
$(B)/td_demo_util.o: $(B)/.dir td/test/progs/demo_util.c
	$(CC) $(TD_TEST_CFLAGS) -c td/test/progs/demo_util.c -o $@
$(B)/td_crash: $(B)/td_crash.o
	$(CC) $(TD_TEST_CFLAGS) -o $@ $(B)/td_crash.o
$(B)/td_crash.o: $(B)/.dir td/test/progs/crash.c
	$(CC) $(TD_TEST_CFLAGS) -c td/test/progs/crash.c -o $@

$(B)/td_values: $(B)/td_values.o
	$(CC) $(TD_TEST_CFLAGS) -o $@ $(B)/td_values.o
$(B)/td_values.o: $(B)/.dir td/test/progs/values.c
	$(CC) $(TD_TEST_CFLAGS) -c td/test/progs/values.c -o $@

$(B)/td_watch: $(B)/td_watch_prog.o
	$(CC) $(TD_TEST_CFLAGS) -o $@ $(B)/td_watch_prog.o
$(B)/td_watch_prog.o: $(B)/.dir td/test/progs/watch.c
	$(CC) $(TD_TEST_CFLAGS) -c td/test/progs/watch.c -o $@

# Threads (IRIX: pthreads are in libpthread too).
TD_TEST_THREADLIBS = -lpthread
$(B)/td_threads: $(B)/td_threads.o
	$(CC) $(TD_TEST_CFLAGS) -o $@ $(B)/td_threads.o $(TD_TEST_THREADLIBS)
$(B)/td_threads.o: $(B)/.dir td/test/progs/threads.c
	$(CC) $(TD_TEST_CFLAGS) -c td/test/progs/threads.c -o $@

# C++ (MIPSpro's CC on IRIX).
$(B)/td_cpp: $(B)/td_cpp.o
	$(CXX) $(TD_TEST_CFLAGS) -o $@ $(B)/td_cpp.o
$(B)/td_cpp.o: $(B)/.dir td/test/progs/cpp.cpp
	$(CXX) $(TD_TEST_CFLAGS) -c td/test/progs/cpp.cpp -o $@

$(B)/td_spin: $(B)/td_spin.o
	$(CC) $(TD_TEST_CFLAGS) -o $@ $(B)/td_spin.o $(TD_TEST_THREADLIBS)
$(B)/td_spin.o: $(B)/.dir td/test/progs/spin.c
	$(CC) $(TD_TEST_CFLAGS) -c td/test/progs/spin.c -o $@

$(B)/libtdshlib.so: $(B)/td_shlib.o
	$(CC) $(TD_TEST_CFLAGS) -shared $(TD_TEST_SONAME) -o $@ $(B)/td_shlib.o
$(B)/td_shlib.o: $(B)/.dir td/test/progs/shlib.c
	$(CC) $(TD_TEST_CFLAGS) $(TD_TEST_PIC) -c td/test/progs/shlib.c -o $@
$(B)/td_shmain: $(B)/td_shmain.o $(B)/libtdshlib.so
	$(CC) $(TD_TEST_CFLAGS) -o $@ $(B)/td_shmain.o -L$(B) -ltdshlib
$(B)/td_shmain.o: $(B)/.dir td/test/progs/shmain.c
	$(CC) $(TD_TEST_CFLAGS) -c td/test/progs/shmain.c -o $@

$(B)/td_dlmain: $(B)/td_dlmain.o $(B)/libtdshlib.so
	$(CC) $(TD_TEST_CFLAGS) -o $@ $(B)/td_dlmain.o $(TD_TEST_DLLIBS)
$(B)/td_dlmain.o: $(B)/.dir td/test/progs/dlmain.c
	$(CC) $(TD_TEST_CFLAGS) -c td/test/progs/dlmain.c -o $@

td-test: $(B)/ttrdb $(B)/td_demo $(B)/td_crash $(B)/td_shmain $(B)/td_dlmain $(B)/td_values \
	$(B)/td_watch $(B)/td_threads $(B)/td_spin $(B)/td_cpp
	sh td/test/run.sh $(B)

# ttrc, To The Roots Commander (ttrc/DESIGN.md): tu + tf (+ tl) on a
# character terminal; no X.
TTRC_OBJS = $(B)/ttrc_main.o \
	$(B)/ttrc_app.o \
	$(B)/ttrc_commands.o \
	$(B)/ttrc_config.o \
	$(B)/ttrc_panel.o \
	$(B)/ttrc_shell.o \
	$(B)/ttrc_viewer.o \
	$(B)/core_settings.o \
	$(B)/core_str.o
TTRC_H = src/ttrc/app.h src/ttrc/cmdline.h src/ttrc/config.h src/ttrc/panel.h src/ttrc/shell.h \
	src/ttrc/theme.h src/ttrc/viewer.h $(TU_H) $(TF_H) $(TL_TERMINAL_H) tp/tp.h \
	src/core/str.h src/core/vector.h ti/ti.h ti/term.h

ttrc: $(B)/ttrc

$(B)/ttrc: $(TTRC_OBJS) $(B)/libtu.a $(B)/libtf.a $(B)/libtl.a $(B)/libtp.a $(B)/libti.a
	$(CXX) $(CXXFLAGS) $(LDFLAGS) -o $@ $(TTRC_OBJS) $(B)/libtu.a $(B)/libtf.a \
		$(B)/libtl.a $(B)/libtp.a $(B)/libti.a $(TI_LIBS)

$(B)/ttrc_main.o: $(B)/.dir src/ttrc/main.cpp $(TTRC_H)
	$(COMPILE) -c src/ttrc/main.cpp -o $@
# ttrc-drive runs ttrc on a pty and checks its screen through tl; the
# scripts in src/ttrc/test/ use it. "make ttrc-test" runs them.
$(B)/ttrc_drive: $(B)/ttrc_test_drive.o $(B)/libtl.a $(B)/libtp.a
	$(CXX) $(CXXFLAGS) $(LDFLAGS) -o $@ $(B)/ttrc_test_drive.o $(B)/libtl.a $(B)/libtp.a
$(B)/ttrc_test_drive.o: $(B)/.dir src/ttrc/test/drive.cpp $(TL_TERMINAL_H) tp/tp.h
	$(COMPILE) -c src/ttrc/test/drive.cpp -o $@

ttrc-test: $(B)/ttrc $(B)/ttre $(B)/ttrc_drive
	sh src/ttrc/test/run.sh $(B)

# ttre, the editor (ttre/DESIGN.md): te + tu, standalone; ttrc's F4 runs
# it. "make ttre-test" drives it on a pty with ttrc_drive.
TTRE_OBJS = $(B)/ttre_main.o \
	$(B)/ttre_editor.o \
	$(B)/ttre_settings.o \
	$(B)/core_settings.o \
	$(B)/core_str.o
TTRE_H = src/ttre/editor.h src/ttre/settings.h $(TU_H) $(TE_H) $(TH_H) src/core/str.h \
	src/core/settings.h

ttre: $(B)/ttre

$(B)/ttre: $(TTRE_OBJS) $(B)/libtu.a $(B)/libte.a $(B)/libth.a $(B)/libtl.a
	$(CXX) $(CXXFLAGS) $(LDFLAGS) -o $@ $(TTRE_OBJS) $(B)/libtu.a $(B)/libte.a \
		$(B)/libth.a $(B)/libtl.a

$(B)/ttre_main.o: $(B)/.dir src/ttre/main.cpp $(TTRE_H)
	$(COMPILE) -c src/ttre/main.cpp -o $@
$(B)/ttre_editor.o: $(B)/.dir src/ttre/editor.cpp $(TTRE_H)
	$(COMPILE) -c src/ttre/editor.cpp -o $@
$(B)/ttre_settings.o: $(B)/.dir src/ttre/settings.cpp $(TTRE_H)
	$(COMPILE) -c src/ttre/settings.cpp -o $@

ttre-test: $(B)/ttre $(B)/ttrc_drive
	sh src/ttre/test/run.sh $(B)

$(B)/ttrc_app.o: $(B)/.dir src/ttrc/app.cpp $(TTRC_H)
	$(COMPILE) -c src/ttrc/app.cpp -o $@
$(B)/ttrc_commands.o: $(B)/.dir src/ttrc/commands.cpp $(TTRC_H)
	$(COMPILE) -c src/ttrc/commands.cpp -o $@
$(B)/ttrc_config.o: $(B)/.dir src/ttrc/config.cpp $(TTRC_H) src/core/settings.h
	$(COMPILE) -c src/ttrc/config.cpp -o $@
$(B)/ttrc_shell.o: $(B)/.dir src/ttrc/shell.cpp $(TTRC_H)
	$(COMPILE) -c src/ttrc/shell.cpp -o $@
$(B)/ttrc_panel.o: $(B)/.dir src/ttrc/panel.cpp $(TTRC_H)
	$(COMPILE) -c src/ttrc/panel.cpp -o $@
$(B)/ttrc_viewer.o: $(B)/.dir src/ttrc/viewer.cpp $(TTRC_H)
	$(COMPILE) -c src/ttrc/viewer.cpp -o $@

# tt, the terminal pane (tt/DESIGN.md): a tl::Terminal in a TwGrid with
# its scroll bar, running a program on a tp::Pty. ttrt and ttrcode use it.
TT_OBJS = $(B)/tt_pane.o \
	$(B)/tt_source.o
TT_H = tt/pane.h tt/source.h tw/grid_widget.h $(TW_H) $(TL_TERMINAL_H) tp/tp.h ti/ti.h

$(B)/libtt.a: $(TT_OBJS)
	rm -f $@
	$(AR) rc $@ $(TT_OBJS)

$(B)/tt_pane.o: $(B)/.dir tt/pane.cpp $(TT_H)
	$(COMPILE) -c tt/pane.cpp -o $@
$(B)/tt_source.o: $(B)/.dir tt/source.cpp tt/source.h tw/tw.h $(TL_TERMINAL_H)
	$(COMPILE) -c tt/source.cpp -o $@

# ttrt, the terminal (ttrt/DESIGN.md): one tt pane in a Motif window.
TTRT_OBJS = $(B)/ttrt_main.o \
	$(B)/ttrt_settingsdlg.o \
	$(B)/x11_svg.o \
	$(B)/core_color.o \
	$(B)/core_scale.o \
	$(B)/core_settings.o \
	$(B)/core_str.o \
	$(B)/core_text.o \
	$(B)/core_theme.o \
	$(B)/shell_colorpicker.o
TTRT_H = src/ttrt/settings.h src/ttrt/settingsdlg.h $(TT_H) $(TX_H)

ttrt: $(B)/ttrt

$(B)/ttrt: $(TTRT_OBJS) $(B)/libtt.a $(B)/libtw.a $(B)/libtl.a $(B)/libtp.a $(B)/libth.a \
		$(B)/libti.a $(B)/libtx.a
	$(CXX) $(CXXFLAGS) $(LDFLAGS) -o $@ $(TTRT_OBJS) $(B)/libtt.a $(B)/libtw.a \
		$(B)/libtl.a $(B)/libtp.a $(B)/libth.a $(B)/libti.a $(B)/libtx.a $(TI_LIBS) $(TW_LIBS) $(LIBS)

$(B)/ttrt_main.o: $(B)/.dir src/ttrt/main.cpp $(TTRT_H) $(CORE_H) $(B)/icon_ttrt.h
	$(COMPILE) -I$(B) -DTTR_DATADIR=\"$(DATADIR)\" -c src/ttrt/main.cpp -o $@
$(B)/ttrt_settingsdlg.o: $(B)/.dir src/ttrt/settingsdlg.cpp $(TTRT_H) \
		src/shell/colorpicker.h $(CORE_H)
	$(COMPILE) -c src/ttrt/settingsdlg.cpp -o $@

# ttrv, the image viewer (ttrv/DESIGN.md): ti + tf in Motif, with
# reader and decoder threads. "make ttrv-test" runs the loader's tests.
TTRV_OBJS = $(B)/ttrv_main.o \
	$(B)/ttrv_app.o \
	$(B)/ttrv_filelist.o \
	$(B)/ttrv_fileops.o \
	$(B)/ttrv_folders.o \
	$(B)/ttrv_glpaint.o \
	$(B)/ttrv_imageview.o \
	$(B)/ttrv_loader.o \
	$(B)/ttrv_render.o \
	$(B)/ttrv_settingsdlg.o \
	$(B)/ttrv_thumbs.o \
	$(B)/ttrv_viewer.o \
	$(B)/ttrv_wallpaper.o \
	$(B)/x11_svg.o \
	$(B)/core_color.o \
	$(B)/core_scale.o \
	$(B)/core_settings.o \
	$(B)/core_str.o \
	$(B)/core_text.o \
	$(B)/core_theme.o \
	$(B)/shell_colorpicker.o
TTRV_H = src/ttrv/app.h src/ttrv/filelist.h src/ttrv/fileops.h src/ttrv/folders.h src/ttrv/glpaint.h \
	src/ttrv/imageview.h src/ttrv/prefs.h src/ttrv/settingsdlg.h \
	src/ttrv/loader.h src/ttrv/pixels.h src/ttrv/render.h src/ttrv/thumbs.h src/ttrv/viewer.h \
	src/ttrv/wallpaper.h \
	$(TF_H) $(TI_H) $(TW_H) $(TX_H) $(TH_H) \
	src/core/settings.h src/core/str.h src/core/vector.h

ttrv: $(B)/ttrv

$(B)/ttrv: $(TTRV_OBJS) $(B)/ti_raw.o $(B)/libtx.a $(B)/libth.a $(B)/libtw.a $(B)/libtf.a \
		$(B)/libti.a
	$(CXX) $(CXXFLAGS) $(LDFLAGS) -o $@ $(TTRV_OBJS) $(B)/ti_raw.o $(B)/libtx.a $(B)/libth.a \
		$(B)/libtw.a $(B)/libtf.a $(B)/libti.a $(RAW_LIBS) $(TI_LIBS) $(TW_LIBS) $(LIBS) \
		$(THREAD_LIBS)

$(B)/ttrv_main.o: $(B)/.dir src/ttrv/main.cpp $(TTRV_H) $(B)/icon_ttrv.h
	$(COMPILE) -I$(B) -c src/ttrv/main.cpp -o $@
$(B)/ttrv_app.o: $(B)/.dir src/ttrv/app.cpp $(TTRV_H) $(B)/icons_tool.h
	$(COMPILE) -I$(B) -c src/ttrv/app.cpp -o $@
$(B)/ttrv_settingsdlg.o: $(B)/.dir src/ttrv/settingsdlg.cpp $(TTRV_H) src/shell/colorpicker.h
	$(COMPILE) -c src/ttrv/settingsdlg.cpp -o $@
$(B)/ttrv_filelist.o: $(B)/.dir src/ttrv/filelist.cpp $(TTRV_H)
	$(COMPILE) -c src/ttrv/filelist.cpp -o $@
$(B)/ttrv_fileops.o: $(B)/.dir src/ttrv/fileops.cpp $(TTRV_H)
	$(COMPILE) -c src/ttrv/fileops.cpp -o $@
$(B)/ttrv_folders.o: $(B)/.dir src/ttrv/folders.cpp $(TTRV_H)
	$(COMPILE) -c src/ttrv/folders.cpp -o $@
$(B)/ttrv_glpaint.o: $(B)/.dir src/ttrv/glpaint.cpp $(TTRV_H)
	$(COMPILE) $(GL_CPPFLAGS) -c src/ttrv/glpaint.cpp -o $@
$(B)/ttrv_imageview.o: $(B)/.dir src/ttrv/imageview.cpp $(TTRV_H)
	$(COMPILE) -c src/ttrv/imageview.cpp -o $@
$(B)/ttrv_loader.o: $(B)/.dir src/ttrv/loader.cpp $(TTRV_H)
	$(COMPILE) -c src/ttrv/loader.cpp -o $@
$(B)/ttrv_render.o: $(B)/.dir src/ttrv/render.cpp $(TTRV_H)
	$(COMPILE) -c src/ttrv/render.cpp -o $@
$(B)/ttrv_thumbs.o: $(B)/.dir src/ttrv/thumbs.cpp $(TTRV_H)
	$(COMPILE) -c src/ttrv/thumbs.cpp -o $@
$(B)/ttrv_viewer.o: $(B)/.dir src/ttrv/viewer.cpp $(TTRV_H)
	$(COMPILE) -c src/ttrv/viewer.cpp -o $@
$(B)/ttrv_wallpaper.o: $(B)/.dir src/ttrv/wallpaper.cpp $(TTRV_H)
	$(COMPILE) -c src/ttrv/wallpaper.cpp -o $@

$(B)/ttrv_test_loader: $(B)/ttrv_test_loader.o $(B)/ttrv_loader.o $(B)/ttrv_thumbs.o \
		$(B)/core_str.o $(B)/ti_raw.o $(B)/libtf.a $(B)/libti.a
	$(CXX) $(CXXFLAGS) $(LDFLAGS) -o $@ $(B)/ttrv_test_loader.o $(B)/ttrv_loader.o $(B)/ttrv_thumbs.o \
		$(B)/core_str.o $(B)/ti_raw.o $(B)/libtf.a $(B)/libti.a $(RAW_LIBS) $(TI_LIBS) \
		$(THREAD_LIBS) -lm
$(B)/ttrv_test_loader.o: $(B)/.dir src/ttrv/test/test_loader.cpp $(TTRV_H)
	$(COMPILE) -c src/ttrv/test/test_loader.cpp -o $@

ttrv-test: $(B)/ttrv_test_loader
	$(B)/ttrv_test_loader

# The GL renderer against the soft one, with timings (needs a display with
# GLX; src/ttrv/test/test_gl.cpp says how to run it).
$(B)/ttrv_test_gl: $(B)/ttrv_test_gl.o $(B)/ttrv_glpaint.o $(B)/ttrv_render.o $(B)/core_str.o \
		$(B)/libtw.a $(B)/libti.a
	$(CXX) $(CXXFLAGS) $(LDFLAGS) -o $@ $(B)/ttrv_test_gl.o $(B)/ttrv_glpaint.o \
		$(B)/ttrv_render.o $(B)/core_str.o $(B)/libtw.a $(B)/libti.a $(TI_LIBS) $(TW_LIBS) \
		-lX11 -lm
$(B)/ttrv_test_gl.o: $(B)/.dir src/ttrv/test/test_gl.cpp $(TTRV_H)
	$(COMPILE) -c src/ttrv/test/test_gl.cpp -o $@

ttrv-test-gl: $(B)/ttrv_test_gl
	$(B)/ttrv_test_gl

# ttrp, the pixel painter (ttrp/DESIGN.md). Its core (pictures, layers,
# undo, brushes, painting, selections) has no X; "make ttrp-test" runs
# the core's tests and scripts.
TTRP_CORE_OBJS = $(B)/ttrp_layer.o \
	$(B)/ttrp_undo.o \
	$(B)/ttrp_picture.o \
	$(B)/ttrp_mask.o \
	$(B)/ttrp_brush.o \
	$(B)/ttrp_paint.o \
	$(B)/ttrp_ttrpfile.o \
	$(B)/ttrp_effect.o \
	$(B)/ttrp_fx_colour.o \
	$(B)/ttrp_fx_pixel.o \
	$(B)/ttrp_fx_filter.o \
	$(B)/ttrp_extfx.o
TTRP_CORE_H = src/ttrp/core.h src/ttrp/layer.h src/ttrp/undo.h src/ttrp/picture.h \
	src/ttrp/mask.h src/ttrp/brush.h src/ttrp/paint.h src/ttrp/ttrpfile.h src/ttrp/effect.h \
	src/ttrp/extfx.h src/core/vector.h \
	$(TI_H)

$(B)/ttrp_layer.o: $(B)/.dir src/ttrp/layer.cpp $(TTRP_CORE_H)
	$(COMPILE) -c src/ttrp/layer.cpp -o $@
$(B)/ttrp_undo.o: $(B)/.dir src/ttrp/undo.cpp $(TTRP_CORE_H)
	$(COMPILE) -c src/ttrp/undo.cpp -o $@
$(B)/ttrp_picture.o: $(B)/.dir src/ttrp/picture.cpp $(TTRP_CORE_H)
	$(COMPILE) -c src/ttrp/picture.cpp -o $@
$(B)/ttrp_mask.o: $(B)/.dir src/ttrp/mask.cpp $(TTRP_CORE_H)
	$(COMPILE) -c src/ttrp/mask.cpp -o $@
$(B)/ttrp_brush.o: $(B)/.dir src/ttrp/brush.cpp $(TTRP_CORE_H)
	$(COMPILE) -c src/ttrp/brush.cpp -o $@
$(B)/ttrp_ttrpfile.o: $(B)/.dir src/ttrp/ttrpfile.cpp $(TTRP_CORE_H)
	$(COMPILE) -c src/ttrp/ttrpfile.cpp -o $@
$(B)/ttrp_paint.o: $(B)/.dir src/ttrp/paint.cpp $(TTRP_CORE_H)
	$(COMPILE) -c src/ttrp/paint.cpp -o $@
$(B)/ttrp_effect.o: $(B)/.dir src/ttrp/effect.cpp $(TTRP_CORE_H)
	$(COMPILE) -c src/ttrp/effect.cpp -o $@
$(B)/ttrp_fx_colour.o: $(B)/.dir src/ttrp/fx_colour.cpp $(TTRP_CORE_H)
	$(COMPILE) -c src/ttrp/fx_colour.cpp -o $@
$(B)/ttrp_fx_pixel.o: $(B)/.dir src/ttrp/fx_pixel.cpp $(TTRP_CORE_H)
	$(COMPILE) -c src/ttrp/fx_pixel.cpp -o $@
$(B)/ttrp_fx_filter.o: $(B)/.dir src/ttrp/fx_filter.cpp $(TTRP_CORE_H)
	$(COMPILE) -c src/ttrp/fx_filter.cpp -o $@
$(B)/ttrp_extfx.o: $(B)/.dir src/ttrp/extfx.cpp $(TTRP_CORE_H)
	$(COMPILE) -c src/ttrp/extfx.cpp -o $@

$(B)/ttrp_test: $(B)/ttrp_test_core.o $(TTRP_CORE_OBJS) $(B)/libti.a
	$(CXX) $(CXXFLAGS) $(LDFLAGS) -o $@ $(B)/ttrp_test_core.o $(TTRP_CORE_OBJS) $(B)/libti.a \
		$(TI_LIBS) -lm
$(B)/ttrp_test_core.o: $(B)/.dir src/ttrp/test/test_core.cpp $(TTRP_CORE_H)
	$(COMPILE) -c src/ttrp/test/test_core.cpp -o $@

ttrp-test: $(B)/ttrp_test
	$(B)/ttrp_test src/ttrp/test/core/*.t

# ttrp_bench: the drawing path's speed (needs a display; see
# src/ttrp/test/bench.cpp). Not built by all.
$(B)/ttrp_bench: $(B)/ttrp_bench.o $(B)/ttrp_render.o $(B)/ttrp_tools.o $(B)/ttrp_xcolors.o \
		$(TTRP_CORE_OBJS) $(B)/libtw.a $(B)/libti.a
	$(CXX) $(CXXFLAGS) $(LDFLAGS) -o $@ $(B)/ttrp_bench.o $(B)/ttrp_render.o $(B)/ttrp_tools.o \
		$(B)/ttrp_xcolors.o \
		$(TTRP_CORE_OBJS) $(B)/libtw.a $(B)/libti.a $(TI_LIBS) $(TW_LIBS) $(LIBS)

$(B)/ttrp_bench.o: $(B)/.dir src/ttrp/test/bench.cpp $(TTRP_H)
	$(COMPILE) -c src/ttrp/test/bench.cpp -o $@

# The window (milestone 3): the TwCanvas view with the painted UI over it,
# Motif for the dialogs.
TTRP_OBJS = $(B)/ttrp_main.o \
	$(B)/ttrp_app.o \
	$(B)/ttrp_app_edit.o \
	$(B)/ttrp_app_sprite.o \
	$(B)/ttrp_app_effects.o \
	$(B)/ttrp_canvas.o \
	$(B)/ttrp_render.o \
	$(B)/ttrp_tools.o \
	$(B)/ttrp_layerspane.o \
	$(B)/ttrp_paled.o \
	$(B)/ttrp_spritepanes.o \
	$(B)/ttrp_ui.o \
	$(B)/ttrp_uifont.o \
	$(B)/ttrp_uiicons.o \
	$(B)/ttrp_uipaint.o \
	$(B)/ttrp_uipane.o \
	$(B)/ttrp_xcolors.o \
	$(B)/x11_svg.o \
	$(TTRP_CORE_OBJS) \
	$(B)/core_color.o \
	$(B)/core_scale.o \
	$(B)/core_settings.o \
	$(B)/core_str.o \
	$(B)/core_text.o \
	$(B)/core_theme.o
TTRP_H = $(TTRP_CORE_H) src/ttrp/app.h src/ttrp/commands.h src/ttrp/canvas.h src/ttrp/render.h \
	src/ttrp/tools.h src/ttrp/layerspane.h src/ttrp/paled.h src/ttrp/spritepanes.h src/ttrp/ui.h \
	src/ttrp/uifont.h src/ttrp/uiicons.h src/ttrp/uipaint.h src/ttrp/uipane.h src/ttrp/xcolors.h tw/canvas_widget.h $(TW_H) $(TX_H) $(TH_H) \
	src/core/str.h

ttrp: $(B)/ttrp

$(B)/ttrp: $(TTRP_OBJS) $(B)/libtx.a $(B)/libth.a $(B)/libtw.a $(B)/libti.a
	$(CXX) $(CXXFLAGS) $(LDFLAGS) -o $@ $(TTRP_OBJS) $(B)/libtx.a $(B)/libth.a $(B)/libtw.a \
		$(B)/libti.a $(TI_LIBS) $(TW_LIBS) $(LIBS)

$(B)/ttrp_main.o: $(B)/.dir src/ttrp/main.cpp $(TTRP_H) $(B)/icon_ttrp.h
	$(COMPILE) -I$(B) -DTTR_DATADIR=\"$(DATADIR)\" -c src/ttrp/main.cpp -o $@
$(B)/ttrp_app.o: $(B)/.dir src/ttrp/app.cpp $(TTRP_H)
	$(COMPILE) -c src/ttrp/app.cpp -o $@
$(B)/ttrp_app_edit.o: $(B)/.dir src/ttrp/app_edit.cpp $(TTRP_H)
	$(COMPILE) -c src/ttrp/app_edit.cpp -o $@
$(B)/ttrp_app_sprite.o: $(B)/.dir src/ttrp/app_sprite.cpp $(TTRP_H)
	$(COMPILE) -c src/ttrp/app_sprite.cpp -o $@
$(B)/ttrp_app_effects.o: $(B)/.dir src/ttrp/app_effects.cpp $(TTRP_H)
	$(COMPILE) -c src/ttrp/app_effects.cpp -o $@
$(B)/ttrp_canvas.o: $(B)/.dir src/ttrp/canvas.cpp $(TTRP_H)
	$(COMPILE) -c src/ttrp/canvas.cpp -o $@
$(B)/ttrp_render.o: $(B)/.dir src/ttrp/render.cpp $(TTRP_H)
	$(COMPILE) -c src/ttrp/render.cpp -o $@
$(B)/ttrp_tools.o: $(B)/.dir src/ttrp/tools.cpp $(TTRP_H)
	$(COMPILE) -c src/ttrp/tools.cpp -o $@
$(B)/ttrp_layerspane.o: $(B)/.dir src/ttrp/layerspane.cpp $(TTRP_H)
	$(COMPILE) -c src/ttrp/layerspane.cpp -o $@
$(B)/ttrp_spritepanes.o: $(B)/.dir src/ttrp/spritepanes.cpp $(TTRP_H)
	$(COMPILE) -c src/ttrp/spritepanes.cpp -o $@
$(B)/ttrp_uipane.o: $(B)/.dir src/ttrp/uipane.cpp $(TTRP_H)
	$(COMPILE) -c src/ttrp/uipane.cpp -o $@
$(B)/ttrp_paled.o: $(B)/.dir src/ttrp/paled.cpp $(TTRP_H)
	$(COMPILE) -c src/ttrp/paled.cpp -o $@
$(B)/ttrp_ui.o: $(B)/.dir src/ttrp/ui.cpp $(TTRP_H)
	$(COMPILE) -c src/ttrp/ui.cpp -o $@
$(B)/ttrp_uipaint.o: $(B)/.dir src/ttrp/uipaint.cpp $(TTRP_H)
	$(COMPILE) -c src/ttrp/uipaint.cpp -o $@
$(B)/ttrp_uifont.o: $(B)/.dir src/ttrp/uifont.cpp src/ttrp/uifont.h
	$(COMPILE) -c src/ttrp/uifont.cpp -o $@
$(B)/ttrp_uiicons.o: $(B)/.dir src/ttrp/uiicons.cpp src/ttrp/uiicons.h
	$(COMPILE) -c src/ttrp/uiicons.cpp -o $@
$(B)/ttrp_xcolors.o: $(B)/.dir src/ttrp/xcolors.cpp $(TTRP_H)
	$(COMPILE) -c src/ttrp/xcolors.cpp -o $@

# libtg.a: grid views on tw for ttrcode and ttrm (tg/DESIGN.md). Its
# users link core_str.o too.
TG_OBJS = $(B)/tg_celllist.o \
	$(B)/tg_editor.o \
	$(B)/tg_editsource.o
TG_H = tg/celllist.h tg/editor.h tg/editsource.h $(TE_H) $(TW_H) src/core/str.h src/core/vector.h

$(B)/libtg.a: $(TG_OBJS)
	rm -f $@
	$(AR) rc $@ $(TG_OBJS)

$(B)/tg_celllist.o: $(B)/.dir tg/celllist.cpp $(TG_H)
	$(COMPILE) -c tg/celllist.cpp -o $@
$(B)/tg_editor.o: $(B)/.dir tg/editor.cpp $(TG_H)
	$(COMPILE) -c tg/editor.cpp -o $@

$(B)/tg_editsource.o: $(B)/.dir tg/editsource.cpp $(TG_H)
	$(COMPILE) -c tg/editsource.cpp -o $@

# ttrn, the notepad (ttrn/DESIGN.md): one te document in a tg::Editor.
TTRN_OBJS = $(B)/ttrn_main.o \
	$(B)/ttrn_app.o \
	$(B)/x11_svg.o \
	$(B)/core_scale.o \
	$(B)/core_settings.o \
	$(B)/core_str.o
TTRN_H = src/ttrn/app.h $(TG_H) $(TE_H) $(TW_H) $(TH_H) $(TX_H) src/core/settings.h src/core/str.h

ttrn: $(B)/ttrn

$(B)/ttrn: $(TTRN_OBJS) $(B)/libtg.a $(B)/libtt.a $(B)/libte.a $(B)/libtw.a $(B)/libtl.a \
		$(B)/libtp.a $(B)/libth.a $(B)/libti.a $(B)/libtx.a $(B)/libtv.a $(B)/libtf.a
	$(CXX) $(CXXFLAGS) $(LDFLAGS) -o $@ $(TTRN_OBJS) $(B)/libtg.a $(B)/libtt.a $(B)/libte.a \
		$(B)/libtw.a $(B)/libtl.a $(B)/libtp.a $(B)/libth.a $(B)/libti.a $(B)/libtx.a \
		$(B)/libtv.a $(B)/libtf.a $(TI_LIBS) $(TW_LIBS) $(LIBS) $(THREAD_LIBS)

$(B)/ttrn_main.o: $(B)/.dir src/ttrn/main.cpp $(TTRN_H) $(B)/icon_ttrn.h
	$(COMPILE) -I$(B) -DTTR_DATADIR=\"$(DATADIR)\" -c src/ttrn/main.cpp -o $@
$(B)/ttrn_app.o: $(B)/.dir src/ttrn/app.cpp $(TTRN_H)
	$(COMPILE) -c src/ttrn/app.cpp -o $@

# ttrf, the falling block game (ttrf/DESIGN.md): its rules in game.cpp
# (no X; "make ttrf-test" plays them), drawn with Xlib or OpenGL 1.1.
TTRF_OBJS = $(B)/ttrf_main.o \
	$(B)/ttrf_app.o \
	$(B)/ttrf_game.o \
	$(B)/ttrf_paint.o \
	$(B)/ttrf_paint_x.o \
	$(B)/ttrf_paint_gl.o \
	$(B)/ttrf_prefs.o \
	$(B)/ttrf_settingsdlg.o \
	$(B)/ttrf_view.o \
	$(B)/x11_svg.o \
	$(B)/core_scale.o \
	$(B)/core_settings.o \
	$(B)/core_str.o
TTRF_H = src/ttrf/app.h src/ttrf/game.h src/ttrf/paint.h src/ttrf/prefs.h src/ttrf/settingsdlg.h \
	src/ttrf/view.h $(TX_H) $(TH_H) src/core/port.h src/core/settings.h src/core/str.h

ttrf: $(B)/ttrf

$(B)/ttrf: $(TTRF_OBJS) $(B)/libtx.a $(B)/libth.a
	$(CXX) $(CXXFLAGS) $(LDFLAGS) -o $@ $(TTRF_OBJS) $(B)/libtx.a $(B)/libth.a $(GL_LIBS) \
		$(LIBS)

$(B)/ttrf_main.o: $(B)/.dir src/ttrf/main.cpp $(TTRF_H) $(B)/icon_ttrf.h
	$(COMPILE) -I$(B) -c src/ttrf/main.cpp -o $@
$(B)/ttrf_app.o: $(B)/.dir src/ttrf/app.cpp $(TTRF_H)
	$(COMPILE) -c src/ttrf/app.cpp -o $@
$(B)/ttrf_game.o: $(B)/.dir src/ttrf/game.cpp src/ttrf/game.h src/core/port.h
	$(COMPILE) -c src/ttrf/game.cpp -o $@
$(B)/ttrf_paint.o: $(B)/.dir src/ttrf/paint.cpp src/ttrf/paint.h
	$(COMPILE) -c src/ttrf/paint.cpp -o $@
$(B)/ttrf_paint_x.o: $(B)/.dir src/ttrf/paint_x.cpp src/ttrf/paint.h
	$(COMPILE) -c src/ttrf/paint_x.cpp -o $@
$(B)/ttrf_paint_gl.o: $(B)/.dir src/ttrf/paint_gl.cpp src/ttrf/paint.h
	$(COMPILE) $(GL_CPPFLAGS) -c src/ttrf/paint_gl.cpp -o $@
$(B)/ttrf_prefs.o: $(B)/.dir src/ttrf/prefs.cpp $(TTRF_H)
	$(COMPILE) -c src/ttrf/prefs.cpp -o $@
$(B)/ttrf_settingsdlg.o: $(B)/.dir src/ttrf/settingsdlg.cpp $(TTRF_H)
	$(COMPILE) -c src/ttrf/settingsdlg.cpp -o $@
$(B)/ttrf_view.o: $(B)/.dir src/ttrf/view.cpp $(TTRF_H)
	$(COMPILE) -c src/ttrf/view.cpp -o $@

$(B)/ttrf_test_game: $(B)/.dir src/ttrf/test/test_game.cpp $(B)/ttrf_game.o
	$(COMPILE) -o $@ src/ttrf/test/test_game.cpp $(B)/ttrf_game.o -lm

ttrf-test: $(B)/ttrf_test_game
	$(B)/ttrf_test_game

# ttrm, the compare tool (ttrm/DESIGN.md): tv + te + tg in Motif, the
# comparing in a worker thread. "make ttrm-test" tests its row map.
TTRM_OBJS = $(B)/ttrm_main.o \
	$(B)/ttrm_app.o \
	$(B)/ttrm_compare.o \
	$(B)/ttrm_rowmap.o \
	$(B)/ttrm_map3.o \
	$(B)/ttrm_merge.o \
	$(B)/ttrm_rediff.o \
	$(B)/ttrm_dirscan.o \
	$(B)/ttrm_ui.o \
	$(B)/ttrm_opendlg.o \
	$(B)/ttrm_dirwin.o \
	$(B)/ttrm_look.o \
	$(B)/x11_svg.o \
	$(B)/core_scale.o \
	$(B)/core_settings.o \
	$(B)/core_str.o
TTRM_H = src/ttrm/app.h src/ttrm/look.h src/ttrm/compare.h src/ttrm/rowmap.h src/ttrm/rediff.h \
	src/ttrm/map3.h src/ttrm/merge.h \
	src/ttrm/dirscan.h src/ttrm/dirwin.h src/ttrm/opendlg.h src/ttrm/ui.h $(TG_H) $(TE_H) $(TV_H) $(TW_H) \
	$(TH_H) $(TX_H) src/core/settings.h src/core/str.h

ttrm: $(B)/ttrm

$(B)/ttrm: $(TTRM_OBJS) $(B)/libtg.a $(B)/libtt.a $(B)/libte.a $(B)/libtw.a $(B)/libtl.a \
		$(B)/libtp.a $(B)/libth.a $(B)/libti.a $(B)/libtx.a $(B)/libtv.a $(B)/libtf.a
	$(CXX) $(CXXFLAGS) $(LDFLAGS) -o $@ $(TTRM_OBJS) $(B)/libtg.a $(B)/libtt.a $(B)/libte.a \
		$(B)/libtw.a $(B)/libtl.a $(B)/libtp.a $(B)/libth.a $(B)/libti.a $(B)/libtx.a \
		$(B)/libtv.a $(B)/libtf.a $(TI_LIBS) $(TW_LIBS) $(LIBS) $(THREAD_LIBS)

$(B)/ttrm_main.o: $(B)/.dir src/ttrm/main.cpp $(TTRM_H) $(B)/icon_ttrm.h
	$(COMPILE) -I$(B) -DTTR_DATADIR=\"$(DATADIR)\" -c src/ttrm/main.cpp -o $@
$(B)/ttrm_app.o: $(B)/.dir src/ttrm/app.cpp $(TTRM_H)
	$(COMPILE) -c src/ttrm/app.cpp -o $@
$(B)/ttrm_look.o: $(B)/.dir src/ttrm/look.cpp $(TTRM_H)
	$(COMPILE) -c src/ttrm/look.cpp -o $@
$(B)/ttrm_compare.o: $(B)/.dir src/ttrm/compare.cpp $(TTRM_H)
	$(COMPILE) -c src/ttrm/compare.cpp -o $@
$(B)/ttrm_rowmap.o: $(B)/.dir src/ttrm/rowmap.cpp src/ttrm/rowmap.h $(TV_H)
	$(COMPILE) -c src/ttrm/rowmap.cpp -o $@
$(B)/ttrm_map3.o: $(B)/.dir src/ttrm/map3.cpp src/ttrm/map3.h src/ttrm/rowmap.h $(TV_H)
	$(COMPILE) -c src/ttrm/map3.cpp -o $@
$(B)/ttrm_merge.o: $(B)/.dir src/ttrm/merge.cpp $(TTRM_H)
	$(COMPILE) -c src/ttrm/merge.cpp -o $@
$(B)/ttrm_rediff.o: $(B)/.dir src/ttrm/rediff.cpp src/ttrm/rediff.h src/ttrm/rowmap.h \
		src/ttrm/compare.h $(TV_H) $(TE_H)
	$(COMPILE) -c src/ttrm/rediff.cpp -o $@

$(B)/ttrm_test_rowmap: $(B)/ttrm_test_rowmap.o $(B)/ttrm_rowmap.o $(B)/ttrm_rediff.o \
		$(B)/ttrm_map3.o $(B)/libtv.a
	$(CXX) $(CXXFLAGS) $(LDFLAGS) -o $@ $(B)/ttrm_test_rowmap.o $(B)/ttrm_rowmap.o \
		$(B)/ttrm_rediff.o $(B)/ttrm_map3.o $(B)/libtv.a
$(B)/ttrm_test_rowmap.o: $(B)/.dir src/ttrm/test/test_rowmap.cpp src/ttrm/rowmap.h \
		src/ttrm/rediff.h src/ttrm/map3.h $(TV_H)
	$(COMPILE) -c src/ttrm/test/test_rowmap.cpp -o $@

$(B)/ttrm_dirwin.o: $(B)/.dir src/ttrm/dirwin.cpp $(TTRM_H) $(TF_H) $(B)/icon_ttrm.h
	$(COMPILE) -I$(B) -c src/ttrm/dirwin.cpp -o $@
$(B)/ttrm_ui.o: $(B)/.dir src/ttrm/ui.cpp $(TTRM_H)
	$(COMPILE) -c src/ttrm/ui.cpp -o $@
$(B)/ttrm_opendlg.o: $(B)/.dir src/ttrm/opendlg.cpp $(TTRM_H)
	$(COMPILE) -c src/ttrm/opendlg.cpp -o $@
$(B)/ttrm_dirscan.o: $(B)/.dir src/ttrm/dirscan.cpp src/ttrm/dirscan.h $(TV_H) src/core/str.h
	$(COMPILE) -c src/ttrm/dirscan.cpp -o $@
$(B)/ttrm_test_dirscan: $(B)/ttrm_test_dirscan.o $(B)/ttrm_dirscan.o $(B)/core_str.o $(B)/libtv.a
	$(CXX) $(CXXFLAGS) $(LDFLAGS) -o $@ $(B)/ttrm_test_dirscan.o $(B)/ttrm_dirscan.o \
		$(B)/core_str.o $(B)/libtv.a $(THREAD_LIBS)
$(B)/ttrm_test_dirscan.o: $(B)/.dir src/ttrm/test/test_dirscan.cpp src/ttrm/dirscan.h $(TV_H)
	$(COMPILE) -c src/ttrm/test/test_dirscan.cpp -o $@

ttrm-test: $(B)/ttrm_test_rowmap $(B)/ttrm_test_dirscan
	$(B)/ttrm_test_rowmap
	$(B)/ttrm_test_dirscan

# ttrcode, the code editor (ttrcode/DESIGN.md): te + tw + tt in Motif.
TTRCODE_OBJS = $(B)/ttrcode_main.o \
	$(B)/ttrcode_about.o \
	$(B)/ttrcode_agent.o \
	$(B)/ttrcode_build.o \
	$(B)/ttrcode_app.o \
	$(B)/ttrcode_attach.o \
	$(B)/ttrcode_breakpoints.o \
	$(B)/ttrcode_datatip.o \
	$(B)/ttrcode_disassembly.o \
	$(B)/ttrcode_debug.o \
	$(B)/ttrcode_debugpanes.o \
	$(B)/ttrcode_debugtool.o \
	$(B)/ttrcode_findfiles.o \
	$(B)/ttrcode_settings.o \
	$(B)/ttrcode_valuetree.o \
	$(B)/x11_svg.o \
	$(B)/core_scale.o \
	$(B)/core_settings.o \
	$(B)/core_str.o
TTRCODE_H = src/ttrcode/app.h src/ttrcode/tgnames.h \
	src/ttrcode/valuetree.h $(TG_H) $(TE_H) $(TT_H) $(TW_H) \
	$(TH_H) $(TX_H) $(TD_H) \
	src/core/settings.h src/core/str.h src/core/vector.h $(TA_H)

ttrcode: $(B)/ttrcode

$(B)/ttrcode: $(TTRCODE_OBJS) $(B)/libtg.a $(B)/libtt.a $(B)/libte.a $(B)/libtw.a $(B)/libtl.a \
		$(B)/libtp.a $(B)/libth.a $(B)/libti.a $(B)/libtx.a $(B)/libtd.a $(B)/libdwarf.a \
		$(B)/libta.a $(B)/libtv.a $(B)/ttra
	$(CXX) $(CXXFLAGS) $(LDFLAGS) -o $@ $(TTRCODE_OBJS) $(B)/libtg.a $(B)/libtt.a $(B)/libte.a \
		$(B)/libtw.a $(B)/libtl.a $(B)/libtp.a $(B)/libth.a $(B)/libti.a $(B)/libtx.a \
		$(B)/libtd.a $(B)/libdwarf.a $(B)/libta.a $(B)/libtv.a $(TI_LIBS) $(TW_LIBS) $(LIBS)

$(B)/ttrcode_main.o: $(B)/.dir src/ttrcode/main.cpp $(TTRCODE_H) $(B)/icon_ttrcode.h
	$(COMPILE) -I$(B) -DTTR_DATADIR=\"$(DATADIR)\" -c src/ttrcode/main.cpp -o $@
$(B)/ttrcode_app.o: $(B)/.dir src/ttrcode/app.cpp $(TTRCODE_H)
	$(COMPILE) -c src/ttrcode/app.cpp -o $@
$(B)/ttrcode_debug.o: $(B)/.dir src/ttrcode/debug.cpp $(TTRCODE_H)
	$(COMPILE) -c src/ttrcode/debug.cpp -o $@
$(B)/ttrcode_debugpanes.o: $(B)/.dir src/ttrcode/debugpanes.cpp $(TTRCODE_H)
	$(COMPILE) -c src/ttrcode/debugpanes.cpp -o $@
$(B)/ttrcode_debugtool.o: $(B)/.dir src/ttrcode/debugtool.cpp $(TTRCODE_H)
	$(COMPILE) -c src/ttrcode/debugtool.cpp -o $@
$(B)/ttrcode_attach.o: $(B)/.dir src/ttrcode/attach.cpp $(TTRCODE_H)
	$(COMPILE) -c src/ttrcode/attach.cpp -o $@
$(B)/ttrcode_breakpoints.o: $(B)/.dir src/ttrcode/breakpoints.cpp $(TTRCODE_H)
	$(COMPILE) -c src/ttrcode/breakpoints.cpp -o $@
$(B)/ttrcode_datatip.o: $(B)/.dir src/ttrcode/datatip.cpp $(TTRCODE_H)
	$(COMPILE) -c src/ttrcode/datatip.cpp -o $@
$(B)/ttrcode_about.o: $(B)/.dir src/ttrcode/about.cpp $(TTRCODE_H)
	$(COMPILE) -c src/ttrcode/about.cpp -o $@
$(B)/ttrcode_build.o: $(B)/.dir src/ttrcode/build.cpp $(TTRCODE_H)
	$(COMPILE) -c src/ttrcode/build.cpp -o $@
$(B)/ttrcode_agent.o: $(B)/.dir src/ttrcode/agent.cpp $(TTRCODE_H)
	$(COMPILE) -c src/ttrcode/agent.cpp -o $@
$(B)/ttrcode_disassembly.o: $(B)/.dir src/ttrcode/disassembly.cpp $(TTRCODE_H)
	$(COMPILE) -c src/ttrcode/disassembly.cpp -o $@
$(B)/ttrcode_valuetree.o: $(B)/.dir src/ttrcode/valuetree.cpp $(TTRCODE_H)
	$(COMPILE) -c src/ttrcode/valuetree.cpp -o $@
$(B)/ttrcode_findfiles.o: $(B)/.dir src/ttrcode/findfiles.cpp $(TTRCODE_H)
	$(COMPILE) -c src/ttrcode/findfiles.cpp -o $@
$(B)/ttrcode_settings.o: $(B)/.dir src/ttrcode/settings.cpp $(TTRCODE_H)
	$(COMPILE) -c src/ttrcode/settings.cpp -o $@

$(B)/tl_charset.o: $(B)/.dir tl/charset.cpp tl/charset.h tl/port.h
	$(COMPILE) -c tl/charset.cpp -o $@
$(B)/tl_grid.o: $(B)/.dir tl/grid.cpp tl/grid.h tl/port.h
	$(COMPILE) -c tl/grid.cpp -o $@
$(B)/tl_style.o: $(B)/.dir tl/style.cpp tl/style.h tl/port.h
	$(COMPILE) -c tl/style.cpp -o $@
$(B)/tl_terminal.o: $(B)/.dir tl/terminal.cpp $(TL_TERMINAL_H)
	$(COMPILE) -c tl/terminal.cpp -o $@
$(B)/tl_test_terminal.o: $(B)/.dir tl/test/test_terminal.cpp tl/test/tltest.h $(TL_TERMINAL_H)
	$(COMPILE) -c tl/test/test_terminal.cpp -o $@
$(B)/tl_prompt.o: $(B)/.dir tl/prompt.cpp $(TL_TERMINAL_H)
	$(COMPILE) -c tl/prompt.cpp -o $@
$(B)/tl_test_prompt.o: $(B)/.dir tl/test/test_prompt.cpp tl/test/tltest.h $(TL_TERMINAL_H)
	$(COMPILE) -c tl/test/test_prompt.cpp -o $@
$(B)/tl_selection.o: $(B)/.dir tl/selection.cpp $(TL_TERMINAL_H)
	$(COMPILE) -c tl/selection.cpp -o $@
$(B)/tl_input.o: $(B)/.dir tl/input.cpp $(TL_TERMINAL_H)
	$(COMPILE) -c tl/input.cpp -o $@
$(B)/tl_kitty.o: $(B)/.dir tl/kitty.cpp $(TL_TERMINAL_H)
	$(COMPILE) -c tl/kitty.cpp -o $@
$(B)/tl_image.o: $(B)/.dir tl/image.cpp tl/image.h tl/grid.h tl/port.h
	$(COMPILE) -c tl/image.cpp -o $@
$(B)/tl_view.o: $(B)/.dir tl/view.cpp $(TL_TERMINAL_H)
	$(COMPILE) -c tl/view.cpp -o $@
$(B)/tl_test_image.o: $(B)/.dir tl/test/test_image.cpp tl/test/tltest.h $(TL_TERMINAL_H)
	$(COMPILE) -c tl/test/test_image.cpp -o $@
$(B)/tl_test_view.o: $(B)/.dir tl/test/test_view.cpp tl/test/tltest.h $(TL_TERMINAL_H)
	$(COMPILE) -c tl/test/test_view.cpp -o $@
$(B)/tl_test_vterm.o: $(B)/.dir tl/test/test_vterm.cpp tl/test/tltest.h $(TL_TERMINAL_H)
	$(COMPILE) -c tl/test/test_vterm.cpp -o $@
$(B)/tl_parser.o: $(B)/.dir tl/parser.cpp tl/parser.h tl/port.h
	$(COMPILE) -c tl/parser.cpp -o $@
$(B)/tl_unicode.o: $(B)/.dir tl/unicode.cpp tl/unicode.h tl/port.h
	$(COMPILE) -c tl/unicode.cpp -o $@
$(B)/tl_unicode_data.o: $(B)/.dir tl/unicode_data.cpp tl/unicode.h tl/port.h
	$(COMPILE) -c tl/unicode_data.cpp -o $@
$(B)/tl_test_main.o: $(B)/.dir tl/test/test_main.cpp tl/test/tltest.h tl/port.h
	$(COMPILE) -c tl/test/test_main.cpp -o $@
$(B)/tl_test_parser.o: $(B)/.dir tl/test/test_parser.cpp tl/test/tltest.h tl/parser.h tl/port.h
	$(COMPILE) -c tl/test/test_parser.cpp -o $@
$(B)/tl_test_unicode.o: $(B)/.dir tl/test/test_unicode.cpp tl/test/tltest.h tl/unicode.h tl/port.h
	$(COMPILE) -c tl/test/test_unicode.cpp -o $@

# Header groups, to keep the rules below short.
X11_H = src/x11/wm.h src/x11/hints.h src/x11/config.h src/x11/xpainter.h \
	src/x11/iconload.h src/x11/svg.h src/x11/keys.h \
	$(CORE_H)
SHELL_H = src/shell/shell.h src/shell/startmenu.h src/shell/taskbar.h \
	src/shell/tray.h src/shell/winmenu.h src/shell/quicklaunch.h \
	src/shell/settings.h src/shell/shortcutsdlg.h src/shell/runcmd.h \
	src/shell/volume.h src/shell/netstatus.h src/shell/trayitem.h \
	src/shell/storagemenu.h src/shell/popup.h src/shell/notifier.h \
	src/shell/notifysrc.h src/shell/pickers.h src/shell/startuppage.h \
	src/shell/colorpicker.h src/shell/colorspage.h tx/pages.h

$(B)/main.o: $(B)/.dir src/main.cpp $(X11_H) $(SHELL_H)
	$(COMPILE) -c src/main.cpp -o $@

$(B)/core_apps.o: $(B)/.dir src/core/apps.cpp $(CORE_H)
	$(COMPILE) -c src/core/apps.cpp -o $@

$(B)/core_audio.o: $(B)/.dir src/core/audio.cpp $(CORE_H)
	$(COMPILE) -c src/core/audio.cpp -o $@

$(B)/core_color.o: $(B)/.dir src/core/color.cpp $(CORE_H)
	$(COMPILE) -c src/core/color.cpp -o $@

$(B)/core_frame.o: $(B)/.dir src/core/frame.cpp $(CORE_H)
	$(COMPILE) -c src/core/frame.cpp -o $@

$(B)/core_geom.o: $(B)/.dir src/core/geom.cpp $(CORE_H)
	$(COMPILE) -c src/core/geom.cpp -o $@

$(B)/core_icon.o: $(B)/.dir src/core/icon.cpp $(CORE_H)
	$(COMPILE) -c src/core/icon.cpp -o $@

$(B)/core_launch.o: $(B)/.dir src/core/launch.cpp $(CORE_H)
	$(COMPILE) -c src/core/launch.cpp -o $@

$(B)/core_net.o: $(B)/.dir src/core/net.cpp $(CORE_H)
	$(COMPILE) -c src/core/net.cpp -o $@

$(B)/core_painter.o: $(B)/.dir src/core/painter.cpp $(CORE_H)
	$(COMPILE) -c src/core/painter.cpp -o $@

$(B)/core_scale.o: $(B)/.dir src/core/scale.cpp $(CORE_H)
	$(COMPILE) -c src/core/scale.cpp -o $@

$(B)/core_settings.o: $(B)/.dir src/core/settings.cpp $(CORE_H)
	$(COMPILE) -c src/core/settings.cpp -o $@

$(B)/core_shortcuts.o: $(B)/.dir src/core/shortcuts.cpp $(CORE_H)
	$(COMPILE) -c src/core/shortcuts.cpp -o $@

$(B)/core_startup.o: $(B)/.dir src/core/startup.cpp $(CORE_H)
	$(COMPILE) -c src/core/startup.cpp -o $@

$(B)/core_storage.o: $(B)/.dir src/core/storage.cpp $(CORE_H)
	$(COMPILE) -c src/core/storage.cpp -o $@

$(B)/core_str.o: $(B)/.dir src/core/str.cpp $(CORE_H)
	$(COMPILE) -c src/core/str.cpp -o $@

$(B)/core_switcher.o: $(B)/.dir src/core/switcher.cpp $(CORE_H)
	$(COMPILE) -c src/core/switcher.cpp -o $@

$(B)/core_text.o: $(B)/.dir src/core/text.cpp $(CORE_H)
	$(COMPILE) -c src/core/text.cpp -o $@

# Where make install puts the themes; built-in, so ttr finds them there.
$(B)/core_theme.o: $(B)/.dir src/core/theme.cpp $(CORE_H)
	$(COMPILE) -DTTR_DATADIR=\"$(DATADIR)\" -c src/core/theme.cpp -o $@

$(B)/core_xdgautostart.o: $(B)/.dir src/core/xdgautostart.cpp $(CORE_H)
	$(COMPILE) -c src/core/xdgautostart.cpp -o $@

$(B)/shell_colorpicker.o: $(B)/.dir src/shell/colorpicker.cpp $(SHELL_H) \
		$(CORE_H) $(TX_H)
	$(COMPILE) -c src/shell/colorpicker.cpp -o $@

$(B)/shell_colorspage.o: $(B)/.dir src/shell/colorspage.cpp $(SHELL_H) \
		$(X11_H)
	$(COMPILE) -c src/shell/colorspage.cpp -o $@

$(B)/shell_netstatus.o: $(B)/.dir src/shell/netstatus.cpp $(SHELL_H) $(X11_H) $(TX_H)
	$(COMPILE) -c src/shell/netstatus.cpp -o $@

$(B)/shell_notifier.o: $(B)/.dir src/shell/notifier.cpp $(SHELL_H) $(X11_H)
	$(COMPILE) -c src/shell/notifier.cpp -o $@

$(B)/shell_notifysrc.o: $(B)/.dir src/shell/notifysrc.cpp $(SHELL_H) $(X11_H)
	$(COMPILE) $(DBUS_CFLAGS) -c src/shell/notifysrc.cpp -o $@

$(B)/shell_pickers.o: $(B)/.dir src/shell/pickers.cpp $(SHELL_H) $(CORE_H) tx/textfield.h
	$(COMPILE) -c src/shell/pickers.cpp -o $@

$(B)/shell_quicklaunch.o: $(B)/.dir src/shell/quicklaunch.cpp $(SHELL_H) \
		$(X11_H)
	$(COMPILE) -c src/shell/quicklaunch.cpp -o $@

$(B)/shell_runcmd.o: $(B)/.dir src/shell/runcmd.cpp $(SHELL_H) $(X11_H)
	$(COMPILE) -c src/shell/runcmd.cpp -o $@

$(B)/shell_settings.o: $(B)/.dir src/shell/settings.cpp $(SHELL_H) $(X11_H) $(TX_H)
	$(COMPILE) -c src/shell/settings.cpp -o $@

$(B)/shell_shell.o: $(B)/.dir src/shell/shell.cpp $(SHELL_H) $(CORE_H)
	$(COMPILE) -c src/shell/shell.cpp -o $@

$(B)/shell_shortcutsdlg.o: $(B)/.dir src/shell/shortcutsdlg.cpp $(SHELL_H) \
		$(X11_H) tx/textfield.h
	$(COMPILE) -c src/shell/shortcutsdlg.cpp -o $@

$(B)/shell_startmenu.o: $(B)/.dir src/shell/startmenu.cpp $(SHELL_H) $(X11_H) tx/textfield.h
	$(COMPILE) -c src/shell/startmenu.cpp -o $@

$(B)/shell_startuppage.o: $(B)/.dir src/shell/startuppage.cpp $(SHELL_H) \
		$(X11_H)
	$(COMPILE) -c src/shell/startuppage.cpp -o $@

$(B)/shell_taskbar.o: $(B)/.dir src/shell/taskbar.cpp $(SHELL_H) $(X11_H)
	$(COMPILE) -c src/shell/taskbar.cpp -o $@

$(B)/shell_storagemenu.o: $(B)/.dir src/shell/storagemenu.cpp $(SHELL_H) \
		$(X11_H)
	$(COMPILE) -c src/shell/storagemenu.cpp -o $@

$(B)/shell_tray.o: $(B)/.dir src/shell/tray.cpp $(SHELL_H) $(X11_H)
	$(COMPILE) -c src/shell/tray.cpp -o $@

$(B)/shell_volume.o: $(B)/.dir src/shell/volume.cpp $(SHELL_H) $(X11_H) $(TX_H)
	$(COMPILE) -c src/shell/volume.cpp -o $@

$(B)/shell_winmenu.o: $(B)/.dir src/shell/winmenu.cpp $(SHELL_H) $(CORE_H)
	$(COMPILE) -c src/shell/winmenu.cpp -o $@

$(B)/x11_config.o: $(B)/.dir src/x11/config.cpp $(X11_H)
	$(COMPILE) -c src/x11/config.cpp -o $@

$(B)/x11_hints.o: $(B)/.dir src/x11/hints.cpp $(X11_H)
	$(COMPILE) -c src/x11/hints.cpp -o $@

$(B)/x11_iconload.o: $(B)/.dir src/x11/iconload.cpp $(X11_H) ti/ti.h
	$(COMPILE) -c src/x11/iconload.cpp -o $@

# Vendored code: our flags, but not our warnings.
NANOSVG = third_party/nanosvg/src
$(B)/x11_svg.o: $(B)/.dir src/x11/svg.cpp src/x11/svg.h src/core/port.h \
		$(NANOSVG)/nanosvg.h $(NANOSVG)/nanosvgrast.h
	$(CXX) $(CPPFLAGS) -I$(NANOSVG) $(CXXFLAGS) -c src/x11/svg.cpp -o $@

$(B)/x11_keys.o: $(B)/.dir src/x11/keys.cpp $(X11_H)
	$(COMPILE) -c src/x11/keys.cpp -o $@

$(B)/x11_wm.o: $(B)/.dir src/x11/wm.cpp $(X11_H)
	$(COMPILE) -c src/x11/wm.cpp -o $@

$(B)/x11_xpainter.o: $(B)/.dir src/x11/xpainter.cpp $(X11_H)
	$(COMPILE) -c src/x11/xpainter.cpp -o $@

# A separate build with AddressSanitizer (gcc or clang), for chasing memory
# errors: build-asan/ttr. Run with ASAN_OPTIONS=detect_leaks=0.
asan:
	$(MAKE) B=build-asan \
		CXXFLAGS="-std=c++98 -g -O0 -fno-exceptions -fno-rtti -fsanitize=address -fno-omit-frame-pointer" \
		LDFLAGS=-fsanitize=address

# The programs' icons (data/icons/NAME.svg) and menu entries
# (dist/applications/NAME.desktop).
APP_ICONS = ttr ttrt ttrc ttre ttrcode ttra ttrv ttrp ttrm ttrn ttrf
APP_ENTRIES = ttrt ttrc ttre ttrcode ttra ttrv ttrp ttrm ttrn ttrf

# Plain mkdir/cp/chmod: IRIX install(1) takes different arguments.
# A running ttr cannot be overwritten ("Text file busy"), but it can be
# renamed: the old one becomes ttr.old and keeps running, and Restart ttr
# starts the new one.
install: $(B)/ttr $(B)/ttrt $(B)/ttrc $(B)/ttre $(B)/ttrcode $(B)/ttra $(B)/ttrv $(B)/ttrp $(B)/ttrm $(B)/ttrn \
		$(B)/ttrf
	mkdir -p $(DESTDIR)$(BINDIR) $(DESTDIR)$(XSESSIONDIR)
	if [ -f $(DESTDIR)$(BINDIR)/ttr ]; then \
		mv -f $(DESTDIR)$(BINDIR)/ttr $(DESTDIR)$(BINDIR)/ttr.old; fi
	cp $(B)/ttr $(DESTDIR)$(BINDIR)/ttr
	chmod 755 $(DESTDIR)$(BINDIR)/ttr
	rm -f $(DESTDIR)$(BINDIR)/ttrt
	cp $(B)/ttrt $(DESTDIR)$(BINDIR)/ttrt
	chmod 755 $(DESTDIR)$(BINDIR)/ttrt
	rm -f $(DESTDIR)$(BINDIR)/ttrc
	cp $(B)/ttrc $(DESTDIR)$(BINDIR)/ttrc
	chmod 755 $(DESTDIR)$(BINDIR)/ttrc
	rm -f $(DESTDIR)$(BINDIR)/ttrv
	cp $(B)/ttrv $(DESTDIR)$(BINDIR)/ttrv
	chmod 755 $(DESTDIR)$(BINDIR)/ttrv
	rm -f $(DESTDIR)$(BINDIR)/ttrp
	cp $(B)/ttrp $(DESTDIR)$(BINDIR)/ttrp
	chmod 755 $(DESTDIR)$(BINDIR)/ttrp
	rm -f $(DESTDIR)$(BINDIR)/ttrcode
	cp $(B)/ttrcode $(DESTDIR)$(BINDIR)/ttrcode
	chmod 755 $(DESTDIR)$(BINDIR)/ttrcode
	rm -f $(DESTDIR)$(BINDIR)/ttrm
	cp $(B)/ttrm $(DESTDIR)$(BINDIR)/ttrm
	chmod 755 $(DESTDIR)$(BINDIR)/ttrm
	rm -f $(DESTDIR)$(BINDIR)/ttrn
	cp $(B)/ttrn $(DESTDIR)$(BINDIR)/ttrn
	chmod 755 $(DESTDIR)$(BINDIR)/ttrn
	rm -f $(DESTDIR)$(BINDIR)/ttrf
	cp $(B)/ttrf $(DESTDIR)$(BINDIR)/ttrf
	chmod 755 $(DESTDIR)$(BINDIR)/ttrf
	rm -f $(DESTDIR)$(BINDIR)/ttra
	cp $(B)/ttra $(DESTDIR)$(BINDIR)/ttra
	chmod 755 $(DESTDIR)$(BINDIR)/ttra
	rm -f $(DESTDIR)$(BINDIR)/ttre
	cp $(B)/ttre $(DESTDIR)$(BINDIR)/ttre
	chmod 755 $(DESTDIR)$(BINDIR)/ttre
	mkdir -p $(DESTDIR)$(TTRC_DATADIR)
	cp data/ttrc/tc.sh data/ttrc/tc.csh $(DESTDIR)$(TTRC_DATADIR)
	chmod 644 $(DESTDIR)$(TTRC_DATADIR)/tc.sh $(DESTDIR)$(TTRC_DATADIR)/tc.csh
	mkdir -p $(DESTDIR)$(DATADIR)/ttrp/effects
	cp data/ttrp/effects/*.effect $(DESTDIR)$(DATADIR)/ttrp/effects
	chmod 644 $(DESTDIR)$(DATADIR)/ttrp/effects/*
	mkdir -p $(DESTDIR)$(DATADIR)/fonts
	cp $(TW_FONTS) third_party/misc-misc/COPYING $(DESTDIR)$(DATADIR)/fonts
	chmod 644 $(DESTDIR)$(DATADIR)/fonts/*
	if [ -n "$(TERMINFO_DIR)$(DESTDIR)" ]; then \
		d=$(DESTDIR)$(TERMINFO_DIR); \
		[ -n "$(TERMINFO_DIR)" ] || d=$(DESTDIR)$(PREFIX)/share/terminfo; \
		mkdir -p $$d && \
		{ tic -o $$d data/ttrt.ti 2>/dev/null || TERMINFO=$$d tic data/ttrt.ti; }; \
	else \
		tic data/ttrt.ti || echo "tic failed: ttrt will use TERM=xterm" >&2; \
	fi
	cp dist/ttr-session $(DESTDIR)$(BINDIR)/ttr-session
	chmod 755 $(DESTDIR)$(BINDIR)/ttr-session
	cp dist/ttr.desktop $(DESTDIR)$(XSESSIONDIR)/ttr.desktop
	chmod 644 $(DESTDIR)$(XSESSIONDIR)/ttr.desktop
	mkdir -p $(DESTDIR)$(DATADIR)/schemes/ttr $(DESTDIR)$(DATADIR)/schemes/irix \
		$(DESTDIR)$(DATADIR)/schemes/text
	cp data/schemes/ttr/*.ad data/schemes/ttr/README.md \
		$(DESTDIR)$(DATADIR)/schemes/ttr
	cp data/schemes/irix/*.ad data/schemes/irix/README.md \
		$(DESTDIR)$(DATADIR)/schemes/irix
	cp data/schemes/text/*.scheme data/schemes/text/README.md \
		$(DESTDIR)$(DATADIR)/schemes/text
	chmod 644 $(DESTDIR)$(DATADIR)/schemes/ttr/* \
		$(DESTDIR)$(DATADIR)/schemes/irix/* $(DESTDIR)$(DATADIR)/schemes/text/*
	mkdir -p $(DESTDIR)$(ICONDIR) $(DESTDIR)$(APPDIR)
	for n in $(APP_ICONS); do \
		cp data/icons/$$n.svg $(DESTDIR)$(ICONDIR)/$$n.svg && \
		chmod 644 $(DESTDIR)$(ICONDIR)/$$n.svg || exit 1; \
	done
	for n in $(APP_ENTRIES); do \
		cp dist/applications/$$n.desktop $(DESTDIR)$(APPDIR)/$$n.desktop && \
		chmod 644 $(DESTDIR)$(APPDIR)/$$n.desktop || exit 1; \
	done

uninstall:
	rm -f $(DESTDIR)$(BINDIR)/ttr $(DESTDIR)$(BINDIR)/ttr.old \
		$(DESTDIR)$(BINDIR)/ttrt $(DESTDIR)$(BINDIR)/ttr-session \
		$(DESTDIR)$(BINDIR)/ttrc $(DESTDIR)$(BINDIR)/ttrcode $(DESTDIR)$(BINDIR)/ttra $(DESTDIR)$(BINDIR)/ttrv $(DESTDIR)$(BINDIR)/ttre \
		$(DESTDIR)$(BINDIR)/ttrp $(DESTDIR)$(BINDIR)/ttrm $(DESTDIR)$(BINDIR)/ttrn \
		$(DESTDIR)$(BINDIR)/ttrf \
		$(DESTDIR)$(TERMINFO_DIR)/t/ttrt $(DESTDIR)$(TERMINFO_DIR)/x/xterm-ttrt \
		$(DESTDIR)/usr/share/terminfo/t/ttrt $(DESTDIR)/usr/share/terminfo/x/xterm-ttrt \
		$(DESTDIR)/usr/share/lib/terminfo/t/ttrt \
		$(DESTDIR)/usr/share/lib/terminfo/x/xterm-ttrt \
		$(DESTDIR)$(XSESSIONDIR)/ttr.desktop
	for n in $(APP_ICONS); do rm -f $(DESTDIR)$(ICONDIR)/$$n.svg; done
	for n in $(APP_ENTRIES); do rm -f $(DESTDIR)$(APPDIR)/$$n.desktop; done
	rm -rf $(DESTDIR)$(DATADIR) $(DESTDIR)$(TTRC_DATADIR)

clean:
	rm -rf $(B) build-asan
