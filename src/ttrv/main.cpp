/*
 * ttrv, the To The Roots image viewer (ttrv/DESIGN.md).
 *
 *   ttrv [-fullscreen] [-renderer auto|gl|soft] [X toolkit options] [folder | image]
 *   ttrv -wallpaper
 *
 * A folder opens in the browser; an image opens in the viewer (full
 * screen with -fullscreen), its folder behind it. Archives are folders.
 * Without one: the folder Tools > Settings says (startFolder), else the
 * current one.
 *
 * -wallpaper sets the wallpaper ttrv set last again (the X server
 * forgets it when it stops) and exits: for a session's start.
 */
#include "app.h"
#include "wallpaper.h"

#include "../../th/motif.h"
#include "../../th/theme.h"
#include "../../tx/appicon.h"
#include "../../tx/scale.h"
#include "../../tx/ttr.h"
#include "../../tx/window.h"
#include "core/settings.h"
#include "icon_ttrv.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/stat.h>
#include <Xm/Xm.h>

namespace {

struct Resources {
    String layout, list_font, ui_scale, ui_theme, image_visual, view_mode, renderer;
    String start_folder, last_folder, viewer_bg, window_size;
    String wall_path, wall_mode, prev_wall_path, prev_wall_mode;
    int slide_seconds;
    Boolean status_bar, set_wallpaper;
    int sort_key, cache_mb, thumb_size, texture_mb;
    Boolean sort_reverse, show_hidden, fullscreen, auto_rotate, toolbar, enlarge;
    Boolean start_maximized, watch_folder, fill, show_name;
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
    { (char*)"-fullscreen", (char*)".fullScreen", XrmoptionNoArg, (XPointer) "true" },
    { (char*)"-renderer", (char*)".renderer", XrmoptionSepArg, (XPointer)0 },
    { (char*)"-wallpaper", (char*)".setWallpaper", XrmoptionNoArg, (XPointer) "true" }
};

XtResource k_resources[] = {
    RSTR("layout", "Layout", layout, ""),
    RSTR("listFont", "ListFont", list_font, ""),
    RSTR("uiScale", "UiScale", ui_scale, ""),
    RSTR("uiTheme", "UiTheme", ui_theme, ""),
    RSTR("imageVisual", "ImageVisual", image_visual, "auto"),
    RSTR("renderer", "Renderer", renderer, "auto"),
    RINT("textureMegabytes", "TextureMegabytes", texture_mb, "0"),
    RINT("sortKey", "SortKey", sort_key, "0"),
    RSTR("viewMode", "ViewMode", view_mode, "details"),
    RINT("thumbnailSize", "ThumbnailSize", thumb_size, "128"),
    RINT("cacheMegabytes", "CacheMegabytes", cache_mb, "0"),
    RBOOL("sortReverse", "SortReverse", sort_reverse, "false"),
    RBOOL("showHidden", "ShowHidden", show_hidden, "false"),
    RBOOL("fullScreen", "FullScreen", fullscreen, "false"),
    RBOOL("autoRotate", "AutoRotate", auto_rotate, "true"),
    RSTR("startFolder", "StartFolder", start_folder, ""),
    RSTR("lastFolder", "LastFolder", last_folder, ""),
    RSTR("viewerBackground", "ViewerBackground", viewer_bg, "#000000"),
    RBOOL("toolbar", "Toolbar", toolbar, "true"),
    RBOOL("enlargeSmall", "EnlargeSmall", enlarge, "false"),
    RBOOL("startMaximized", "StartMaximized", start_maximized, "true"),
    RSTR("windowSize", "WindowSize", window_size, ""),
    RBOOL("watchFolder", "WatchFolder", watch_folder, "true"),
    RBOOL("fillWindow", "FillWindow", fill, "false"),
    RBOOL("showName", "ShowName", show_name, "true"),
    RINT("slideShowSeconds", "SlideShowSeconds", slide_seconds, "5"),
    RBOOL("statusBar", "StatusBar", status_bar, "true"),
    RSTR("wallpaper", "Wallpaper", wall_path, ""),
    RSTR("wallpaperMode", "WallpaperMode", wall_mode, "fill"),
    RSTR("previousWallpaper", "PreviousWallpaper", prev_wall_path, ""),
    RSTR("previousWallpaperMode", "PreviousWallpaperMode", prev_wall_mode, "fill"),
    RBOOL("setWallpaper", "SetWallpaper", set_wallpaper, "false")
};

/* A folder there is (local: archives and the like are checked when they
 * are listed). */
bool is_folder(const char* path)
{
    struct stat st;
    return path && *path == '/' && stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}
#undef RSTR
#undef RINT
#undef RBOOL
#undef ROFF

/* The settings file's lines as the application's resources, under what
 * the command line says. */
void merge_settings(Widget top)
{
    ttr::SettingsFile file;
    if (!file.load(ttrv::settings_path().c_str()))
        return;
    XrmDatabase db = XtDatabase(XtDisplay(top));
    XrmDatabase mine = 0;
    for (int i = 0; i < file.count(); i++) {
        char spec[200];
        if (strlen(file.name(i)) > 100)
            continue;
        sprintf(spec, "TTRv.%s", file.name(i));
        XrmPutStringResource(&mine, spec, file.value(i));
    }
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
        (String)"*XmToggleButton.selectColor: #3c5a8c",
        (String)"*XmScrollBar.width: 17",
        (String)"*XmScrollBar.height: 17",
        0
    };
    XtAppContext ctx;
    Widget top = XtAppInitialize(&ctx, "TTRv", k_options, XtNumber(k_options), &argc, argv,
                                 fallbacks, 0, 0);
    merge_settings(top);
    Resources res;
    XtGetApplicationResources(top, &res, k_resources, XtNumber(k_resources), 0, 0);
    /* More than one path (files dropped on the IRIX desktop icon): the
     * first. */
    for (int i = 1; i < argc; i++)
        if (argv[i][0] == '-') {
            fprintf(stderr, "usage: ttrv [-fullscreen] [-renderer auto|gl|soft] "
                            "[X toolkit options] [folder | image]\n"
                            "       ttrv -wallpaper\n");
            return 2;
        }
    if (res.set_wallpaper) {
        if (!res.wall_path || !*res.wall_path) {
            fprintf(stderr, "ttrv: no wallpaper set yet (Tools > Wallpaper)\n");
            return 1;
        }
        char err[300];
        if (!ttrv::set_wallpaper(XtDisplay(top), res.wall_path, ttrv::wall_mode_of(res.wall_mode),
                                 res.auto_rotate != False, err, sizeof(err))) {
            fprintf(stderr, "ttrv: %s: %s\n", res.wall_path, err);
            return 1;
        }
        return 0;
    }

