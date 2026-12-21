/* ttrv's window (app.h). */
#include "app.h"
#include "../../tx/textfield.h"

#include "settingsdlg.h"
#include "thumbs.h"
#include "wallpaper.h"

#include "../../tf/path.h"
#include "../../tf/trash.h"
#include "../../tf/vfs.h"
#include "../../th/motif.h"
#include "../../th/theme.h"
#include "../../tx/pixmap.h"
#include "../../tx/ttr.h"
#include "../../tx/window.h"
#include "core/settings.h"
#include "icons_tool.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <X11/keysym.h>
#include <X11/Xutil.h>
#include <Xm/CascadeB.h>
#include <Xm/Form.h>
#include <Xm/Frame.h>
#include <Xm/Label.h>
#include <Xm/MessageB.h>
#include <Xm/Protocols.h>
#include <Xm/PushB.h>
#include <Xm/RowColumn.h>
#include <Xm/Separator.h>
#include <Xm/Text.h>
#include <Xm/TextF.h>
#include <Xm/ToggleB.h>

namespace ttrv {

namespace {

/* Copy / Move to Folder: how many recent folders are kept. */
const int k_recent_folders = 12;

App* g_app = 0;

void command_cb(Widget, XtPointer closure, XtPointer)
{
    g_app->command((Command)(long)closure);
}

void input_cb(XtPointer, int*, XtInputId*)
{
    g_app->loader_ready();
}

void location_cb(Widget, XtPointer, XtPointer)
{
    g_app->location_entered();
}

/* How often the folder shown is looked at for changes. */
const unsigned long k_watch_ms = 2000;

void watch_cb(XtPointer, XtIntervalId*)
{
    if (g_app)
        g_app->watch_timer();
}

void wants_cb(XtPointer, XtIntervalId*)
{
    g_app->wants_timer();
}

void tool_cb(void*, int id)
{
    g_app->tool(id);
}

void hint_cb(void*, const char* text)
{
    g_app->tool_hint(text);
}

/* The window manager's close: as File > Exit, so the settings are saved. */
void close_cb(Widget, XtPointer, XtPointer)
{
    g_app->command(CMD_EXIT);
}

Widget menu_item(Widget menu, const char* label, char mnemonic, const char* accel,
                 const char* accel_text, Command cmd)
{
    XmString l = XmStringCreateLocalized((char*)label);
    Arg a[6];
    int n = 0;
    XtSetArg(a[n], XmNlabelString, l); n++;
    if (mnemonic) {
        XtSetArg(a[n], XmNmnemonic, (KeySym)mnemonic); n++;
    }
    XmString at = 0;
    if (accel) {
        XtSetArg(a[n], XmNaccelerator, accel); n++;
    }
    if (accel_text) {
        at = XmStringCreateLocalized((char*)accel_text);
        XtSetArg(a[n], XmNacceleratorText, at); n++;
    }
    Widget b = XmCreatePushButton(menu, (char*)"item", a, n);
    XtAddCallback(b, XmNactivateCallback, command_cb, (XtPointer)(long)cmd);
    XtManageChild(b);
    XmStringFree(l);
    if (at)
        XmStringFree(at);
    return b;
}

Widget menu_toggle(Widget menu, const char* label, char mnemonic, bool on, Command cmd)
{
    XmString l = XmStringCreateLocalized((char*)label);
    Arg a[5];
    int n = 0;
    XtSetArg(a[n], XmNlabelString, l); n++;
    XtSetArg(a[n], XmNmnemonic, (KeySym)mnemonic); n++;
    XtSetArg(a[n], XmNset, on ? True : False); n++;
    XtSetArg(a[n], XmNvisibleWhenOff, True); n++;
    Widget b = XmCreateToggleButton(menu, (char*)"toggle", a, n);
    XtAddCallback(b, XmNvalueChangedCallback, command_cb, (XtPointer)(long)cmd);
    XtManageChild(b);
    XmStringFree(l);
    return b;
}

Widget pulldown(Widget bar, const char* title, char mnemonic)
{
    Widget menu = XmCreatePulldownMenu(bar, (char*)"menu", 0, 0);
    XmString t = XmStringCreateLocalized((char*)title);
    Widget c = XtVaCreateManagedWidget("cascade", xmCascadeButtonWidgetClass, bar,
                                       XmNlabelString, t, XmNmnemonic, (KeySym)mnemonic,
                                       XmNsubMenuId, menu, (char*)0);
    XmStringFree(t);
    if (strcmp(title, "Help") == 0)
        XtVaSetValues(bar, XmNmenuHelpWidget, c, (char*)0);
    return menu;
}

void separator(Widget menu)
{
    XtManageChild(XmCreateSeparator(menu, (char*)"sep", 0, 0));
}

void set_label(Widget w, const char* text)
{
    XmString s = XmStringCreateLocalized((char*)text);
    XtVaSetValues(w, XmNlabelString, s, (char*)0);
    XmStringFree(s);
}

/* The folder above path, and the name to select in it; false at "/".
 * "/a/b.zip/uzip://" is in "/a", named "b.zip". */
bool parent_of(const char* path, ttr::Str* parent, ttr::Str* name)
{
    char p[4300];
    snprintf(p, sizeof(p), "%s", path);
    size_t n = strlen(p);
    if (n <= 1)
        return false;
    /* An archive's root: drop "/scheme://". */
    if (n > 3 && strcmp(p + n - 3, "://") == 0) {
        p[n - 3] = 0;
        char* s = strrchr(p, '/');
        if (!s)
            return false;
        *s = 0;
        n = strlen(p);
    } else if (p[n - 1] == '/') {
        p[--n] = 0;
    }
    char* s = strrchr(p, '/');
    if (!s)
        return false;
    *name = s + 1;
    /* Inside an archive the parent may be its root ("x.zip/uzip://"). */
    if (s > p && s[-1] == '/' && s - p >= 3 && s[-2] == ':') {
        s[1] = 0;
        *parent = p;
        return true;
    }
    if (s == p)
        p[1] = 0;
    else
        *s = 0;
    *parent = p;
    return true;
}

unsigned long alloc_rgb(Display* dpy, Colormap cmap, unsigned long rgb)
{
    XColor c;
    c.red = (unsigned short)(((rgb >> 16) & 255) * 257);
    c.green = (unsigned short)(((rgb >> 8) & 255) * 257);
    c.blue = (unsigned short)((rgb & 255) * 257);
    c.flags = DoRed | DoGreen | DoBlue;
    if (XAllocColor(dpy, cmap, &c))
        return c.pixel;
    return th::brightness(rgb) > 127 ? WhitePixel(dpy, DefaultScreen(dpy))
                                     : BlackPixel(dpy, DefaultScreen(dpy));
}

/* The decoded images' budget when none is set: a quarter of the memory,
 * at most 512 MB (64 MB without a way to ask). */
/* A setting in the file, or none where it is the default. */
void put(ttr::SettingsFile* f, const char* name, const char* value, const char* dflt)
{
    if (!*value || strcmp(value, dflt) == 0)
        f->remove(name);
    else
        f->set(name, value);
}

int automatic_cache_mb()
{
    long mb = physical_mb() ? (long)(physical_mb() / 4) : 64;
    if (mb > 512)
        mb = 512;
    if (mb < 16)
        mb = 16;
    return (int)mb;
}

} /* namespace */

int automatic_cache_megabytes()
{
    return automatic_cache_mb();
}

ttr::Str settings_path()
{
    const char* xdg = getenv("XDG_CONFIG_HOME");
    const char* home = getenv("HOME");
    char path[1100];
    if (xdg && *xdg && strlen(xdg) < 1000)
        sprintf(path, "%s/ttrv/settings", xdg);
    else
        sprintf(path, "%.1000s/.config/ttrv/settings", home ? home : ".");
    return ttr::Str(path);
}

App::App(Widget top, const Options& o)
    : top_(top), browse_bar_(0), view_bar_(0), hidden_w_(0), toolbar_w_(0), statusbar_w_(0), statusbar_(0), hint_saved_(0),
      settings_(0), info_(0), docks_(0), list_(0), viewer_box_(0), viewer_(0), step_dir_(0),
      view_first_(false), view_start_(false), direct_(false), tree_(0), preview_(0), input_(0),
      wants_timer_(0), watch_timer_(0), dir_st_ok_(false), pending_ok_(false),
      pending_time_(0), watch_recheck_(false), quiet_(false), opt_(o), list_err_(0), thumb_bytes_(0), cache_bytes_(0), use_clock_(0),
      cache_mb_(0), show_hidden_(o.prefs.show_hidden), vis_first_(-1), vis_last_(-1), ops_(top),
      clip_move_(false)
{
    g_app = this;
    tree_ = new FolderTree(this);
    tree_->set_show_hidden(show_hidden_);
    form_ = XtVaCreateManagedWidget("window", xmFormWidgetClass, top, (char*)0);
    build_menus();
    build_toolbar();
    build_status();
    /* The viewer in the window: in the body's place while it is up. */
    viewer_box_ = XtVaCreateWidget("viewerBox", xmFormWidgetClass, form_,
                                   XmNtopAttachment, XmATTACH_WIDGET, XmNtopWidget, locbar_,
                                   XmNbottomAttachment, XmATTACH_WIDGET,
                                   XmNbottomWidget, statusbar_,
                                   XmNleftAttachment, XmATTACH_FORM,
                                   XmNrightAttachment, XmATTACH_FORM, (char*)0);
    viewer_ = new Viewer(viewer_box_, top_, this);
    body_ = XtVaCreateWidget("body", xmFormWidgetClass, form_,
                             XmNtopAttachment, XmATTACH_WIDGET, XmNtopWidget, locbar_,
                             XmNbottomAttachment, XmATTACH_WIDGET,
                             XmNbottomWidget, statusbar_,
                             XmNleftAttachment, XmATTACH_FORM,
                             XmNrightAttachment, XmATTACH_FORM, (char*)0);
    Pixel bg = 0, sel = 0;
    XtVaGetValues(form_, XmNbackground, &bg, (char*)0);
    XmGetColors(XtScreen(form_), DefaultColormapOfScreen(XtScreen(form_)), bg, 0, 0, 0, &sel);
    docks_ = new tx::Docks(body_, this, sel);
    list_ = new FileList(docks_->center(), "list", this, list_colors(),
                         opt_.prefs.list_font.c_str());
    XtVaSetValues(list_->widget(), XmNtopAttachment, XmATTACH_FORM,
                  XmNbottomAttachment, XmATTACH_FORM, XmNleftAttachment, XmATTACH_FORM,
                  XmNrightAttachment, XmATTACH_FORM, (char*)0);
    const Prefs& pr = opt_.prefs;
    list_->sort_by((SortKey)(pr.sort_key >= 0 && pr.sort_key < SORT_COUNT ? pr.sort_key : 0),
                   pr.sort_reverse);
    list_->set_mode(pr.thumbnails ? VIEW_THUMBS : VIEW_DETAILS, pr.thumb_size);
    viewer_->set_background(pr.viewer_bg);
    viewer_->set_enlarge(pr.enlarge);
    viewer_->set_slide_seconds(pr.slide_seconds);
    if (!pr.status_bar)
        show_statusbar(false);
    viewer_->set_fill(pr.fill);
    viewer_->set_flash(pr.show_name);
    pane_folders_ = new tx::Pane("folders", "Folders", tx::SIDE_LEFT);
    pane_preview_ = new tx::Pane("preview", "Preview", tx::SIDE_BOTTOM);
    pane_info_ = new tx::Pane("info", "Information", tx::SIDE_BOTTOM);
    docks_->add(pane_folders_);
    docks_->add(pane_preview_);
    docks_->add(pane_info_);
    layout_ = opt_.layout && *opt_.layout ? opt_.layout
                                          : "left:240=folders;bottom:240=info@300|preview;right:200=";
    docks_->apply(layout_.c_str());
    XtManageChild(body_);
    cache_mb_ = pr.cache_mb > 0 ? pr.cache_mb : automatic_cache_mb();
    {
        /* The settings file's own, not X resources: recentFolder1... */
        ttr::SettingsFile sf;
        sf.load(settings_path().c_str());
        for (int i = 1; i <= k_recent_folders; i++) {
            char k[32];
            sprintf(k, "recentFolder%d", i);
            const char* v = sf.get(k);
            if (v && *v)
                recent_.push_back(ttr::Str(v));
        }
    }
    XtVaSetValues(form_, XmNinitialFocus, body_, (char*)0);
    show_toolbar(pr.toolbar);
    XtVaSetValues(top_, XmNdeleteResponse, XmDO_NOTHING, (char*)0);
    XmAddWMProtocolCallback(top_, XInternAtom(XtDisplay(top_), "WM_DELETE_WINDOW", False),
                            close_cb, 0);

    loader_.set_disk_thumbs(thumbs_init());
    loader_.set_auto_rotate(pr.auto_rotate);
    if (!loader_.start(this))
        fprintf(stderr, "ttrv: cannot start the loader threads\n");
    else
        input_ = XtAppAddInput(XtWidgetToApplicationContext(top), loader_.notify_fd(),
                               (XtPointer)XtInputReadMask, input_cb, 0);

    /* The start: a folder, or a file in it (selected). */
    ttr::Str start(opt_.start && *opt_.start ? opt_.start : "");
    if (start.empty()) {
        char cwd[2048];
        start = getcwd(cwd, sizeof(cwd)) ? cwd : "/";
    }
    tf::Stat st;
    if (tf::local_fs()->stat(start.c_str(), &st, true) == 0 && st.type == tf::FT_FILE &&
        !tf::archive_scheme(start.c_str())) {
        ttr::Str parent, name;
        if (parent_of(start.c_str(), &parent, &name))
        {
            /* An image: its folder, and the viewer on it (ACDSee's). */
            view_start_ = image_name(name.c_str());
            go(parent.c_str(), name.c_str(), false);
        }
        else
            go("/", 0, false);
    } else if (st.type == tf::FT_FILE && tf::archive_scheme(start.c_str())) {
        go(child_path(tf::Path(start.c_str()).parent().c_str(),
                      tf::Path(start.c_str()).name(), true).c_str(), 0, false);
    } else {
        go(start.c_str(), 0, false);
    }
    watch_timer_ = XtAppAddTimeOut(XtWidgetToApplicationContext(top_), k_watch_ms, watch_cb, 0);
}

App::~App()
{
    loader_.stop();
    if (watch_timer_)
        XtRemoveTimeOut(watch_timer_);
    for (int i = 0; i < cache_.size(); i++) {
        delete cache_[i]->r;
        delete cache_[i];
    }
    for (int i = 0; i < thumbs_.size(); i++) {
        delete thumbs_[i]->r;
        delete thumbs_[i];
    }
    for (int i = 0; i < back_.size(); i++)
        delete back_[i];
    for (int i = 0; i < forward_.size(); i++)
        delete forward_[i];
    for (int i = 0; i < tree_wants_.size(); i++)
        delete tree_wants_[i];
    delete settings_;
    delete browse_bar_;
    delete view_bar_;
    if (hint_saved_)
        XmStringFree(hint_saved_);
    delete viewer_;
    delete list_;
    delete preview_;
    delete docks_;
    delete tree_;
}

ListColors App::list_colors()
{
    th::Theme t;
    th::find_theme(theme_name(), &t);
    Display* dpy = XtDisplay(top_);
    Colormap cm = DefaultColormapOfScreen(XtScreen(top_));
    th::ColorSet hdr = th::motif_colors(t.get(th::ROLE_BACKGROUND));
    ListColors c;
    c.bg = alloc_rgb(dpy, cm, t.get(th::ROLE_LIST));
    c.fg = alloc_rgb(dpy, cm, t.get(th::ROLE_FOREGROUND));
    c.sel_bg = alloc_rgb(dpy, cm, t.get(th::ROLE_ACTIVE));
    c.sel_fg = alloc_rgb(dpy, cm, t.get(th::ROLE_ACTIVE_TEXT));
    c.header_bg = alloc_rgb(dpy, cm, hdr.bg);
    c.cell_rgb = hdr.bg;
    c.header_fg = alloc_rgb(dpy, cm, hdr.fg);
    c.header_top = alloc_rgb(dpy, cm, hdr.top);
    c.header_bottom = alloc_rgb(dpy, cm, hdr.bottom);
    c.dim = alloc_rgb(dpy, cm, th::mix(t.get(th::ROLE_LIST), t.get(th::ROLE_FOREGROUND), 50));
    c.folder = alloc_rgb(dpy, cm, 0xe8c860);
    c.image = alloc_rgb(dpy, cm, 0x6890d0);
    c.archive = alloc_rgb(dpy, cm, t.dark ? 0xe07070 : 0xa02020);
    return c;
}

void App::build_menus()
{
    menubar_ = XmCreateMenuBar(form_, (char*)"menuBar", 0, 0);
    XtVaSetValues(menubar_, XmNtopAttachment, XmATTACH_FORM, XmNleftAttachment, XmATTACH_FORM,
                  XmNrightAttachment, XmATTACH_FORM, (char*)0);
    Widget m = pulldown(menubar_, "File", 'F');
    menu_item(m, "Open Location...", 'O', "Ctrl<Key>l", "Ctrl+L", CMD_LOCATION);
    menu_item(m, "New Folder...", 'N', 0, "Ctrl+Shift+N", CMD_NEW_FOLDER);
    separator(m);
    menu_item(m, "Exit", 'x', "Ctrl<Key>w", "Ctrl+W", CMD_EXIT);
    m = pulldown(menubar_, "Edit", 'E');
    /* The keys are the file list's and the viewer's own (file_key), not
     * accelerators, so the location bar keeps Del and its Ctrl keys. */
    menu_item(m, "Cut", 't', 0, "Ctrl+X", CMD_CUT);
    menu_item(m, "Copy", 'C', 0, "Ctrl+C", CMD_COPY);
    menu_item(m, "Paste", 'P', 0, "Ctrl+V", CMD_PASTE);
    separator(m);
    menu_item(m, "Copy to Folder...", 'o', 0, "Alt+C", CMD_COPY_TO);
    menu_item(m, "Move to Folder...", 'M', 0, "Alt+M", CMD_MOVE_TO);
    separator(m);
    menu_item(m, "Rename...", 'R', 0, "F2", CMD_RENAME);
#ifdef __sgi
    menu_item(m, "Delete...", 'D', 0, "Del", CMD_DELETE_NOW);
#else
    menu_item(m, "Move to Trash...", 'D', 0, "Del", CMD_DELETE);
    menu_item(m, "Delete Permanently...", 'e', 0, "Shift+Del", CMD_DELETE_NOW);
#endif
    separator(m);
    menu_item(m, "Mark All", 'A', "Ctrl<Key>a", "Ctrl+A", CMD_MARK_ALL);
    menu_item(m, "Mark Images", 'I', "Ctrl<Key>i", "Ctrl+I", CMD_MARK_IMAGES);
    menu_item(m, "Unmark All", 'U', 0, 0, CMD_UNMARK_ALL);
    m = pulldown(menubar_, "View", 'V');
    menu_toggle(m, "Folders", 'F', true, CMD_PANE_FOLDERS);
    menu_toggle(m, "Preview", 'P', true, CMD_PANE_PREVIEW);
    menu_toggle(m, "Information", 'I', true, CMD_PANE_INFO);
    separator(m);
    menu_item(m, "Details", 'e', "Ctrl<Key>1", "Ctrl+1", CMD_DETAILS);
    menu_item(m, "Thumbnails", 'u', "Ctrl<Key>2", "Ctrl+2", CMD_THUMBNAILS);
    menu_item(m, "Small Thumbnails (64)", '6', 0, 0, CMD_THUMB_64);
    menu_item(m, "Medium Thumbnails (96)", '9', 0, 0, CMD_THUMB_96);
    menu_item(m, "Large Thumbnails (128)", '1', 0, 0, CMD_THUMB_128);
    menu_item(m, "Huge Thumbnails (192)", 'g', 0, 0, CMD_THUMB_192);
    separator(m);
    hidden_w_ = menu_toggle(m, "Hidden Files", 'H', show_hidden_, CMD_HIDDEN);
    toolbar_w_ = menu_toggle(m, "Toolbar", 'b', opt_.prefs.toolbar, CMD_TOOLBAR);
    statusbar_w_ = menu_toggle(m, "Status Bar", 'a', opt_.prefs.status_bar, CMD_STATUSBAR);
    separator(m);
    menu_item(m, "Sort by Name", 'N', 0, 0, CMD_SORT_NAME);
    menu_item(m, "Sort by Size", 'S', 0, 0, CMD_SORT_SIZE);
    menu_item(m, "Sort by Image Size", 'm', 0, 0, CMD_SORT_IMAGE);
    menu_item(m, "Sort by Type", 'T', 0, 0, CMD_SORT_TYPE);
    menu_item(m, "Sort by Date", 'D', 0, 0, CMD_SORT_TIME);
    separator(m);
    menu_item(m, "Refresh", 'R', "<Key>F5", "F5", CMD_REFRESH);
    m = pulldown(menubar_, "Go", 'G');
    menu_item(m, "Back", 'B', "Alt<Key>Left", "Alt+Left", CMD_BACK);
    menu_item(m, "Forward", 'F', "Alt<Key>Right", "Alt+Right", CMD_FORWARD);
    menu_item(m, "Up", 'U', "Alt<Key>Up", "Alt+Up", CMD_UP);
    menu_item(m, "Home", 'H', "Alt<Key>Home", "Alt+Home", CMD_HOME);
    m = pulldown(menubar_, "Tools", 'T');
    /* The keys are file_key's (the full-screen viewer has no menus). */
    menu_item(m, "Wallpaper: Fill the Screen", 'W', 0, "Ctrl+Alt+W", CMD_WALL_FILL);
    menu_item(m, "Wallpaper: Tile", 'T', 0, "Ctrl+Shift+W", CMD_WALL_TILE);
    menu_item(m, "Wallpaper: Restore the Previous", 'P', 0, "Alt+W", CMD_WALL_RESTORE);
    separator(m);
    menu_item(m, "Settings...", 'S', 0, 0, CMD_SETTINGS);
    m = pulldown(menubar_, "Help", 'H');
    menu_item(m, "About ttrv", 'A', 0, 0, CMD_ABOUT);
    XtManageChild(menubar_);
}

/* The toolbar's ids: the browser's are commands, the viewer's its
 * actions after them. */
enum { TOOL_VIEWER = 1000 };

void App::build_toolbar()
{
    toolarea_ = XtVaCreateManagedWidget("toolArea", xmFormWidgetClass, form_,
                                        XmNtopAttachment, XmATTACH_WIDGET,
                                        XmNtopWidget, menubar_,
                                        XmNleftAttachment, XmATTACH_FORM,
                                        XmNrightAttachment, XmATTACH_FORM, (char*)0);
    tx::Toolbar* t = browse_bar_ = new tx::Toolbar(toolarea_, "toolbar", tool_cb, 0);
    t->add(CMD_BACK, k_tool_back, "Back (Alt+Left)");
    t->add(CMD_FORWARD, k_tool_forward, "Forward (Alt+Right)");
    t->add(CMD_UP, k_tool_up, "Up a folder (Backspace)");
    t->add(CMD_REFRESH, k_tool_refresh, "Refresh (F5)");
    t->separator();
    t->add(CMD_DETAILS, k_tool_details, "Details (Ctrl+1)", true);
    t->add(CMD_THUMBNAILS, k_tool_thumbnails, "Thumbnails (Ctrl+2)", true);
    t->separator();
    t->add(CMD_VIEW, k_tool_view, "View the image (Enter)");
    t->add(CMD_FULLSCREEN, k_tool_fullscreen, "View full screen (Alt+Enter)");
    t->separator();
    t->add(CMD_CUT, k_tool_cut, "Cut (Ctrl+X)");
    t->add(CMD_COPY, k_tool_copy, "Copy (Ctrl+C)");
    t->add(CMD_PASTE, k_tool_paste, "Paste (Ctrl+V)");
#ifdef __sgi
    t->add(CMD_DELETE_NOW, k_tool_delete, "Delete (Del)");
#else
    t->add(CMD_DELETE, k_tool_delete, "Move to the trash (Del)");
#endif
    t->separator();
    t->add(CMD_SETTINGS, k_tool_settings, "Settings");
    t = view_bar_ = new tx::Toolbar(toolarea_, "viewerToolbar", tool_cb, 0);
    t->add(TOOL_VIEWER + Viewer::V_CLOSE, k_tool_thumbnails, "Back to the browser (Enter)");
    t->separator();
    t->add(TOOL_VIEWER + Viewer::V_PREVIOUS, k_tool_previous, "Previous image (Backspace)");
    t->add(TOOL_VIEWER + Viewer::V_NEXT, k_tool_next, "Next image (Space)");
    t->separator();
    t->add(TOOL_VIEWER + Viewer::V_ZOOM_IN, k_tool_zoomin, "Zoom in (+)");
    t->add(TOOL_VIEWER + Viewer::V_ZOOM_OUT, k_tool_zoomout, "Zoom out (-)");
    t->add(TOOL_VIEWER + Viewer::V_ACTUAL, k_tool_actual, "Actual size (1)");
    t->add(TOOL_VIEWER + Viewer::V_FIT, k_tool_fit, "Fit in the window (Z)");
    t->separator();
    t->add(TOOL_VIEWER + Viewer::V_TURN_LEFT, k_tool_rotleft, "Turn left ([)");
    t->add(TOOL_VIEWER + Viewer::V_TURN_RIGHT, k_tool_rotright, "Turn right (])");
    t->separator();
    t->add(TOOL_VIEWER + Viewer::V_FULLSCREEN, k_tool_fullscreen, "Full screen (F)");
    t->add(TOOL_VIEWER + Viewer::V_INFO, k_tool_info, "Information over the image (I)");
    t->separator();
#ifdef __sgi
    t->add(CMD_DELETE_NOW, k_tool_delete, "Delete (Del)");
#else
    t->add(CMD_DELETE, k_tool_delete, "Move to the trash (Del)");
#endif
    browse_bar_->set_hint(hint_cb, 0);
    view_bar_->set_hint(hint_cb, 0);
    XtVaSetValues(browse_bar_->widget(), XmNtopAttachment, XmATTACH_FORM,
                  XmNleftAttachment, XmATTACH_FORM, XmNbottomAttachment, XmATTACH_FORM,
                  (char*)0);
    XtVaSetValues(view_bar_->widget(), XmNtopAttachment, XmATTACH_FORM,
                  XmNleftAttachment, XmATTACH_FORM, XmNbottomAttachment, XmATTACH_FORM,
                  (char*)0);
    XtUnmanageChild(view_bar_->widget());
    locbar_ = XtVaCreateManagedWidget("locationBar", xmFormWidgetClass, form_,
                                      XmNtopAttachment, XmATTACH_WIDGET,
                                      XmNtopWidget, toolarea_,
                                      XmNleftAttachment, XmATTACH_FORM,
                                      XmNrightAttachment, XmATTACH_FORM, (char*)0);
    XmString l = XmStringCreateLocalized((char*)"Location:");
    Widget label = XtVaCreateManagedWidget("label", xmLabelWidgetClass, locbar_,
                                           XmNlabelString, l,
                                           XmNleftAttachment, XmATTACH_FORM,
                                           XmNleftOffset, 4,
                                           XmNtopAttachment, XmATTACH_FORM,
                                           XmNbottomAttachment, XmATTACH_FORM, (char*)0);
    XmStringFree(l);
    location_ = XtVaCreateManagedWidget("location", xmTextFieldWidgetClass, locbar_,
                                        XmNleftAttachment, XmATTACH_WIDGET,
                                        XmNleftWidget, label,
                                        XmNrightAttachment, XmATTACH_FORM,
                                        XmNrightOffset, 2,
                                        XmNtopAttachment, XmATTACH_FORM,
                                        XmNbottomAttachment, XmATTACH_FORM, (char*)0);
    tx::edit_field(location_);
    XtAddCallback(location_, XmNactivateCallback, location_cb, 0);
}

void App::build_status()
{
    Widget bar = statusbar_ = XtVaCreateManagedWidget("statusBar", xmFormWidgetClass, form_,
                                         XmNbottomAttachment, XmATTACH_FORM,
                                         XmNleftAttachment, XmATTACH_FORM,
                                         XmNrightAttachment, XmATTACH_FORM, (char*)0);
    static const int widths[4] = { 220, 200, 220, 0 };
    Widget prev = 0;
    for (int i = 0; i < 4; i++) {
        Arg a[8];
        int n = 0;
        XtSetArg(a[n], XmNshadowType, XmSHADOW_IN); n++;
        XtSetArg(a[n], XmNtopAttachment, XmATTACH_FORM); n++;
        XtSetArg(a[n], XmNbottomAttachment, XmATTACH_FORM); n++;
        if (prev) {
            XtSetArg(a[n], XmNleftAttachment, XmATTACH_WIDGET); n++;
            XtSetArg(a[n], XmNleftWidget, prev); n++;
        } else {
            XtSetArg(a[n], XmNleftAttachment, XmATTACH_FORM); n++;
        }
        if (i == 3) {
            XtSetArg(a[n], XmNrightAttachment, XmATTACH_FORM); n++;
        }
        Widget f = XmCreateFrame(bar, (char*)"field", a, n);
        status_[i] = XtVaCreateManagedWidget("text", xmLabelWidgetClass, f,
                                             XmNalignment, XmALIGNMENT_BEGINNING,
                                             XmNrecomputeSize, False,
                                             XmNmarginWidth, 4, (char*)0);
        if (widths[i])
            XtVaSetValues(status_[i], XmNwidth, widths[i], (char*)0);
        set_label(status_[i], " ");
        XtManageChild(f);
        prev = f;
    }
}

void App::realized()
{
    XmProcessTraversal(list_->canvas(), XmTRAVERSE_CURRENT);
}

/* ------------------------------------------------------------------ */
/* Panes                                                               */

Widget App::build_pane(tx::Pane* p, Widget parent)
{
    if (p == pane_folders_) {
        if (tree_->list())
            XtDestroyWidget(XtParent(tree_->list()));
        Widget w = tree_->build(parent);
        if (!dir_.empty())
            tree_->show_path(dir_.c_str());
        return w;
    }
    if (p == pane_preview_) {
        if (preview_) {
            Widget old = preview_->widget();
            delete preview_;
            XtDestroyWidget(old);
        }
        preview_ = new ImageView(parent, "preview", this);
        Pixel bg = 0;
        XtVaGetValues(parent, XmNbackground, &bg, (char*)0);
        XColor c;
        c.pixel = bg;
        XQueryColor(XtDisplay(parent), DefaultColormapOfScreen(XtScreen(parent)), &c);
        preview_->set_background(((unsigned long)(c.red >> 8) << 16) |
                                 ((unsigned long)(c.green >> 8) << 8) | (c.blue >> 8));
        show_preview();
        return preview_->widget();
    }
    if (p == pane_info_) {
        if (info_)
            XtDestroyWidget(XtParent(info_));
        Arg a[6];
        int n = 0;
        XtSetArg(a[n], XmNeditMode, XmMULTI_LINE_EDIT); n++;
        XtSetArg(a[n], XmNeditable, False); n++;
        XtSetArg(a[n], XmNcursorPositionVisible, False); n++;
        XtSetArg(a[n], XmNwordWrap, True); n++;
        XtSetArg(a[n], XmNscrollHorizontal, False); n++;
        info_ = XmCreateScrolledText(parent, (char*)"info", a, n);
        XtManageChild(info_);
        show_info();
        return XtParent(info_);
    }
    return 0;
}

void App::drop_pane(tx::Pane* p)
{
    if (p == pane_folders_) {
        if (tree_->list())
            XtDestroyWidget(XtParent(tree_->list()));
        tree_->drop();
    } else if (p == pane_preview_) {
        if (preview_) {
            Widget old = preview_->widget();
            delete preview_;
            XtDestroyWidget(old);
            preview_ = 0;
        }
    } else if (p == pane_info_) {
        if (info_)
            XtDestroyWidget(XtParent(info_));
        info_ = 0;
    }
    if (list_)
        XmProcessTraversal(list_->canvas(), XmTRAVERSE_CURRENT);
    schedule_wants();
}

void App::layout_changed()
{
    layout_ = docks_->layout();
    save_settings();
}

void App::set_pane(tx::Pane* p, bool on)
{
    if (on)
        docks_->show(p);
    else
        docks_->close(p);
    layout_changed();
}

/* ------------------------------------------------------------------ */
/* Folders                                                             */

void App::go(const char* path, const char* select, bool remember)
{
    if (remember && !dir_.empty() && strcmp(dir_.c_str(), path) != 0) {
        back_.push_back(here());
        for (int i = 0; i < forward_.size(); i++)
            delete forward_[i];
        forward_.clear();
    }
    listing_ = path;
    select_ = select ? select : "";
    listing_started(path);
    XmTextFieldSetString(location_, (char*)path);
    if (tree_)
        tree_->show_path(path);
    set_label(status_[0], "Reading...");
    update_wants();
}

void App::take_exif(Row* row, const Result* r)
{
    if (!row->exif && r->exif.present)
        row->exif = new ti::Exif(r->exif);
}

App::Place* App::here() const
{
    Place* p = new Place;
    p->dir = dir_;
    Row* r = list_->row(list_->cursor());
    if (r && !r->up)
        p->name = r->name;
    return p;
}

namespace {

int row_name_cmp(const void* a, const void* b)
{
    return strcmp((*(Row* const*)a)->name.c_str(), (*(Row* const*)b)->name.c_str());
}

/* The row of this name in rows sorted by row_name_cmp, or 0. */
Row* row_named(Row** sorted, int n, const char* name)
{
    int lo = 0, hi = n - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        int c = strcmp(sorted[mid]->name.c_str(), name);
        if (c == 0)
            return sorted[mid];
        if (c < 0)
            lo = mid + 1;
        else
            hi = mid - 1;
    }
    return 0;
}

} /* namespace */

