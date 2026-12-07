/*
 * ttrp, the To The Roots pixel painter (ttrp/DESIGN.md).
 *
 *   ttrp [-window] [-visual auto|ci|truecolor|default] [-size WxH] [-rgb]
 *        [X toolkit options] [picture ...]
 *
 * Full screen unless -window. Each picture named is opened; without one
 * there is a new picture of -size (320x200), indexed unless -rgb.
 */
#include "app.h"
#include "xcolors.h"

#include "../../th/motif.h"
#include "../../th/theme.h"
#include "../../tx/appicon.h"
#include "../../tx/scale.h"
#include "../../tx/ttr.h"
#include "icon_ttrp.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <Xm/Xm.h>

#if !defined(TTR_DATADIR)
#define TTR_DATADIR "/usr/share/ttr"
#endif

namespace {

struct Resources {
    String visual, size, ui_scale, ui_theme, font_dir, toolbox_side, ui_scheme, ui_pixel;
    Boolean window, rgb;
};

#define ROFF(f) XtOffsetOf(Resources, f)
XtResource k_resources[] = {
    { (String)"pictureVisual", (String)"PictureVisual", (String)XtRString, sizeof(String),
      ROFF(visual), (String)XtRString, (XtPointer) "auto" },
    { (String)"newSize", (String)"NewSize", (String)XtRString, sizeof(String), ROFF(size),
      (String)XtRString, (XtPointer) "320x200" },
    { (String)"uiScale", (String)"UiScale", (String)XtRString, sizeof(String), ROFF(ui_scale),
      (String)XtRString, (XtPointer) "" },
    { (String)"uiTheme", (String)"UiTheme", (String)XtRString, sizeof(String), ROFF(ui_theme),
      (String)XtRString, (XtPointer) "" },
    { (String)"window", (String)"Window", (String)XtRBoolean, sizeof(Boolean), ROFF(window),
      (String)XtRString, (XtPointer) "false" },
    { (String)"newRgb", (String)"NewRgb", (String)XtRBoolean, sizeof(Boolean), ROFF(rgb),
      (String)XtRString, (XtPointer) "false" },
    { (String)"fontDir", (String)"FontDir", (String)XtRString, sizeof(String), ROFF(font_dir),
      (String)XtRString, (XtPointer) "" },
    { (String)"toolboxSide", (String)"ToolboxSide", (String)XtRString, sizeof(String),
      ROFF(toolbox_side), (String)XtRString, (XtPointer) "left" },
    { (String)"uiScheme", (String)"UiScheme", (String)XtRString, sizeof(String),
      ROFF(ui_scheme), (String)XtRString, (XtPointer) "stone" },
    { (String)"uiPixel", (String)"UiPixel", (String)XtRString, sizeof(String), ROFF(ui_pixel),
      (String)XtRString, (XtPointer) "auto" }
};
#undef ROFF

XrmOptionDescRec k_options[] = {
    { (char*)"-window", (char*)".window", XrmoptionNoArg, (XPointer) "true" },
    { (char*)"-visual", (char*)".pictureVisual", XrmoptionSepArg, (XPointer)0 },
    { (char*)"-size", (char*)".newSize", XrmoptionSepArg, (XPointer)0 },
    { (char*)"-rgb", (char*)".newRgb", XrmoptionNoArg, (XPointer) "true" }
};

bool is_dir(const char* p)
{
    struct stat st;
    return stat(p, &st) == 0 && S_ISDIR(st.st_mode);
}

/* The text tool's fonts: the fontDir resource, else the ones installed
 * with ttr, else (run from the build tree) the source's. */
const char* font_dir(const char* res, const char* argv0)
{
    static char buf[1200];
    if (res && *res)
        return res;
    if (is_dir(TTR_DATADIR "/fonts"))
        return TTR_DATADIR "/fonts";
    const char* slash = strrchr(argv0, '/');
    if (slash && slash - argv0 < 1000) {
        sprintf(buf, "%.*s/../third_party/misc-misc", (int)(slash - argv0), argv0);
        if (is_dir(buf))
            return buf;
    }
    return 0;
}

/* The external effects that come with ttrp: installed, else (run
 * from the build tree) the source's. */
const char* effects_dir(const char* argv0)
{
    static char buf[1200];
    if (is_dir(TTR_DATADIR "/ttrp/effects"))
        return TTR_DATADIR "/ttrp/effects";
    const char* slash = strrchr(argv0, '/');
    if (slash && slash - argv0 < 1000) {
        sprintf(buf, "%.*s/../data/ttrp/effects", (int)(slash - argv0), argv0);
        if (is_dir(buf))
            return buf;
    }
    return 0;
}

} /* namespace */

