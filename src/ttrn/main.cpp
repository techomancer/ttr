/*
 * ttrn, the To The Roots notepad (ttrn/DESIGN.md).
 *
 *   ttrn [-new] [-fn font] [-renderer auto|core|soft|gl] [X toolkit options] [[+LINE] file]...
 *
 * Several files open in tabs; without one, an empty "Untitled". A file
 * that does not exist is made when it is saved.
 */
#include "app.h"

#include "../../th/motif.h"
#include "../../th/theme.h"
#include "../../tt/pane.h"
#include "../../tx/appicon.h"
#include "../../tx/scale.h"
#include "../../tx/ttr.h"
#include "core/settings.h"

/* data/icons/ttrn.svg, made into a header by the Makefile. */
#include "icon_ttrn.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <Xm/Xm.h>

#if !defined(TTR_DATADIR)
#define TTR_DATADIR "/usr/share/ttr"
#endif

namespace {

struct Resources {
    String font, scheme, ui_theme, ui_scale, text_rendering, renderer, window_size;
    int tab_width, indent_width, ruler;
    Boolean insert_spaces, auto_indent, line_numbers, show_whitespace, highlight_line;
    Boolean syntax, status_bar, reopen_files, start_empty;
};

#define ROFF(f) XtOffsetOf(Resources, f)
#define RSTR(name, cls, f, dflt) \
    { (String)name, (String)cls, (String)XtRString, sizeof(String), ROFF(f), (String)XtRString, \
      (XtPointer)dflt }
#define RINT(name, cls, f, dflt) \
    { (String)name, (String)cls, (String)XtRInt, sizeof(int), ROFF(f), (String)XtRString, \
      (XtPointer)dflt }
#define RBOOL(name, cls, f, dflt) \
    { (String)name, (String)cls, (String)XtRBoolean, sizeof(Boolean), ROFF(f), \
      (String)XtRString, (XtPointer)dflt }

XrmOptionDescRec k_options[] = {
    { (char*)"-fn", (char*)".font", XrmoptionSepArg, (XPointer)0 },
    { (char*)"-renderer", (char*)".renderer", XrmoptionSepArg, (XPointer)0 },
    /* An empty "Untitled", not last time's files (New Window). */
    { (char*)"-new", (char*)".startEmpty", XrmoptionNoArg, (XPointer) "true" }
};

XtResource k_resources[] = {
    RSTR("font", "Font", font, ""),
    RSTR("colorScheme", "ColorScheme", scheme, ""),
    RSTR("uiTheme", "UiTheme", ui_theme, ""),
    RSTR("uiScale", "UiScale", ui_scale, ""),
    RSTR("textRendering", "TextRendering", text_rendering, "auto"),
    RSTR("renderer", "Renderer", renderer, "auto"),
    RSTR("windowSize", "WindowSize", window_size, ""),
    RINT("tabWidth", "TabWidth", tab_width, "8"),
    RINT("indentWidth", "IndentWidth", indent_width, "4"),
    RINT("rulerColumn", "RulerColumn", ruler, "0"),
    RBOOL("insertSpaces", "InsertSpaces", insert_spaces, "true"),
    RBOOL("autoIndent", "AutoIndent", auto_indent, "true"),
    RBOOL("lineNumbers", "LineNumbers", line_numbers, "false"),
    RBOOL("showWhitespace", "ShowWhitespace", show_whitespace, "false"),
    RBOOL("highlightLine", "HighlightLine", highlight_line, "false"),
    RBOOL("syntaxColors", "SyntaxColors", syntax, "true"),
    RBOOL("statusBar", "StatusBar", status_bar, "true"),
    RBOOL("reopenFiles", "ReopenFiles", reopen_files, "true"),
    RBOOL("startEmpty", "StartEmpty", start_empty, "false")
};

#undef RSTR
#undef RINT
#undef RBOOL
#undef ROFF

/* The settings file's lines as the application's resources, under what
 * the command line says. */
void merge_settings(Widget top)
{
    ttr::SettingsFile file;
    if (!file.load(ttrn::settings_path().c_str()))
        return;
    XrmDatabase db = XtDatabase(XtDisplay(top));
    XrmDatabase mine = 0;
    for (int i = 0; i < file.count(); i++) {
        char spec[200];
        if (strlen(file.name(i)) > 100)
            continue;
        sprintf(spec, "TTRn.%s", file.name(i));
        XrmPutStringResource(&mine, spec, file.value(i));
    }
    if (mine)
        XrmCombineDatabase(mine, &db, False);
}

int usage()
{
    fprintf(stderr, "usage: ttrn [-new] [-fn font] [-renderer auto|core|soft|gl] [X toolkit options] "
                    "[[+LINE] file]...\n");
    return 2;
}

} /* namespace */

