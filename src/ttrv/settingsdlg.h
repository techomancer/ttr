/*
 * ttrv's Settings dialog (Tools > Settings, ttrv/DESIGN.md section 7),
 * in pages as every ttr program's (tx/pages.h): the browser (where to
 * start, the view, the sort, the font, the toolbar), the viewer (its
 * background, small images, EXIF orientation, the renderer), memory
 * (the caches) and appearance (UI scale and theme). OK and Apply change
 * the window at once, except what says "next start", and save the
 * settings file.
 */
#ifndef TTRV_SETTINGSDLG_H
#define TTRV_SETTINGSDLG_H

#include "prefs.h"

#include "core/color.h"
#include "../../th/theme.h"
#include "../../tx/pages.h"

#include <X11/Intrinsic.h>

namespace ttr {
class ColorPicker;
}
namespace tx {
class FontChooser;
}

namespace ttrv {

class App;

class SettingsDialog {
public:
    SettingsDialog(Widget parent, App* app);
    ~SettingsDialog();
    /* Built anew each time, from the settings in effect. */
    void show();

private:
    SettingsDialog(const SettingsDialog&);
    SettingsDialog& operator=(const SettingsDialog&);

    void build();
    void destroy();
    bool collect(Prefs* p);
    bool commit();
    void error(const char* msg);
    void update_swatch();
    void update_folder();

    static void pressed(void* data, int which);
    static void start_cb(Widget w, XtPointer closure, XtPointer call);
    static void color_cb(Widget w, XtPointer closure, XtPointer call);
    static void default_cb(Widget w, XtPointer closure, XtPointer call);
    static void picked(void* closure, const ttr::Rgb& c);

    Widget parent_;
    App* app_;
    tx::PagedDialog pages_;
    Widget dialog_;
    Prefs orig_;                /* in effect when shown or applied */

    Widget start_w_, folder_w_;
    Widget view_w_, size_w_, sort_w_, reverse_w_, hidden_w_, toolbar_w_;
    Widget maximized_w_, watch_w_;
    tx::FontChooser* font_;
    unsigned long bg_;
    Widget swatch_, bg_default_;
    ttr::ColorPicker* picker_;
    Widget enlarge_w_, fill_w_, name_w_, slide_w_, rotate_w_, renderer_w_;
    Widget cache_w_, texture_w_;
    int cache_values_[8], ncache_;
    int texture_values_[8], ntexture_;
    int size_values_[8], nsize_;
    Widget scale_w_, theme_w_;
    th::List themes_;
};

} /* namespace ttrv */

#endif