    static const tx::ScaledFont fonts[] = {
        { "*fontList", "-*-helvetica-medium-r-normal--12-*-*-*-*-*-iso8859-1" },
        { "*menuBar*fontList", "-*-helvetica-bold-r-normal--12-*-*-*-*-*-iso8859-1" },
        { "*tabs*fontList", "-*-helvetica-medium-r-normal--12-*-*-*-*-*-iso8859-1" }
    };
    int scale = tx::ui_scale_of(res.ui_scale);
    tx::apply_ui_scale(top, scale, fonts, (int)(sizeof(fonts) / sizeof(fonts[0])));
    th::read_system(XtDisplay(top));
    th::Theme theme;
    th::find_theme(res.ui_theme && *res.ui_theme ? res.ui_theme : tx::ttr_theme(), &theme);
    XrmDatabase db = XtDatabase(XtDisplay(top));
    th::apply_theme(&db, theme);

    /* The start: an absolute path. */
    static char start[4200];
    start[0] = 0;
    if (argc == 2) {
        if (argv[1][0] == '/') {
            snprintf(start, sizeof(start), "%s", argv[1]);
        } else {
            char cwd[2048];
            if (!getcwd(cwd, sizeof(cwd)))
                strcpy(cwd, "/");
            snprintf(start, sizeof(start), "%s/%s", cwd, argv[1]);
        }
        size_t l = strlen(start);
        while (l > 1 && start[l - 1] == '/')
            start[--l] = 0;
    } else if (res.start_folder && strcmp(res.start_folder, "last") == 0) {
        /* Gone since: the current folder. An archive's is checked when
         * it is listed. */
        const char* last = res.last_folder;
        if (last && (is_folder(last) || (*last == '/' && strstr(last, "://"))))
            snprintf(start, sizeof(start), "%s", last);
    } else if (res.start_folder && *res.start_folder) {
        /* "~/pics" is in the home folder. */
        const char* home = getenv("HOME");
        if (res.start_folder[0] == '~' && home)
            snprintf(start, sizeof(start), "%s%s", home, res.start_folder + 1);
        else
            snprintf(start, sizeof(start), "%s", res.start_folder);
        if (!is_folder(start))
            start[0] = 0;
    }

