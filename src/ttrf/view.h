/*
 * ttrf's picture (ttrf/DESIGN.md section 4): the fields, the pieces
 * beside them, the numbers, the effects, and the screens drawn in the
 * game's own pixels (the title menu, pause, game over, name entry, the
 * high score tables), so the game plays the same in a window and full
 * screen. It draws through a Painter and keeps the effects' state; what
 * to draw comes from the App in a Scene.
 */
#ifndef TTRF_VIEW_H
#define TTRF_VIEW_H

#include "game.h"
#include "paint.h"
#include "prefs.h"

namespace ttrf {

enum GameScreen {
    SC_TITLE,           /* the menu */
    SC_PLAY,
    SC_COUNTDOWN,       /* play, with 3 2 1 over it */
    SC_PAUSED,
    SC_OVER,            /* the game ended: a summary and a menu */
    SC_NAME,            /* a high score's name being typed */
    SC_SCORES           /* the high score tables */
};

struct Scene {
    int screen;
    int players;                /* 1 or 2 */
    const Game* game[2];
    int wins[2];
    /* A menu (title, pause, game over): items, the one chosen. */
    const char* const* items;
    int item_count;
    int selected;
    /* Title or result lines over the field(s). */
    const char* heading;
    const char* lines[4];
    int countdown;              /* SC_COUNTDOWN: 3, 2, 1, 0 for "go" */
    const char* name;           /* SC_NAME: what has been typed */
    const Scores* scores;
    int new_mode, new_rank;     /* the score just made, to light up */
    const char* hint;           /* the line along the bottom */
    Scene();
};

class View {
public:
    View();

    void set_prefs(const Prefs* p) { prefs_ = p; }
    /* A new game for player i: its effects go. */
    void reset(int player);
    void event(int player, const Event& e, const Game& g, int64_t now);
    /* Something moves without the game changing: draw again. */
    bool animating(int64_t now) const;

    /* Draws what changed since the last call: everything on a GL
     * painter, the parts whose contents changed on X (where every
     * pixel sent costs). False when nothing was drawn. */
    bool draw(Painter& p, int w, int h, const Scene& s, int64_t now);
    /* The next draw draws everything (after an expose). */
    void invalidate();

    static unsigned piece_color(int style, int kind);

private:
    struct Layout {
        int s;                  /* cell size */
        int fx, fy;             /* the field's top left (first visible row) */
        int hold_x, next_x;     /* the columns beside it */
    };
    struct Particle {
        float x, y, vx, vy;
        int64_t born;
        int life;
        unsigned rgb;
        float size;
    };
    struct Popup {
        char text[3][32];
        int64_t born;
        int life;
        bool big;
    };
    struct Fx {
        int64_t flash_at;
        int flash_rows[4];
        int flash_n;
        int64_t shake_at;
        int shake_dx, shake_dy;
        int64_t lock_at;
        int lock_cells[4][2];
        int64_t trail_at;
        int trail_cells[4][2];
        int trail_from;
        int trail_kind;
        Popup popups[3];
        int popup_n;
        int64_t garbage_at;
    };
    enum { PARTICLES = 600 };
    /* The parts of a player's side, drawn and compared on their own. */
    enum { Z_HOLD = 1, Z_NEXT = 2, Z_LABELS = 4, Z_STATS = 8, Z_POPUPS = 16, Z_FIELD = 32,
           Z_ALL = 63, Z_COUNT = 5 };

    void layout(int w, int h, int players, int i, Layout* out) const;
    void draw_background(Painter& p, int w, int h, int64_t now);
    void draw_side(Painter& p, const Layout& l, const Game& g, int player, int64_t now,
                   int players, int wins, unsigned mask);
    void draw_field(Painter& p, const Layout& l0, const Game& g, int player, int64_t now);
    void draw_overlays(Painter& p, int w, int h, const Scene& s, int64_t now);
    void stats_strings(const Game& g, int wins, const char** lab, char v[4][32]) const;
    void zone_rect(const Layout& l, unsigned zone, int* x, int* y, int* w, int* h) const;
    unsigned zone_sig(const Game& g, int player, unsigned zone, int wins, int64_t now) const;
    unsigned scene_key(const Painter& p, int w, int h, const Scene& s, int64_t now) const;
    void draw_field_frame(Painter& p, const Layout& l);
    void draw_cell(Painter& p, int x, int y, int s, int kind, int alpha, bool ghost);
    void draw_piece_at(Painter& p, int kind, int cx, int cy, int s, int shape);
    void draw_neon_cells(Painter& p, const Layout& l, const Game& g, int dx, int dy);
    void draw_stats(Painter& p, const Layout& l, const Game& g, int players, int wins);
    void draw_popups(Painter& p, const Layout& l, int player, int64_t now, bool big);
    void draw_particles(Painter& p, int64_t now);
    void draw_menu(Painter& p, int w, int h, const Scene& s, int top);
    void draw_title(Painter& p, int w, int h, const Scene& s, int64_t now);
    void draw_scores(Painter& p, int w, int h, const Scene& s);
    void draw_overlay_box(Painter& p, int x, int y, int w, int h);
    void popup(int player, const char* a, const char* b, const char* c, bool big, int64_t now);
    void burst(int player, const Event& e, int64_t now);

    unsigned bg() const;
    unsigned field_bg() const;
    unsigned text_color() const;
    unsigned dim_text() const;
    unsigned accent() const;
    int style() const;

    const Prefs* prefs_;
    Fx fx_[2];
    Layout last_[2];
    bool have_layout_[2];
    Particle parts_[PARTICLES];
    int part_n_;
    unsigned rng_;
    unsigned full_key_;         /* scene_key of the last full draw */
    unsigned zone_sig_[2][Z_COUNT];
    bool sparks_;               /* particles: only where they cost nothing */
};

} /* namespace ttrf */

#endif
