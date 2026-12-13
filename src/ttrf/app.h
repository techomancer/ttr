/*
 * ttrf's window (ttrf/DESIGN.md section 5): a Motif main window with a
 * menu bar over the game, a full screen shell with nothing but the
 * game, the clock that runs it, the keys, and the screens between games.
 */
#ifndef TTRF_APP_H
#define TTRF_APP_H

#include "game.h"
#include "paint.h"
#include "prefs.h"
#include "view.h"

#include <X11/Intrinsic.h>

namespace ttrf {

class SettingsDialog;

class App {
public:
    App(Widget top, const char* program, int renderer);
    ~App();

    void realized();
    void set_fullscreen(bool on);
    void command(int cmd);
    /* From the Settings dialog: prefs_ changed. */
    void prefs_changed(bool renderer_changed);
    Prefs& prefs() { return prefs_; }
    Widget shell() const { return top_; }

    enum {
        CMD_MARATHON = 1, CMD_SPRINT, CMD_VERSUS, CMD_PAUSE, CMD_SCORES, CMD_MENU, CMD_QUIT,
        CMD_FULLSCREEN, CMD_SETTINGS
    };

private:
    /* A drawing area and the painter that draws in it. */
    struct Canvas {
        Widget da;
        Window win;             /* the window drawn in */
        bool own_win;           /* a child window in the GL visual */
        Colormap cmap;
        Painter* painter;
        int w, h;
    };

    void make_menus(Widget form);
    bool ensure_painter(Canvas* c);
    void drop_painter(Canvas* c);
    Canvas* canvas() { return full_ ? &fs_ : &win_; }
    void make_fullscreen_shell();

    static void tick_cb(XtPointer data, XtIntervalId* id);
    static void event_cb(Widget w, XtPointer data, XEvent* ev, Boolean* go_on);
    void tick();
    void handle(Widget w, XEvent* ev);
    void key(XKeyEvent* ev, bool down);
    void game_key(KeySym ks, bool down);
    void menu_key(KeySym ks, XKeyEvent* ev);
    void draw();

    void start(int mode);
    void begin_play();
    void end_game();
    void pause(bool on);
    void to_title();
    void select(int item);
    void build_items();
    void enter_name_done();

    Widget top_, form_, bar_;
    Widget fs_shell_;
    Canvas win_, fs_;
    bool full_;
    int renderer_override_;     /* -1: the setting */
    XtAppContext ctx_;
    XtIntervalId timer_;

    Prefs prefs_;
    Scores scores_;
    View view_;
    Game games_[2];
    int players_;
    int mode_;
    int wins_[2];
    int screen_;
    int back_screen_;           /* where the high scores go back to */
    int selected_;
    int64_t last_;
    int64_t screen_at_;         /* when this screen began */
    int64_t countdown_at_;
    bool dirty_;
    unsigned versions_[2];
    char name_[NAME_MAX_LEN + 1];
    int new_rank_, new_mode_;
    Score pending_;
    char heading_[64];
    char lines_[4][64];
    char marathon_label_[40];
    const char* items_[8];
    int item_cmd_[8];
    int item_count_;
    KeyCode repeat_skip_;       /* the press after an auto-repeat release */
    SettingsDialog* settings_;
};

} /* namespace ttrf */

#endif
