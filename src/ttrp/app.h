/*
 * ttrp's window (ttrp/DESIGN.md sections 1 and 2): the pictures open,
 * each with its scratch page; the canvas and the painted UI over it
 * (menus, toolbox, status line); the keys; full screen and the UI toggle; opening and saving.
 */
#ifndef TTRP_APP_H
#define TTRP_APP_H

#include "brush.h"
#include "canvas.h"
#include "paint.h"
#include "picture.h"
#include "tools.h"
#include "ui.h"
#include "xcolors.h"

#include "../core/str.h"
#include "../core/vector.h"

#include <Xm/Xm.h>

namespace ttrp {

struct Page {
    Picture pic;
    PageView view;
    Mask sel;               /* the selection (section 5), when has_sel */
    bool has_sel;
    Page() : has_sel(false) {}
};

/* A picture open, and its scratch page (section 1), which shares its
 * palette. */
struct Doc {
    Page main, scratch;
    bool has_scratch;
    int cur;                /* 0: the picture, 1: the scratch page */
    ttr::Str path;          /* "" until saved */
    long changes, saved;    /* steps made and undone; the count when saved */
    bool blank;             /* new and never painted: opening a file replaces it */
    Doc() : has_scratch(false), cur(0), changes(0), saved(0), blank(false) {}
    Page& page() { return cur ? scratch : main; }
    bool modified() const { return changes != saved; }
};

struct FxState;
class Effect;
struct FxValues;

struct Options {
    bool fullscreen;
    const char* visual;     /* ViewColors::init's choice */
    int new_w, new_h;
    bool new_rgb;
    const char* font_dir;   /* the BDF fonts the text tool lists */
    const char* effects_dir; /* the external effects that come with ttrp */
    bool toolbox_left;      /* the toolbox on the left (righties) or the right */
    int scheme;             /* the UI's colour scheme (ui.h) */
    int ui_pixel;           /* window pixels a UI pixel (0: by the screen's height) */
    Options()
        : fullscreen(true), visual("auto"), new_w(320), new_h(200), new_rgb(false), font_dir(0), effects_dir(0),
          toolbox_left(true), scheme(SCHEME_STONE), ui_pixel(0)
    {
    }
};

/* Select > All, None, Invert, From Layer. */
enum SelectOp {
    SO_ALL,
    SO_NONE,
    SO_INVERT,
    SO_LAYER
};

/* Shared by app.cpp and app_edit.cpp. */
XmString xms(const char* s);
const char* base_name(const char* path);
bool read_file(const char* path, unsigned char** data, size_t* len, char* err, size_t errlen);
bool write_file(const char* path, const unsigned char* data, size_t len, char* err,
                size_t errlen);
/* A PNG file's tEXt value for key, into out (false: none). */
bool png_text(const unsigned char* d, size_t n, const char* key, char* out, size_t outlen);

class App : public CanvasHost, public ToolsHost, public UiHost {
public:
    App(Widget top, ViewColors& vc, const Options& o);
    ~App();

    /* Before realizing: a picture from a file (false, with why, if it
     * cannot be read), or a new one. */
    bool open_file(const char* path, char* err, size_t errlen);
    /* clear: the picture starts clear, else in BG. */
    void new_picture(int w, int h, bool rgb, bool clear);
    /* After the shell is realized, before it is mapped. */
    void realized();

    /* Commands, from the keys, the menus and the toolbox. */
    void command(int c);

    /* CanvasHost */
    void canvas_input(XEvent* ev);
    void canvas_resized();
    /* ToolsHost */
    Picture* tools_picture();
    const PaintState& tools_state();
    void tools_damage(const Rect& r);
    void tools_changed();
    void tools_marquee(const Rect& r);
    void tools_picked(int x, int y, int button);
    void tools_cut(const Rect& r, bool right);
    void tools_timer(bool on);
    const Mask* tools_selection();
    void tools_select(Mask& m, int op);
    void tools_path(const int* xy, int n, bool closed);
    void tools_moved(int dx, int dy);
    void tools_move_done(unsigned step, int dx, int dy);
    /* UiHost */
    void ui_command(int cmd);
    bool ui_checked(int cmd);
    bool ui_enabled(int cmd);
    const char* ui_label(int cmd);
    void ui_damage(const Rect& wr);
    void ui_flush();
    void swatch_entry(int i, int button, bool double_click);
    void swatch_brush(int shape, int size);
    void swatch_swap();
    void swatch_clear(int button);
    void pal_preview(const Colors& c);
    void pal_commit(const Colors& before);
    void colour_preview(bool fg, const unsigned char* rgba);
    void pal_cycle();
    bool pal_cycling();
    void layer_select(int i);
    void layer_set(int i, int prop, int value, bool commit);
    void layer_move(int from, int to);
    void layer_rename(int i);
    void layer_button(int b);
    void layers_pane(bool on);
    void sheet_cell(int col, int row, int button);
    void sprite_pane(int pane, bool on);

