/* ttrv's Settings dialog (settingsdlg.h). */
#include "settingsdlg.h"
#include "../../tx/textfield.h"

#include "app.h"
#include "filelist.h"

#include "../../tx/fontchooser.h"
#include "../../tx/pixmap.h"
#include "../../tx/scale.h"
#include "../../th/th.h"
#include "core/scale.h"
#include "core/settings.h"
#include "shell/colorpicker.h"

#include <Xm/Xm.h>
#include <Xm/ComboBox.h>
#include <Xm/MessageB.h>
#include <Xm/PushB.h>
#include <Xm/RowColumn.h>
#include <Xm/TextF.h>
#include <Xm/ToggleB.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

using ttr::Str;
using ttr::scaled;

namespace ttrv {

namespace {

const char* const k_start_labels[] = { "The current folder", "The last folder", "This folder:" };
const char* const k_view_labels[] = { "Details", "Thumbnails" };
/* In SortKey's order. */
const char* const k_sort_labels[] = { "Name", "Size", "Image size", "Type", "Date" };
const char* const k_renderer_labels[] = { "Automatic", "OpenGL", "Software" };
const char* const k_slide_labels[] = { "2 seconds", "3 seconds", "5 seconds", "10 seconds",
                                       "20 seconds", "30 seconds", "60 seconds" };
const int k_slide_values[] = { 2, 3, 5, 10, 20, 30, 60 };
const int k_nslides = 7;
const char* const k_renderer_values[] = { "auto", "gl", "soft" };
const char* const k_list_font =
    "-*-helvetica-medium-r-normal--12-*-*-*-*-*-iso8859-1";

Widget toggle(Widget parent, const char* label, bool on)
{
    XmString l = XmStringCreateLocalized((char*)label);
    Arg a[1];
    XtSetArg(a[0], XmNlabelString, l);
    Widget t = XmCreateToggleButton(parent, (char*)"toggle", a, 1);
    XmStringFree(l);
    XmToggleButtonSetState(t, on, False);
    XtManageChild(t);
    return t;
}

Widget push(Widget parent, const char* name, const char* label, XtCallbackProc cb,
            XtPointer closure)
{
    XmString l = XmStringCreateLocalized((char*)label);
    Arg a[1];
    XtSetArg(a[0], XmNlabelString, l);
    Widget b = XmCreatePushButton(parent, (char*)name, a, 1);
    XmStringFree(l);
    XtAddCallback(b, XmNactivateCallback, cb, closure);
    XtManageChild(b);
    return b;
}

/* A drop-down of megabytes: "Automatic" (0), then values[1..]; a value
 * set by hand that is not among them gets an entry of its own. Fills
 * values and returns the count. */
Widget megabytes(Widget parent, const char* name, const char* automatic, const int* choices,
                 int nchoices, int current, int* values, int* count)
{
    char labels[8][40];
    const char* ptrs[8];
    int n = 0;
    values[n] = 0;
    snprintf(labels[n], sizeof(labels[n]), "%s", automatic);
    n++;
    bool have = current <= 0;
    for (int i = 0; i < nchoices && n < 7; i++) {
        if (!have && current < choices[i]) {
            values[n] = current;
            snprintf(labels[n], sizeof(labels[n]), "%d MB", current);
            n++;
            have = true;
        }
        if (current == choices[i])
            have = true;
        values[n] = choices[i];
        snprintf(labels[n], sizeof(labels[n]), "%d MB", choices[i]);
        n++;
    }
    if (!have) {
        values[n] = current;
        snprintf(labels[n], sizeof(labels[n]), "%d MB", current);
        n++;
    }
    for (int i = 0; i < n; i++)
        ptrs[i] = labels[i];
    Widget w = tx::drop_down(parent, name, ptrs, n, n, 16);
    for (int i = 0; i < n; i++)
        if (values[i] == (current > 0 ? current : 0))
            tx::choose(w, i);
    *count = n;
    return w;
}

/* "~/x" as the home folder's x. */
void expand_home(const char* s, char* out, size_t n)
{
    const char* home = getenv("HOME");
    if (s[0] == '~' && (s[1] == '/' || !s[1]) && home)
        snprintf(out, n, "%s%s", home, s + 1);
    else
        snprintf(out, n, "%s", s);
}

} /* namespace */

SettingsDialog::SettingsDialog(Widget parent, App* app)
    : parent_(parent), app_(app), dialog_(0), start_w_(0), folder_w_(0), view_w_(0), size_w_(0),
      sort_w_(0), reverse_w_(0), hidden_w_(0), toolbar_w_(0),
      maximized_w_(0), watch_w_(0), font_(0), bg_(0), swatch_(0),
      bg_default_(0), picker_(new ttr::ColorPicker(picked, this)), enlarge_w_(0), fill_w_(0), name_w_(0), slide_w_(0), rotate_w_(0),
      renderer_w_(0), cache_w_(0), texture_w_(0), ncache_(0), ntexture_(0), nsize_(0),
      scale_w_(0), theme_w_(0)
{
}

SettingsDialog::~SettingsDialog()
{
    destroy();
    delete picker_;
}

void SettingsDialog::show()
{
    destroy();
    build();
    XtManageChild(dialog_);
}

void SettingsDialog::destroy()
{
    pages_.destroy();
    dialog_ = 0;
    delete font_;
    font_ = 0;
}

void SettingsDialog::build()
{
    orig_ = app_->prefs();
    bg_ = orig_.viewer_bg;
    enum { PAGE_BROWSER, PAGE_VIEWER, PAGE_MEMORY, PAGE_APPEARANCE, PAGE_COUNT };
    static const char* const names[PAGE_COUNT] = { "Browser", "Viewer", "Memory", "Appearance" };
    pages_.create(parent_, "settingsDialog", "ttrv Settings", names, PAGE_COUNT);
    dialog_ = pages_.dialog();
    using tx::frame;
    using tx::row;
    using tx::note;
    using tx::drop_down;
    int i;

    /* Browser */
    Widget pg = pages_.page(PAGE_BROWSER);
    Widget f = frame(pg, "Start");
    Widget r = row(f, "Start in:");
    start_w_ = drop_down(r, "startFolder", k_start_labels, 3, 3, 18);
    const char* sf = orig_.start_folder.c_str();
    tx::choose(start_w_, !*sf ? 0 : strcmp(sf, "last") == 0 ? 1 : 2);
    XtAddCallback(start_w_, XmNselectionCallback, start_cb, (XtPointer)this);
    r = row(f, "");
    folder_w_ = XtVaCreateManagedWidget("folder", xmTextFieldWidgetClass, r, XmNcolumns, 36,
                                        (char*)0);
    tx::edit_field(folder_w_);
    if (*sf && strcmp(sf, "last") != 0)
        XmTextFieldSetString(folder_w_, (char*)sf);
    note(row(f, ""), "When ttrv is started without a folder or an image.");
    update_folder();

    f = frame(pg, "Files");
    r = row(f, "View:");
    view_w_ = drop_down(r, "viewMode", k_view_labels, 2, 2, 12);
    tx::choose(view_w_, orig_.thumbnails ? 1 : 0);
    {
        static const int sizes[] = { 64, 96, 128, 192 };
        char labels[6][24];
        const char* ptrs[6];
        nsize_ = 0;
        bool have = false;
        for (i = 0; i < 4; i++) {
            if (!have && orig_.thumb_size < sizes[i]) {
                size_values_[nsize_++] = orig_.thumb_size;
                have = true;
            }
            if (orig_.thumb_size == sizes[i])
                have = true;
            size_values_[nsize_++] = sizes[i];
        }
        if (!have)
            size_values_[nsize_++] = orig_.thumb_size;
        for (i = 0; i < nsize_; i++) {
            snprintf(labels[i], sizeof(labels[i]), "%d pixels", size_values_[i]);
            ptrs[i] = labels[i];
        }
        r = row(f, "Thumbnails:");
        size_w_ = drop_down(r, "thumbnailSize", ptrs, nsize_, nsize_, 12);
        for (i = 0; i < nsize_; i++)
            if (size_values_[i] == orig_.thumb_size)
                tx::choose(size_w_, i);
    }
    r = row(f, "Sort by:");
    sort_w_ = drop_down(r, "sortKey", k_sort_labels, SORT_COUNT, SORT_COUNT, 12);
    tx::choose(sort_w_, orig_.sort_key >= 0 && orig_.sort_key < SORT_COUNT ? orig_.sort_key : 0);
    reverse_w_ = toggle(r, "Reverse", orig_.sort_reverse);
    hidden_w_ = toggle(row(f, "Hidden files:"), "Show (names starting with a dot)",
                       orig_.show_hidden);
    watch_w_ = toggle(row(f, "Changes:"), "Show files as they come and go", orig_.watch_folder);
    r = row(f, "Font:");
    font_ = new tx::FontChooser(r, "listFont", tx::FontChooser::AUTOMATIC);
    font_->set_automatic_preview(k_list_font);
    font_->set(orig_.list_font.c_str());

    f = frame(pg, "Window");
    toolbar_w_ = toggle(row(f, "Toolbar:"), "Show", orig_.toolbar);
    r = row(f, "At start:");
    maximized_w_ = toggle(r, "Maximized (else the size it last had)", orig_.start_maximized);
    note(r, "next start");

    /* Viewer */
    pg = pages_.page(PAGE_VIEWER);
    f = frame(pg, "Viewer");
    r = row(f, "Background:");
    {
        XmString l = XmStringCreateLocalized((char*)"#000000");
        swatch_ = XtVaCreateManagedWidget("swatch", xmPushButtonWidgetClass, r,
                                          XmNlabelString, l, XmNwidth, scaled(90),
                                          XmNrecomputeSize, False, (char*)0);
        XmStringFree(l);
        XtAddCallback(swatch_, XmNactivateCallback, color_cb, (XtPointer)this);
    }
    bg_default_ = push(r, "default", "Black", default_cb, (XtPointer)this);
    r = row(f, "Fit:");
    fill_w_ = toggle(r, "Fill the window (no bars; the edges are cut off)", orig_.fill);
    note(r, "Z, X");
    enlarge_w_ = toggle(row(f, "Small images:"), "Enlarge to fit the window", orig_.enlarge);
    name_w_ = toggle(row(f, "New image:"), "Show its name and size for a moment",
                     orig_.show_name);
    r = row(f, "Slide show:");
    slide_w_ = drop_down(r, "slideShowSeconds", k_slide_labels, k_nslides, k_nslides, 12);
    tx::choose(slide_w_, 2);
    for (i = 0; i < k_nslides; i++)
        if (orig_.slide_seconds == k_slide_values[i])
            tx::choose(slide_w_, i);
    note(r, "the next image (Pause)");
    rotate_w_ = toggle(row(f, "Photos:"), "Turn upright by their EXIF orientation",
                       orig_.auto_rotate);
    note(row(f, ""), "Thumbnails are upright either way.");
    f = frame(pg, "Drawing");
    r = row(f, "Renderer:");
    renderer_w_ = drop_down(r, "renderer", k_renderer_labels, 3, 3, 12);
    tx::choose(renderer_w_, 0);
    for (i = 0; i < 3; i++)
        if (strcmp(orig_.renderer.c_str(), k_renderer_values[i]) == 0)
            tx::choose(renderer_w_, i);
    note(r, "next start");
    note(row(f, ""), "Automatic: OpenGL where the display has it.");

    /* Memory */
    pg = pages_.page(PAGE_MEMORY);
    f = frame(pg, "Decoded images");
    r = row(f, "Cache:");
    {
        static const int choices[] = { 64, 128, 256, 512, 1024 };
        char automatic[40];
        snprintf(automatic, sizeof(automatic), "Automatic (%d MB)", automatic_cache_megabytes());
        cache_w_ = megabytes(r, "cacheMegabytes", automatic, choices, 5, orig_.cache_mb,
                             cache_values_, &ncache_);
    }
    note(row(f, ""), "Images kept to step back and forth at once.");
    note(row(f, ""), "Automatic: a quarter of the memory, at most 512 MB.");
    f = frame(pg, "OpenGL");
    r = row(f, "Textures:");
    {
        static const int choices[] = { 64, 128, 256, 512 };
        texture_w_ = megabytes(r, "textureMegabytes", "Automatic", choices, 4,
                               orig_.texture_mb, texture_values_, &ntexture_);
    }
    note(r, "next start");
    f = frame(pg, "Thumbnails");
    note(row(f, "Kept in:"), "~/.cache/thumbnails, shared with other programs");

    /* Appearance */
    pg = pages_.page(PAGE_APPEARANCE);
    f = frame(pg, "Size");
    r = row(f, "UI scale:");
    scale_w_ = tx::scale_drop_down(r, orig_.ui_scale.c_str());
    note(r, "next start");
    f = frame(pg, "Colors");
    themes_.clear();
    th::list_themes(&themes_);
    {
        const char** tn = new const char*[themes_.count() + 1];
        tn[0] = "Same as ttr";
        for (i = 0; i < themes_.count(); i++)
            tn[i + 1] = themes_[i].name;
        r = row(f, "UI theme:");
        theme_w_ = drop_down(r, "theme", tn, themes_.count() + 1, 12, 18);
        delete [] tn;
        tx::choose(theme_w_, 0);
        const char* cur = orig_.ui_theme.c_str();
        for (i = 0; *cur && i < themes_.count(); i++)
            if (th::compare_names(themes_[i].name, cur) == 0)
                tx::choose(theme_w_, i + 1);
    }

    /* Where it saves, with the home folder as ~. */
    Str path = settings_path();
    const char* home = getenv("HOME");
    const char* shown = path.c_str();
    size_t hl = home ? strlen(home) : 0;
    char where[1200];
    if (hl > 1 && strncmp(shown, home, hl) == 0 && shown[hl] == '/')
        snprintf(where, sizeof(where), "Saved in ~%.1100s", shown + hl);
    else
        snprintf(where, sizeof(where), "Saved in %.1100s", shown);
    pages_.finish(where, tx::PagedDialog::OK | tx::PagedDialog::APPLY | tx::PagedDialog::CANCEL,
                  pressed, this);
    update_swatch();
}

void SettingsDialog::update_folder()
{
    XtSetSensitive(folder_w_, tx::chosen(start_w_) == 2);
}

void SettingsDialog::update_swatch()
{
    char hex[16];
    snprintf(hex, sizeof(hex), "#%06lx", bg_ & 0xffffff);
    XmString l = XmStringCreateLocalized(hex);
    XtVaSetValues(swatch_, XmNlabelString, l, (char*)0);
    XmStringFree(l);
    XmChangeColor(swatch_, tx::rgb_pixel(XtDisplay(swatch_), XtScreen(swatch_),
                                         (uint32_t)bg_));
    XtSetSensitive(bg_default_, bg_ != 0);
}

void SettingsDialog::start_cb(Widget, XtPointer closure, XtPointer)
{
    SettingsDialog* self = (SettingsDialog*)closure;
    self->update_folder();
    if (tx::chosen(self->start_w_) == 2)
        XmProcessTraversal(self->folder_w_, XmTRAVERSE_CURRENT);
}

void SettingsDialog::color_cb(Widget, XtPointer closure, XtPointer)
{
    SettingsDialog* self = (SettingsDialog*)closure;
    self->picker_->show(self->dialog_, "Viewer Background", ttr::Rgb::hex(self->bg_));
}

void SettingsDialog::default_cb(Widget, XtPointer closure, XtPointer)
{
    SettingsDialog* self = (SettingsDialog*)closure;
    self->bg_ = 0;
    self->update_swatch();
}

void SettingsDialog::picked(void* closure, const ttr::Rgb& c)
{
    SettingsDialog* self = (SettingsDialog*)closure;
    if (!self->dialog_)
        return;
    self->bg_ = ((unsigned long)(c.r >> 8) << 16) | ((unsigned long)(c.g >> 8) << 8) |
                (unsigned long)(c.b >> 8);
    self->update_swatch();
}

/* The settings as the dialog shows them; false (and a message) where one
 * cannot be used. */
bool SettingsDialog::collect(Prefs* p)
{
    *p = orig_;
    int start = tx::chosen(start_w_);
    if (start == 2) {
        char* t = XmTextFieldGetString(folder_w_);
        char folder[1100], full[1200];
        snprintf(folder, sizeof(folder), "%s", t ? t : "");
        XtFree(t);
        /* Trailing slashes off; a relative folder means nothing here. */
        size_t l = strlen(folder);
        while (l > 1 && folder[l - 1] == '/')
            folder[--l] = 0;
        expand_home(folder, full, sizeof(full));
        struct stat st;
        if (full[0] != '/' || stat(full, &st) != 0 || !S_ISDIR(st.st_mode)) {
            char m[1300];
            snprintf(m, sizeof(m), "%.1000s is not a folder.\n\n"
                     "Start in: needs a whole path, such as ~/pictures.",
                     *folder ? folder : "(none)");
            error(m);
            return false;
        }
        p->start_folder = folder;
    } else {
        p->start_folder = start == 1 ? "last" : "";
    }
    p->thumbnails = tx::chosen(view_w_) == 1;
    int sz = tx::chosen(size_w_);
    if (sz >= 0 && sz < nsize_)
        p->thumb_size = size_values_[sz];
    int sk = tx::chosen(sort_w_);
    p->sort_key = sk >= 0 && sk < SORT_COUNT ? sk : 0;
    p->sort_reverse = XmToggleButtonGetState(reverse_w_) != False;
    p->show_hidden = XmToggleButtonGetState(hidden_w_) != False;
    p->list_font = font_->get();
    p->toolbar = XmToggleButtonGetState(toolbar_w_) != False;
    p->start_maximized = XmToggleButtonGetState(maximized_w_) != False;
    p->watch_folder = XmToggleButtonGetState(watch_w_) != False;
    p->viewer_bg = bg_;
    p->enlarge = XmToggleButtonGetState(enlarge_w_) != False;
    p->fill = XmToggleButtonGetState(fill_w_) != False;
    p->show_name = XmToggleButtonGetState(name_w_) != False;
    int sl = tx::chosen(slide_w_);
    if (sl >= 0 && sl < k_nslides)
        p->slide_seconds = k_slide_values[sl];
    p->auto_rotate = XmToggleButtonGetState(rotate_w_) != False;
    int rp = tx::chosen(renderer_w_);
    p->renderer = k_renderer_values[rp >= 0 && rp < 3 ? rp : 0];
    int c = tx::chosen(cache_w_);
    if (c >= 0 && c < ncache_)
        p->cache_mb = cache_values_[c];
    c = tx::chosen(texture_w_);
    if (c >= 0 && c < ntexture_)
        p->texture_mb = texture_values_[c];
    p->ui_scale = tx::scale_drop_down_value(scale_w_);
    int tp = tx::chosen(theme_w_);
    p->ui_theme = tp >= 1 && tp <= themes_.count() ? themes_[tp - 1].name : "";
    return true;
}

bool SettingsDialog::commit()
{
    Prefs p;
    if (!collect(&p))
        return false;
    app_->set_prefs(p);
    orig_ = app_->prefs();
    font_->set(orig_.list_font.c_str());
    /* A new theme recoloured the swatch with the rest. */
    update_swatch();
    return true;
}

void SettingsDialog::error(const char* msg)
{
    XmString m = XmStringCreateLocalized((char*)msg);
    XmString t = XmStringCreateLocalized((char*)"ttrv Settings");
    Arg a[2];
    XtSetArg(a[0], XmNmessageString, m);
    XtSetArg(a[1], XmNdialogTitle, t);
    Widget err = XmCreateErrorDialog(dialog_, (char*)"settingsError", a, 2);
    XmStringFree(m);
    XmStringFree(t);
    XtUnmanageChild(XtNameToWidget(err, "Help"));
    XtUnmanageChild(XtNameToWidget(err, "Cancel"));
    XtManageChild(err);
}

void SettingsDialog::pressed(void* data, int which)
{
    SettingsDialog* self = (SettingsDialog*)data;
    if (which == tx::PagedDialog::CANCEL)
        XtUnmanageChild(self->dialog_);
    else if (self->commit() && which == tx::PagedDialog::OK)
        XtUnmanageChild(self->dialog_);
}

} /* namespace ttrv */