int main(int argc, char** argv)
{
    static String fallbacks[] = {
        (String)"*fontList: -*-helvetica-medium-r-normal--12-*-*-*-*-*-iso8859-1",
        (String)"*menuBar*fontList: -*-helvetica-bold-r-normal--12-*",
        (String)"*settingsDialog*frame.title.fontList: -*-helvetica-bold-r-normal--12-*",
        (String)"*XmToggleButton.selectColor: #3c5a8c",
        0
    };
    XtAppContext ctx;
    Widget top = XtAppInitialize(&ctx, "TTRn", k_options, XtNumber(k_options), &argc, argv,
                                 fallbacks, 0, 0);
    th::set_program_path(argv[0]);
    merge_settings(top);
    Resources res;
    XtGetApplicationResources(top, &res, k_resources, XtNumber(k_resources), 0, 0);
    Display* dpy = XtDisplay(top);

    for (int i = 1; i < argc; i++)
        if (argv[i][0] == '-')
            return usage();

    /* The UI scale: Motif's fonts and sizes, before the widgets are made,
     * and the font picked when none is set. */
    static const tx::ScaledFont fonts[] = {
        { "*fontList", "-*-helvetica-medium-r-normal--12-*-*-*-*-*-iso8859-1" },
        { "*menuBar*fontList", "-*-helvetica-bold-r-normal--12-*-*-*-*-*-iso8859-1" },
        { "*settingsDialog*frame.title.fontList",
          "-*-helvetica-bold-r-normal--12-*-*-*-*-*-iso8859-1" }
    };
    int scale = tx::ui_scale_of(res.ui_scale);
    tx::apply_ui_scale(top, scale, fonts, (int)(sizeof(fonts) / sizeof(fonts[0])));

    ttrn::Options o;
    o.font = res.font ? res.font : "";
    o.auto_font = scale == 100 ? ttr::Str(tt::pick_font(dpy))
                               : tx::scale_font(dpy, tt::pick_font(dpy), scale);
    char fdirs[2048];
    tt::font_path(argv[0], TTR_DATADIR, fdirs, sizeof(fdirs));
    o.fallback_fonts = fdirs;
    o.tab_width = res.tab_width > 0 ? res.tab_width : 8;
    o.indent_width = res.indent_width >= 0 ? res.indent_width : 4;
    o.insert_spaces = res.insert_spaces != False;
    o.auto_indent = res.auto_indent != False;
    o.line_numbers = res.line_numbers != False;
    o.show_whitespace = res.show_whitespace != False;
    o.highlight_line = res.highlight_line != False;
    o.ruler = res.ruler > 0 ? res.ruler : 0;
    o.syntax = res.syntax != False;
    o.status_bar = res.status_bar != False;
    o.scheme = res.scheme ? res.scheme : "";
    o.ui_theme = res.ui_theme ? res.ui_theme : "";
    o.ui_scale = res.ui_scale ? res.ui_scale : "";
    o.text_rendering = res.text_rendering ? res.text_rendering : "auto";
    o.renderer = res.renderer && *res.renderer ? res.renderer : "auto";
    o.window_size = res.window_size ? res.window_size : "";
    o.reopen_files = res.reopen_files != False;

    /* The UI theme, for every widget made from here on. */
    th::read_system(dpy);
    th::Theme theme;
    th::find_theme(o.ui_theme.empty() ? tx::ttr_theme() : o.ui_theme.c_str(), &theme);
    XrmDatabase db = XtDatabase(dpy);
    th::apply_theme(&db, theme);

    ttrn::App* app = new ttrn::App(top, o, argv[0]);
    /* Each file in a tab; +LINE goes with the file after it. The first
     * one is shown. */
    long line = 0;
    bool any = false;
    for (int i = 1; i < argc; i++) {
        const char* file = argv[i];
        if (file[0] == '+' && file[1] >= '0' && file[1] <= '9') {
            line = atol(file + 1);
            continue;
        }
        char path[4096];
        if (file[0] == '/') {
            snprintf(path, sizeof(path), "%s", file);
        } else {
            char cwd[2048];
            if (!getcwd(cwd, sizeof(cwd)))
                strcpy(cwd, "/");
            snprintf(path, sizeof(path), "%s/%s", cwd, file);
        }
        app->open(path);
        if (line > 0)
            app->go_to_line(line);
        line = 0;
        any = true;
    }
    if (any)
        app->show_first();
    else if (!res.start_empty)
        app->reopen();
    XtRealizeWidget(top);
    tx::set_app_icon(top, k_icon_ttrn);
    app->realized();
    XtAppMainLoop(ctx);
    return 0;
}