    /* Callbacks (public for the C trampolines). */
    void timer_tick();
    void cycle_tick();
    void file_chosen(Widget dialog, const char* path);
    void question_answer(int answer);
    void new_dialog_ok();
    void indexed_dialog_ok();
    void grid_dialog_ok();
    void prompt_ok(const char* text);
    void map_event();
    /* The clipboard (app_edit.cpp). */
    Boolean convert_clip(Atom target, Atom* type, XtPointer* value, unsigned long* length,
                         int* format);
    void lost_clip();
    void got_targets(Atom type, XtPointer value, unsigned long length);
    void got_image(Atom type, XtPointer value, unsigned long length);
    void text_ok();
    void font_file(const char* path);
    /* Effects (app_effects.cpp). */
    void fx_dialog_changed();
    void fx_dialog_apply();
    void fx_dialog_done(int button);
    void fx_proc_input(int fd);
    void fx_proc_poll();
    void fx_edit_button(int b);
    void fx_edit_select(int i);
    bool fx_meter_step(double done);
    void fx_meter_stop();
    void fx_meter_draw();
    void fx_meter_tick();

private:
    App(const App&);
    App& operator=(const App&);

    void handle_input(XEvent* ev);
    void relayout(bool animate);
    void set_fullscreen(bool on);
    void key(XEvent* ev);
    bool key_command(KeySym ks, unsigned state, int* cmd) const;
    void show_doc(int i);
    void page_changed();
    void colors_changed();
    /* The page's palette to the view, cycled if cycling is on. */
    void view_colors();
    void set_cycling(bool on);
    /* Shows cycling's step now (force: even if no range moved). */
    void show_cycle(bool force);
    void update_brush();
    void update_title();
    void update_status();
    void update_menus();
    void message(const char* text);
    void error(const char* text);
    void set_colour(bool fg, int index);
    void set_colour_rgba(bool fg, const unsigned char* rgba);
    void set_clear(bool fg);
    void step_colour(bool fg, int d);
    Brush& editable_brush();
    void brush_changed();
    void set_tool(int t);
    void undo_redo(bool redo);
    void layer_op(int c);
    void layer_done(const char* what);
    void layer_to_picture();
    void swap_scratch();
    void copy_to_scratch();
    bool save(const char* path);
    bool save_own(const char* path);
    void ask_save(int then);
    void do_pending();
    void close_doc();
    void open_dialog(bool save);
    void new_dialog();
    /* Picture > To RGB, To Indexed (both pages, one palette). */
    void indexed_dialog();
    void change_mode(Mode m, const Colors& c, int dither, const char* what);
    void rotate_dialog();
    void prompt(int kind, const char* title, const char* label, const char* initial);
    void file_dialog(Widget* dlg, const char* name, const char* title, const char* pattern);
    void snap(int* x, int* y) const;
    void tool_point(int wx, int wy, int* px, int* py) const;
    void symmetry(int kind);
    /* app_edit.cpp: selections, the clipboard, text, brush files. */
    void selection_changed();
    void select_op(int c);
    bool settle();
    void cut_selection_brush();
    void erase_selection(const char* name);
    void copy(bool cut);
    void paste(bool as_new);
    bool brush_from_picture(Picture& from, const char* what);
    bool picture_from_data(const unsigned char* d, size_t n, Picture* out, char* err,
                           size_t errlen);
    void text_dialog();
    void scan_fonts();
    void brush_file(bool save, const char* path);
    void remap_brush();
    /* app_sprite.cpp: the grid, the sprite view, its cells and panes,
     * importing and exporting cells (section 6). */
    bool sprite_command(int c);
    const Grid* shown_grid() const;
    void set_sprite(bool on);
    /* The current cell to col, row (clamped to the sheet), the sprite
     * view showing it where it showed the last one. */
    void set_cell(int col, int row);
    /* A cell dx, dy away, or di on in reading order. */
    void step_cell(int dx, int dy, int di);
    void set_arrange(int a);
    /* The painting clip and wrap from the sprite view (PaintState). */
    void update_clip();
    void grid_dialog();
    /* A press at window x, y in view v that chooses a neighbour's cell
     * (Chosen arrangement): true if taken. */
    bool choose_slot(int wx, int wy, int v);
    void import_cells(const char* first);
    void export_cells(const char* path);
    /* app_effects.cpp: the Effects menu (section 10). Effects are named
     * by "which": a built-in's index, or an external one's. */
    void fx_init(const char* sys_dir);
    void fx_free();
    void fx_scan();
    void fx_build_menu();
    const MenuItem* fx_menu() const;
    const Effect* fx_effect(int which) const;
    FxValues* fx_values(int which);
    /* An external effect's program runs for the picture: the rest waits. */
    bool fx_busy() const;
    const char* fx_label(int c);
    bool fx_enabled(int c, bool* on);
    bool fx_command(int c);
    void fx_filter(const char* command);
    const char* fx_last_command() const;
    void fx_go(int which, const FxValues& v, bool preview);
    void fx_failed(const char* why, bool preview);
    void fx_applied(int which, const FxValues& v, bool preview, Picture& p, unsigned before,
                    const Rect& dirty);
    void fx_unpreview();
    void fx_dialog(int which);
    void fx_dialog_values(FxValues* v);
    void fx_start(int which, const FxValues& v, bool preview);
    void fx_stop();
    void fx_stop_preview_run();
    /* The progress dialog (Stop). */
    void fx_meter_begin(const char* title, bool external);
    void fx_meter_show();
    void fx_meter_text();
    void fx_meter_data();
    void fx_meter_end();
    void fx_edit();
    void fx_edit_fill(const char* select);

