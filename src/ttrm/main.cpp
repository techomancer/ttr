/*
 * ttrm, the ttr compare tool (ttrm/DESIGN.md).
 *
 *   ttrm [-fn font] [-renderer auto|core|soft|gl] [-text sharp|smooth|auto]
 *        [X toolkit options] LEFT RIGHT
 *   ttrm [options] LEFT BASE RIGHT [-o OUTPUT]
 *   ttrm [options] --merge LOCAL BASE REMOTE -o MERGED
 *
 * Compares two files side by side, or two directories as one tree. A
 * directory and a file compare the file with the one of the same name
 * in the directory, as diff does. Three files are merged: LEFT and
 * RIGHT both changed from BASE, the result saved to OUTPUT (BASE when
 * there is none). --merge is git's mergetool: the exit status is 0 only
 * when MERGED was saved with no conflicts left.
 */
#include "app.h"
#include "dirwin.h"
#include "look.h"
#include "merge.h"
#include "opendlg.h"

#include "../../th/motif.h"
#include "../../tt/pane.h"
#include "../core/settings.h"
#include "../../tx/appicon.h"
#include "../../tx/scale.h"
#include "../../tx/ttr.h"

/* data/icons/ttrm.svg, made into a header by the Makefile. */
#include "icon_ttrm.h"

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
    String scheme, diff_colors, ui_theme, ui_scale;
    String renderer, text_rendering;
    int tab_width;
    Boolean line_numbers, show_whitespace;
    String algorithm, ignore_space;
    Boolean ignore_case, ignore_blank_lines;
    String dir_method, exclude;
    Boolean follow_links, sort_ignore_case;
    Boolean show_identical, show_different, show_left, show_right;
    Boolean auto_merge, show_base;
};

#define ROFF(f) XtOffsetOf(Resources, f)
#define RSTR(name, cls, f, dflt) \
    { (String)name, (String)cls, (String)XtRString, sizeof(String), ROFF(f), (String)XtRString, \
      (XtPointer)dflt }
#define RBOOL(name, cls, f, dflt) \
    { (String)name, (String)cls, (String)XtRBoolean, sizeof(Boolean), ROFF(f), \
      (String)XtRString, (XtPointer)dflt }
XtResource k_resources[] = {
    RSTR("font", "Font", font, ""),
    RSTR("colorScheme", "ColorScheme", scheme, "Light"),
    RSTR("diffColors", "DiffColors", diff_colors, "Soft"),
    RSTR("uiTheme", "UiTheme", ui_theme, ""),
    RSTR("uiScale", "UiScale", ui_scale, ""),
    RSTR("renderer", "Renderer", renderer, "auto"),
    RSTR("textRendering", "TextRendering", text_rendering, "auto"),
    { (String)"tabWidth", (String)"TabWidth", (String)XtRInt, sizeof(int), ROFF(tab_width),
      (String)XtRString, (XtPointer)"8" },
    RBOOL("lineNumbers", "LineNumbers", line_numbers, "true"),
    RBOOL("showWhitespace", "ShowWhitespace", show_whitespace, "false"),
    RSTR("algorithm", "Algorithm", algorithm, "histogram"),
    RSTR("ignoreSpace", "IgnoreSpace", ignore_space, "trailing"),
    RBOOL("ignoreCase", "IgnoreCase", ignore_case, "false"),
    RBOOL("ignoreBlankLines", "IgnoreBlankLines", ignore_blank_lines, "false"),
    RSTR("dirMethod", "DirMethod", dir_method, "content"),
    RSTR("exclude", "Exclude", exclude, ".git .svn CVS build build-* *.o *.obj"),
    RBOOL("followLinks", "FollowLinks", follow_links, "false"),
    RBOOL("sortIgnoreCase", "SortIgnoreCase", sort_ignore_case, "false"),
    RBOOL("showIdentical", "ShowIdentical", show_identical, "true"),
    RBOOL("showDifferent", "ShowDifferent", show_different, "true"),
    RBOOL("showLeftOnly", "ShowLeftOnly", show_left, "true"),
    RBOOL("showRightOnly", "ShowRightOnly", show_right, "true"),
    RBOOL("autoMerge", "AutoMerge", auto_merge, "true"),
    RBOOL("showBase", "ShowBase", show_base, "false")
};
#undef RBOOL
#undef RSTR
#undef ROFF