void App::fill_list(const Result* r)
{
    bool same = strcmp(dir_.c_str(), r->path.c_str()) == 0;
    bool quiet = quiet_ && same;
    quiet_ = false;
    dir_ = r->path;
    list_err_ = r->err;
    if (strcmp(pending_path_.c_str(), r->path.c_str()) == 0) {
        dir_st_ = pending_st_;
        dir_st_ok_ = pending_ok_;
        watch_recheck_ = pending_ok_ && dir_st_.mtime >= pending_time_ - 1;
    } else {
        dir_st_ok_ = false;
    }
    /* The same folder again: the files that changed are decoded afresh;
     * a quiet refresh keeps the marks, what headers said and the scroll. */
    int nold = 0;
    Row** old = 0;
    if (same && list_->count() > 0) {
        old = (Row**)malloc(sizeof(Row*) * (size_t)list_->count());
        if (old) {
            for (int i = 0; i < list_->count(); i++)
                old[nold++] = list_->row(i);
            qsort(old, (size_t)nold, sizeof(Row*), row_name_cmp);
        }
    }
    int top = list_->top(), cursor = list_->cursor();
    ttr::Vector<Row*> fresh;
    ttr::Str pname, pchild;
    if (parent_of(dir_.c_str(), &pname, &pchild)) {
        Row* up = new Row;
        up->name = "..";
        up->up = true;
        up->dir = true;
        fresh.push_back(up);
    }
    for (int i = 0; i < r->entries.size(); i++) {
        const Entry* e = r->entries[i];
        if (!show_hidden_ && e->name.c_str()[0] == '.')
            continue;
        Row* row = new Row;
        row->name = e->name;
        row->st = e->st;
        row->archive = e->archive;
        row->dir = e->st.type == tf::FT_DIR || e->archive;
        row->image = !row->dir && image_name(e->name.c_str());
        if (!row->dir && e->st.mtime >= pending_time_ - 1)
            watch_recheck_ = true;
        Row* was = old ? row_named(old, nold, row->name.c_str()) : 0;
        if (was && !row->dir) {
            if (was->st.mtime != row->st.mtime || was->st.size != row->st.size ||
                was->st.ino != row->st.ino) {
                forget(path_of(row).c_str(), false);
            } else if (quiet) {
                row->probed = was->probed;
                row->info = was->info;
                if (was->exif)
                    row->exif = new ti::Exif(*was->exif);
            }
        }
        if (was && quiet)
            row->marked = was->marked;
        fresh.push_back(row);
    }
    free(old);
    list_->clear();
    ttr::Vector<Row*>& rows = list_->rows();
    for (int i = 0; i < fresh.size(); i++)
        rows.push_back(fresh[i]);
    if (quiet)
        list_->set_top(top);
    /* Back in the folder we came out of: the cursor on that one. */
    ttr::Str keep_name(select_);
    const char* keep = keep_name.empty() ? 0 : keep_name.c_str();
    bool opened = !keep && !quiet;
    if (quiet && keep && list_->find(keep) < 0) {
        /* The file under the cursor went: the cursor stays where it was. */
        keep = 0;
        list_->rows_changed(0);
        list_->set_cursor(cursor);
    } else {
        list_->rows_changed(keep);
    }
    if (opened) {
        /* A folder opened: the cursor on its first image (the preview
         * shows it), else on the first row. */
        int at = 0;
        for (int i = 0; i < list_->count(); i++)
            if (list_->row(i)->image) {
                at = i;
                break;
            }
        list_->set_cursor(at);
    }
    select_ = "";
    vis_first_ = vis_last_ = -1;
    int f, l;
    list_->visible(&f, &l);
    list_visible(list_, f, l);
    show_status();
    if (viewer_->active()) {
        /* A folder step while viewing: its first image (or the one the
         * cursor came back to). */
        int at = -1;
        for (int i = view_first_ ? 0 : list_->cursor(); i < list_->count() && at < 0; i++)
            if (list_->row(i)->image)
                at = i;
        view_first_ = false;
        if (at >= 0)
            list_->set_cursor(at);
        viewer_->reset(at);
    } else if (view_start_) {
        view_start_ = false;
        Row* cur = list_->row(list_->cursor());
        /* Started on an image: it alone, full screen, as a picture opened
         * from a file manager. Enter goes on to its folder; Escape quits
         * (viewer_escape). */
        if (cur && cur->image && strcmp(cur->name.c_str(), keep ? keep : "") == 0) {
            direct_ = true;
            view(list_->cursor(), true);
        }
    }
    update_tools();
}