    Widget top_, form_;
    ViewColors& vc_;
    Options opt_;
    Canvas* canvas_;
    Ui* ui_view_;
    char undo_label_[80], redo_label_[80];
    Tools tools_;
    ttr::Vector<Doc*> docs_;
    int doc_;
    PaintState st_;
    Brush builtin_, cut_;
    int brush_shape_, brush_size_;
    bool use_cut_;
    int prev_tool_;             /* after Pick and Cut */
    bool full_, ui_;
    bool space_, panning_;
    int pan_x_, pan_y_;
    bool pan_mag_;              /* the drag began in the magnifier: it moves */
    int pan_cx_, pan_cy_;       /* the magnifier's centre when it began */
    int press_view_;
    Time last_press_;
    int last_px_, last_py_;
    bool snap_, grid_shown_;
    Grid grid_;
    int last_sym_;
    XtIntervalId timer_;
    Widget file_dialog_, save_dialog_, question_, new_dialog_, prompt_;
    int prompt_kind_;
    int rename_layer_;
    bool opacity_preview_;      /* the pane's opacity slider is being dragged */
    int opacity_before_;
    Widget brush_open_, brush_save_, font_dialog_;
    Widget text_dialog_, text_text_, text_fonts_;
    ttr::Vector<ttr::Str> fonts_;
    int font_;
    /* The clipboard: what this program put there, in its own pixels. */
    Brush clip_;
    Colors clip_colors_;
    bool own_clip_, paste_new_;
    Atom a_clipboard_, a_targets_, a_png_;
    Colors cut_colors_;         /* the palette the cut brush's pixels index */
    /* The last move put down: undoing it moves the selection back. */
    Picture* move_pic_;
    unsigned move_step_;
    int move_dx_, move_dy_;
    Widget new_w_, new_h_, new_rgb_, new_clear_;
    Widget grid_dialog_, grid_f_[6], import_dialog_, export_dialog_;
    bool sprite_after_grid_;    /* Sprite View asked for the grid first */
    Widget ix_dialog_, ix_quant_, ix_n_, ix_dither_[3];
    int pending_;               /* what to do after the question (or a save) */
    ttr::Str message_;
    bool mapped_;
    /* Colour cycling (Shift+Tab): when it began, its timer, and each
     * range's step last shown. */
    bool cycling_;
    double cycle_t0_;
    XtIntervalId cycle_timer_;
    int cycle_shown_[ti::k_max_ranges];
    FxState* fx_;
    UiMenu menus_[12];
    int nmenus_;
};

} /* namespace ttrp */

#endif