XrmOptionDescRec k_options[] = {
    { (char*)"-fn", (char*)".font", XrmoptionSepArg, 0 },
    { (char*)"-font", (char*)".font", XrmoptionSepArg, 0 },
    { (char*)"-renderer", (char*)".renderer", XrmoptionSepArg, 0 },
    { (char*)"-text", (char*)".textRendering", XrmoptionSepArg, 0 }
};

/* The settings file's lines as the application's resources, under what
 * the command line says. */
void merge_settings(Widget top)
{
    ttr::SettingsFile file;
    if (!file.load(ttrm::settings_path().c_str()))
        return;
    XrmDatabase db = XtDatabase(XtDisplay(top));
    XrmDatabase mine = 0;
    for (int i = 0; i < file.count(); i++) {
        char spec[200];
        if (strlen(file.name(i)) > 100)
            continue;
        sprintf(spec, "TTRm.%s", file.name(i));
        XrmPutStringResource(&mine, spec, file.value(i));
    }
    if (mine)
        XrmCombineDatabase(mine, &db, False);
}

int usage()
{
    fprintf(stderr, "usage: ttrm [-fn font] [-renderer auto|core|soft|gl] [-text sharp|smooth|auto]\n"
                    "            LEFT RIGHT\n"
                    "       ttrm [options] LEFT BASE RIGHT [-o OUTPUT]\n"
                    "       ttrm [options] --merge LOCAL BASE REMOTE -o MERGED\n"
                    "LEFT and RIGHT are two files, or two directories. With three files,\n"
                    "LEFT and RIGHT are merged from BASE into OUTPUT (BASE if not given).\n"
                    "Without two paths, ttrm asks for them in its Compare dialog.\n");
    return 2;
}

bool is_dir(const char* p)
{
    struct stat st;
    return stat(p, &st) == 0 && S_ISDIR(st.st_mode);
}

/* An absolute path; a directory paired with a file becomes the file of
 * the same name in it. */
void resolve(const char* cwd, const char* p, const char* other, char* out, size_t cap)
{
    char abs[4096];
    while (p[0] == '.' && p[1] == '/' && p[2])
        for (p += 2; *p == '/'; p++) {}
    if (p[0] == '/')
        snprintf(abs, sizeof(abs), "%s", p);
    else
        snprintf(abs, sizeof(abs), "%s/%s", cwd, p);
    if (is_dir(abs) && !is_dir(other)) {
        const char* base = strrchr(other, '/');
        base = base ? base + 1 : other;
        size_t l = strlen(abs);
        while (l > 1 && abs[l - 1] == '/')
            abs[--l] = 0;
        snprintf(out, cap, "%s/%s", abs, base);
    } else {
        snprintf(out, cap, "%s", abs);
    }
}

} /* namespace */