void App::tree_list(const char* path)
{
    for (int i = 0; i < tree_wants_.size(); i++)
        if (strcmp(tree_wants_[i]->c_str(), path) == 0)
            return;
    tree_wants_.push_back(new ttr::Str(path));
    schedule_wants();
}

void App::tree_chosen(const char* path)
{
    if (strcmp(path, dir_.c_str()) != 0 || !listing_.empty())
        go(path);
}

/* ------------------------------------------------------------------ */
/* The loader                                                          */

void App::loader_ready()
{
    loader_.dispatch();
}

ttr::Str App::path_of(const Row* r) const
{
    return child_path(dir_.c_str(), r->name.c_str(), false);
}

void App::loaded(Result* r)
{
    bool keep = false;
    if (r->kind == JOB_LIST && !step_parent_.empty() &&
        strcmp(r->path.c_str(), step_parent_.c_str()) == 0)
        folder_listed(r);
    if (r->kind == JOB_LIST) {
        for (int i = 0; i < tree_wants_.size(); i++)
            if (strcmp(tree_wants_[i]->c_str(), r->path.c_str()) == 0) {
                delete tree_wants_[i];
                tree_wants_.remove_at(i);
                break;
            }
        tree_->listed(r);
        if (strcmp(r->path.c_str(), listing_.c_str()) == 0) {
            listing_ = "";
            if (r->err) {
                char m[300];
                snprintf(m, sizeof(m), "Cannot read %s: %s", r->path.c_str(), strerror(r->err));
                set_label(status_[0], m);
                /* Back where we were, if anywhere. */
                if (!dir_.empty())
                    XmTextFieldSetString(location_, (char*)dir_.c_str());
                if (tree_ && !dir_.empty())
                    tree_->show_path(dir_.c_str());
            } else {
                fill_list(r);
            }
        }
    } else if (r->kind == JOB_THUMB) {
        size_t dl = strlen(dir_.c_str());
        const char* p = r->path.c_str();
        thumb_put(r);
        keep = true;
        if (strncmp(p, dir_.c_str(), dl) == 0) {
            const char* name = p + dl;
            if (*name == '/')
                name++;
            int i = list_->find(name);
            Row* row = list_->row(i);
            if (row) {
                /* Decoded from the file: its header too. */
                if (!row->probed && r->info.format) {
                    row->probed = true;
                    row->info = r->info;
                }
                take_exif(row, r);
                list_->row_changed(i);
            }
        }
    } else if (r->kind == JOB_HEADER) {
        size_t dl = strlen(dir_.c_str());
        const char* p = r->path.c_str();
        if (strncmp(p, dir_.c_str(), dl) == 0) {
            const char* name = p + dl;
            if (*name == '/')
                name++;
            int i = list_->find(name);
            Row* row = list_->row(i);
            if (row && !row->probed) {
                row->probed = true;
                row->info = r->info;
                take_exif(row, r);
                list_->row_changed(i);
                if (i == list_->cursor()) {
                    show_info();
                    show_status();
                }
            }
        }
    } else {
        cache_put(r);
        keep = true;
        viewer_->loaded(r);
        Row* cur = list_->row(list_->cursor());
        if (cur && strcmp(path_of(cur).c_str(), r->path.c_str()) == 0) {
            if (!cur->probed && r->info.width) {
                cur->probed = true;
                cur->info = r->info;
                list_->row_changed(list_->cursor());
            }
            take_exif(cur, r);
            show_preview();
            show_info();
            show_status();
        }
    }
    if (!keep)
        delete r;
    schedule_wants();
}

