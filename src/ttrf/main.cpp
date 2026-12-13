/*
 * ttrf, the ttr falling block game (ttrf/DESIGN.md).
 *
 *   ttrf [-fullscreen] [-renderer auto|x11|gl] [X toolkit options]
 *
 * One player (marathon, 40 lines) or two on one keyboard (versus), in a
 * window or full screen.
 */
#include "app.h"

#include "../../th/motif.h"
#include "../../th/th.h"
#include "../../th/theme.h"
#include "../../tx/appicon.h"
#include "../../tx/scale.h"
#include "../../tx/ttr.h"

/* data/icons/ttrf.svg, made into a header by the Makefile. */
#include "icon_ttrf.h"

#include <stdio.h>
#include <string.h>
#include <Xm/Xm.h>

namespace {

int usage()
{
    fprintf(stderr, "usage: ttrf [-fullscreen] [-renderer auto|x11|gl] [X toolkit options]\n");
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
    Widget top = XtAppInitialize(&ctx, "TTRf", 0, 0, &argc, argv, fallbacks, 0, 0);
    th::set_program_path(argv[0]);
    Display* dpy = XtDisplay(top);

    bool full = false;
    int renderer = -1;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-fullscreen") == 0) {
            full = true;
        } else if (strcmp(argv[i], "-renderer") == 0 && i + 1 < argc) {
            i++;
            if (strcmp(argv[i], "auto") == 0)
                renderer = ttrf::R_AUTO;
            else if (strcmp(argv[i], "x11") == 0 || strcmp(argv[i], "x") == 0)
                renderer = ttrf::R_X;
            else if (strcmp(argv[i], "gl") == 0)
                renderer = ttrf::R_GL;
            else
                return usage();
        } else {
            return usage();
        }
    }

    /* The UI scale and theme, before any widget but the shell. */
    ttrf::Prefs prefs;
    prefs.load();
    static const tx::ScaledFont fonts[] = {
        { "*fontList", "-*-helvetica-medium-r-normal--12-*-*-*-*-*-iso8859-1" },
        { "*menuBar*fontList", "-*-helvetica-bold-r-normal--12-*-*-*-*-*-iso8859-1" },
        { "*settingsDialog*frame.title.fontList",
          "-*-helvetica-bold-r-normal--12-*-*-*-*-*-iso8859-1" }
    };
    int scale = tx::ui_scale_of(prefs.ui_scale.c_str());
    tx::apply_ui_scale(top, scale, fonts, (int)(sizeof(fonts) / sizeof(fonts[0])));
    th::read_system(dpy);
    th::Theme theme;
    th::find_theme(prefs.ui_theme.empty() ? tx::ttr_theme() : prefs.ui_theme.c_str(), &theme);
    XrmDatabase db = XtDatabase(dpy);
    th::apply_theme(&db, theme);

    ttrf::App* app = new ttrf::App(top, argv[0], renderer);
    XtRealizeWidget(top);
    tx::set_app_icon(top, k_icon_ttrf);
    app->realized();
    if (full)
        app->set_fullscreen(true);
    XtAppMainLoop(ctx);
    return 0;
}
