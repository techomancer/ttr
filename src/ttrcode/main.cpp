/*
 * ttrcode, the ttr code editor (ttrcode/DESIGN.md).
 *
 *   ttrcode [-fn font] [-renderer auto|core|soft|gl] [-dynbg name]
 *           [-text sharp|smooth|auto] [X toolkit options] [directory] [file ...]
 *
 * The directory is the workspace (default: the current one); files open
 * in tabs.
 */
#include "app.h"

#include "../../th/motif.h"
#include "../../tt/pane.h"
#include "core/settings.h"
#include "../../tx/appicon.h"
#include "../../tx/scale.h"

/* data/icons/ttrcode.svg, made into a header by the Makefile. */
#include "icon_ttrcode.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <Xm/Xm.h>

#if !defined(TTR_DATADIR)
#define TTR_DATADIR "/usr/share/ttr"
#endif

namespace {

struct Resources {
    String font;
    int tab_width;
    int indent_width;
    Boolean insert_spaces;
    Boolean line_numbers;
    String scheme, ui_theme;
    int tree_width, bottom_height;
    String renderer, terminal_background;
    Boolean auto_indent, show_whitespace, highlight_line, cursor_blink;
    int ruler;
    String cursor_shape, cursor_color;
    String terminal_font, text_rendering, terminal_text_rendering;
    String layout, debug_layout, debug_program, debug_args, debug_dir, debug_watch,
        debug_breakpoints, debug_data_breakpoints;
    String ui_scale;
    String agent_program, agent_endpoint, agent_model, agent_mode;
    Boolean agent_follow;
    String build_command, build_dir;
    Boolean build_save;
};

#define ROFF(f) XtOffsetOf(Resources, f)
#define RSTR(name, cls, f, dflt) \
    { (String)name, (String)cls, (String)XtRString, sizeof(String), ROFF(f), (String)XtRString, \
      (XtPointer)dflt }
XtResource k_resources[] = {
    RSTR("font", "Font", font, ""),
    { (String)"tabWidth", (String)"TabWidth", (String)XtRInt, sizeof(int), ROFF(tab_width),
      (String)XtRString, (XtPointer)"8" },
    { (String)"indentWidth", (String)"IndentWidth", (String)XtRInt, sizeof(int),
      ROFF(indent_width), (String)XtRString, (XtPointer)"4" },
    { (String)"insertSpaces", (String)"InsertSpaces", (String)XtRBoolean, sizeof(Boolean),
      ROFF(insert_spaces), (String)XtRString, (XtPointer)"true" },
    { (String)"lineNumbers", (String)"LineNumbers", (String)XtRBoolean, sizeof(Boolean),
      ROFF(line_numbers), (String)XtRString, (XtPointer)"true" },
    RSTR("colorScheme", "ColorScheme", scheme, "Light"),
    RSTR("uiTheme", "UiTheme", ui_theme, ""),
    { (String)"treeWidth", (String)"TreeWidth", (String)XtRInt, sizeof(int), ROFF(tree_width),
      (String)XtRString, (XtPointer)"220" },
    { (String)"bottomHeight", (String)"BottomHeight", (String)XtRInt, sizeof(int),
      ROFF(bottom_height), (String)XtRString, (XtPointer)"220" },
    RSTR("renderer", "Renderer", renderer, "auto"),
    { (String)"autoIndent", (String)"AutoIndent", (String)XtRBoolean, sizeof(Boolean),
      ROFF(auto_indent), (String)XtRString, (XtPointer)"true" },
    { (String)"showWhitespace", (String)"ShowWhitespace", (String)XtRBoolean, sizeof(Boolean),
      ROFF(show_whitespace), (String)XtRString, (XtPointer)"false" },
    { (String)"highlightLine", (String)"HighlightLine", (String)XtRBoolean, sizeof(Boolean),
      ROFF(highlight_line), (String)XtRString, (XtPointer)"true" },
    { (String)"cursorBlink", (String)"CursorBlink", (String)XtRBoolean, sizeof(Boolean),
      ROFF(cursor_blink), (String)XtRString, (XtPointer)"true" },
    { (String)"rulerColumn", (String)"RulerColumn", (String)XtRInt, sizeof(int), ROFF(ruler),
      (String)XtRString, (XtPointer)"80" },
    RSTR("cursorShape", "CursorShape", cursor_shape, "bar"),
    RSTR("cursorColor", "CursorColor", cursor_color, ""),
    RSTR("terminalBackground", "TerminalBackground", terminal_background, ""),
    RSTR("terminalFont", "TerminalFont", terminal_font, ""),
    RSTR("textRendering", "TextRendering", text_rendering, "auto"),
    RSTR("terminalTextRendering", "TerminalTextRendering", terminal_text_rendering, "auto"),
    RSTR("layout", "Layout", layout, ""),
    RSTR("debugLayout", "DebugLayout", debug_layout, ""),
    RSTR("debugProgram", "DebugProgram", debug_program, ""),
    RSTR("debugArgs", "DebugArgs", debug_args, ""),
    RSTR("debugDir", "DebugDir", debug_dir, ""),
    RSTR("debugWatch", "DebugWatch", debug_watch, ""),
    RSTR("debugBreakpoints", "DebugBreakpoints", debug_breakpoints, ""),
    RSTR("debugDataBreakpoints", "DebugDataBreakpoints", debug_data_breakpoints, ""),
    RSTR("uiScale", "UiScale", ui_scale, ""),
    RSTR("agentProgram", "AgentProgram", agent_program, ""),
    RSTR("agentEndpoint", "AgentEndpoint", agent_endpoint, ""),
    RSTR("agentModel", "AgentModel", agent_model, ""),
    RSTR("agentMode", "AgentMode", agent_mode, "ask"),
    { (String)"agentFollow", (String)"AgentFollow", (String)XtRBoolean, sizeof(Boolean),
      ROFF(agent_follow), (String)XtRString, (XtPointer)"false" },
    RSTR("buildCommand", "BuildCommand", build_command, "make"),
    RSTR("buildDirectory", "BuildDirectory", build_dir, ""),
    { (String)"buildSaveFiles", (String)"BuildSaveFiles", (String)XtRBoolean, sizeof(Boolean),
      ROFF(build_save), (String)XtRString, (XtPointer)"true" }
};
#undef RSTR
#undef ROFF

XrmOptionDescRec k_options[] = {
    { (char*)"-fn", (char*)".font", XrmoptionSepArg, 0 },
    { (char*)"-font", (char*)".font", XrmoptionSepArg, 0 },
    { (char*)"-renderer", (char*)".renderer", XrmoptionSepArg, 0 },
    { (char*)"-dynbg", (char*)".terminalBackground", XrmoptionSepArg, 0 },
    { (char*)"-text", (char*)".textRendering", XrmoptionSepArg, 0 }
};

/* The settings file's lines as the application's resources, under what
 * the command line says. */
void merge_settings(Widget top)
{
    ttr::SettingsFile file;
    if (!file.load(ttrcode::settings_path().c_str()))
        return;
    XrmDatabase db = XtDatabase(XtDisplay(top));
    XrmDatabase mine = 0;
    for (int i = 0; i < file.count(); i++) {
        char spec[200];
        if (strlen(file.name(i)) > 100)
            continue;
        sprintf(spec, "TTRcode.%s", file.name(i));
        XrmPutStringResource(&mine, spec, file.value(i));
    }
    /* Not over what is already there (the command line, -xrm). */
    if (mine)
        XrmCombineDatabase(mine, &db, False);
}

} /* namespace */