void App::schedule_wants()
{
    if (!wants_timer_)
        wants_timer_ = XtAppAddTimeOut(XtWidgetToApplicationContext(top_), 0, wants_cb, 0);
}

void App::wants_timer()
{
    wants_timer_ = 0;
    update_wants();
}

/* What to load, most important first (ttrv/DESIGN.md section 4.2):
 * the folder, the file under the cursor, its neighbours, the headers in
 * sight, the tree's folders, then the rest of the headers. */
void App::update_wants()
{
    ttr::Vector<Want*> w;
    if (!listing_.empty())
        w.push_back(new Want(JOB_LIST, listing_.c_str()));
    if (!step_parent_.empty())
        w.push_back(new Want(JOB_LIST, step_parent_.c_str()));
    if (listing_.empty())
        viewer_->wants(&w);
    int pw = 0, ph = 0;
    if (preview_)
        preview_->size(&pw, &ph);
    int cur = list_->cursor();
    if (listing_.empty() && preview_ && pw > 8 && ph > 8 && !viewer_->active()) {
        static const int order[] = { 0, 1, -1, 2 };
        for (int k = 0; k < 4; k++) {
            Row* r = list_->row(cur + order[k]);
            if (!r || !r->image)
                continue;
            ttr::Str p = path_of(r);
            if (!cached(p.c_str(), pw, ph))
                w.push_back(new Want(JOB_IMAGE, p.c_str(), pw, ph));
        }
    }
    bool grid = list_->mode() == VIEW_THUMBS && !viewer_->active();
    int ts = list_->thumb_size();
    if (listing_.empty() && grid) {
        /* The thumbnails in sight, top to bottom. */
        int f = vis_first_ >= 0 ? vis_first_ : 0;
        int l = vis_last_ >= 0 ? vis_last_ : -1;
        for (int i = f; i <= l; i++) {
            Row* r = list_->row(i);
            if (r && r->image && !thumb_of(path_of(r).c_str(), ts))
                w.push_back(new Want(JOB_THUMB, path_of(r).c_str(), ts, ts));
        }
    }
    for (int i = 0; i < tree_wants_.size(); i++)
        w.push_back(new Want(JOB_LIST, tree_wants_[i]->c_str()));
    if (listing_.empty()) {
        int f = vis_first_ >= 0 ? vis_first_ : 0;
        int l = vis_last_ >= 0 ? vis_last_ : -1;
        if (grid) {
            /* The next screen's thumbnails, then the one before. */
            int n = l - f + 1;
            for (int i = l + 1; i <= l + n; i++) {
                Row* r = list_->row(i);
                if (r && r->image && !thumb_of(path_of(r).c_str(), ts))
                    w.push_back(new Want(JOB_THUMB, path_of(r).c_str(), ts, ts));
            }
            for (int i = f - 1; i >= f - n && i >= 0; i--) {
                Row* r = list_->row(i);
                if (r && r->image && !thumb_of(path_of(r).c_str(), ts))
                    w.push_back(new Want(JOB_THUMB, path_of(r).c_str(), ts, ts));
            }
        }
        for (int i = f; i <= l; i++) {
            Row* r = list_->row(i);
            if (r && r->image && !r->probed)
                w.push_back(new Want(JOB_HEADER, path_of(r).c_str()));
        }
        /* The rest, a few hundred at a time. */
        int more = 0;
        for (int i = 0; i < list_->count() && more < 300; i++) {
            if (i >= f && i <= l)
                continue;
            Row* r = list_->row(i);
            if (r && r->image && !r->probed) {
                w.push_back(new Want(JOB_HEADER, path_of(r).c_str()));
                more++;
            }
        }
    }
    Want* arr = new Want[w.size() > 0 ? w.size() : 1];
    for (int i = 0; i < w.size(); i++) {
        arr[i] = *w[i];
        delete w[i];
    }
    loader_.set_wants(arr, w.size());
    delete [] arr;
}

/* ------------------------------------------------------------------ */
/* The cache                                                           */

App::Cached* App::thumb_of(const char* path, int size)
{
    for (int i = 0; i < thumbs_.size(); i++) {
        Cached* c = thumbs_[i];
        if (c->w == size && strcmp(c->path.c_str(), path) == 0) {
            c->used = ++use_clock_;
            return c;
        }
    }
    return 0;
}

void App::thumb_put(Result* r)
{
    Cached* c = thumb_of(r->path.c_str(), r->w);
    if (c) {
        list_->forget_thumbs();
        thumb_bytes_ -= (unsigned long)c->r->image.w * c->r->image.h * 4;
        delete c->r;
        c->r = r;
    } else {
        c = new Cached;
        c->path = r->path;
        c->w = r->w;
        c->h = r->h;
        c->r = r;
        thumbs_.push_back(c);
    }
    c->used = ++use_clock_;
    thumb_bytes_ += (unsigned long)r->image.w * r->image.h * 4;
    /* A quarter of the cache, at least 16 MB (128-pixel thumbnails: 250). */
    unsigned long budget = (unsigned long)(cache_mb_ / 4 > 16 ? cache_mb_ / 4 : 16) << 20;
    bool dropped = false;
    while (thumb_bytes_ > budget && thumbs_.size() > 1) {
        int lru = -1;
        for (int i = 0; i < thumbs_.size(); i++)
            if (thumbs_[i] != c && (lru < 0 || thumbs_[i]->used < thumbs_[lru]->used))
                lru = i;
        if (lru < 0)
            break;
        Cached* o = thumbs_[lru];
        thumb_bytes_ -= (unsigned long)o->r->image.w * o->r->image.h * 4;
        delete o->r;
        delete o;
        thumbs_.remove_at(lru);
        dropped = true;
    }
    /* The list's pixmaps may name the ones that went. */
    if (dropped)
        list_->forget_thumbs();
}

const ti::Image* App::list_thumb(FileList*, int i)
{
    Row* r = list_->row(i);
    if (!r || !r->image)
        return 0;
    Cached* c = thumb_of(path_of(r).c_str(), list_->thumb_size());
    return c && !c->r->image.empty() ? &c->r->image : 0;
}

App::Cached* App::cached(const char* path, int w, int h)
{
    for (int i = 0; i < cache_.size(); i++) {
        Cached* c = cache_[i];
        if (c->w == w && c->h == h && strcmp(c->path.c_str(), path) == 0) {
            c->used = ++use_clock_;
            return c;
        }
    }
    return 0;
}

/* Any size of it, the most recently used: shown while the right size
 * decodes. */
App::Cached* App::cached_any(const char* path)
{
    Cached* best = 0;
    for (int i = 0; i < cache_.size(); i++) {
        Cached* c = cache_[i];
        if (strcmp(c->path.c_str(), path) == 0 && (!best || c->used > best->used))
            best = c;
    }
    return best;
}

void App::cache_put(Result* r)
{
    Cached* old = cached(r->path.c_str(), r->w, r->h);
    if (old) {
        cache_bytes_ -= old->r->image.empty() ? 0 : (unsigned long)old->r->image.w * old->r->image.h * 4;
        delete old->r;
        old->r = r;
    } else {
        old = new Cached;
        old->path = r->path;
        old->w = r->w;
        old->h = r->h;
        old->r = r;
        cache_.push_back(old);
    }
    old->used = ++use_clock_;
    cache_bytes_ += r->image.empty() ? 0 : (unsigned long)r->image.w * r->image.h * 4;
    /* Over the budget: the least recently used go, never the one shown. */
    unsigned long budget = (unsigned long)(cache_mb_ > 4 ? cache_mb_ : 4) << 20;
    const ti::Image* shown = preview_ ? preview_->shown() : 0;
    ttr::Str viewed = viewer_->current_path();
    while (cache_bytes_ > budget && cache_.size() > 1) {
        int lru = -1;
        for (int i = 0; i < cache_.size(); i++) {
            Cached* c = cache_[i];
            if (c == old || &c->r->image == shown || strcmp(c->path.c_str(), viewed.c_str()) == 0)
                continue;
            if (lru < 0 || c->used < cache_[lru]->used)
                lru = i;
        }
        if (lru < 0)
            break;
        Cached* c = cache_[lru];
        cache_bytes_ -= c->r->image.empty() ? 0 : (unsigned long)c->r->image.w * c->r->image.h * 4;
        delete c->r;
        delete c;
        cache_.remove_at(lru);
    }
}

/* ------------------------------------------------------------------ */
/* What the panes show                                                 */

void App::show_preview()
{
    if (!preview_)
        return;
    Row* r = list_->row(list_->cursor());
    if (!r || !r->image) {
        preview_->show(0);
        preview_->set_text(r && r->dir && !r->up ? r->name.c_str() : "");
        return;
    }
    int pw, ph;
    preview_->size(&pw, &ph);
    ttr::Str p = path_of(r);
    Cached* c = cached(p.c_str(), pw, ph);
    bool exact = c != 0;
    if (!c)
        c = cached_any(p.c_str());
    if (c && !c->r->image.empty()) {
        preview_->show(&c->r->image);
        preview_->set_text(exact ? "" : "Decoding...");
    } else if (c && exact) {
        preview_->show(0);
        char m[300];
        snprintf(m, sizeof(m), "%s", c->r->err ? strerror(c->r->err) : c->r->msg);
        preview_->set_text(m);
    } else {
        preview_->show(0);
        preview_->set_text("Decoding...");
    }
}