    ttrv::ImageView::set_visual_choice(res.image_visual);
    ttrv::ImageView::set_renderer(res.renderer, res.texture_mb);
    ttrv::Options o;
    o.start = start;
    o.layout = res.layout ? res.layout : "";
    o.fullscreen = res.fullscreen != False;
    ttrv::Prefs& p = o.prefs;
    p.start_folder = res.start_folder ? res.start_folder : "";
    p.list_font = res.list_font ? res.list_font : "";
    p.sort_key = res.sort_key;
    p.sort_reverse = res.sort_reverse != False;
    p.show_hidden = res.show_hidden != False;
    p.cache_mb = res.cache_mb > 0 ? res.cache_mb : 0;
    p.texture_mb = res.texture_mb > 0 ? res.texture_mb : 0;
    p.auto_rotate = res.auto_rotate != False;
    p.thumbnails = res.view_mode && strcmp(res.view_mode, "thumbnails") == 0;
    p.thumb_size = res.thumb_size;
    p.toolbar = res.toolbar != False;
    p.enlarge = res.enlarge != False;
    p.start_maximized = res.start_maximized != False;
    p.watch_folder = res.watch_folder != False;
    p.fill = res.fill != False;
    p.show_name = res.show_name != False;
    p.slide_seconds = res.slide_seconds > 0 ? res.slide_seconds : 5;
    p.status_bar = res.status_bar != False;
    p.wall_path = res.wall_path ? res.wall_path : "";
    p.wall_mode = res.wall_mode ? res.wall_mode : "fill";
    p.prev_wall_path = res.prev_wall_path ? res.prev_wall_path : "";
    p.prev_wall_mode = res.prev_wall_mode ? res.prev_wall_mode : "fill";
    p.renderer = res.renderer && *res.renderer ? res.renderer : "auto";
    p.ui_scale = res.ui_scale ? res.ui_scale : "";
    p.ui_theme = res.ui_theme ? res.ui_theme : "";
    if (!ttrv::parse_rgb(res.viewer_bg, &p.viewer_bg))
        p.viewer_bg = 0x000000;
    XtVaSetValues(top, XmNtitle, "ttrv", XmNiconName, "ttrv", (char*)0);
    ttrv::App* app = new ttrv::App(top, o);
    /* The window: -geometry (or a geometry resource) as it says; else
     * maximized, or the size it had last time. */
    String geometry = 0;
    XtVaGetValues(top, XmNgeometry, &geometry, (char*)0);
    bool maximize = false;
    if (!geometry) {
        int w = 1000, h = 720;
        if (res.window_size && sscanf(res.window_size, "%dx%d", &w, &h) != 2)
            w = 1000, h = 720;
        Screen* scr = XtScreen(top);
        if (w < 200 || w > WidthOfScreen(scr))
            w = w < 200 ? 1000 : WidthOfScreen(scr);
        if (h < 150 || h > HeightOfScreen(scr))
            h = h < 150 ? 720 : HeightOfScreen(scr);
        XtVaSetValues(top, XmNwidth, (Dimension)w, XmNheight, (Dimension)h, (char*)0);
        maximize = p.start_maximized;
    }
    XtSetMappedWhenManaged(top, False);
    XtRealizeWidget(top);
    if (maximize)
        tx::start_maximized(top);
    tx::set_app_icon(top, k_icon_ttrv);
    XtMapWidget(top);
    app->realized();
    XtAppMainLoop(ctx);
    return 0;
}
