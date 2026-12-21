/*
 * ttrv's window (ttrv/DESIGN.md section 1): the menu bar, the toolbar,
 * the location bar, the file list in the centre, the folder tree,
 * preview and information as dock panes around it, and ACDSee's status
 * bar. It turns what is on screen into the loader's wants and puts the
 * results where they belong.
 */
#ifndef TTRV_APP_H
#define TTRV_APP_H

#include "fileops.h"
#include "filelist.h"
#include "folders.h"
#include "imageview.h"
#include "loader.h"
#include "prefs.h"
#include "viewer.h"

#include "../../tx/dock.h"
#include "../../tx/toolbar.h"
#include "core/str.h"
#include "core/vector.h"

#include <Xm/Xm.h>

namespace ttrv {

struct Options {
    const char* start;          /* the folder (or a file in it) to open */
    const char* layout;         /* the docks; "" for the default */
    Prefs prefs;
    Options() : start(""), layout("") {}
};

enum Command {
    CMD_BACK,
    CMD_FORWARD,
    CMD_UP,
    CMD_HOME,
    CMD_REFRESH,
    CMD_LOCATION,
    CMD_HIDDEN,
    CMD_SORT_NAME,
    CMD_SORT_SIZE,
    CMD_SORT_IMAGE,
    CMD_SORT_TYPE,
    CMD_SORT_TIME,
    CMD_PANE_FOLDERS,
    CMD_PANE_PREVIEW,
    CMD_PANE_INFO,
    CMD_MARK_ALL,
    CMD_UNMARK_ALL,
    CMD_DETAILS,
    CMD_THUMBNAILS,
    CMD_THUMB_64,
    CMD_THUMB_96,
    CMD_THUMB_128,
    CMD_THUMB_192,
    CMD_RENAME,
    CMD_DELETE,
    CMD_DELETE_NOW,     /* Shift+Del: not to the trash */
    CMD_CUT,
    CMD_COPY,
    CMD_PASTE,
    CMD_COPY_TO,        /* Alt+C: copy to a folder chosen */
    CMD_MOVE_TO,        /* Alt+M: move ... */
    CMD_NEW_FOLDER,
    CMD_VIEW,           /* the file under the cursor in the viewer */
    CMD_FULLSCREEN,     /* ... full screen */
    CMD_TOOLBAR,
    CMD_SETTINGS,
    CMD_ABOUT,
    CMD_STATUSBAR,
    CMD_MARK_IMAGES,
    CMD_WALL_FILL,      /* the image as the desktop's wallpaper */
    CMD_WALL_TILE,
    CMD_WALL_RESTORE,   /* the one before */
    CMD_EXIT
};

class SettingsDialog;

ttr::Str settings_path();
/* The decoded images' budget, MB, when cacheMegabytes is 0. */
int automatic_cache_megabytes();

class App : public LoaderClient,
            public FileListHost,
            public FolderTreeHost,
            public ImageViewHost,
            public ViewerHost,
            public tx::PaneBuilder {
public:
    App(Widget top, const Options& o);
    ~App();

    void realized();
    void command(Command c);
    /* Show a folder; 'select' puts the cursor on that name. */
    void go(const char* path, const char* select = 0, bool remember = true);

    /* LoaderClient */
    void loaded(Result* r);
    /* FileListHost */
    void list_cursor(FileList* l, int row);
    void list_activate(FileList* l, int row);
    void list_back(FileList* l);
    void list_visible(FileList* l, int first, int last);
    /* FolderTreeHost */
    void tree_list(const char* path);
    void tree_chosen(const char* path);
    /* ImageViewHost */
    void view_resized(ImageView* v);
    bool list_key(FileList* l, XKeyEvent* ev);
    const ti::Image* list_thumb(FileList* l, int row);
    /* ViewerHost */
    int viewer_count();
    const Row* viewer_row(int i);
    ttr::Str viewer_path(int i);
    const Result* viewer_image(int i, int w, int h);
    const Result* viewer_best(int i);
    void viewer_changed();
    void viewer_closed(int i);
    void viewer_windowed();
    void viewer_folder(int step);
    void viewer_status(const char* text);
    bool viewer_key(XKeyEvent* ev);
    bool viewer_escape();
    /* tx::PaneBuilder */
    Widget build_pane(tx::Pane* p, Widget parent);
    void drop_pane(tx::Pane* p);
    void layout_changed();

    /* Tools > Settings: the settings in effect, and new ones to apply
     * and save. */
    Prefs prefs() const;
    void set_prefs(const Prefs& p);

    /* Callbacks (public for the C trampolines). */
    void tool(int id);
    void tool_hint(const char* text);
    void loader_ready();
    void location_entered();
    void wants_timer();
    void watch_timer();

private:
    App(const App&);
    App& operator=(const App&);

    /* A place in the history: the folder and the file the cursor was on. */
    struct Place {
        ttr::Str dir, name;
    };

    struct Cached {
        ttr::Str path;
        int w, h;
        Result* r;
        unsigned long used;
    };

    void build_menus();
    void build_toolbar();
    void show_toolbar(bool on);
    void show_statusbar(bool on);
    void cmd_wallpaper(int mode);
    void cmd_wall_restore();
    void update_tools();
    void recolor(const char* theme);
    const char* theme_name() const;
    void build_status();
    void fill_list(const Result* r);
    void update_wants();
    void schedule_wants();
    void show_preview();
    void show_info();
    void show_status();
    Cached* cached(const char* path, int w, int h);
    Cached* cached_any(const char* path);
    void cache_put(Result* r);
    void thumb_put(Result* r);
    Cached* thumb_of(const char* path, int size);
    ttr::Str path_of(const Row* r) const;
    void save_settings();
    ListColors list_colors();
    void set_pane(tx::Pane* p, bool on);
    Place* here() const;
    void take_exif(Row* row, const Result* r);
    void view(int row, bool fullscreen);
    void folder_listed(const Result* r);
    /* Watching the folder shown (section 2.5): read again, quietly, when
     * it or a file in view changed. */
    void listing_started(const char* path);
    bool folder_changed();
    void refresh_quiet();
    /* File operations (section 2.4). */
    bool file_key(XKeyEvent* ev);
    bool read_only(const char* what);
    void selection(ttr::Vector<ttr::Str>* names, bool cursor_only);
    ttr::Str neighbour(const ttr::Vector<ttr::Str>& going, bool images);
    void forget(const char* path, bool dir);
    void reload(const char* keep);
    void cmd_rename();
    void cmd_delete(bool permanent);
    void cmd_clip(bool cut);
    void cmd_paste();
    void cmd_to_folder(bool move);
    void remember_folder(const char* path);
    void cmd_new_folder();

    Widget top_, form_, menubar_, toolarea_, locbar_, location_, body_;
    tx::Toolbar* browse_bar_;       /* the browser's buttons */
    tx::Toolbar* view_bar_;         /* the viewer's, while it is in the window */
    Widget hidden_w_, toolbar_w_;   /* View > Hidden Files, View > Toolbar */
    Widget statusbar_w_;            /* View > Status Bar */
    Widget statusbar_;
    XmString hint_saved_;           /* the status text a tool tip covers */
    ttr::Str hint_text_;
    SettingsDialog* settings_;
    Widget status_[4];
    Widget info_;                   /* the information pane's text */
    tx::Docks* docks_;
    tx::Pane* pane_folders_;
    tx::Pane* pane_preview_;
    tx::Pane* pane_info_;
    FileList* list_;
    Widget viewer_box_;
    Viewer* viewer_;
    ttr::Str step_parent_, step_from_;  /* Ctrl+Up/Down: listing the parent */
    int step_dir_;
    bool view_first_;           /* view the first image of the folder listed */
    bool view_start_;           /* view the image ttrv was started with */
    bool direct_;               /* viewing it still: Escape quits */
    FolderTree* tree_;
    ImageView* preview_;
    Loader loader_;
    XtInputId input_;
    XtIntervalId wants_timer_;
    XtIntervalId watch_timer_;
    tf::Stat dir_st_, pending_st_;  /* the folder shown, and the one being read, at reading */
    ttr::Str pending_path_;
    bool dir_st_ok_, pending_ok_;
    long pending_time_;
    bool watch_recheck_;            /* it changed the second it was read: once more */
    bool quiet_;                    /* this listing is the watch's: keep marks, scroll */

    Options opt_;
    ttr::Str layout_;
    ttr::Str dir_;                  /* the folder shown */
    ttr::Str listing_;              /* the folder asked for, not here yet */
    ttr::Str select_;               /* the name to put the cursor on then */
    int list_err_;
    ttr::Vector<Place*> back_, forward_;
    ttr::Vector<ttr::Str*> tree_wants_;
    ttr::Vector<Cached*> cache_;
    ttr::Vector<Cached*> thumbs_;   /* their own budget: stepping never pushes them out */
    unsigned long thumb_bytes_;
    unsigned long cache_bytes_, use_clock_;
    int cache_mb_;                  /* the budget in effect: opt_'s, or automatic */
    bool show_hidden_;
    int vis_first_, vis_last_;
    Ops ops_;
    ttr::Vector<ttr::Str> clip_;    /* Ctrl+C / Ctrl+X: the files, whole paths */
    bool clip_move_;
    ttr::Vector<ttr::Str> recent_;  /* Copy / Move to Folder's, the last first */
};

} /* namespace ttrv */

#endif