void App::show_info()
{
    if (!info_)
        return;
    Row* r = list_->row(list_->cursor());
    char t[3000];
    t[0] = 0;
    if (r && !r->up) {
        char size[40], when[64] = "";
        format_size(r->st.size, size, sizeof(size));
        time_t tt = (time_t)r->st.mtime;
        struct tm* tm = localtime(&tt);
        if (tm)
            strftime(when, sizeof(when), "%Y-%m-%d %H:%M:%S", tm);
        int n = snprintf(t, sizeof(t), "Name: %s\nFolder: %s\n", r->name.c_str(), dir_.c_str());
        if (!r->dir)
            n += snprintf(t + n, sizeof(t) - (size_t)n, "Size: %s (%lu bytes)\n", size,
                          (unsigned long)r->st.size);
        n += snprintf(t + n, sizeof(t) - (size_t)n, "Modified: %s\n", when);
        if (r->probed && r->info.format) {
            n += snprintf(t + n, sizeof(t) - (size_t)n, "\nFormat: %s\nDimensions: %d x %d\n",
                          ti::format_name(r->info.format), r->info.width, r->info.height);
            if (r->info.colors)
                n += snprintf(t + n, sizeof(t) - (size_t)n, "Colours: %d (%d bits)\n",
                              r->info.colors, r->info.bits);
            else
                n += snprintf(t + n, sizeof(t) - (size_t)n, "Depth: %d bits\n", r->info.bits);
        }
        Cached* c = r->image ? cached_any(path_of(r).c_str()) : 0;
        if (c && c->r->info.decoder)
            n += snprintf(t + n, sizeof(t) - (size_t)n, "Decoder: %s\n", c->r->info.decoder);
        const ti::Exif* x = r->exif;
        if (x && (int)sizeof(t) - n > 200) {
            /* The camera's, as ACDSee's EXIF tab listed it. */
            n += snprintf(t + n, sizeof(t) - (size_t)n, "\n");
            struct Line { const char* name; const char* value; };
            char date[40] = "", exp[40] = "", fnum[20] = "", iso[20] = "", focal[40] = "",
                 bias[20] = "", flash[20] = "", gps[80] = "", orient[20] = "";
            if (x->date[0]) {
                /* "2001:07:04 12:31:05" -> "2001-07-04 12:31:05" */
                snprintf(date, sizeof(date), "%s", x->date);
                if (strlen(date) >= 10 && date[4] == ':' && date[7] == ':')
                    date[4] = date[7] = '-';
            }
            if (x->exposure > 0) {
                if (x->exposure < 0.5)
                    snprintf(exp, sizeof(exp), "1/%.0f s", 1.0 / x->exposure);
                else
                    snprintf(exp, sizeof(exp), "%.1f s", x->exposure);
            }
            if (x->fnumber > 0)
                snprintf(fnum, sizeof(fnum), "f/%.1f", x->fnumber);
            if (x->iso > 0)
                snprintf(iso, sizeof(iso), "%d", x->iso);
            if (x->focal > 0) {
                if (x->focal35 > 0)
                    snprintf(focal, sizeof(focal), "%.0f mm (%d mm in 35 mm)", x->focal,
                             x->focal35);
                else
                    snprintf(focal, sizeof(focal), "%.0f mm", x->focal);
            }
            if (x->has_bias)
                snprintf(bias, sizeof(bias), "%+.1f EV", x->bias);
            if (x->flash >= 0)
                snprintf(flash, sizeof(flash), "%s", x->flash & 1 ? "fired" : "did not fire");
            if (x->has_gps)
                snprintf(gps, sizeof(gps), "%.5f %s, %.5f %s", x->latitude < 0 ? -x->latitude
                                                                              : x->latitude,
                         x->latitude < 0 ? "S" : "N",
                         x->longitude < 0 ? -x->longitude : x->longitude,
                         x->longitude < 0 ? "W" : "E");
            static const char* const k_orient[9] = { "", "normal", "mirrored", "turned 180",
                                                     "flipped", "transposed", "turned right",
                                                     "transversed", "turned left" };
            if (x->orientation > 1)
                snprintf(orient, sizeof(orient), "%s", k_orient[x->orientation]);
            const Line lines[] = {
                { "Camera", x->make }, { "Model", x->model }, { "Lens", x->lens },
                { "Taken", date }, { "Exposure", exp }, { "Aperture", fnum }, { "ISO", iso },
                { "Focal length", focal }, { "Exposure bias", bias }, { "Flash", flash },
                { "Orientation", orient }, { "GPS", gps }, { "Software", x->software },
                { "Artist", x->artist }, { "Copyright", x->copyright },
                { "Description", x->description }, { 0, 0 }
            };
            for (int k = 0; lines[k].name && n < (int)sizeof(t) - 1; k++)
                if (lines[k].value[0])
                    n += snprintf(t + n, sizeof(t) - (size_t)n, "%s: %s\n", lines[k].name,
                                  lines[k].value);
        }
    }
    XmTextSetString(info_, t);
}

void App::show_status()
{
    char b[300];
    int files = 0;
    uint64_t bytes = 0;
    for (int i = 0; i < list_->count(); i++) {
        Row* r = list_->row(i);
        if (!r->dir) {
            files++;
            bytes += r->st.size;
        }
    }
    char sz[40];
    format_size(bytes, sz, sizeof(sz));
    int marked = list_->marked_count();
    if (marked)
        snprintf(b, sizeof(b), "Total %d files (%s), %d marked", files, sz, marked);
    else
        snprintf(b, sizeof(b), "Total %d files (%s)", files, sz);
    if (!viewer_->active())     /* else the viewer's own line (viewer_status) */
        set_label(status_[0], b);
    Row* r = list_->row(list_->cursor());
    if (r && !r->up) {
        char when[64] = "";
        time_t tt = (time_t)r->st.mtime;
        struct tm* tm = localtime(&tt);
        if (tm)
            strftime(when, sizeof(when), "%Y-%m-%d %H:%M", tm);
        if (r->dir)
            snprintf(b, sizeof(b), "%s", when);
        else {
            format_size(r->st.size, sz, sizeof(sz));
            snprintf(b, sizeof(b), "%s, %s", sz, when);
        }
        set_label(status_[1], b);
        set_label(status_[2], r->name.c_str());
        if (r->probed && r->info.width) {
            char im[60];
            format_image(r->info, im, sizeof(im));
            snprintf(b, sizeof(b), "%s %s", im, ti::format_name(r->info.format));
            set_label(status_[3], b);
        } else {
            set_label(status_[3], " ");
        }
    } else {
        set_label(status_[1], " ");
        set_label(status_[2], " ");
        set_label(status_[3], " ");
    }
}

/* ------------------------------------------------------------------ */
/* The list                                                            */

void App::list_cursor(FileList*, int)
{
    show_preview();
    show_info();
    show_status();
    schedule_wants();
}

void App::list_activate(FileList*, int i)
{
    Row* r = list_->row(i);
    if (!r)
        return;
    if (r->up) {
        command(CMD_UP);
        return;
    }
    if (r->dir) {
        go(child_path(dir_.c_str(), r->name.c_str(), r->archive).c_str());
        return;
    }
    if (r->image)
        view(i, false);
}

void App::list_back(FileList*)
{
    command(CMD_UP);
}

void App::list_visible(FileList*, int first, int last)
{
    vis_first_ = first;
    vis_last_ = last;
    schedule_wants();
}

void App::view_resized(ImageView*)
{
    show_preview();
    schedule_wants();
}

void App::location_entered()
{
    char* t = XmTextFieldGetString(location_);
    ttr::Str p(t ? t : "");
    XtFree(t);
    if (p.empty())
        return;
    const char* s = p.c_str();
    if (s[0] == '~') {
        const char* home = getenv("HOME");
        char b[4200];
        snprintf(b, sizeof(b), "%s%s", home ? home : "", s + 1);
        p = b;
    } else if (s[0] != '/') {
        p = child_path(dir_.c_str(), s, false);
    }
    go(p.c_str());
    XmProcessTraversal(list_->canvas(), XmTRAVERSE_CURRENT);
}

void App::command(Command c)
{
    /* The browser's moves mean nothing while the viewer is up; Alt+Right
     * (Forward's key) fits the image's width there, as in ACDSee. */
    if (viewer_->active() && c == CMD_FORWARD) {
        viewer_->action(Viewer::V_FIT_WIDTH);
        return;
    }
    if (viewer_->active() && (c == CMD_BACK || c == CMD_UP ||
                              c == CMD_HOME || c == CMD_LOCATION))
        return;
    switch (c) {
    case CMD_BACK:
    case CMD_FORWARD: {
        ttr::Vector<Place*>& from = c == CMD_BACK ? back_ : forward_;
        ttr::Vector<Place*>& to = c == CMD_BACK ? forward_ : back_;
        if (!from.empty()) {
            to.push_back(here());
            Place* p = from.back();
            from.remove_at(from.size() - 1);
            go(p->dir.c_str(), p->name.c_str(), false);
            delete p;
        }
        break;
    }
    case CMD_UP: {
        ttr::Str parent, name;
        if (parent_of(dir_.c_str(), &parent, &name))
            go(parent.c_str(), name.c_str());
        break;
    }
    case CMD_HOME: {
        const char* home = getenv("HOME");
        go(home && *home ? home : "/");
        break;
    }
    case CMD_REFRESH:
        if (!dir_.empty()) {
            Row* r = list_->row(list_->cursor());
            ttr::Str keep(r ? r->name.c_str() : "");
            for (int i = cache_.size() - 1; i >= 0; i--) {
                delete cache_[i]->r;
                delete cache_[i];
            }
            cache_.clear();
            cache_bytes_ = 0;
            if (preview_)
                preview_->show(0);
            go(dir_.c_str(), keep.c_str(), false);
        }
        break;
    case CMD_LOCATION:
        XmProcessTraversal(location_, XmTRAVERSE_CURRENT);
        XmTextFieldSetSelection(location_, 0, XmTextFieldGetLastPosition(location_),
                                CurrentTime);
        break;
    case CMD_HIDDEN:
        show_hidden_ = !show_hidden_;
        XmToggleButtonSetState(hidden_w_, show_hidden_, False);
        tree_->set_show_hidden(show_hidden_);
        save_settings();
        command(CMD_REFRESH);
        break;
    case CMD_TOOLBAR:
        show_toolbar(!XtIsManaged(toolarea_));
        save_settings();
        break;
    case CMD_STATUSBAR:
        show_statusbar(!XtIsManaged(statusbar_));
        save_settings();
        break;
    case CMD_MARK_IMAGES:
        for (int i = 0; i < list_->count(); i++)
            if (list_->row(i)->image)
                list_->row(i)->marked = true;
        list_->row_changed(list_->cursor());
        list_->rows_changed(0);
        show_status();
        break;
    case CMD_WALL_FILL:
    case CMD_WALL_TILE:
        cmd_wallpaper(c == CMD_WALL_TILE ? WALL_TILE : WALL_FILL);
        break;
    case CMD_WALL_RESTORE:
        cmd_wall_restore();
        break;
    case CMD_SORT_NAME: case CMD_SORT_SIZE: case CMD_SORT_IMAGE: case CMD_SORT_TYPE:
    case CMD_SORT_TIME: {
        SortKey k = (SortKey)(c - CMD_SORT_NAME);
        list_->sort_by(k, k == list_->sort_key() ? !list_->sort_reverse() : false);
        save_settings();
        break;
    }
    case CMD_PANE_FOLDERS:
        set_pane(pane_folders_, !docks_->open(pane_folders_));
        break;
    case CMD_PANE_PREVIEW:
        set_pane(pane_preview_, !docks_->open(pane_preview_));
        break;
    case CMD_PANE_INFO:
        set_pane(pane_info_, !docks_->open(pane_info_));
        break;
    case CMD_DETAILS:
    case CMD_THUMBNAILS:
        list_->set_mode(c == CMD_THUMBNAILS ? VIEW_THUMBS : VIEW_DETAILS, list_->thumb_size());
        save_settings();
        update_tools();
        schedule_wants();
        break;
    case CMD_THUMB_64: case CMD_THUMB_96: case CMD_THUMB_128: case CMD_THUMB_192: {
        static const int sizes[] = { 64, 96, 128, 192 };
        list_->set_mode(VIEW_THUMBS, sizes[c - CMD_THUMB_64]);
        save_settings();
        update_tools();
        schedule_wants();
        break;
    }
    case CMD_MARK_ALL: case CMD_UNMARK_ALL:
        for (int i = 0; i < list_->count(); i++)
            if (!list_->row(i)->up && !list_->row(i)->dir)
                list_->row(i)->marked = c == CMD_MARK_ALL;
        list_->row_changed(list_->cursor());
        list_->rows_changed(0);
        show_status();
        break;
    case CMD_RENAME:
        cmd_rename();
        break;
    case CMD_DELETE:
    case CMD_DELETE_NOW:
        cmd_delete(c == CMD_DELETE_NOW);
        break;
    case CMD_CUT:
    case CMD_COPY:
        cmd_clip(c == CMD_CUT);
        break;
    case CMD_PASTE:
        cmd_paste();
        break;
    case CMD_COPY_TO:
    case CMD_MOVE_TO:
        cmd_to_folder(c == CMD_MOVE_TO);
        break;
    case CMD_NEW_FOLDER:
        cmd_new_folder();
        break;
    case CMD_VIEW:
    case CMD_FULLSCREEN: {
        int cur = list_->cursor();
        Row* r = list_->row(cur);
        if (r && r->image)
            view(cur, c == CMD_FULLSCREEN);
        else if (r && c == CMD_VIEW)
            list_activate(list_, cur);
        break;
    }
    case CMD_SETTINGS:
        if (!settings_)
            settings_ = new SettingsDialog(top_, this);
        settings_->show();
        break;
    case CMD_ABOUT: {
        Widget d = XmCreateInformationDialog(top_, (char*)"about", 0, 0);
        char about[600];
        const char* r = viewer_->renderer();
        snprintf(about, sizeof(about),
                 "ttrv, the To The Roots image viewer.\n\n"
                 "Browse with the arrows; Enter opens a folder,\n"
                 "Backspace goes up. Archives are folders.%s%.300s",
                 r ? "\n\nThe viewer draws with: " : "", r ? r : "");
        XmString m = XmStringGenerate((XtPointer)about, (char*)XmFONTLIST_DEFAULT_TAG,
                                      XmCHARSET_TEXT, 0);
        XmString title = XmStringGenerate((XtPointer) "About ttrv", (char*)XmFONTLIST_DEFAULT_TAG,
                                          XmCHARSET_TEXT, 0);
        XtVaSetValues(d, XmNmessageString, m, XmNdialogTitle, title, (char*)0);
        XmStringFree(m);
        XmStringFree(title);
        XtUnmanageChild(XtNameToWidget(d, "Cancel"));
        XtUnmanageChild(XtNameToWidget(d, "Help"));
        XtManageChild(d);
        break;
    }
    case CMD_EXIT:
        save_settings();
        exit(0);
    }
}

/* ------------------------------------------------------------------ */
/* The viewer                                                          */

void App::view(int row, bool fullscreen)
{
    if (!viewer_->active() && !fullscreen) {
        XtUnmanageChild(body_);
        XtManageChild(viewer_box_);
    }
    viewer_->open(row, fullscreen);
    update_tools();
}

bool App::list_key(FileList*, XKeyEvent* ev)
{
    KeySym ks = XLookupKeysym(ev, 0);
    if ((ks == XK_Return || ks == XK_KP_Enter) && (ev->state & Mod1Mask)) {
        Row* r = list_->row(list_->cursor());
        if (r && r->image)
            view(list_->cursor(), true);
        return true;
    }
    return file_key(ev);
}

