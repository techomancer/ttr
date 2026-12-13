/*
 * ttrf's rules (game.h, ttrf/DESIGN.md section 2).
 */
#include "game.h"

#include <math.h>
#include <string.h>

namespace ttrf {

namespace {

/* The pieces in their boxes, rotation 0 (spawn), R, 2, L; rows from the
 * top. */
const char* const k_shapes[K_COUNT][4][4] = {
    { { 0 } },
    {   /* I */
        { "....", "####", "....", "...." },
        { "..#.", "..#.", "..#.", "..#." },
        { "....", "....", "####", "...." },
        { ".#..", ".#..", ".#..", ".#.." } },
    {   /* O */
        { ".##.", ".##.", "....", 0 },
        { ".##.", ".##.", "....", 0 },
        { ".##.", ".##.", "....", 0 },
        { ".##.", ".##.", "....", 0 } },
    {   /* T */
        { ".#.", "###", "...", 0 },
        { ".#.", ".##", ".#.", 0 },
        { "...", "###", ".#.", 0 },
        { ".#.", "##.", ".#.", 0 } },
    {   /* S */
        { ".##", "##.", "...", 0 },
        { ".#.", ".##", "..#", 0 },
        { "...", ".##", "##.", 0 },
        { "#..", "##.", ".#.", 0 } },
    {   /* Z */
        { "##.", ".##", "...", 0 },
        { "..#", ".##", ".#.", 0 },
        { "...", "##.", ".##", 0 },
        { ".#.", "##.", "#..", 0 } },
    {   /* J */
        { "#..", "###", "...", 0 },
        { ".##", ".#.", ".#.", 0 },
        { "...", "###", "..#", 0 },
        { ".#.", ".#.", "##.", 0 } },
    {   /* L */
        { "..#", "###", "...", 0 },
        { ".#.", ".#.", ".##", 0 },
        { "...", "###", "#..", 0 },
        { "##.", ".#.", ".#.", 0 } },
    { { 0 } }
};

/* Wall kicks, x right and y UP as the SRS tables are written: [from][0]
 * turns right (from -> from+1), [from][1] left (from -> from-1). */
const int k_kicks[4][2][5][2] = {
    { { { 0, 0 }, { -1, 0 }, { -1, 1 }, { 0, -2 }, { -1, -2 } },     /* 0->R */
      { { 0, 0 }, { 1, 0 }, { 1, 1 }, { 0, -2 }, { 1, -2 } } },      /* 0->L */
    { { { 0, 0 }, { 1, 0 }, { 1, -1 }, { 0, 2 }, { 1, 2 } },         /* R->2 */
      { { 0, 0 }, { 1, 0 }, { 1, -1 }, { 0, 2 }, { 1, 2 } } },       /* R->0 */
    { { { 0, 0 }, { 1, 0 }, { 1, 1 }, { 0, -2 }, { 1, -2 } },        /* 2->L */
      { { 0, 0 }, { -1, 0 }, { -1, 1 }, { 0, -2 }, { -1, -2 } } },   /* 2->R */
    { { { 0, 0 }, { -1, 0 }, { -1, -1 }, { 0, 2 }, { -1, 2 } },      /* L->0 */
      { { 0, 0 }, { -1, 0 }, { -1, -1 }, { 0, 2 }, { -1, 2 } } }     /* L->2 */
};

const int k_kicks_i[4][2][5][2] = {
    { { { 0, 0 }, { -2, 0 }, { 1, 0 }, { -2, -1 }, { 1, 2 } },       /* 0->R */
      { { 0, 0 }, { -1, 0 }, { 2, 0 }, { -1, 2 }, { 2, -1 } } },     /* 0->L */
    { { { 0, 0 }, { -1, 0 }, { 2, 0 }, { -1, 2 }, { 2, -1 } },       /* R->2 */
      { { 0, 0 }, { 2, 0 }, { -1, 0 }, { 2, 1 }, { -1, -2 } } },     /* R->0 */
    { { { 0, 0 }, { 2, 0 }, { -1, 0 }, { 2, 1 }, { -1, -2 } },       /* 2->L */
      { { 0, 0 }, { 1, 0 }, { -2, 0 }, { 1, -2 }, { -2, 1 } } },     /* 2->R */
    { { { 0, 0 }, { 1, 0 }, { -2, 0 }, { 1, -2 }, { -2, 1 } },       /* L->0 */
      { { 0, 0 }, { -2, 0 }, { 1, 0 }, { -2, -1 }, { 1, 2 } } }      /* L->2 */
};

/* Half turns: the kicks most games with a 180 button use. */
const int k_kicks_180[4][6][2] = {
    { { 0, 0 }, { 0, 1 }, { 1, 1 }, { -1, 1 }, { 1, 0 }, { -1, 0 } },    /* 0->2 */
    { { 0, 0 }, { 1, 0 }, { 1, 2 }, { 1, 1 }, { 0, 2 }, { 0, 1 } },      /* R->L */
    { { 0, 0 }, { 0, -1 }, { -1, -1 }, { 1, -1 }, { -1, 0 }, { 1, 0 } },  /* 2->0 */
    { { 0, 0 }, { -1, 0 }, { -1, 2 }, { -1, 1 }, { 0, 2 }, { 0, 1 } }    /* L->R */
};

const int k_points[3][5] = {
    { 0, 100, 300, 500, 800 },          /* plain */
    { 100, 200, 400, 400, 400 },        /* T-spin mini */
    { 400, 800, 1200, 1600, 1600 }      /* T-spin */
};

const int k_attack[3][5] = {
    { 0, 0, 1, 2, 4 },
    { 0, 0, 1, 1, 1 },
    { 0, 2, 4, 6, 6 }
};

const int k_combo_attack[] = { 0, 0, 1, 1, 1, 2, 2, 3, 3, 4, 4, 4, 5 };

const int k_perfect_points[5] = { 0, 800, 1200, 1800, 2000 };

enum { SPAWN_X = 3, SPAWN_Y = FIRST_VISIBLE - 2 };

} /* namespace */

int clear_points(int lines, int tspin)
{
    if (lines < 0)
        lines = 0;
    if (lines > 4)
        lines = 4;
    return k_points[tspin][lines];
}

int clear_attack(int lines, int tspin)
{
    if (lines < 0)
        lines = 0;
    if (lines > 4)
        lines = 4;
    return k_attack[tspin][lines];
}

int combo_attack(int combo)
{
    int n = (int)(sizeof(k_combo_attack) / sizeof(k_combo_attack[0]));
    if (combo < 0)
        return 0;
    return k_combo_attack[combo < n ? combo : n - 1];
}

uint32_t Rng::next()
{
    uint32_t x = s_;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    s_ = x;
    return x;
}

void Game::shape(int kind, int rot, int out[4][2])
{
    int n = 0;
    if (kind <= K_NONE || kind >= K_GARBAGE) {
        memset(out, 0, sizeof(int) * 8);
        return;
    }
    const char* const* rows = k_shapes[kind][rot & 3];
    for (int r = 0; r < 4 && rows[r]; r++)
        for (int c = 0; rows[r][c]; c++)
            if (rows[r][c] == '#' && n < 4) {
                out[n][0] = c;
                out[n][1] = r;
                n++;
            }
}

Game::Game()
    : mode_(M_MARATHON), queue_n_(0), piece_(K_NONE), rot_(0), x_(0), y_(0), hold_(K_NONE),
      hold_used_(false), last_rotate_(false), last_kick_(0), fall_(0), lock_timer_(0),
      lock_resets_(0), lowest_(0), dir_(0), das_timer_(0), arr_timer_(0), started_(false),
      over_(false), finished_(false), score_(0), lines_(0), level_(1), start_level_(1),
      pieces_(0), time_(0), combo_(-1), b2b_(false), sent_(0), attack_(0), garbage_n_(0),
      version_(0), ev_head_(0), ev_n_(0)
{
    memset(field_, 0, sizeof(field_));
    memset(held_, 0, sizeof(held_));
}

void Game::start(Mode mode, uint32_t seed, int level, const Handling& h)
{
    mode_ = mode;
    handling_ = h;
    bag_rng_ = Rng(seed);
    hole_rng_ = Rng(seed * 2654435761u + 12345u);
    memset(field_, 0, sizeof(field_));
    queue_n_ = 0;
    hold_ = K_NONE;
    hold_used_ = false;
    started_ = true;
    over_ = finished_ = false;
    score_ = 0;
    lines_ = 0;
    start_level_ = level < 1 ? 1 : level;
    level_ = mode == M_MARATHON ? start_level_ : 1;
    pieces_ = 0;
    time_ = 0;
    combo_ = -1;
    b2b_ = false;
    sent_ = 0;
    attack_ = 0;
    garbage_n_ = 0;
    ev_head_ = ev_n_ = 0;
    dir_ = held_[A_RIGHT] ? 1 : held_[A_LEFT] ? -1 : 0;
    das_timer_ = arr_timer_ = 0;
    refill();
    spawn_next();
    version_++;
}

void Game::refill()
{
    while (queue_n_ <= NEXT_SHOWN + 1 && queue_n_ + 7 <= QUEUE_MAX) {
        int bag[7];
        int i;
        for (i = 0; i < 7; i++)
            bag[i] = K_I + i;
        for (i = 6; i > 0; i--) {
            int j = bag_rng_.below(i + 1);
            int t = bag[i];
            bag[i] = bag[j];
            bag[j] = t;
        }
        for (i = 0; i < 7; i++)
            queue_[queue_n_++] = bag[i];
    }
}

int Game::next(int i) const
{
    return i >= 0 && i < queue_n_ ? queue_[i] : K_NONE;
}

bool Game::fits(int kind, int rot, int x, int y) const
{
    int c[4][2];
    shape(kind, rot, c);
    for (int i = 0; i < 4; i++) {
        int cx = x + c[i][0], cy = y + c[i][1];
        if (cx < 0 || cx >= FIELD_W || cy < 0 || cy >= FIELD_H)
            return false;
        if (field_[cy][cx])
            return false;
    }
    return true;
}

void Game::piece_cells(int out[4][2]) const
{
    shape(piece_, rot_, out);
    for (int i = 0; i < 4; i++) {
        out[i][0] += x_;
        out[i][1] += y_;
    }
}

int Game::ghost_drop() const
{
    if (piece_ == K_NONE)
        return 0;
    int d = 0;
    while (fits(piece_, rot_, x_, y_ + d + 1))
        d++;
    return d;
}

int Game::lock_progress() const
{
    return lock_timer_;
}

void Game::spawn(int kind)
{
    piece_ = kind;
    rot_ = 0;
    x_ = SPAWN_X;
    y_ = SPAWN_Y;
    last_rotate_ = false;
    last_kick_ = 0;
    fall_ = 0;
    lock_timer_ = 0;
    lock_resets_ = 0;
    if (!fits(kind, 0, x_, y_)) {
        /* Block out: no room to come in. */
        over_ = true;
        Event e;
        memset(&e, 0, sizeof(e));
        e.type = EV_TOP_OUT;
        emit(e);
        version_++;
        return;
    }
    /* In at once a row lower, where there is room. */
    if (fits(kind, 0, x_, y_ + 1))
        y_++;
    lowest_ = y_;
    Event e;
    memset(&e, 0, sizeof(e));
    e.type = EV_SPAWN;
    e.kind = kind;
    emit(e);
    version_++;
}

void Game::put_piece(int kind, int rot, int x, int y)
{
    piece_ = kind;
    rot_ = rot & 3;
    x_ = x;
    y_ = y;
    lowest_ = y;
    last_rotate_ = false;
    lock_timer_ = 0;
    lock_resets_ = 0;
    fall_ = 0;
    version_++;
}

void Game::spawn_next()
{
    int k = queue_[0];
    for (int i = 1; i < queue_n_; i++)
        queue_[i - 1] = queue_[i];
    queue_n_--;
    refill();
    hold_used_ = false;
    spawn(k);
}

/* A move or turn that worked: on the ground it restarts the lock delay,
 * as long as it has resets left. */
void Game::touched()
{
    version_++;
    bool ground = !fits(piece_, rot_, x_, y_ + 1);
    if (lock_timer_ > 0 || ground) {
        if (lock_resets_ < LOCK_RESETS) {
            lock_timer_ = 0;
            lock_resets_++;
        }
    }
}

bool Game::move(int dx)
{
    if (piece_ == K_NONE || !fits(piece_, rot_, x_ + dx, y_))
        return false;
    x_ += dx;
    last_rotate_ = false;
    touched();
    return true;
}

bool Game::rotate(int turn)
{
    if (piece_ == K_NONE)
        return false;
    if (piece_ == K_O)
        return false;
    int to = (rot_ + turn + 4) & 3;
    int n = turn == 2 ? 6 : 5;
    for (int i = 0; i < n; i++) {
        int kx, ky;
        if (turn == 2) {
            kx = k_kicks_180[rot_][i][0];
            ky = k_kicks_180[rot_][i][1];
        } else {
            const int (*t)[2][5][2] = piece_ == K_I ? k_kicks_i : k_kicks;
            int d = turn == 1 ? 0 : 1;
            kx = t[rot_][d][i][0];
            ky = t[rot_][d][i][1];
        }
        if (fits(piece_, to, x_ + kx, y_ - ky)) {
            x_ += kx;
            y_ -= ky;
            rot_ = to;
            last_rotate_ = true;
            last_kick_ = i;
            if (y_ > lowest_) {
                lowest_ = y_;
                lock_resets_ = 0;
            }
            touched();
            return true;
        }
    }
    return false;
}

void Game::hard_drop()
{
    if (piece_ == K_NONE)
        return;
    int d = ghost_drop();
    if (d > 0)
        last_rotate_ = false;
    y_ += d;
    score_ += 2 * d;
    Event e;
    memset(&e, 0, sizeof(e));
    e.type = EV_HARD_DROP;
    e.kind = piece_;
    e.from = d;
    piece_cells(e.cells);
    emit(e);
    lock();
}

void Game::do_hold()
{
    if (piece_ == K_NONE || hold_used_)
        return;
    int was = piece_;
    Event e;
    memset(&e, 0, sizeof(e));
    e.type = EV_HOLD;
    e.kind = was;
    emit(e);
    if (hold_ == K_NONE) {
        hold_ = was;
        spawn_next();
    } else {
        int k = hold_;
        hold_ = was;
        spawn(k);
    }
    hold_used_ = true;
    version_++;
}

void Game::press(Action a)
{
    if (held_[a])
        return;
    held_[a] = true;
    if (!playing())
        return;
    switch (a) {
    case A_LEFT:
    case A_RIGHT:
        dir_ = a == A_LEFT ? -1 : 1;
        das_timer_ = 0;
        arr_timer_ = 0;
        move(dir_);
        break;
    case A_SOFT:
        break;
    case A_HARD:
        hard_drop();
        break;
    case A_CW:
        rotate(1);
        break;
    case A_CCW:
        rotate(-1);
        break;
    case A_180:
        rotate(2);
        break;
    case A_HOLD:
        do_hold();
        break;
    default:
        break;
    }
}

void Game::release(Action a)
{
    held_[a] = false;
    if ((a == A_LEFT && dir_ < 0) || (a == A_RIGHT && dir_ > 0)) {
        dir_ = held_[A_LEFT] ? -1 : held_[A_RIGHT] ? 1 : 0;
        das_timer_ = 0;
        arr_timer_ = 0;
    }
}

void Game::release_all()
{
    for (int i = 0; i < A_COUNT; i++)
        held_[i] = false;
    dir_ = 0;
}

void Game::shift_held(int ms)
{
    if (!dir_ || piece_ == K_NONE)
        return;
    int das = handling_.das;
    if (das_timer_ < das) {
        das_timer_ += ms;
        if (das_timer_ < das)
            return;
        /* Charged: the first repeat now. */
        if (handling_.arr <= 0) {
            while (move(dir_)) {
            }
        } else {
            move(dir_);
        }
        arr_timer_ = 0;
        return;
    }
    if (handling_.arr <= 0) {
        while (move(dir_)) {
        }
        return;
    }
    arr_timer_ += ms;
    while (arr_timer_ >= handling_.arr) {
        arr_timer_ -= handling_.arr;
        if (!move(dir_)) {
            arr_timer_ = 0;
            break;
        }
    }
}

/* Rows per millisecond at the level: (0.8 - (level - 1) * 0.007) ^ (level
 * - 1) seconds a row, the usual curve, flat from level 20. */
double Game::gravity() const
{
    int l = level_ < 1 ? 1 : level_ > 20 ? 20 : level_;
    double s = pow(0.8 - (l - 1) * 0.007, (double)(l - 1));
    return 1.0 / (s * 1000.0);
}

void Game::step(int ms)
{
    for (int t = 0; t < ms; t++) {
        if (!playing() || piece_ == K_NONE)
            return;
        time_++;
        if (mode_ == M_VERSUS) {
            /* Faster each minute, so a game has to end. */
            int l = 1 + (int)(time_ / 60000);
            if (l > 15)
                l = 15;
            if (l != level_) {
                level_ = l;
                Event e;
                memset(&e, 0, sizeof(e));
                e.type = EV_LEVEL;
                e.count = l;
                emit(e);
            }
        }
        shift_held(1);
        if (piece_ == K_NONE)
            continue;
        double g = gravity();
        bool soft = held_[A_SOFT];
        if (soft)
            g = handling_.sdf >= SDF_INSTANT ? (double)FIELD_H : g * handling_.sdf;
        if (fits(piece_, rot_, x_, y_ + 1)) {
            lock_timer_ = 0;
            fall_ += g;
            if (fall_ > FIELD_H)
                fall_ = FIELD_H;
            while (fall_ >= 1.0) {
                if (!fits(piece_, rot_, x_, y_ + 1)) {
                    fall_ = 0;
                    break;
                }
                y_++;
                fall_ -= 1.0;
                last_rotate_ = false;
                if (soft)
                    score_ += 1;
                if (y_ > lowest_) {
                    lowest_ = y_;
                    lock_resets_ = 0;
                }
                version_++;
            }
        } else {
            fall_ = 0;
            lock_timer_++;
            /* Out of resets, it locks as soon as it is down. */
            if (lock_timer_ >= LOCK_DELAY || lock_resets_ >= LOCK_RESETS)
                lock();
            else if ((lock_timer_ & 31) == 0)
                version_++;     /* the lock shading moves on */
        }
    }
}

void Game::lock()
{
    int c[4][2];
    piece_cells(c);
    int kind = piece_;
    bool above = true;
    int i;
    for (i = 0; i < 4; i++) {
        field_[c[i][1]][c[i][0]] = (unsigned char)kind;
        if (c[i][1] >= FIRST_VISIBLE)
            above = false;
    }
    pieces_++;
    Event e;
    memset(&e, 0, sizeof(e));
    e.type = EV_LOCK;
    e.kind = kind;
    memcpy(e.cells, c, sizeof(c));
    emit(e);

    /* T-spin: a T that turned last, with three of the four corners round
     * its middle taken (walls and floor count). Both corners it points
     * at, or the last kick of the table, make it a full one. */
    int tspin = TS_NONE;
    if (kind == K_T && last_rotate_) {
        int cx = x_ + 1, cy = y_ + 1;
        const int corner[4][2] = { { -1, -1 }, { 1, -1 }, { 1, 1 }, { -1, 1 } };
        bool taken[4];
        int n = 0;
        for (i = 0; i < 4; i++) {
            int x = cx + corner[i][0], y = cy + corner[i][1];
            taken[i] = x < 0 || x >= FIELD_W || y >= FIELD_H || (y >= 0 && field_[y][x]);
            if (taken[i])
                n++;
        }
        if (n >= 3) {
            /* The corners on the pointed side: up (0) top left and top
             * right, R top right and bottom right, and so on round. */
            int a = rot_, b = (rot_ + 1) & 3;
            tspin = (taken[a] && taken[b]) || last_kick_ == 4 ? TS_FULL : TS_MINI;
        }
    }

    piece_ = K_NONE;
    if (above) {
        over_ = true;
        Event t;
        memset(&t, 0, sizeof(t));
        t.type = EV_TOP_OUT;
        emit(t);
        version_++;
        return;
    }

    /* Full rows. */
    Event ce;
    memset(&ce, 0, sizeof(ce));
    ce.type = EV_CLEAR;
    int cleared = 0;
    int y;
    for (y = 0; y < FIELD_H; y++) {
        int x;
        for (x = 0; x < FIELD_W; x++)
            if (!field_[y][x])
                break;
        if (x < FIELD_W)
            continue;
        if (cleared < 4) {
            ce.rows[cleared] = y;
            memcpy(ce.row_kinds[cleared], field_[y], FIELD_W);
        }
        cleared++;
        for (int yy = y; yy > 0; yy--)
            memcpy(field_[yy], field_[yy - 1], FIELD_W);
        memset(field_[0], 0, FIELD_W);
    }

    Clear& cl = ce.clear;
    cl.lines = cleared;
    cl.tspin = tspin;
    cl.combo = -1;
    int lvl = level_;
    long pts = clear_points(cleared, tspin);
    int atk = clear_attack(cleared, tspin);
    bool difficult = cleared > 0 && (cleared >= 4 || tspin != TS_NONE);
    if (cleared > 0) {
        if (difficult) {
            if (b2b_) {
                cl.b2b = true;
                pts = pts * 3 / 2;
                atk += 1;
            }
            b2b_ = true;
        } else {
            b2b_ = false;
        }
        combo_++;
        cl.combo = combo_;
        if (combo_ > 0)
            pts += 50 * combo_;
        atk += combo_attack(combo_);
        bool empty = true;
        for (y = 0; y < FIELD_H && empty; y++)
            for (int x = 0; x < FIELD_W; x++)
                if (field_[y][x]) {
                    empty = false;
                    break;
                }
        if (empty) {
            cl.perfect = true;
            pts += cleared >= 4 && cl.b2b ? 3200 : k_perfect_points[cleared > 4 ? 4 : cleared];
            atk += 10;
        }
    } else {
        combo_ = -1;
    }
    cl.points = (int)(pts * lvl);
    cl.attack = atk;
    score_ += cl.points;
    if (cleared > 0 || tspin != TS_NONE)
        emit(ce);

    if (mode_ == M_VERSUS) {
        if (cleared > 0) {
            /* Clears cancel what is coming in first. */
            int a = atk;
            while (a > 0 && garbage_n_ > 0) {
                int take = a < garbage_[0] ? a : garbage_[0];
                garbage_[0] -= take;
                a -= take;
                if (garbage_[0] == 0) {
                    for (int k = 1; k < garbage_n_; k++) {
                        garbage_[k - 1] = garbage_[k];
                        garbage_hole_[k - 1] = garbage_hole_[k];
                    }
                    garbage_n_--;
                }
            }
            attack_ += a;
            sent_ += a;
        } else if (garbage_n_ > 0) {
            int room = GARBAGE_CAP;
            int came = 0;
            while (room > 0 && garbage_n_ > 0 && !over_) {
                int take = room < garbage_[0] ? room : garbage_[0];
                int hole = garbage_hole_[0];
                for (int k = 0; k < take; k++) {
                    for (int x = 0; x < FIELD_W; x++)
                        if (field_[0][x])
                            over_ = true;
                    for (y = 0; y < FIELD_H - 1; y++)
                        memcpy(field_[y], field_[y + 1], FIELD_W);
                    memset(field_[FIELD_H - 1], K_GARBAGE, FIELD_W);
                    field_[FIELD_H - 1][hole] = 0;
                }
                came += take;
                room -= take;
                garbage_[0] -= take;
                if (garbage_[0] == 0) {
                    for (int k = 1; k < garbage_n_; k++) {
                        garbage_[k - 1] = garbage_[k];
                        garbage_hole_[k - 1] = garbage_hole_[k];
                    }
                    garbage_n_--;
                }
            }
            Event g;
            memset(&g, 0, sizeof(g));
            g.type = EV_GARBAGE;
            g.count = came;
            emit(g);
            if (over_) {
                Event t;
                memset(&t, 0, sizeof(t));
                t.type = EV_TOP_OUT;
                emit(t);
                version_++;
                return;
            }
        }
    }

    if (cleared > 0) {
        lines_ += cleared;
        if (mode_ == M_MARATHON) {
            int l = start_level_ + lines_ / 10;
            if (l != level_) {
                level_ = l;
                Event le;
                memset(&le, 0, sizeof(le));
                le.type = EV_LEVEL;
                le.count = l;
                emit(le);
            }
        }
        if (mode_ == M_SPRINT && lines_ >= SPRINT_LINES) {
            finished_ = true;
            Event f;
            memset(&f, 0, sizeof(f));
            f.type = EV_FINISHED;
            emit(f);
            version_++;
            return;
        }
    }
    spawn_next();
}

void Game::receive(int lines)
{
    if (lines <= 0 || over_)
        return;
    if (garbage_n_ >= QUEUE_MAX) {
        garbage_[garbage_n_ - 1] += lines;
    } else {
        garbage_[garbage_n_] = lines;
        garbage_hole_[garbage_n_] = hole_rng_.below(FIELD_W);
        garbage_n_++;
    }
    version_++;
}

int Game::take_attack()
{
    int a = attack_;
    attack_ = 0;
    return a;
}

int Game::incoming() const
{
    int n = 0;
    for (int i = 0; i < garbage_n_; i++)
        n += garbage_[i];
    return n;
}

void Game::emit(const Event& e)
{
    if (ev_n_ == EVENTS_MAX) {
        /* Nobody reads them: drop the oldest. */
        ev_head_ = (ev_head_ + 1) % EVENTS_MAX;
        ev_n_--;
    }
    events_[(ev_head_ + ev_n_) % EVENTS_MAX] = e;
    ev_n_++;
}

bool Game::poll(Event* ev)
{
    if (ev_n_ == 0)
        return false;
    *ev = events_[ev_head_];
    ev_head_ = (ev_head_ + 1) % EVENTS_MAX;
    ev_n_--;
    return true;
}

} /* namespace ttrf */