int main(int argc, char** argv)
{
    static String fallbacks[] = {
        (String)"*fontList: -*-helvetica-medium-r-normal--12-*-*-*-*-*-iso8859-1",
        (String)"*menuBar*fontList: -*-helvetica-bold-r-normal--12-*",
        (String)"*tabs*fontList: -*-helvetica-medium-r-normal--12-*",
        (String)"*settingsDialog*frame.title.fontList: -*-helvetica-bold-r-normal--12-*",
        (String)"*XmToggleButton.selectColor: #3c5a8c",
        (String)"*XmScrollBar.width: 17",
        (String)"*XmScrollBar.height: 17",
        (String)"*tree.visibleItemCount: 20",
        0
    };
    XtAppContext ctx;
    Widget top = XtAppInitialize(&ctx, "TTRcode", k_options, XtNumber(k_options), &argc, argv,
                                 fallbacks, 0, 0);
    th::set_program_path(argv[0]);
    merge_settings(top);
    Resources res;
    XtGetApplicationResources(top, &res, k_resources, XtNumber(k_resources), 0, 0);
    Display* dpy = XtDisplay(top);

    /* The workspace: a directory argument, or here. */
    char cwd[2048];
    if (!getcwd(cwd, sizeof(cwd)))
        strcpy(cwd, "/");
    static char workspace[2048];
    strcpy(workspace, cwd);
    int first_file = 1;
    struct stat st;
    if (argc > 1 && argv[1][0] == '-') {
        fprintf(stderr, "usage: ttrcode [-fn font] [-renderer auto|core|soft|gl] [-dynbg name]\n"
                        "               [-text sharp|smooth|auto] [directory] [file ...]\n");
        return 2;
    }
    if (argc > 1 && stat(argv[1], &st) == 0 && S_ISDIR(st.st_mode)) {
        if (argv[1][0] == '/')
            snprintf(workspace, sizeof(workspace), "%s", argv[1]);
        else
            snprintf(workspace, sizeof(workspace), "%s/%s", cwd, argv[1]);
        size_t l = strlen(workspace);
        while (l > 1 && workspace[l - 1] == '/')
            workspace[--l] = 0;
        first_file = 2;
    }

    /* The UI scale: Motif's fonts and sizes, before the widgets are made,
     * and the font picked when none is set. */
    static const tx::ScaledFont fonts[] = {
        { "*fontList", "-*-helvetica-medium-r-normal--12-*-*-*-*-*-iso8859-1" },
        { "*menuBar*fontList", "-*-helvetica-bold-r-normal--12-*-*-*-*-*-iso8859-1" },
        { "*tabs*fontList", "-*-helvetica-medium-r-normal--12-*-*-*-*-*-iso8859-1" },
        { "*settingsDialog*frame.title.fontList",
          "-*-helvetica-bold-r-normal--12-*-*-*-*-*-iso8859-1" }
    };
    int scale = tx::ui_scale_of(res.ui_scale);
    tx::apply_ui_scale(top, scale, fonts, (int)(sizeof(fonts) / sizeof(fonts[0])));
    static ttr::Str auto_font;
    auto_font = scale == 100 ? ttr::Str(tt::pick_font(dpy))
                             : tx::scale_font(dpy, tt::pick_font(dpy), scale);

    static char fdirs[2048];
    tt::font_path(argv[0], TTR_DATADIR, fdirs, sizeof(fdirs));
    ttrcode::Options o;
    o.font = res.font ? res.font : "";
    o.auto_font = auto_font.c_str();
    o.ui_scale = res.ui_scale ? res.ui_scale : "";
    o.fallback_fonts = fdirs;
    o.workspace = workspace;
    o.tab_width = res.tab_width > 0 ? res.tab_width : 8;
    o.indent_width = res.indent_width > 0 ? res.indent_width : 0;
    o.insert_spaces = res.insert_spaces != False;
    o.line_numbers = res.line_numbers != False;
    o.scheme = res.scheme;
    o.ui_theme = res.ui_theme ? res.ui_theme : "";
    o.tree_width = res.tree_width > 40 ? res.tree_width : 220;
    o.bottom_height = res.bottom_height > 40 ? res.bottom_height : 220;
    o.renderer = res.renderer;
    o.auto_indent = res.auto_indent != False;
    o.show_whitespace = res.show_whitespace != False;
    o.highlight_line = res.highlight_line != False;
    o.cursor_blink = res.cursor_blink != False;
    o.ruler = res.ruler >= 0 ? res.ruler : 0;
    o.cursor_shape = res.cursor_shape ? res.cursor_shape : "bar";
    o.cursor_color = res.cursor_color ? res.cursor_color : "";
    o.terminal_background = res.terminal_background;
    o.terminal_font = res.terminal_font ? res.terminal_font : "";
    o.text_rendering = res.text_rendering ? res.text_rendering : "auto";
    o.terminal_text_rendering = res.terminal_text_rendering ? res.terminal_text_rendering : "auto";
    o.layout = res.layout ? res.layout : "";
    o.debug_layout = res.debug_layout ? res.debug_layout : "";
    o.debug_program = res.debug_program ? res.debug_program : "";
    o.debug_args = res.debug_args ? res.debug_args : "";
    o.debug_dir = res.debug_dir ? res.debug_dir : "";
    o.debug_watch = res.debug_watch ? res.debug_watch : "";
    o.debug_breakpoints = res.debug_breakpoints ? res.debug_breakpoints : "";
    o.debug_data_breakpoints = res.debug_data_breakpoints ? res.debug_data_breakpoints : "";
    o.agent_program = res.agent_program ? res.agent_program : "";
    o.agent_endpoint = res.agent_endpoint ? res.agent_endpoint : "";
    o.agent_model = res.agent_model ? res.agent_model : "";
    o.agent_mode = res.agent_mode ? res.agent_mode : "ask";
    o.agent_follow = res.agent_follow != False;
    o.build_command = res.build_command ? res.build_command : "make";
    o.build_dir = res.build_dir ? res.build_dir : "";
    o.build_save = res.build_save != False;
    /* ttra from the same place as ttrcode (the build directory, or the
     * installed bin), else from PATH. */
    static char agent_default[2048];
    strcpy(agent_default, "ttra");
    {
        const char* slash = strrchr(argv[0], '/');
        if (slash && strlen(cwd) + (size_t)(slash - argv[0]) + 8 < sizeof(agent_default)) {
            char p[2048];
            size_t k = 0;
            if (argv[0][0] != '/') {
                k = strlen(cwd);
                memcpy(p, cwd, k);
                p[k++] = '/';
            }
            memcpy(p + k, argv[0], slash - argv[0] + 1);
            strcpy(p + k + (slash - argv[0] + 1), "ttra");
            if (access(p, X_OK) == 0)
                strcpy(agent_default, p);
        }
    }
    o.agent_default = agent_default;

    /* The UI theme, for every widget made from here on. */
    th::read_system(dpy);
    th::Theme theme;
    th::find_theme(o.ui_theme[0] ? o.ui_theme : tx::ttr_theme(), &theme);
    XrmDatabase db = XtDatabase(dpy);
    th::apply_theme(&db, theme);

    ttrcode::App* app = new ttrcode::App(top, o);
    for (int i = first_file; i < argc; i++) {
        char path[2048];
        if (argv[i][0] == '/')
            snprintf(path, sizeof(path), "%s", argv[i]);
        else
            snprintf(path, sizeof(path), "%s/%s", cwd, argv[i]);
        app->open_file(path);
    }
    if (first_file >= argc)
        app->command(ttrcode::CMD_NEW);

    XtRealizeWidget(top);
    tx::set_app_icon(top, k_icon_ttrcode);
    app->realized();
    XtAppMainLoop(ctx);
    return 0;
}