int App::viewer_count()
{
    return list_->count();
}

const Row* App::viewer_row(int i)
{
    return list_->row(i);
}

ttr::Str App::viewer_path(int i)
{
    Row* r = list_->row(i);
    return r ? path_of(r) : ttr::Str("");
}

const Result* App::viewer_image(int i, int w, int h)
{
    Row* r = list_->row(i);
    if (!r)
        return 0;
    Cached* c = cached(path_of(r).c_str(), w, h);
    return c ? c->r : 0;
}

const Result* App::viewer_best(int i)
{
    Row* r = list_->row(i);
    if (!r)
        return 0;
    ttr::Str p = path_of(r);
    Cached* best = 0;
    for (int k = 0; k < cache_.size(); k++) {
        Cached* c = cache_[k];
        if (c->r->image.empty() || strcmp(c->path.c_str(), p.c_str()) != 0)
            continue;
        if (!best || c->r->image.w * c->r->image.h > best->r->image.w * best->r->image.h)
            best = c;
    }
    return best ? best->r : 0;
}

void App::viewer_changed()
{
    if (viewer_->index() >= 0 && viewer_->index() != list_->cursor())
        list_->set_cursor(viewer_->index());
    schedule_wants();
}

void App::viewer_windowed()
{
    if (!XtIsManaged(viewer_box_)) {
        XtUnmanageChild(body_);
        XtManageChild(viewer_box_);
    }
    update_tools();
}

void App::viewer_closed(int i)
{
    direct_ = false;
    if (XtIsManaged(viewer_box_)) {
        XtUnmanageChild(viewer_box_);
        XtManageChild(body_);
    }
    if (i >= 0)
        list_->set_cursor(i);
    update_tools();
    XmProcessTraversal(list_->canvas(), XmTRAVERSE_CURRENT);
    show_status();
    show_preview();
    schedule_wants();
}

bool App::viewer_escape()
{
    if (!direct_)
        return false;
    command(CMD_EXIT);
    return true;
}

void App::viewer_status(const char* text)
{
    set_label(status_[0], text);
}

bool App::viewer_key(XKeyEvent* ev)
{
    /* B: ACDSee's status bar on / off. */
    if (XLookupKeysym(ev, 0) == XK_b && !(ev->state & (ControlMask | Mod1Mask | ShiftMask))) {
        command(CMD_STATUSBAR);
        return true;
    }
    return file_key(ev);
}

/* ------------------------------------------------------------------ */
/* File operations (section 2.4)                                       */

/* F2, Del, Ctrl+X / C / V, Alt+C / M, Ctrl+Shift+N, from the list or
 * the viewer. */
bool App::file_key(XKeyEvent* ev)
{
    KeySym ks = XLookupKeysym(ev, 0);
    bool ctrl = (ev->state & ControlMask) != 0, shift = (ev->state & ShiftMask) != 0;
    bool alt = (ev->state & Mod1Mask) != 0;
    /* ACDSee's wallpaper keys, Alt+R rename, Alt+C / Alt+M copy or move
     * to a folder and Ctrl+W exit; here
     * rather than as accelerators so the full-screen viewer has them. */
    if (ks == XK_w && ctrl && alt) {
        command(CMD_WALL_FILL);
        return true;
    }
    if (ks == XK_w && ctrl && shift) {
        command(CMD_WALL_TILE);
        return true;
    }
    if (ks == XK_w && alt && !ctrl && !shift) {
        command(CMD_WALL_RESTORE);
        return true;
    }
    if (ks == XK_r && alt && !ctrl && !shift) {
        command(CMD_RENAME);
        return true;
    }
    if ((ks == XK_c || ks == XK_m) && alt && !ctrl && !shift) {
        command(ks == XK_m ? CMD_MOVE_TO : CMD_COPY_TO);
        return true;
    }
    if (ks == XK_w && ctrl && !alt && !shift) {
        command(CMD_EXIT);
        return true;
    }
    if (alt)
        return false;
    if (ks == XK_F2 && !ctrl) {
        command(CMD_RENAME);
        return true;
    }
    if ((ks == XK_Delete || ks == XK_KP_Delete) && !ctrl) {
        command(shift ? CMD_DELETE_NOW : CMD_DELETE);
        return true;
    }
    if (!ctrl)
        return false;
    switch (ks) {
    case XK_x: command(CMD_CUT); return true;
    case XK_c: command(CMD_COPY); return true;
    case XK_v: command(CMD_PASTE); return true;
    case XK_n:
        if (shift) {
            command(CMD_NEW_FOLDER);
            return true;
        }
        return false;
    default:
        return false;
    }
}

/* Ctrl+Alt+W, Ctrl+Shift+W: the image shown (or under the cursor) as
 * the desktop's wallpaper, remembered for Alt+W and ttrv -wallpaper. */
void App::cmd_wallpaper(int mode)
{
    ttr::Str path, name;
    if (viewer_->active()) {
        path = viewer_->current_path();
        const Row* r = list_->row(viewer_->index());
        name = r ? r->name : ttr::Str("");
    } else {
        Row* r = list_->row(list_->cursor());
        if (r && r->image) {
            path = path_of(r);
            name = r->name;
        }
    }
    if (path.empty()) {
        set_label(status_[0], "Not an image: no wallpaper set.");
        return;
    }
    set_label(status_[0], "Setting the wallpaper...");
    XmUpdateDisplay(top_);
    char err[300];
    if (!set_wallpaper(XtDisplay(top_), path.c_str(), mode, opt_.prefs.auto_rotate, err,
                       sizeof(err))) {
        char m[1200];
        snprintf(m, sizeof(m), "%.600s cannot be the wallpaper:\n%.300s", name.c_str(), err);
        ops_.error("Wallpaper", m);
        return;
    }
    Prefs& p = opt_.prefs;
    const char* mn = wall_mode_name(mode);
    if (strcmp(p.wall_path.c_str(), path.c_str()) != 0 || strcmp(p.wall_mode.c_str(), mn) != 0) {
        p.prev_wall_path = p.wall_path;
        p.prev_wall_mode = p.wall_mode;
    }
    p.wall_path = path;
    p.wall_mode = mn;
    save_settings();
    char m[700];
    snprintf(m, sizeof(m), "Wallpaper: %.600s", name.c_str());
    set_label(status_[0], m);
}

/* Alt+W: the wallpaper before (none: the server's own background);
 * again, back to this one. */
void App::cmd_wall_restore()
{
    Prefs& p = opt_.prefs;
    ttr::Str path = p.prev_wall_path, mode = p.prev_wall_mode;
    char err[300];
    if (path.empty()) {
        clear_wallpaper(XtDisplay(top_));
    } else if (!set_wallpaper(XtDisplay(top_), path.c_str(), wall_mode_of(mode.c_str()),
                              p.auto_rotate, err, sizeof(err))) {
        char m[1200];
        snprintf(m, sizeof(m), "%.600s cannot be the wallpaper:\n%.300s", path.c_str(), err);
        ops_.error("Wallpaper", m);
        return;
    }
    p.prev_wall_path = p.wall_path;
    p.prev_wall_mode = p.wall_mode;
    p.wall_path = path;
    p.wall_mode = mode;
    save_settings();
    set_label(status_[0], path.empty() ? "Wallpaper: none" : "Wallpaper: the previous one");
}

/* Inside an archive nothing changes: say so. */
bool App::read_only(const char* what)
{
    if (dir_.empty() || !listing_.empty())
        return true;
    if (tf::is_local_path(dir_.c_str()))
        return false;
    char m[200];
    snprintf(m, sizeof(m), "This folder is inside an archive: files here cannot be %s.", what);
    ops_.error("ttrv", m);
    return true;
}

/* The files an operation is for: the marked ones, else the one under the
 * cursor; in the viewer, the image shown. */
void App::selection(ttr::Vector<ttr::Str>* names, bool cursor_only)
{
    names->clear();
    if (!cursor_only && !viewer_->active())
        for (int i = 0; i < list_->count(); i++)
            if (list_->row(i)->marked && !list_->row(i)->up)
                names->push_back(list_->row(i)->name);
    if (names->empty()) {
        Row* r = list_->row(list_->cursor());
        if (r && !r->up)
            names->push_back(r->name);
    }
}

/* Where the cursor goes when these go: the next row after the cursor
 * that stays (an image, in the viewer), else the one before. */
ttr::Str App::neighbour(const ttr::Vector<ttr::Str>& going, bool images)
{
    int c = list_->cursor();
    for (int pass = 0; pass < 2; pass++)
        for (int i = pass ? c - 1 : c; pass ? i >= 0 : i < list_->count(); pass ? i-- : i++) {
            Row* r = list_->row(i);
            if (!r || r->up || (images && !r->image))
                continue;
            bool gone = false;
            for (int j = 0; j < going.size() && !gone; j++)
                gone = strcmp(going[j].c_str(), r->name.c_str()) == 0;
            if (!gone)
                return r->name;
        }
    return ttr::Str("");
}

/* A file renamed, moved or deleted: its decodes and thumbnails go, in
 * memory and on disk (the thumbnail spec says so). */
void App::forget(const char* path, bool dir)
{
    size_t pl = strlen(path);
    ttr::Vector<Cached*>* lists[2] = { &cache_, &thumbs_ };
    for (int l = 0; l < 2; l++) {
        ttr::Vector<Cached*>& v = *lists[l];
        for (int i = v.size() - 1; i >= 0; i--) {
            const char* p = v[i]->path.c_str();
            if (strncmp(p, path, pl) != 0 || (p[pl] != 0 && p[pl] != '/'))
                continue;
            if (viewer_->active() && strcmp(p, viewer_->current_path().c_str()) == 0)
                continue;   /* still on screen; the cache's budget takes it later */
            unsigned long b = (unsigned long)v[i]->r->image.w * v[i]->r->image.h * 4;
            if (l == 0)
                cache_bytes_ -= b < cache_bytes_ ? b : cache_bytes_;
            else
                thumb_bytes_ -= b < thumb_bytes_ ? b : thumb_bytes_;
            delete v[i]->r;
            delete v[i];
            v.remove_at(i);
        }
    }
    if (!dir) {
        static const int sizes[2] = { 128, 256 };
        for (int i = 0; i < 2; i++) {
            char t[4200];
            if (thumb_path(path, sizes[i], t, sizeof(t)))
                unlink(t);
        }
    }
    list_->forget_thumbs();
}

/* The folder read again after an operation, the cursor on 'keep'. Not
 * F5: the decodes of the files that stayed stay. */
void App::reload(const char* keep)
{
    if (preview_)
        preview_->show(0);
    go(dir_.c_str(), keep && *keep ? keep : 0, false);
}

void App::cmd_rename()
{
    ttr::Vector<ttr::Str> names;
    selection(&names, true);
    if (names.empty() || read_only("renamed"))
        return;
    ttr::Str old_path = child_path(dir_.c_str(), names[0].c_str(), false);
    Row* r = list_->row(list_->find(names[0].c_str()));
    bool dir = r && r->dir;
    char label[700];
    snprintf(label, sizeof(label), "New name for %.600s:", names[0].c_str());
    ttr::Str name(names[0]);
    if (!ops_.ask_name("Rename", label, &name) || name.empty() ||
        strcmp(name.c_str(), names[0].c_str()) == 0)
        return;
    if (strchr(name.c_str(), '/') || strcmp(name.c_str(), ".") == 0 ||
        strcmp(name.c_str(), "..") == 0) {
        ops_.error("Rename", "A name cannot contain a slash, or be \".\" or \"..\".");
        return;
    }
    ttr::Str new_path = child_path(dir_.c_str(), name.c_str(), false);
    tf::Fs* fs = tf::local_fs();
    tf::Stat st;
    int err = fs->stat(new_path.c_str(), &st, false) == 0 ? EEXIST
                                                          : fs->rename(old_path.c_str(),
                                                                       new_path.c_str());
    if (err) {
        char m[1400];
        snprintf(m, sizeof(m), "Cannot rename %.600s:\n%s", names[0].c_str(),
                 err == EEXIST ? "a file of that name is already here." : strerror(err));
        ops_.error("Rename", m);
        return;
    }
    forget(old_path.c_str(), dir);
    reload(name.c_str());
}