int main(int argc, char** argv)
{
    static String fallbacks[] = {
        (String)"*fontList: -*-helvetica-medium-r-normal--12-*-*-*-*-*-iso8859-1",
        (String)"*menuBar*fontList: -*-helvetica-bold-r-normal--12-*",
        (String)"*toolbox*fontList: -*-helvetica-medium-r-normal--10-*-*-*-*-*-iso8859-1",
        (String)"*XmToggleButton.selectColor: #3c5a8c",
        0
    };
    XtAppContext ctx;
    Widget top = XtAppInitialize(&ctx, "TTRp", k_options, XtNumber(k_options), &argc, argv,
                                 fallbacks, 0, 0);
    Resources res;
    XtGetApplicationResources(top, &res, k_resources, XtNumber(k_resources), 0, 0);
    for (int i = 1; i < argc; i++)
        if (argv[i][0] == '-') {
            fprintf(stderr, "usage: ttrp [-window] [-visual auto|ci|truecolor|default] "
                            "[-size WxH] [-rgb] [X toolkit options] [picture ...]\n");
            return 2;
        }
    static const tx::ScaledFont fonts[] = {
        { "*fontList", "-*-helvetica-medium-r-normal--12-*-*-*-*-*-iso8859-1" },
        { "*menuBar*fontList", "-*-helvetica-bold-r-normal--12-*-*-*-*-*-iso8859-1" },
        { "*toolbox*fontList", "-*-helvetica-medium-r-normal--10-*-*-*-*-*-iso8859-1" }
    };
    tx::apply_ui_scale(top, tx::ui_scale_of(res.ui_scale), fonts,
                       (int)(sizeof(fonts) / sizeof(fonts[0])));
    th::read_system(XtDisplay(top));
    th::Theme theme;
    th::find_theme(res.ui_theme && *res.ui_theme ? res.ui_theme : tx::ttr_theme(), &theme);
    XrmDatabase db = XtDatabase(XtDisplay(top));
    th::apply_theme(&db, theme);

    ttrp::Options o;
    o.fullscreen = !res.window;
    o.visual = res.visual;
    o.new_rgb = res.rgb != False;
    o.font_dir = font_dir(res.font_dir, argv[0]);
    o.effects_dir = effects_dir(argv[0]);
    o.toolbox_left = !res.toolbox_side || strcmp(res.toolbox_side, "right") != 0;
    o.scheme = ttrp::ui_scheme_by_name(res.ui_scheme);
    if (o.scheme < 0)
        o.scheme = ttrp::SCHEME_STONE;
    o.ui_pixel = res.ui_pixel ? atoi(res.ui_pixel) : 0;
    if (res.size && sscanf(res.size, "%dx%d", &o.new_w, &o.new_h) != 2)
        o.new_w = 320, o.new_h = 200;
    if (o.new_w < 1 || o.new_h < 1 || o.new_w > ttrp::k_max_side || o.new_h > ttrp::k_max_side)
        o.new_w = 320, o.new_h = 200;

    /* The visual follows the first picture's mode (section 8). */
    Display* dpy = XtDisplay(top);
    static ttrp::ViewColors vc;
    bool first_rgb = o.new_rgb;
    if (argc > 1) {
        /* Peeked at cheaply: PNG, JPEG and TIFF are mostly RGB. */
        const char* ext = strrchr(argv[1], '.');
        first_rgb = ext && (strcmp(ext, ".jpg") == 0 || strcmp(ext, ".jpeg") == 0 ||
                            strcmp(ext, ".JPG") == 0);
    }
    if (!vc.init(dpy, DefaultScreen(dpy), o.visual, first_rgb)) {
        fprintf(stderr, "ttrp: the screen has no visual ttrp can draw in\n");
        return 1;
    }
    XtVaSetValues(top, XmNtitle, "ttrp", XmNiconName, "ttrp", (char*)0);
    ttrp::App* app = new ttrp::App(top, vc, o);
    for (int i = 1; i < argc; i++) {
        char err[300];
        if (!app->open_file(argv[i], err, sizeof(err)))
            fprintf(stderr, "ttrp: %s: %s\n", argv[i], err);
    }
    Screen* scr = XtScreen(top);
    if (o.fullscreen)
        XtVaSetValues(top, XmNx, 0, XmNy, 0, XmNwidth, (Dimension)WidthOfScreen(scr), XmNheight,
                      (Dimension)HeightOfScreen(scr), (char*)0);
    else
        XtVaSetValues(top, XmNwidth, (Dimension)960, XmNheight, (Dimension)720, (char*)0);
    XtSetMappedWhenManaged(top, False);
    XtRealizeWidget(top);
    tx::set_app_icon(top, k_icon_ttrp);
    app->realized();
    XtMapWidget(top);
    XtAppMainLoop(ctx);
    return 0;
}
