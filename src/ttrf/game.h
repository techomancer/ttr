/*
 * ttrf's rules (ttrf/DESIGN.md section 2): one player's field, without
 * X or time of day, so that the tests can play it and two of them can
 * play each other.
 *
 * The field is 10 wide and 40 high, rows counted from the top; the
 * bottom 20 are the ones shown. Pieces come from a seven-bag, rotate by
 * the Super Rotation System (its wall kicks, plus a 180 turn with the
 * kicks most modern games give it), and lock after half a second on the
 * ground, a delay that moves and turns restart up to 15 times. Scores
 * are the usual ones: lines times the level, T-spins, back-to-back,
 * combos, perfect clears, one point a row for soft drops and two for
 * hard drops. In versus, clears send garbage to the other field.
 *
 * Time is milliseconds handed to step(); nothing here reads a clock.
 */
#ifndef TTRF_GAME_H
#define TTRF_GAME_H

#include "core/port.h"

namespace ttrf {

enum Kind { K_NONE = 0, K_I, K_O, K_T, K_S, K_Z, K_J, K_L, K_GARBAGE, K_COUNT };

enum {
    FIELD_W = 10,
    FIELD_H = 40,
    VISIBLE = 20,           /* rows FIELD_H - VISIBLE .. FIELD_H - 1 */
    FIRST_VISIBLE = FIELD_H - VISIBLE,
    NEXT_SHOWN = 5,
    QUEUE_MAX = 32,
    EVENTS_MAX = 32,
    LOCK_DELAY = 500,
    LOCK_RESETS = 15,
    SPRINT_LINES = 40,
    GARBAGE_CAP = 8         /* lines of garbage one lock lets in */
};

enum Action { A_LEFT, A_RIGHT, A_SOFT, A_HARD, A_CW, A_CCW, A_180, A_HOLD, A_COUNT };

enum Mode { M_MARATHON, M_SPRINT, M_VERSUS, M_MODES };

/* Soft drop factor that means "at once". */
enum { SDF_INSTANT = 41 };

struct Handling {
    int das;        /* ms a sideways key is held before it repeats */
    int arr;        /* ms between repeats; 0: straight to the wall */
    int sdf;        /* soft drop: gravity times this; SDF_INSTANT */
    Handling() : das(167), arr(33), sdf(20) {}
};

/* xorshift32: the same numbers on every machine. */
class Rng {
public:
    explicit Rng(uint32_t seed = 1) : s_(seed ? seed : 0x9e3779b9u) {}
    uint32_t next();
    int below(int n) { return (int)(next() % (uint32_t)n); }
private:
    uint32_t s_;
};

enum TSpin { TS_NONE, TS_MINI, TS_FULL };

/* What one lock did. */
struct Clear {
    int lines;
    int tspin;
    bool b2b;           /* this clear was back-to-back */
    int combo;          /* 0 for the first clear in a row, -1 none */
    bool perfect;
    int points;
    int attack;         /* garbage lines it is worth (before cancelling) */
};

enum EventType {
    EV_SPAWN,
    EV_LOCK,            /* cells: the piece's four */
    EV_CLEAR,           /* rows, row_kinds, clear */
    EV_HARD_DROP,       /* cells at the end, from: rows dropped */
    EV_HOLD,
    EV_GARBAGE,         /* count: lines that came in */
    EV_LEVEL,           /* count: the new level */
    EV_TOP_OUT,
    EV_FINISHED         /* sprint done */
};

struct Event {
    int type;
    int count;
    int kind;
    int cells[4][2];            /* x, y */
    int from;
    int rows[4];                /* cleared rows (before they went) */
    unsigned char row_kinds[4][FIELD_W];
    Clear clear;
};

class Game {
public:
    Game();

    void start(Mode mode, uint32_t seed, int level, const Handling& h);
    void set_handling(const Handling& h) { handling_ = h; }

    void press(Action a);
    void release(Action a);
    /* Every key up (focus went away). */
    void release_all();
    void step(int ms);

    /* versus: garbage from the other side, and what this one sends. */
    void receive(int lines);
    int take_attack();
    int incoming() const;

    bool poll(Event* ev);

    /* The field. */
    int cell(int x, int y) const { return field_[y][x]; }
    bool over() const { return over_; }
    bool finished() const { return finished_; }
    bool playing() const { return started_ && !over_ && !finished_; }

    /* The falling piece: its kind (K_NONE between pieces), its cells now
     * and where a hard drop would put them. */
    int piece() const { return piece_; }
    int rotation() const { return rot_; }
    void piece_cells(int out[4][2]) const;
    int ghost_drop() const;     /* rows it can still fall */
    int lock_progress() const;  /* 0..LOCK_DELAY on the ground, else 0 */

    int hold() const { return hold_; }
    bool hold_used() const { return hold_used_; }
    int next(int i) const;

    Mode mode() const { return mode_; }
    long score() const { return score_; }
    int lines() const { return lines_; }
    int level() const { return level_; }
    int64_t time_ms() const { return time_; }
    int pieces() const { return pieces_; }
    int combo() const { return combo_; }
    bool b2b() const { return b2b_; }
    int attack_sent() const { return sent_; }
    /* Changes whenever something shown changes. */
    unsigned version() const { return version_; }

    /* For the tests: a cell of the field, the falling piece put where
     * they want it. */
    void set_cell(int x, int y, int kind) { field_[y][x] = (unsigned char)kind; }
    void put_piece(int kind, int rot, int x, int y);

    /* Shapes, for drawing pieces outside the field (hold, next). */
    static void shape(int kind, int rot, int out[4][2]);

private:
    bool fits(int kind, int rot, int x, int y) const;
    void spawn(int kind);
    void spawn_next();
    void refill();
    bool move(int dx);
    bool rotate(int turn);
    void hard_drop();
    void do_hold();
    void lock();
    void touched();
    void emit(const Event& e);
    void add_garbage(int lines);
    void update_gravity();
    void shift_held(int ms);
    double gravity() const;     /* rows per ms */

    Mode mode_;
    Handling handling_;
    Rng bag_rng_, hole_rng_;
    unsigned char field_[FIELD_H][FIELD_W];
    int queue_[QUEUE_MAX];
    int queue_n_;

    int piece_, rot_, x_, y_;
    int hold_;
    bool hold_used_;
    bool last_rotate_;          /* the last thing that moved it turned it */
    int last_kick_;
    double fall_;               /* rows of gravity owed */
    int lock_timer_;
    int lock_resets_;
    int lowest_;

    bool held_[A_COUNT];
    int dir_;                   /* -1, 0, 1: the sideways key in charge */
    int das_timer_;
    int arr_timer_;

    bool started_, over_, finished_;
    long score_;
    int lines_, level_, start_level_, pieces_;
    int64_t time_;
    int combo_;
    bool b2b_;
    int sent_;
    int attack_;                /* waiting for take_attack() */
    int garbage_[QUEUE_MAX];    /* incoming, in chunks */
    int garbage_hole_[QUEUE_MAX];   /* each chunk's open column */
    int garbage_n_;
    unsigned version_;

    Event events_[EVENTS_MAX];
    int ev_head_, ev_n_;
};

/* Score names and garbage, for the tests. */
int clear_points(int lines, int tspin);
int clear_attack(int lines, int tspin);
int combo_attack(int combo);

} /* namespace ttrf */

#endif