void App::cmd_delete(bool permanent)
{
#ifdef __sgi
    permanent = true;   /* the Dumpster is the desktop's own */
#endif
    ttr::Vector<ttr::Str> names;
    selection(&names, false);
    if (names.empty() || read_only("deleted"))
        return;
    char q[800];
    Row* one = names.size() == 1 ? list_->row(list_->find(names[0].c_str())) : 0;
    if (one && one->dir)
        snprintf(q, sizeof(q), permanent ? "Delete the folder %.600s and all in it for good?\nIt does not go to the Trash."
                                         : "Move the folder %.600s and all in it to the Trash?",
                 names[0].c_str());
    else if (names.size() == 1)
        snprintf(q, sizeof(q), permanent ? "Delete %.600s for good?\nIt does not go to the Trash."
                                         : "Move %.600s to the Trash?",
                 names[0].c_str());
    else
        snprintf(q, sizeof(q), permanent ? "Delete these %d files for good?\nThey do not go to the Trash."
                                         : "Move these %d files to the Trash?",
                 names.size());
    if (!ops_.confirm(permanent ? "Delete" : "Move to Trash", q, permanent ? "Delete" : "Move to Trash"))
        return;
    ttr::Str keep = neighbour(names, viewer_->active());
    ttr::Vector<ttr::Str> left;     /* what the trash would not take */
    int why = 0;
    for (int i = 0; i < names.size(); i++) {
        ttr::Str p = child_path(dir_.c_str(), names[i].c_str(), false);
        Row* r = list_->row(list_->find(names[i].c_str()));
        int err = permanent ? -1 : tf::trash(p.c_str());
        if (err == 0)
            forget(p.c_str(), r && r->dir);
        else {
            left.push_back(names[i]);
            if (err > 0 && !why)
                why = err;
        }
    }
    if (!left.empty() && !permanent) {
        char m[1200];
        snprintf(m, sizeof(m), "%s%.600s cannot go to the Trash:\n%s.\n\nDelete %s for good?",
                 left.size() == 1 ? "" : "These files, starting with ",
                 left[0].c_str(),
                 why == EXDEV ? "its file system has no trash" : strerror(why),
                 left.size() == 1 ? "it" : "them");
        if (!ops_.confirm("Move to Trash", m, "Delete"))
            left.clear();
    }
    if (!left.empty()) {
        tf::Job job(tf::OP_DELETE, tf::local_fs(), 0);
        for (int i = 0; i < left.size(); i++)
            job.add(child_path(dir_.c_str(), left[i].c_str(), false).c_str());
        ops_.run(job, "Deleting");
        for (int i = 0; i < left.size(); i++) {
            Row* r = list_->row(list_->find(left[i].c_str()));
            forget(child_path(dir_.c_str(), left[i].c_str(), false).c_str(), r && r->dir);
        }
    }
    reload(keep.c_str());
}

void App::cmd_clip(bool cut)
{
    ttr::Vector<ttr::Str> names;
    selection(&names, false);
    if (names.empty() || (cut && read_only("moved")))
        return;
    clip_.clear();
    for (int i = 0; i < names.size(); i++)
        clip_.push_back(child_path(dir_.c_str(), names[i].c_str(), false));
    clip_move_ = cut;
    char m[700];
    if (names.size() == 1)
        snprintf(m, sizeof(m), "%.600s: %s", names[0].c_str(), cut ? "to move (Ctrl+V)" : "to copy (Ctrl+V)");
    else
        snprintf(m, sizeof(m), "%d files to %s (Ctrl+V)", names.size(), cut ? "move" : "copy");
    set_label(status_[0], m);
    update_tools();
}

void App::cmd_paste()
{
    if (clip_.empty() || read_only("added"))
        return;
    const char* here = dir_.c_str();
    size_t hl = strlen(here);
    tf::Job job(clip_move_ ? tf::OP_MOVE : tf::OP_COPY, tf::vfs(), tf::vfs());
    job.preserve_attrs = true;
    int queued = 0;
    ttr::Str first("");
    for (int i = 0; i < clip_.size(); i++) {
        const char* src = clip_[i].c_str();
        const char* slash = strrchr(src, '/');
        size_t sl = strlen(src);
        /* A folder into itself, or below itself. */
        if (strncmp(here, src, sl) == 0 && (here[sl] == 0 || here[sl] == '/')) {
            char m[1200];
            snprintf(m, sizeof(m), "%.600s cannot go into itself.", slash ? slash + 1 : src);
            ops_.error(clip_move_ ? "Move" : "Copy", m);
            return;
        }
        bool same = slash && (size_t)(slash - src) == (hl == 1 ? 0 : hl) &&
                    strncmp(src, here, (size_t)(slash - src)) == 0;
        if (same && clip_move_)
            continue;   /* already here */
        if (same) {
            /* A copy in its own folder: "a copy.jpg", "a copy 2.jpg". */
            const char* name = slash + 1;
            const char* dot = strrchr(name, '.');
            if (!dot || dot == name)
                dot = name + strlen(name);
            char n[1200];
            tf::Stat st;
            for (int k = 1; k < 1000; k++) {
                if (k == 1)
                    snprintf(n, sizeof(n), "%.*s copy%s", (int)(dot - name), name, dot);
                else
                    snprintf(n, sizeof(n), "%.*s copy %d%s", (int)(dot - name), name, k, dot);
                if (tf::local_fs()->stat(child_path(here, n, false).c_str(), &st, false) != 0)
                    break;
            }
            tf::Job one(tf::OP_COPY, tf::vfs(), tf::vfs());
            one.preserve_attrs = true;
            one.add(src);
            one.set_target(child_path(here, n, false).c_str(), false);
            if (!ops_.run(one, "Copying"))
                break;
            if (first.empty())
                first = n;
            continue;
        }
        job.add(src);
        if (first.empty())
            first = slash ? slash + 1 : src;
        queued++;
    }
    if (queued) {
        job.set_target(here, true);
        bool done = ops_.run(job, clip_move_ ? "Moving" : "Copying");
        if (clip_move_) {
            for (int i = 0; i < clip_.size(); i++)
                forget(clip_[i].c_str(), true);
            if (done)
                clip_.clear();
        }
    }
    reload(first.c_str());
}

/* The folder first among the recent ones (Copy / Move to Folder). */
void App::remember_folder(const char* path)
{
    for (int i = recent_.size() - 1; i >= 0; i--)
        if (strcmp(recent_[i].c_str(), path) == 0)
            recent_.remove_at(i);
    recent_.insert_front(ttr::Str(path));
    while (recent_.size() > k_recent_folders)
        recent_.remove_at(recent_.size() - 1);
}

/* Alt+C / Alt+M: the files to a folder chosen in a dialog, which lists
 * the recent ones (1 to 9 pick one), so sorting pictures into folders is
 * a key or two per picture. A move in the viewer shows the next image,
 * as a delete does. */
void App::cmd_to_folder(bool move)
{
    ttr::Vector<ttr::Str> names;
    selection(&names, false);
    if (names.empty() || (move && read_only("moved")))
        return;
    const char* title = move ? "Move to Folder" : "Copy to Folder";
    char head[800];
    if (names.size() == 1)
        snprintf(head, sizeof(head), "%s %.600s to:", move ? "Move" : "Copy", names[0].c_str());
    else
        snprintf(head, sizeof(head), "%s these %d files to:", move ? "Move" : "Copy", names.size());
    ttr::Str dest;
    bool chosen = ops_.pick_folder(title, head, move ? "Move" : "Copy", dir_.c_str(), &recent_,
                                   &dest);
    if (!chosen) {
        save_settings();    /* the list may have lost some */
        return;
    }
    const char* d = dest.c_str();
    tf::Fs* fs = tf::local_fs();
    tf::Stat st;
    if (fs->stat(d, &st, true) != 0) {
        char q[1300];
        snprintf(q, sizeof(q), "%.1200s does not exist. Make it?", d);
        if (!ops_.confirm(title, q, "Make It"))
            return;
        /* Each missing folder on the way, as mkdir -p. */
        char p[4200];
        snprintf(p, sizeof(p), "%s", d);
        int err = 0;
        for (char* s = p + 1; !err; s++) {
            if (*s != '/' && *s)
                continue;
            char was = *s;
            *s = 0;
            if (fs->stat(p, &st, true) != 0)
                err = fs->mkdir(p, 0777);
            *s = was;
            if (!was)
                break;
        }
        if (err) {
            char m[1400];
            snprintf(m, sizeof(m), "Cannot make %.1200s:\n%s", d, strerror(err));
            ops_.error(title, m);
            return;
        }
    } else if (st.type != tf::FT_DIR) {
        char m[1300];
        snprintf(m, sizeof(m), "%.1200s is not a folder.", d);
        ops_.error(title, m);
        return;
    }
    if (strcmp(d, dir_.c_str()) == 0) {
        ops_.error(title, move ? "The files are in that folder already."
                               : "That is this folder: Ctrl+C and Ctrl+V copy a file beside itself.");
        return;
    }
    size_t dl = strlen(d);
    for (int i = 0; i < names.size(); i++) {
        ttr::Str src = child_path(dir_.c_str(), names[i].c_str(), false);
        size_t sl = strlen(src.c_str());
        if (strncmp(d, src.c_str(), sl) == 0 && (dl == sl || d[sl] == '/')) {
            char m[1200];
            snprintf(m, sizeof(m), "%.600s cannot go into itself.", names[i].c_str());
            ops_.error(title, m);
            return;
        }
    }
    remember_folder(d);
    save_settings();
    tf::Job job(move ? tf::OP_MOVE : tf::OP_COPY, tf::vfs(), tf::vfs());
    job.preserve_attrs = true;
    for (int i = 0; i < names.size(); i++)
        job.add(child_path(dir_.c_str(), names[i].c_str(), false).c_str());
    job.set_target(d, true);
    ttr::Str keep = move ? neighbour(names, viewer_->active()) : ttr::Str("");
    bool done = ops_.run(job, move ? "Moving" : "Copying");
    if (move) {
        for (int i = 0; i < names.size(); i++) {
            Row* r = list_->row(list_->find(names[i].c_str()));
            forget(child_path(dir_.c_str(), names[i].c_str(), false).c_str(), r && r->dir);
        }
        reload(keep.c_str());
    }
    char m[1400];
    if (!done)
        snprintf(m, sizeof(m), "%s to %.1200s stopped.", move ? "Moving" : "Copying", d);
    else if (job.failures())
        snprintf(m, sizeof(m), "%s to %.1200s: %d not done.", move ? "Moved" : "Copied", d,
                 job.failures());
    else if (names.size() == 1)
        snprintf(m, sizeof(m), "%s %.300s to %.1000s.", move ? "Moved" : "Copied",
                 names[0].c_str(), d);
    else
        snprintf(m, sizeof(m), "%s %d files to %.1200s.", move ? "Moved" : "Copied",
                 names.size(), d);
    set_label(status_[0], m);
}

void App::cmd_new_folder()
{
    if (read_only("added"))
        return;
    ttr::Str name("New Folder");
    if (!ops_.ask_name("New Folder", "Name of the new folder:", &name) || name.empty())
        return;
    if (strchr(name.c_str(), '/') || strcmp(name.c_str(), ".") == 0 ||
        strcmp(name.c_str(), "..") == 0) {
        ops_.error("New Folder", "A name cannot contain a slash, or be \".\" or \"..\".");
        return;
    }
    int err = tf::local_fs()->mkdir(child_path(dir_.c_str(), name.c_str(), false).c_str(), 0777);
    if (err) {
        char m[1200];
        snprintf(m, sizeof(m), "Cannot make %.600s:\n%s", name.c_str(), strerror(err));
        ops_.error("New Folder", m);
        return;
    }
    reload(name.c_str());
}

/* Ctrl+Down / Ctrl+Up in the viewer: the parent is listed, and the next
 * folder in its order opened at its first image. */
void App::viewer_folder(int step)
{
    ttr::Str parent, name;
    if (!parent_of(dir_.c_str(), &parent, &name))
        return;
    step_parent_ = parent;
    step_from_ = name;
    step_dir_ = step;
    schedule_wants();
}

namespace {

int folder_cmp(const void* a, const void* b)
{
    return natural_compare(((const Entry* const*)a)[0]->name.c_str(),
                           ((const Entry* const*)b)[0]->name.c_str());
}

} /* namespace */

void App::folder_listed(const Result* r)
{
    ttr::Str parent(step_parent_);
    step_parent_ = "";
    if (r->err)
        return;
    int n = 0;
    const Entry** dirs = (const Entry**)malloc(sizeof(Entry*) * (size_t)(r->entries.size() + 1));
    if (!dirs)
        return;
    for (int i = 0; i < r->entries.size(); i++) {
        const Entry* e = r->entries[i];
        if (!show_hidden_ && e->name.c_str()[0] == '.')
            continue;
        if (e->st.type == tf::FT_DIR || e->archive)
            dirs[n++] = e;
    }
    qsort(dirs, (size_t)n, sizeof(Entry*), folder_cmp);
    int at = -1;
    for (int i = 0; i < n; i++)
        if (strcmp(dirs[i]->name.c_str(), step_from_.c_str()) == 0)
            at = i;
    int to = at + step_dir_;
    if (at >= 0 && to >= 0 && to < n) {
        view_first_ = true;
        go(child_path(parent.c_str(), dirs[to]->name.c_str(), dirs[to]->archive).c_str(), 0,
           false);
    } else {
        viewer_status(step_dir_ > 0 ? "This is the last folder." : "This is the first folder.");
    }
    free(dirs);
}

/* ------------------------------------------------------------------ */
/* Watching the folder                                                 */

/* What the folder was when it was read: a change after shows. Archives
 * are not watched. */
void App::listing_started(const char* path)
{
    pending_path_ = path;
    pending_time_ = (long)time(0);
    pending_ok_ = tf::is_local_path(path) && tf::local_fs()->stat(path, &pending_st_, true) == 0;
}

/* No inotify or FAM: ttrv runs where neither is (and IRIX's fam is often
 * off), so it polls. The folder's times say a file came, went or was
 * renamed; the files in view are looked at for a change in place (an
 * image saved again). A few dozen stat() calls every two seconds. */
