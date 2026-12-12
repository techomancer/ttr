/*
 * ttrc's application: the two panels, the command line, the function key
 * bar, menus and dialogs, and the shell, and the event loop that runs
 * them (ttrc/DESIGN.md sections 4 and 7). Commands are in commands.cpp.
 */
#ifndef TTRC_APP_H
#define TTRC_APP_H

#include "cmdline.h"
#include "config.h"
#include "panel.h"
#include "shell.h"
#include "theme.h"
#include "viewer.h"

#include "../../tf/ops.h"
#include "../../tu/input.h"
#include "../../tu/screen.h"
#include "../../tu/term.h"
#include "../../tu/widgets.h"
#include "core/vector.h"

namespace ttrc {

/* argv[0], to find the ttre next to this ttrc (an uninstalled build). */
void set_program_path(const char* argv0);
/* ttre: next to ttrc if there is one, else found in $PATH. */
ttr::Str ttre_path();

class App {
public:
    App(tu::Term& term, const tf::Path& left, const tf::Path& right, bool dirs_given);
    ~App();
    int run();
    const tf::Path& active_path() const { return panels_[active_]->path(); }

    /* For work that runs while a dialog is open (find file): called
     * between events; return true while there is more to do. */
    typedef bool (*IdleFn)(void* ctx);

private:
    enum Mode {
        MODE_PANELS,        /* ttrc on screen, the shell waits */
        MODE_SHELL,         /* the shell on screen (Ctrl-O) */
        MODE_COMMAND        /* a command from the command line runs */
    };
    enum Pending {
        PEND_NONE,
        PEND_SHOW,          /* show the shell once the cd is done */
        PEND_RUN            /* run pending_cmd once the cd is done */
    };

    /* Drawing */
    void draw();
    void update_title();
    void draw_menu_bar();
    void draw_key_bar();
    void draw_command_line();
    /* The command line's row: the last, or above the function key bar. */
    int command_row() { return screen_.rows() - (config_.key_bar ? 2 : 1); }
    void apply_look();

    /* Input */
    bool wait_input(int timeout_ms, bool* timed_out);
    void handle(const tu::Event& ev);
    bool handle_panel_key(const tu::Event& ev);
    void handle_mouse(const tu::Event& ev);
    void shell_input(const char* data, size_t n);
    void function_key(int n);
    /* F10 and friends: quit, after asking if so configured. */
    void request_quit();
    void suspend();
    void message(const char* fmt, const char* arg = 0);
    Panel* active() { return panels_[active_]; }
    Panel* other() { return panels_[1 - active_]; }

    /* The shell */
    void start_shell();
    void enter_pressed();
    void run(const char* command);
    bool needs_cd();
    void send_cd();
    void show_shell();
    void back_to_panels(bool finished);
    void follow_shell();
    void tick(int64_t now);
    void shell_output();
    void resize();

    /* Dialogs and commands (commands.cpp) */
    int modal(tu::Dialog& d, const tu::DialogStyle& st, IdleFn idle = 0, void* ctx = 0);
    int ask(const char* title, const char* text, const char* const* buttons, bool alarm);
    bool ask_search(SearchQuery* q);
    bool ask_text(const char* title, const char* label, ttr::Str* value, tu::StrList* history);
    void show_error(const char* text);
    bool run_job(tf::Job& job, const char* title);
    void open_menu(int which);
    void menu_command(int id);
    void cmd_copy(bool move);
    void cmd_mkdir();
    void cmd_delete();
    void cmd_select(char how);
    void cmd_chmod();
    void cmd_chown();
    void cmd_symlink();
    void cmd_hotlist();
    void cmd_other_dir();
    void insert_dir();
    void cmd_find();
    void cmd_compare();
    void cmd_user_menu();
    /* F3, F4: 'search' (Find file's text) is found once open; 0: the
     * panel's search_text(). */
    void cmd_view(const char* search = 0);
    /* ttrc's viewer on a file, until it closes. */
    void view_internal(const tf::Path& p, const char* search = "");
    void cmd_edit(const char* search = 0);
    void cmd_config();
    void cmd_appearance();
    void save_setup();
    bool open_file(const Entry& e);
    void run_tool(FullScreen* tool);
    /* The command F4 runs for a file: ttre or $EDITOR. */
    ttr::Str editor_command(const char* file, const char* search = "");
    void cmd_new_file();
    /* Opening a big archive: a progress dialog, Esc stops it. */
    static bool archive_progress_cb(void* ctx, const char* what, uint64_t done, uint64_t total);
    bool archive_progress(const char* what, uint64_t done, uint64_t total);
    /* The temporary copies F3/F4 make for external programs. */
    ttr::Str temp_dir() const;
    void remove_temp_dir();
    ttr::Str local_file(const Entry& e);
    ttr::Str expand(const char* command);
    ttr::Str quoted(const char* s);

    tu::Term& term_;
    tu::Screen screen_;
    tu::Input input_;
    Config config_;
    Theme theme_;
    Panel* panels_[2];
    int active_;
    bool quit_;
    CmdLine cmd_;
    char message_[512];
    bool quick_;
    char quick_text_[128];
    int panel_x_[2], panel_w_[2], panel_y_, panel_h_;
    int shrink_;                /* panel rows given to the shell's output */
    int64_t last_click_;
    int last_click_entry_;
    bool ctrl_x_;               /* Ctrl-X was pressed: a second key follows */
    tu::MenuBar menu_;

    Shell shell_;
    ShellView* view_;
    Mode mode_;
    Pending pending_;
    bool syncing_;
    int64_t sync_started_, cmd_started_;
    ttr::Str who_;              /* user@host for the window title */
    ttr::Str synced_path_;      /* the active panel's directory when the shell last followed it */
    ttr::Str pending_cmd_;
    ttr::Str queued_cmd_;       /* asked for before the shell was ready */
    ttr::Str prompt_;           /* the shell's prompt, when last idle */
    bool prompt_known_;
    ttr::Vector<ttr::Str> history_;
    int history_pos_;
    tu::StrList hist_target_, hist_mkdir_, hist_pattern_, hist_find_, hist_search_;
    FullScreen* tool_;          /* the viewer or editor on screen, or 0 */
    tu::Dialog* progress_;      /* "Opening archive", while one opens */
    tu::Label* progress_text_;
    tu::ProgressBar* progress_bar_;
    bool in_progress_;
};

} /* namespace ttrc */

#endif
