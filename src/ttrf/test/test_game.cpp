/*
 * ttrf's rules (src/ttrf/game.h): bags, spawns, kicks, T-spins, scores,
 * the lock delay, sideways repeat and versus garbage. "make ttrf-test".
 */
#include "../game.h"

#include <stdio.h>
#include <string.h>

using namespace ttrf;

namespace {

int g_failed = 0;

void check(bool ok, const char* what)
{
    if (!ok) {
        printf("FAIL: %s\n", what);
        g_failed++;
    }
}

void drain(Game& g)
{
    Event e;
    while (g.poll(&e)) {
    }
}

/* The last EV_CLEAR waiting, if there is one. */
bool last_clear(Game& g, Clear* out)
{
    Event e;
    bool got = false;
    while (g.poll(&e))
        if (e.type == EV_CLEAR) {
            *out = e.clear;
            got = true;
        }
    return got;
}

void fill_row(Game& g, int y, int skip_from, int skip_to)
{
    for (int x = 0; x < FIELD_W; x++)
        g.set_cell(x, y, x >= skip_from && x <= skip_to ? K_NONE : K_GARBAGE);
}

void test_bag()
{
    Game a, b;
    Handling h;
    a.start(M_MARATHON, 42, 1, h);
    b.start(M_MARATHON, 42, 1, h);
    /* The piece out and the queue behind it hold two whole bags. */
    int got[14];
    got[0] = a.piece();
    int i;
    for (i = 1; i < 14; i++)
        got[i] = a.next(i - 1);
    check(a.piece() == b.piece(), "same seed, same first piece");
    for (i = 0; i < 13; i++)
        check(a.next(i) == b.next(i), "same seed, same queue");
    for (int bag = 0; bag < 2; bag++) {
        int seen = 0;
        for (i = 0; i < 7; i++)
            seen |= 1 << got[bag * 7 + i];
        check(seen == 0xfe, "a bag has all seven kinds");
    }
    Game c;
    c.start(M_MARATHON, 43, 1, h);
    bool differ = c.piece() != a.piece();
    for (i = 0; i < 5; i++)
        if (c.next(i) != b.next(i))
            differ = true;
    check(differ, "another seed, another order");
}

void test_spawn()
{
    Game g;
    Handling h;
    g.start(M_MARATHON, 1, 1, h);
    g.put_piece(K_T, 0, 3, FIRST_VISIBLE - 2);
    int c[4][2];
    g.piece_cells(c);
    int miny = 99, maxy = -1;
    for (int i = 0; i < 4; i++) {
        if (c[i][1] < miny)
            miny = c[i][1];
        if (c[i][1] > maxy)
            maxy = c[i][1];
    }
    check(miny == FIRST_VISIBLE - 2 && maxy == FIRST_VISIBLE - 1, "T spawns above the field");
    /* A real spawn comes in a row lower, the flat side on the top row. */
    Game s;
    s.start(M_MARATHON, 7, 1, h);
    s.piece_cells(c);
    maxy = -1;
    for (int j = 0; j < 4; j++)
        if (c[j][1] > maxy)
            maxy = c[j][1];
    check(maxy == FIRST_VISIBLE || (s.piece() == K_I && maxy == FIRST_VISIBLE),
          "a spawn drops one row in");
}

void test_hard_drop_points()
{
    Game g;
    Handling h;
    g.start(M_MARATHON, 5, 1, h);
    int d = g.ghost_drop();
    long before = g.score();
    g.press(A_HARD);
    check(g.score() - before == 2 * d, "hard drop scores 2 a row");
    check(g.pieces() == 1, "hard drop locks");
}

/* The T-spin double slot: row 39 full but column 4, row 38 full but 3..5,
 * an overhang at (3, 37). */
void tsd_field(Game& g)
{
    fill_row(g, FIELD_H - 1, 4, 4);
    fill_row(g, FIELD_H - 2, 3, 5);
    g.set_cell(3, FIELD_H - 3, K_GARBAGE);
}

void test_tspin_double()
{
    Game g;
    Handling h;
    g.start(M_MARATHON, 9, 1, h);
    drain(g);
    tsd_field(g);
    g.put_piece(K_T, 1, 3, FIELD_H - 3);
    g.press(A_CW);
    g.release(A_CW);
    check(g.rotation() == 2, "T turns into the slot");
    long before = g.score();
    g.press(A_HARD);
    Clear cl;
    check(last_clear(g, &cl), "TSD clears");
    check(cl.lines == 2 && cl.tspin == TS_FULL, "TSD is a full T-spin double");
    check(g.score() - before == 1200, "TSD scores 1200 at level 1");
    check(cl.attack == 4, "TSD sends 4");
}

void test_tspin_mini()
{
    /* The TSD slot entered the other way: the T ends pointing up, with
     * the overhang and the floor of the slot as its three corners, but
     * only one of them in front. */
    Game g;
    Handling h;
    g.start(M_MARATHON, 9, 1, h);
    drain(g);
    tsd_field(g);
    g.put_piece(K_T, 1, 3, FIELD_H - 3);
    g.press(A_CCW);
    g.release(A_CCW);
    check(g.rotation() == 0, "T turns back up");
    long before = g.score();
    g.press(A_HARD);
    Clear cl;
    bool got = last_clear(g, &cl);
    check(got && cl.tspin == TS_MINI && cl.lines == 1, "that is a T-spin mini single");
    check(g.score() - before == 200, "mini single scores 200");
}

void test_wall_kick_i()
{
    /* A vertical I against the right wall turned flat must kick left. */
    Game g;
    Handling h;
    g.start(M_MARATHON, 3, 1, h);
    g.put_piece(K_I, 1, 7, 25);     /* column 9 */
    g.press(A_CW);
    check(g.rotation() == 2, "I turns at the wall");
    int c[4][2];
    g.piece_cells(c);
    int maxx = 0;
    for (int i = 0; i < 4; i++)
        if (c[i][0] > maxx)
            maxx = c[i][0];
    check(maxx == 9, "I kicked off the right wall");
}

void test_scores()
{
    Game g;
    Handling h;
    g.start(M_MARATHON, 11, 1, h);
    drain(g);
    /* Four rows with a well in column 9, then an I down it. */
    int y;
    for (y = FIELD_H - 4; y < FIELD_H; y++)
        fill_row(g, y, 9, 9);
    for (y = FIELD_H - 8; y < FIELD_H - 4; y++)
        fill_row(g, y, 9, 9);
    g.put_piece(K_I, 1, 7, FIELD_H - 12);
    long s0 = g.score();
    int d = g.ghost_drop();
    g.press(A_HARD);
    g.release(A_HARD);
    Clear cl;
    check(last_clear(g, &cl) && cl.lines == 4, "four rows");
    check(g.score() - s0 == 800 + 2 * d, "four rows score 800");
    check(!cl.b2b && cl.combo == 0, "the first is not back-to-back");
    g.put_piece(K_I, 1, 7, FIELD_H - 12);
    s0 = g.score();
    d = g.ghost_drop();
    g.press(A_HARD);
    g.release(A_HARD);
    check(last_clear(g, &cl) && cl.b2b, "the second four is back-to-back");
    check(cl.perfect, "the field is empty: a perfect clear");
    /* 800 * 1.5, combo 1 (50), and a back-to-back four's perfect clear */
    check(g.score() - s0 == 1200 + 50 + 3200 + 2 * d, "B2B four, combo, PC score 4450");
}

void test_perfect_clear()
{
    Game g;
    Handling h;
    g.start(M_MARATHON, 13, 1, h);
    drain(g);
    fill_row(g, FIELD_H - 1, 0, 3);
    g.put_piece(K_I, 0, 0, FIELD_H - 2);
    long s0 = g.score();
    g.press(A_HARD);
    Clear cl;
    check(last_clear(g, &cl) && cl.perfect, "single perfect clear");
    check(g.score() - s0 == 100 + 800, "PC single scores 900");
    check(cl.attack == 10, "PC sends 10");
}

void test_lock_delay()
{
    Game g;
    Handling h;
    g.start(M_MARATHON, 17, 1, h);
    drain(g);
    g.put_piece(K_O, 0, 3, FIELD_H - 2);
    g.step(LOCK_DELAY - 1);
    check(g.pieces() == 0, "not locked before the delay");
    g.step(1);
    check(g.pieces() == 1, "locked when the delay is up");
    /* Moves on the ground restart it, 15 times at most. */
    Game m;
    m.start(M_MARATHON, 17, 1, h);
    m.put_piece(K_T, 0, 3, FIELD_H - 2);
    int i;
    for (i = 0; i < 10; i++) {
        m.step(400);
        m.press(i & 1 ? A_LEFT : A_RIGHT);
        m.release(i & 1 ? A_LEFT : A_RIGHT);
    }
    check(m.pieces() == 0, "moves keep it from locking");
    for (i = 0; i < 6; i++) {
        m.step(10);
        m.press(i & 1 ? A_LEFT : A_RIGHT);
        m.release(i & 1 ? A_LEFT : A_RIGHT);
    }
    m.step(1);
    check(m.pieces() == 1, "the 16th move does not save it");
}

void test_das()
{
    Game g;
    Handling h;
    h.das = 100;
    h.arr = 20;
    g.start(M_MARATHON, 19, 1, h);
    g.put_piece(K_T, 0, 3, FIRST_VISIBLE);
    g.press(A_RIGHT);
    int c[4][2];
    g.piece_cells(c);
    check(c[0][0] == 5, "a press moves at once");    /* top cell: x + 1 */
    g.step(99);
    g.piece_cells(c);
    check(c[0][0] == 5, "no repeat before DAS");
    g.step(1);
    g.piece_cells(c);
    check(c[0][0] == 6, "the first repeat at DAS");
    g.step(20);
    g.piece_cells(c);
    check(c[0][0] == 7, "then one every ARR");
    g.step(100);
    g.piece_cells(c);
    check(c[0][0] == 8, "and it stops at the wall");
    g.release(A_RIGHT);
    /* ARR 0: straight to the wall once charged. */
    Game z;
    h.arr = 0;
    z.start(M_MARATHON, 19, 1, h);
    z.put_piece(K_T, 0, 3, FIRST_VISIBLE);
    z.press(A_LEFT);
    z.step(100);
    z.piece_cells(c);
    check(c[0][0] == 1, "ARR 0 goes to the wall");
}

void test_garbage()
{
    Game a, b;
    Handling h;
    a.start(M_VERSUS, 21, 1, h);
    b.start(M_VERSUS, 21, 1, h);
    drain(a);
    drain(b);
    tsd_field(a);
    a.put_piece(K_T, 1, 3, FIELD_H - 3);
    a.press(A_CW);
    a.press(A_HARD);
    check(a.take_attack() == 4, "TSD attacks with 4");
    check(a.take_attack() == 0, "an attack is taken once");

    b.receive(3);
    check(b.incoming() == 3, "garbage waits");
    b.put_piece(K_O, 0, 3, FIELD_H - 12);
    b.press(A_HARD);
    check(b.incoming() == 0, "a lock without a clear lets it in");
    int hole = -1, rows = 0;
    for (int y = FIELD_H - 3; y < FIELD_H; y++) {
        int filled = 0, h_at = -1;
        for (int x = 0; x < FIELD_W; x++) {
            if (b.cell(x, y) == K_GARBAGE)
                filled++;
            else if (b.cell(x, y) == K_NONE)
                h_at = x;
        }
        if (filled == FIELD_W - 1) {
            rows++;
            if (hole < 0)
                hole = h_at;
            check(h_at == hole, "one hole for one attack");
        }
    }
    check(rows == 3, "three rows of garbage");

    /* Clearing cancels what is coming. */
    Game c;
    c.start(M_VERSUS, 23, 1, h);
    drain(c);
    c.receive(3);
    tsd_field(c);
    c.put_piece(K_T, 1, 3, FIELD_H - 3);
    c.press(A_CW);
    c.press(A_HARD);
    check(c.incoming() == 0, "the TSD cancels the 3 coming");
    check(c.take_attack() == 1, "and sends the 1 left");
}

void test_top_out()
{
    Game g;
    Handling h;
    g.start(M_MARATHON, 25, 1, h);
    for (int i = 0; i < 100 && !g.over(); i++) {
        g.press(A_HARD);
        g.release(A_HARD);
    }
    check(g.over(), "dropping in the middle tops out");
}

} /* namespace */

int main()
{
    test_bag();
    test_spawn();
    test_hard_drop_points();
    test_tspin_double();
    test_tspin_mini();
    test_wall_kick_i();
    test_scores();
    test_perfect_clear();
    test_lock_delay();
    test_das();
    test_garbage();
    test_top_out();
    if (g_failed) {
        printf("%d failed\n", g_failed);
        return 1;
    }
    printf("ttrf game: all passed\n");
    return 0;
}