bool App::folder_changed()
{
    if (watch_recheck_) {
        /* Read the second it changed: what came later that second does
         * not show in the times. */
        watch_recheck_ = false;
        return true;
    }
    tf::Fs* fs = tf::local_fs();
    tf::Stat st;
    if (fs->stat(dir_.c_str(), &st, true) != 0)
        return true;
    if (st.mtime != dir_st_.mtime || st.ctime != dir_st_.ctime || st.ino != dir_st_.ino)
        return true;
    int f, l;
    list_->visible(&f, &l);
    if (l >= list_->count())
        l = list_->count() - 1;
    for (int i = f < 0 ? 0 : f, n = 0; i <= l && n < 400; i++) {
        Row* r = list_->row(i);
        if (!r || r->dir)
            continue;
        n++;
        if (fs->stat(path_of(r).c_str(), &st, false) != 0)
            return true;
        if (st.mtime != r->st.mtime || st.size != r->st.size)
            return true;
    }
    return false;
}

void App::watch_timer()
{
    watch_timer_ = XtAppAddTimeOut(XtWidgetToApplicationContext(top_), k_watch_ms, watch_cb, 0);
    if (!opt_.prefs.watch_folder || dir_.empty() || !listing_.empty() || !dir_st_ok_ ||
        viewer_->active() || ops_.busy())
        return;
    if (folder_changed())
        refresh_quiet();
}

/* The folder read again as it is, without a sound: the cursor, marks
 * and scroll stay; a folder that went is left for the nearest one there
 * is. */
void App::refresh_quiet()
{
    ttr::Str dir(dir_);
    tf::Stat st;
    if (tf::local_fs()->stat(dir.c_str(), &st, true) != 0 || st.type != tf::FT_DIR) {
        ttr::Str p(dir), parent, name;
        while (parent_of(p.c_str(), &parent, &name)) {
            p = parent;
            if (tf::local_fs()->stat(p.c_str(), &st, true) == 0 && st.type == tf::FT_DIR)
                break;
        }
        dir_st_ok_ = false;
        go(p.c_str(), 0, false);
        return;
    }
    Row* r = list_->row(list_->cursor());
    listing_ = dir;
    select_ = r ? r->name.c_str() : "";
    quiet_ = true;
    listing_started(dir.c_str());
    update_wants();
}

/* ------------------------------------------------------------------ */
/* The toolbar and Tools > Settings                                    */

/* The status bar off: the body (or the viewer) down to the bottom. */
void App::show_statusbar(bool on)
{
    if (on) {
        XtManageChild(statusbar_);
        XtVaSetValues(body_, XmNbottomAttachment, XmATTACH_WIDGET, XmNbottomWidget, statusbar_,
                      (char*)0);
        XtVaSetValues(viewer_box_, XmNbottomAttachment, XmATTACH_WIDGET, XmNbottomWidget,
                      statusbar_, (char*)0);
    } else {
        XtVaSetValues(body_, XmNbottomAttachment, XmATTACH_FORM, (char*)0);
        XtVaSetValues(viewer_box_, XmNbottomAttachment, XmATTACH_FORM, (char*)0);
        XtUnmanageChild(statusbar_);
    }
    if (statusbar_w_)
        XmToggleButtonSetState(statusbar_w_, on, False);
}

void App::show_toolbar(bool on)
{
    if (on) {
        XtManageChild(toolarea_);
        XtVaSetValues(locbar_, XmNtopWidget, toolarea_, (char*)0);
    } else {
        XtUnmanageChild(toolarea_);
        XtVaSetValues(locbar_, XmNtopWidget, menubar_, (char*)0);
    }
    XmToggleButtonSetState(toolbar_w_, on, False);
}

/* The viewer's buttons while it is in the window, else the browser's;
 * what can be pressed now. */
void App::update_tools()
{
    if (!browse_bar_ || !list_)
        return;
    bool viewing = viewer_ && viewer_->active() && XtIsManaged(viewer_box_);
    if (viewing != (XtIsManaged(view_bar_->widget()) != False)) {
        XtUnmanageChild(viewing ? browse_bar_->widget() : view_bar_->widget());
        XtManageChild(viewing ? view_bar_->widget() : browse_bar_->widget());
    }
    ttr::Str parent, name;
    browse_bar_->set_sensitive(CMD_BACK, !back_.empty());
    browse_bar_->set_sensitive(CMD_FORWARD, !forward_.empty());
    browse_bar_->set_sensitive(CMD_UP, parent_of(dir_.c_str(), &parent, &name));
    browse_bar_->set_sensitive(CMD_PASTE, !clip_.empty());
    browse_bar_->set_on(CMD_DETAILS, list_->mode() == VIEW_DETAILS);
    browse_bar_->set_on(CMD_THUMBNAILS, list_->mode() == VIEW_THUMBS);
}

void App::tool(int id)
{
    if (id >= TOOL_VIEWER) {
        viewer_->action((Viewer::Action)(id - TOOL_VIEWER));
        return;
    }
    command((Command)id);
    /* The keys stay with the list (the buttons take no focus, but a
     * command may have moved it). */
    if (!viewer_->active() && id != CMD_SETTINGS)
        XmProcessTraversal(list_->canvas(), XmTRAVERSE_CURRENT);
}

/* A button's tip in the status bar's first field while the pointer is on
 * it; what was there comes back, unless something else was written
 * meanwhile. */
void App::tool_hint(const char* text)
{
    Widget w = status_[0];
    if (text) {
        if (!hint_saved_)
            XtVaGetValues(w, XmNlabelString, &hint_saved_, (char*)0);
        set_label(w, text);
        hint_text_ = text;
        return;
    }
    if (!hint_saved_)
        return;
    XmString now = 0;
    XtVaGetValues(w, XmNlabelString, &now, (char*)0);
    XmString was = XmStringCreateLocalized((char*)hint_text_.c_str());
    if (now && XmStringCompare(now, was))
        XtVaSetValues(w, XmNlabelString, hint_saved_, (char*)0);
    XmStringFree(was);
    if (now)
        XmStringFree(now);
    XmStringFree(hint_saved_);
    hint_saved_ = 0;
}

const char* App::theme_name() const
{
    return !opt_.prefs.ui_theme.empty() ? opt_.prefs.ui_theme.c_str() : tx::ttr_theme();
}

/* A new UI theme on the widgets there are: Motif's in place, the list and
 * the toolbars drawn again. */
void App::recolor(const char* theme)
{
    th::Theme t;
    th::find_theme(theme && *theme ? theme : tx::ttr_theme(), &t);
    XrmDatabase db = XtDatabase(XtDisplay(top_));
    th::apply_theme(&db, t);
    /* Every widget: the page area of a dialog is a clip window, a kind of
     * drawing area. The list's and the images' own colours go back on
     * after. */
    th::recolor(top_, t, 0);
    /* The chosen dock tab: the background's select shade, as at start. */
    Pixel bg = 0, sel = 0;
    XtVaGetValues(form_, XmNbackground, &bg, (char*)0);
    XmGetColors(XtScreen(form_), DefaultColormapOfScreen(XtScreen(form_)), bg, 0, 0, 0, &sel);
    docks_->set_tab_fill(sel);
    list_->set_colors(list_colors());
    browse_bar_->recolor();
    view_bar_->recolor();
    if (preview_) {
        XtVaGetValues(XtParent(preview_->widget()), XmNbackground, &bg, (char*)0);
        preview_->set_background(tx::pixel_rgb(XtDisplay(top_), XtScreen(top_), bg));
    }
}

Prefs App::prefs() const
{
    Prefs p = opt_.prefs;
    p.thumbnails = list_->mode() == VIEW_THUMBS;
    p.thumb_size = list_->thumb_size();
    p.sort_key = (int)list_->sort_key();
    p.sort_reverse = list_->sort_reverse();
    p.show_hidden = show_hidden_;
    p.fill = viewer_->fill();
    p.status_bar = statusbar_ && XtIsManaged(statusbar_);
    p.toolbar = XtIsManaged(toolarea_) != False;
    return p;
}

void App::set_prefs(const Prefs& n)
{
    Prefs o = prefs();
    opt_.prefs = n;
    if (n.sort_key != o.sort_key || n.sort_reverse != o.sort_reverse)
        list_->sort_by((SortKey)(n.sort_key >= 0 && n.sort_key < SORT_COUNT ? n.sort_key : 0),
                       n.sort_reverse);
    if (n.thumbnails != o.thumbnails || n.thumb_size != o.thumb_size)
        list_->set_mode(n.thumbnails ? VIEW_THUMBS : VIEW_DETAILS, n.thumb_size);
    if (n.toolbar != o.toolbar)
        show_toolbar(n.toolbar);
    if (strcmp(n.list_font.c_str(), o.list_font.c_str()) != 0)
        list_->set_font(n.list_font.c_str());
    if (n.viewer_bg != o.viewer_bg)
        viewer_->set_background(n.viewer_bg);
    if (n.enlarge != o.enlarge)
        viewer_->set_enlarge(n.enlarge);
    if (n.fill != o.fill)
        viewer_->set_fill(n.fill);
    viewer_->set_slide_seconds(n.slide_seconds);
    viewer_->set_flash(n.show_name);
    if (n.cache_mb != o.cache_mb)
        cache_mb_ = n.cache_mb > 0 ? n.cache_mb : automatic_cache_mb();
    if (strcmp(n.ui_theme.c_str(), o.ui_theme.c_str()) != 0)
        recolor(n.ui_theme.c_str());
    bool refresh = false;
    if (n.auto_rotate != o.auto_rotate) {
        /* The decodes there are were turned (or not): read again. */
        loader_.set_auto_rotate(n.auto_rotate);
        refresh = true;
    }
    if (n.show_hidden != o.show_hidden) {
        show_hidden_ = n.show_hidden;
        XmToggleButtonSetState(hidden_w_, show_hidden_, False);
        tree_->set_show_hidden(show_hidden_);
        refresh = true;
    }
    save_settings();
    update_tools();
    if (refresh)
        command(CMD_REFRESH);
    else
        schedule_wants();
}

void App::save_settings()
{
    ttr::SettingsFile f;
    ttr::Str path = settings_path();
    static const char* const header[] = {
        "# ttrv's settings: X resource names (TTRv*name) and values.", 0
    };
    f.set_header(header);
    f.load(path.c_str());
    char v[32];
    f.set("layout", layout_.c_str());
    sprintf(v, "%d", (int)list_->sort_key());
    f.set("sortKey", v);
    f.set("sortReverse", list_->sort_reverse() ? "true" : "false");
    f.set("showHidden", show_hidden_ ? "true" : "false");
    f.set("viewMode", list_->mode() == VIEW_THUMBS ? "thumbnails" : "details");
    sprintf(v, "%d", list_->thumb_size());
    f.set("thumbnailSize", v);
    f.set("toolbar", XtIsManaged(toolarea_) ? "true" : "false");
    if (!dir_.empty())
        f.set("lastFolder", dir_.c_str());
    /* The size to start with when not maximized: not while it is (or
     * fills the screen as it does under 4Dwm). */
    if (XtIsRealized(top_) && !tx::is_maximized(top_)) {
        Dimension w = 0, h = 0;
        XtVaGetValues(top_, XmNwidth, &w, XmNheight, &h, (char*)0);
        Screen* scr = XtScreen(top_);
        if (w >= 200 && h >= 150 && (w < WidthOfScreen(scr) - 12 || h < HeightOfScreen(scr) - 36)) {
            char sz[40];
            sprintf(sz, "%dx%d", (int)w, (int)h);
            f.set("windowSize", sz);
        }
    }
    /* The rest of Tools > Settings: removed where they are the default,
     * so X resources apply again. */
    const Prefs& p = opt_.prefs;
    Prefs d;
    put(&f, "startFolder", p.start_folder.c_str(), d.start_folder.c_str());
    put(&f, "listFont", p.list_font.c_str(), d.list_font.c_str());
    sprintf(v, "#%06lx", p.viewer_bg & 0xffffff);
    put(&f, "viewerBackground", v, "#000000");
    put(&f, "enlargeSmall", p.enlarge ? "true" : "false", "false");
    put(&f, "fillWindow", viewer_->fill() ? "true" : "false", "false");
    put(&f, "showName", p.show_name ? "true" : "false", "true");
    sprintf(v, "%d", p.slide_seconds);
    put(&f, "slideShowSeconds", v, "5");
    put(&f, "statusBar", statusbar_ && XtIsManaged(statusbar_) ? "true" : "false", "true");
    put(&f, "wallpaper", p.wall_path.c_str(), "");
    put(&f, "wallpaperMode", p.wall_mode.c_str(), "fill");
    put(&f, "previousWallpaper", p.prev_wall_path.c_str(), "");
    put(&f, "previousWallpaperMode", p.prev_wall_mode.c_str(), "fill");
    put(&f, "startMaximized", p.start_maximized ? "true" : "false", "true");
    put(&f, "watchFolder", p.watch_folder ? "true" : "false", "true");
    put(&f, "autoRotate", p.auto_rotate ? "true" : "false", "true");
    put(&f, "renderer", p.renderer.c_str(), d.renderer.c_str());
    sprintf(v, "%d", p.cache_mb);
    put(&f, "cacheMegabytes", v, "0");
    sprintf(v, "%d", p.texture_mb);
    put(&f, "textureMegabytes", v, "0");
    put(&f, "uiScale", p.ui_scale.c_str(), d.ui_scale.c_str());
    put(&f, "uiTheme", p.ui_theme.c_str(), d.ui_theme.c_str());
    for (int i = 1; i <= k_recent_folders; i++) {
        char k[32];
        sprintf(k, "recentFolder%d", i);
        if (i <= recent_.size())
            f.set(k, recent_[i - 1].c_str());
        else
            f.remove(k);
    }
    f.save(path.c_str());
}

} /* namespace ttrv */