int main(int argc, char** argv)
{
    static String fallbacks[] = {
        (String)"*fontList: -*-helvetica-medium-r-normal--12-*-*-*-*-*-iso8859-1",
        (String)"*menuBar*fontList: -*-helvetica-bold-r-normal--12-*",
        (String)"*XmToggleButton.selectColor: #3c5a8c",
        0
    };
    XtAppContext ctx;
    Widget top = XtAppInitialize(&ctx, "TTRm", k_options, XtNumber(k_options), &argc, argv,
                                 fallbacks, 0, 0);
    th::set_program_path(argv[0]);
    merge_settings(top);
    Resources res;
    XtGetApplicationResources(top, &res, k_resources, XtNumber(k_resources), 0, 0);
    Display* dpy = XtDisplay(top);

    /* The paths, --merge and -o OUTPUT. */
    const char* path[3] = { 0, 0, 0 };
    const char* output = 0;
    bool git = false;
    int npaths = 0;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--merge") == 0) {
            git = true;
        } else if (strcmp(argv[i], "-o") == 0 && i + 1 < argc) {
            output = argv[++i];
        } else if (argv[i][0] == '-' && argv[i][1]) {
            return usage();
        } else {
            if (npaths == 3)
                return usage();
            path[npaths++] = argv[i];
        }
    }
    /* Fewer than two paths open the Compare dialog (below); -o is for
     * three, and --merge needs both. */
    if ((git && (npaths != 3 || !output)) || (!git && output && npaths != 3))
        return usage();

    static const tx::ScaledFont fonts[] = {
        { "*fontList", "-*-helvetica-medium-r-normal--12-*-*-*-*-*-iso8859-1" },
        { "*menuBar*fontList", "-*-helvetica-bold-r-normal--12-*-*-*-*-*-iso8859-1" }
    };
    int scale = res.ui_scale && *res.ui_scale ? tx::ui_scale_of(res.ui_scale) : tx::ttr_ui_scale();
    tx::apply_ui_scale(top, scale, fonts, (int)(sizeof(fonts) / sizeof(fonts[0])));
    ttrm::Look& look = ttrm::look();
    look.auto_font = scale == 100 ? ttr::Str(tt::pick_font(dpy))
                                  : tx::scale_font(dpy, tt::pick_font(dpy), scale);
    look.font = res.font ? res.font : "";
    look.text_rendering = res.text_rendering && *res.text_rendering ? res.text_rendering : "auto";
    look.scheme = res.scheme && *res.scheme ? res.scheme : "Light";
    look.diff_colors = res.diff_colors && *res.diff_colors ? res.diff_colors : "Soft";
    look.ui_scale = res.ui_scale ? res.ui_scale : "";
    look.ui_theme = res.ui_theme ? res.ui_theme : "";

    static char fdirs[2048];
    tt::font_path(argv[0], TTR_DATADIR, fdirs, sizeof(fdirs));
    ttrm::AppOptions o;
    o.fallback_fonts = fdirs;
    o.renderer = res.renderer;
    o.tab_width = res.tab_width > 0 ? res.tab_width : 8;
    o.line_numbers = res.line_numbers != False;
    o.show_whitespace = res.show_whitespace != False;
    o.compare.algorithm = res.algorithm && strcmp(res.algorithm, "myers") == 0 ? tv::MYERS
                                                                             : tv::HISTOGRAM;
    unsigned flags = 0;
    const char* sp = res.ignore_space ? res.ignore_space : "trailing";
    if (strcmp(sp, "all") == 0)
        flags |= tv::IGNORE_ALL_SPACE;
    else if (strcmp(sp, "change") == 0)
        flags |= tv::IGNORE_SPACE_CHANGE;
    else if (strcmp(sp, "trailing") == 0)
        flags |= tv::IGNORE_TRAILING_SPACE;
    if (res.ignore_case)
        flags |= tv::IGNORE_CASE;
    if (res.ignore_blank_lines)
        flags |= tv::IGNORE_BLANK_LINES;
    o.compare.flags = flags;

    th::read_system(dpy);
    th::Theme theme;
    th::find_theme(res.ui_theme && *res.ui_theme ? res.ui_theme : tx::ttr_theme(), &theme);
    XrmDatabase db = XtDatabase(dpy);
    th::apply_theme(&db, theme);

    static char asked[ttrm::CP_COUNT][ttrm::CP_PATH_MAX];
    if (npaths < 2) {
        if (!ttrm::compare_dialog(dpy, k_icon_ttrm, path[0], asked))
            return 0;
        path[0] = asked[ttrm::CP_LEFT];
        if (asked[ttrm::CP_BASE][0]) {
            npaths = 3;
            path[1] = asked[ttrm::CP_BASE];
            path[2] = asked[ttrm::CP_RIGHT];
            output = asked[ttrm::CP_OUTPUT][0] ? asked[ttrm::CP_OUTPUT] : 0;
        } else {
            npaths = 2;
            path[1] = asked[ttrm::CP_RIGHT];
        }
    }
    char cwd[2048];
    if (!getcwd(cwd, sizeof(cwd)))
        strcpy(cwd, "/");
    static char left[4096], right[4096], base[4096], out[4096];
    bool three = npaths == 3;
    if (three) {
        for (int i = 0; i < 3; i++)
            if (is_dir(path[i])) {
                fprintf(stderr, "ttrm: %s is a directory; three-way merges are of files\n",
                        path[i]);
                return 2;
            }
        resolve(cwd, path[0], path[0], left, sizeof(left));
        resolve(cwd, path[1], path[1], base, sizeof(base));
        resolve(cwd, path[2], path[2], right, sizeof(right));
        resolve(cwd, output ? output : path[1], output ? output : path[1], out, sizeof(out));
    } else {
        resolve(cwd, path[0], path[1], left, sizeof(left));
        resolve(cwd, path[1], path[0], right, sizeof(right));
    }
    bool dirs = !three && is_dir(left) && is_dir(right);
    if (!git)
        ttrm::add_recent(left, right, three ? base : 0, three && output ? out : 0);

    char title[600];
    const char* lb = strrchr(left, '/');
    const char* rb = strrchr(right, '/');
    snprintf(title, sizeof(title), "%.250s - %.250s - ttrm", lb ? lb + 1 : left, rb ? rb + 1 : right);
    if (three) {
        const char* ob = strrchr(out, '/');
        snprintf(title, sizeof(title), "Merge %.500s - ttrm", ob ? ob + 1 : out);
        ttrm::MergeWin* w = new ttrm::MergeWin(top, o, res.auto_merge != False,
                                               res.show_base != False);
        XtVaSetValues(top, XmNtitle, title, XmNiconName, "ttrm", (char*)0);
        ttrm::fit_screen(top);
        XtRealizeWidget(top);
        tx::set_app_icon(top, k_icon_ttrm);
        w->realized();
        w->set_labels(path[0], path[1], path[2]);
        w->merge(left, base, right, out, git);
    } else if (dirs) {
        ttrm::DirOptions d;
        const char* m = res.dir_method ? res.dir_method : "content";
        d.method = strcmp(m, "quick") == 0 ? ttrm::DM_QUICK
                 : strcmp(m, "text") == 0 ? ttrm::DM_TEXT : ttrm::DM_CONTENT;
        d.flags = flags;
        d.follow_links = res.follow_links != False;
        d.ignore_case = res.sort_ignore_case != False;
        d.exclude = res.exclude ? res.exclude : "";
        ttrm::DirViewOptions v;
        for (int i = 0; i < ttrm::ST_COUNT; i++)
            v.show[i] = true;
        v.show[ttrm::ST_SAME] = res.show_identical != False;
        v.show[ttrm::ST_DIFFERS] = res.show_different != False;
        v.show[ttrm::ST_LEFT] = res.show_left != False;
        v.show[ttrm::ST_RIGHT] = res.show_right != False;
        ttrm::DirWin* w = new ttrm::DirWin(top, o, d, v);
        XtVaSetValues(top, XmNtitle, title, XmNiconName, "ttrm", (char*)0);
        ttrm::fit_screen(top);
        XtRealizeWidget(top);
        tx::set_app_icon(top, k_icon_ttrm);
        w->realized();
        w->compare(left, right);
    } else {
        ttrm::App* app = new ttrm::App(top, o);
        XtVaSetValues(top, XmNtitle, title, XmNiconName, "ttrm", (char*)0);
        ttrm::fit_screen(top);
        XtRealizeWidget(top);
        tx::set_app_icon(top, k_icon_ttrm);
        app->realized();
        app->compare(left, right);
    }
    XtAppMainLoop(ctx);
    return 0;
}
