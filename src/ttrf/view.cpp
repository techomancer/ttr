/*
 * ttrf's picture (view.h).
 */
#include "view.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

namespace ttrf {

namespace {

/* Our own colours, not any other game's: [style][kind]. */
const unsigned k_colors[ST_COUNT][K_COUNT] = {
    { 0x000000, 0xe0533c, 0x3fb3b0, 0xe6a93a, 0xa066d8, 0x6cc04a, 0x4a7ee0, 0xe0709a,
      0x6e747e },
    { 0x000000, 0xff6a50, 0x40fff0, 0xffd040, 0xd080ff, 0x80ff60, 0x60a0ff, 0xff80c0,
      0x8890a8 }
};

const char* const k_line_names[5] = { "", "SINGLE", "DOUBLE", "TRIPLE", "QUAD" };

int since(int64_t now, int64_t then)
{
    int64_t d = now - then;
    if (d < 0)
        return 0;
    if (d > 1000000)
        return 1000000;
    return (int)d;
}

/* 255 down to 0 over 'life' ms. */
int fade(int64_t now, int64_t then, int life)
{
    int t = since(now, then);
    if (t >= life || then == 0)
        return 0;
    return 255 - t * 255 / life;
}

void format_time(char* out, int64_t ms)
{
    long s = (long)(ms / 1000);
    sprintf(out, "%ld:%02ld.%02ld", s / 60, s % 60, (long)(ms % 1000) / 10);
}

} /* namespace */

Scene::Scene()
    : screen(SC_TITLE), players(1), items(0), item_count(0), selected(0), heading(0),
      countdown(-1), name(0), scores(0), new_mode(-1), new_rank(-1), hint(0)
{
    game[0] = game[1] = 0;
    wins[0] = wins[1] = 0;
    for (int i = 0; i < 4; i++)
        lines[i] = 0;
}

View::View() : prefs_(0), part_n_(0), rng_(12345), full_key_(0), sparks_(false)
{
    memset(fx_, 0, sizeof(fx_));
    have_layout_[0] = have_layout_[1] = false;
}

unsigned View::piece_color(int style, int kind)
{
    if (kind < 0 || kind >= K_COUNT)
        return 0x808080;
    return k_colors[style == ST_NEON ? 1 : 0][kind];
}

int View::style() const
{
    return prefs_ ? prefs_->style : ST_CLASSIC;
}

unsigned View::bg() const
{
    return style() == ST_NEON ? 0x06040c : 0x22262f;
}

unsigned View::field_bg() const
{
    return style() == ST_NEON ? 0x000000 : 0x0b0c10;
}

unsigned View::text_color() const
{
    return style() == ST_NEON ? 0xe0f8ff : 0xeceef4;
}

unsigned View::dim_text() const
{
    return style() == ST_NEON ? 0x6080a8 : 0x8e95a4;
}

unsigned View::accent() const
{
    return style() == ST_NEON ? 0xff40c0 : 0xf0c040;
}

void View::reset(int player)
{
    memset(&fx_[player], 0, sizeof(fx_[player]));
    if (player == 0)
        part_n_ = 0;
}

void View::popup(int player, const char* a, const char* b, const char* c, bool big, int64_t now)
{
    Fx& f = fx_[player];
    /* Newest first; the oldest falls off. */
    for (int i = 2; i > 0; i--)
        f.popups[i] = f.popups[i - 1];
    Popup& p = f.popups[0];
    memset(&p, 0, sizeof(p));
    sprintf(p.text[0], "%.30s", a ? a : "");
    sprintf(p.text[1], "%.30s", b ? b : "");
    sprintf(p.text[2], "%.30s", c ? c : "");
    p.born = now;
    p.life = big ? 2200 : 1600;
    p.big = big;
    if (f.popup_n < 3)
        f.popup_n++;
}

void View::burst(int player, const Event& e, int64_t now)
{
    if (!have_layout_[player] || !prefs_ || !prefs_->effects || !sparks_)
        return;
    const Layout& l = last_[player];
    int n = e.clear.lines < 4 ? e.clear.lines : 4;
    for (int r = 0; r < n; r++) {
        int y = l.fy + (e.rows[r] - FIRST_VISIBLE) * l.s;
        for (int x = 0; x < FIELD_W; x++) {
            int per = e.clear.lines >= 4 || e.clear.tspin ? 3 : 2;
            for (int k = 0; k < per && part_n_ < PARTICLES; k++) {
                Particle& p = parts_[part_n_++];
                rng_ = rng_ * 1103515245u + 12345u;
                float a = (float)((rng_ >> 8) % 1000) / 1000.0f;
                rng_ = rng_ * 1103515245u + 12345u;
                float b = (float)((rng_ >> 8) % 1000) / 1000.0f;
                p.x = (float)(l.fx + x * l.s + l.s / 2);
                p.y = (float)(y + l.s / 2);
                p.vx = (a - 0.5f) * l.s * 0.012f * (1.0f + 3.0f * b);
                p.vy = -(0.004f + b * 0.016f) * l.s;
                p.born = now;
                p.life = 500 + (int)(b * 500);
                p.rgb = piece_color(style(), e.row_kinds[r][x] ? (int)e.row_kinds[r][x] : (int)K_GARBAGE);
                p.size = l.s * (0.12f + 0.18f * a);
            }
        }
    }
}

void View::event(int player, const Event& e, const Game& g, int64_t now)
{
    Fx& f = fx_[player];
    bool effects = prefs_ && prefs_->effects;
    (void)g;
    switch (e.type) {
    case EV_LOCK:
        f.lock_at = now;
        memcpy(f.lock_cells, e.cells, sizeof(f.lock_cells));
        break;
    case EV_HARD_DROP:
        if (effects) {
            f.trail_at = now;
            memcpy(f.trail_cells, e.cells, sizeof(f.trail_cells));
            f.trail_from = e.from;
            f.trail_kind = e.kind;
            if (e.from > 2) {
                f.shake_at = now;
                f.shake_dx = 0;
                f.shake_dy = 1;
            }
        }
        break;
    case EV_CLEAR: {
        const Clear& c = e.clear;
        if (c.lines > 0) {
            f.flash_at = now;
            f.flash_n = c.lines < 4 ? c.lines : 4;
            memcpy(f.flash_rows, e.rows, sizeof(f.flash_rows));
            burst(player, e, now);
        }
        char a[32], b[32], cc[32];
        a[0] = b[0] = cc[0] = 0;
        if (c.tspin)
            sprintf(a, "%s", c.tspin == TS_MINI ? "T-SPIN MINI" : "T-SPIN");
        if (c.lines > 0) {
            if (a[0])
                sprintf(b, "%s", k_line_names[c.lines > 4 ? 4 : c.lines]);
            else
                sprintf(a, "%s", k_line_names[c.lines > 4 ? 4 : c.lines]);
        }
        if (c.b2b)
            sprintf(b[0] ? cc : b, "BACK-TO-BACK");
        if (c.combo >= 1 && !cc[0]) {
            if (b[0])
                sprintf(cc, "COMBO %d", c.combo);
            else
                sprintf(b, "COMBO %d", c.combo);
        }
        /* Single plain clears say nothing: they happen all the time. */
        if (c.tspin || c.lines >= 2 || c.combo >= 1)
            popup(player, a, b, cc, false, now);
        if (c.perfect)
            popup(player, "PERFECT", "CLEAR", "", true, now);
        break;
    }
    case EV_LEVEL: {
        char a[32];
        sprintf(a, "LEVEL %d", e.count);
        popup(player, a, "", "", false, now);
        break;
    }
    case EV_GARBAGE:
        if (effects) {
            f.shake_at = now;
            f.shake_dx = 1;
            f.shake_dy = 0;
        }
        f.garbage_at = now;
        break;
    default:
        break;
    }
}

bool View::animating(int64_t now) const
{
    if (part_n_ > 0)
        return true;
    for (int i = 0; i < 2; i++) {
        const Fx& f = fx_[i];
        if (fade(now, f.flash_at, 300) || fade(now, f.shake_at, 200) ||
            fade(now, f.lock_at, 150) || fade(now, f.trail_at, 200))
            return true;
        for (int k = 0; k < f.popup_n; k++)
            if (fade(now, f.popups[k].born, f.popups[k].life))
                return true;
    }
    return false;
}

/* ---- layout ---- */

void View::layout(int w, int h, int players, int i, Layout* out) const
{
    int wu = players == 2 ? 47 : 24, hu = 25;
    int s = w / wu < h / hu ? w / wu : h / hu;
    if (s < 4)
        s = 4;
    int side = s * 46 / 10, gap = s * 9 / 10;
    int block = side + gap + 10 * s + gap + side;
    int x0;
    if (players == 2) {
        int between = 3 * s;
        int total = 2 * block + between;
        x0 = (w - total) / 2 + i * (block + between);
    } else {
        x0 = (w - block) / 2;
    }
    out->s = s;
    out->hold_x = x0;
    out->fx = x0 + side + gap;
    out->next_x = out->fx + 10 * s + gap;
    out->fy = (h - 20 * s) / 2 + s / 2;
}

/* ---- drawing ---- */

void View::draw_background(Painter& p, int w, int h, int64_t now)
{
    p.set_backdrop(bg());
    if (!p.fancy()) {
        p.fill(0, 0, w, h, bg());
        return;
    }
    if (style() == ST_NEON) {
        p.gradient(0, 0, w, h * 6 / 10, 0x000000, 0x200838);
        p.gradient(0, h * 6 / 10, w, h - h * 6 / 10, 0x100420, 0x000000);
        if (prefs_ && !prefs_->effects)
            return;
        /* A floor of lines running off to the horizon. */
        int hy = h * 6 / 10;
        GLPainter& gl = (GLPainter&)p;
        gl.additive(true);
        double phase = (double)(now % 2000) / 2000.0;
        for (int i = 0; i < 14; i++) {
            double z = (i + phase) / 14.0;
            int y = hy + (int)((h - hy) * z * z);
            int a = (int)(110 * z);
            gl.fill_alpha(0, y, w, 1 + (int)(z * 2), 0xff30c0, a);
        }
        for (int i = -12; i <= 12; i++) {
            int xb = w / 2 + i * w / 10;
            int a = 70;
            gl.line(w / 2 + i * w / 60, hy, xb, h, mix(0x000000, 0x9030ff, a), 1);
        }
        gl.additive(false);
    } else {
        p.gradient(0, 0, w, h, 0x2c3242, 0x111318);
    }
}

void View::draw_cell(Painter& p, int x, int y, int s, int kind, int alpha, bool ghost)
{
    unsigned c = piece_color(style(), kind);
    if (style() == ST_NEON) {
        /* The neon outlines come from draw_neon_cells; here the faint
         * inside. */
        if (ghost)
            return;
        p.fill_alpha(x + 1, y + 1, s - 2, s - 2, c, alpha * 60 / 255);
        return;
    }
    if (ghost) {
        p.fill_alpha(x, y, s, s, c, 50);
        int b = s / 12 > 1 ? s / 12 : 1;
        p.frame(x + 1, y + 1, s - 2, s - 2, mix(field_bg(), c, 150), b);
        return;
    }
    p.bevel(x, y, s, c, alpha);
}

/* A piece by itself (hold, next), centred on cx, cy. */
void View::draw_piece_at(Painter& p, int kind, int cx, int cy, int s, int shape)
{
    if (shape <= K_NONE || shape >= K_GARBAGE)
        return;
    int c[4][2];
    Game::shape(shape, 0, c);
    int minx = 9, maxx = -1, miny = 9, maxy = -1, i;
    for (i = 0; i < 4; i++) {
        if (c[i][0] < minx)
            minx = c[i][0];
        if (c[i][0] > maxx)
            maxx = c[i][0];
        if (c[i][1] < miny)
            miny = c[i][1];
        if (c[i][1] > maxy)
            maxy = c[i][1];
    }
    int pw = (maxx - minx + 1) * s, ph = (maxy - miny + 1) * s;
    int x0 = cx - pw / 2, y0 = cy - ph / 2;
    unsigned col = piece_color(style(), kind);
    for (i = 0; i < 4; i++) {
        int x = x0 + (c[i][0] - minx) * s, y = y0 + (c[i][1] - miny) * s;
        if (style() == ST_NEON) {
            p.fill_alpha(x + 1, y + 1, s - 2, s - 2, col, 60);
            int lw = s / 9 > 1 ? s / 9 : 1;
            /* Outline the outside edges only. */
            for (int d = 0; d < 4; d++) {
                int nx = c[i][0] + (d == 0 ? -1 : d == 1 ? 1 : 0);
                int ny = c[i][1] + (d == 2 ? -1 : d == 3 ? 1 : 0);
                bool inside = false;
                for (int k = 0; k < 4; k++)
                    if (c[k][0] == nx && c[k][1] == ny)
                        inside = true;
                if (inside)
                    continue;
                if (d == 0)
                    p.glow_line(x, y, x, y + s, col, lw);
                else if (d == 1)
                    p.glow_line(x + s, y, x + s, y + s, col, lw);
                else if (d == 2)
                    p.glow_line(x, y, x + s, y, col, lw);
                else
                    p.glow_line(x, y + s, x + s, y + s, col, lw);
            }
        } else {
            p.bevel(x, y, s, col);
        }
    }
}

void View::draw_field_frame(Painter& p, const Layout& l)
{
    int s = l.s, x = l.fx, y = l.fy, w = 10 * s, h = 20 * s;
    if (style() == ST_NEON) {
        if (p.fancy())
            p.fill_alpha(x, y, w, h, 0x000000, 210);
        else
            p.fill(x, y, w, h, field_bg());
        p.set_backdrop(field_bg());
        /* Dots where the lines would cross. */
        unsigned dot = 0x1c2850;
        for (int gy = 1; gy < 20; gy++)
            for (int gx = 1; gx < 10; gx++)
                p.fill(x + gx * s - 1, y + gy * s - 1, 2, 2, dot);
        int lw = s / 8 > 1 ? s / 8 : 1;
        unsigned c = 0x4060ff;
        p.glow_line(x - lw, y, x - lw, y + h + lw, c, lw);
        p.glow_line(x + w + lw, y, x + w + lw, y + h + lw, c, lw);
        p.glow_line(x - lw, y + h + lw, x + w + lw, y + h + lw, c, lw);
        return;
    }
    int b = s / 5 > 2 ? s / 5 : 2;
    unsigned edge = 0x9aa2b2;
    int top[8] = { x - b, y - b, x + w + b, y - b, x + w, y, x, y };
    int left[8] = { x - b, y - b, x, y, x, y + h, x - b, y + h + b };
    int bottom[8] = { x - b, y + h + b, x, y + h, x + w, y + h, x + w + b, y + h + b };
    int right[8] = { x + w + b, y - b, x + w + b, y + h + b, x + w, y + h, x + w, y };
    p.polygon(top, 4, darker(edge, 90));
    p.polygon(left, 4, darker(edge, 60));
    p.polygon(bottom, 4, lighter(edge, 80));
    p.polygon(right, 4, lighter(edge, 40));
    p.fill(x, y, w, h, field_bg());
    p.set_backdrop(field_bg());
    unsigned grid = mix(field_bg(), 0xffffff, 14);
    for (int gx = 1; gx < 10; gx++)
        p.fill(x + gx * s, y, 1, h, grid);
    for (int gy = 1; gy < 20; gy++)
        p.fill(x, y + gy * s, w, 1, grid);
}

/* Neon: every edge between a filled cell and anything else, lit. */
void View::draw_neon_cells(Painter& p, const Layout& l, const Game& g, int dx, int dy)
{
    int s = l.s;
    int lw = s / 10 > 1 ? s / 10 : 1;
    int top = FIRST_VISIBLE - 2;
    for (int y = top; y < FIELD_H; y++)
        for (int x = 0; x < FIELD_W; x++) {
            int k = g.cell(x, y);
            if (!k)
                continue;
            unsigned c = piece_color(ST_NEON, k);
            int px = l.fx + x * s + dx, py = l.fy + (y - FIRST_VISIBLE) * s + dy;
            p.fill_alpha(px + 1, py + 1, s - 2, s - 2, c, 50);
            if (x == 0 || g.cell(x - 1, y) != k)
                p.glow_line(px, py, px, py + s, c, lw);
            if (x == FIELD_W - 1 || g.cell(x + 1, y) != k)
                p.glow_line(px + s, py, px + s, py + s, c, lw);
            if (y == top || g.cell(x, y - 1) != k)
                p.glow_line(px, py, px + s, py, c, lw);
            if (y == FIELD_H - 1 || g.cell(x, y + 1) != k)
                p.glow_line(px, py + s, px + s, py + s, c, lw);
        }
}

void View::draw_stats(Painter& p, const Layout& l, const Game& g, int players, int wins)
{
    int s = l.s;
    int x = l.hold_x, y = l.fy + s * 45 / 10;
    int lh = s * 42 / 100, vh = s * 62 / 100;
    const char* lab[4];
    char v[4][32];
    stats_strings(g, wins, lab, v);
    (void)players;
    bool neon = style() == ST_NEON;
    p.set_backdrop(bg());
    for (int i = 0; i < 4; i++) {
        p.text(x, y, lh, lab[i], dim_text());
        p.text(x, y + lh + s / 4, vh, v[i], text_color(), neon);
        y += s * 16 / 10;
    }
}

void View::draw_popups(Painter& p, const Layout& l, int player, int64_t now, bool big)
{
    const Fx& f = fx_[player];
    int s = l.s;
    int y = l.fy + s * 115 / 10;
    bool neon = style() == ST_NEON;
    for (int i = 0; i < f.popup_n; i++) {
        const Popup& pp = f.popups[i];
        int a = fade(now, pp.born, pp.life);
        if (!a || pp.big != big)
            continue;
        if (pp.big) {
            /* Across the middle of the field. */
            int h = s * 9 / 10;
            unsigned c = p.fancy() ? mix(field_bg(), accent(), a) : accent();
            int cy = l.fy + 8 * s;
            p.text_centered(l.fx + 5 * s, cy, h, pp.text[0], c, neon);
            p.text_centered(l.fx + 5 * s, cy + h * 3 / 2, h, pp.text[1], c, neon);
            continue;
        }
        unsigned c = p.fancy() ? mix(bg(), text_color(), a) : (a > 60 ? text_color() : dim_text());
        unsigned c2 = p.fancy() ? mix(bg(), accent(), a) : accent();
        int h = s * 48 / 100;
        for (int k = 0; k < 3; k++) {
            if (!pp.text[k][0])
                continue;
            p.text(l.hold_x, y, h, pp.text[k], k == 0 ? c2 : c, neon && k == 0);
            y += h * 17 / 10;
        }
        y += s / 2;
        if (y > l.fy + 19 * s)
            break;
    }
}

void View::draw_particles(Painter& p, int64_t now)
{
    int w = 0;
    bool fancy = p.fancy();
    if (fancy)
        ((GLPainter&)p).additive(true);
    for (int i = 0; i < part_n_; i++) {
        Particle& q = parts_[i];
        int t = since(now, q.born);
        if (t >= q.life)
            continue;
        parts_[w++] = q;
        float ft = (float)t;
        float x = q.x + q.vx * ft;
        float y = q.y + q.vy * ft + 0.0000035f * ft * ft * q.size * 40.0f;
        int a = 255 - t * 255 / q.life;
        int sz = (int)q.size + 1;
        if (fancy) {
            GLPainter& gl = (GLPainter&)p;
            gl.fill_alpha_f(x - sz, y - sz, (float)(2 * sz), (float)(2 * sz), q.rgb, a / 3);
            gl.fill_alpha_f(x - sz / 2.0f, y - sz / 2.0f, (float)sz, (float)sz,
                            lighter(q.rgb, 120), a);
        } else if (a > 80) {
            p.fill((int)x - sz / 2, (int)y - sz / 2, sz, sz, q.rgb);
        }
    }
    part_n_ = w;
    if (fancy)
        ((GLPainter&)p).additive(false);
}

void View::draw_side(Painter& p, const Layout& l, const Game& g, int player, int64_t now,
                     int players, int wins, unsigned mask)
{
    int s = l.s;
    bool neon = style() == ST_NEON;
    int lh = s * 45 / 100;
    if (mask & Z_HOLD) {
        p.set_backdrop(bg());
        p.text(l.hold_x, l.fy - lh - s / 4, lh, "HOLD", dim_text());
        if (neon) {
            p.frame(l.hold_x, l.fy, s * 46 / 10, s * 3, 0x203070, 1);
        } else {
            p.fill(l.hold_x, l.fy, s * 46 / 10, s * 3, field_bg());
            p.set_backdrop(field_bg());
        }
        if (g.hold()) {
            int hs = s * 8 / 10;
            /* Used for this piece: greyed. Without blending, drawn grey. */
            bool grey = g.hold_used() && !p.fancy();
            draw_piece_at(p, grey ? (int)K_GARBAGE : g.hold(), l.hold_x + s * 23 / 10,
                          l.fy + s * 3 / 2, hs, g.hold());
            if (g.hold_used() && p.fancy())
                p.fill_alpha(l.hold_x, l.fy, s * 46 / 10, s * 3, neon ? 0x000000 : field_bg(),
                             150);
        }
    }
    if (mask & Z_NEXT) {
        p.set_backdrop(bg());
        p.text(l.next_x, l.fy - lh - s / 4, lh, "NEXT", dim_text());
        if (neon) {
            p.frame(l.next_x, l.fy, s * 46 / 10, s * 13, 0x203070, 1);
        } else {
            p.fill(l.next_x, l.fy, s * 46 / 10, s * 13, field_bg());
            p.set_backdrop(field_bg());
        }
        for (int i = 0; i < NEXT_SHOWN; i++) {
            int ns = i == 0 ? s * 85 / 100 : s * 7 / 10;
            int cy = l.fy + s * 3 / 2 + i * s * 25 / 10 + (i ? s / 3 : 0);
            draw_piece_at(p, g.next(i), l.next_x + s * 23 / 10, cy, ns, g.next(i));
        }
    }
    p.set_backdrop(bg());
    if ((mask & Z_LABELS) && players == 2) {
        char who[24];
        sprintf(who, "PLAYER %d", player + 1);
        p.text(l.fx, l.fy - s * 3, s * 55 / 100, who, accent(), neon);
    }
    if (mask & Z_STATS)
        draw_stats(p, l, g, players, wins);
    if (mask & Z_POPUPS)
        draw_popups(p, l, player, now, false);
}

void View::draw_field(Painter& p, const Layout& l0, const Game& g, int player, int64_t now)
{
    Layout l = l0;
    Fx& f = fx_[player];
    int s = l.s;
    bool neon = style() == ST_NEON;
    /* Shaken: a little push that dies away. */
    int sa = fade(now, f.shake_at, 160);
    if (sa) {
        int amp = s * sa / 255 / 5;
        if (f.shake_dy)
            l.fy += amp;
        if (f.shake_dx)
            l.fx += (since(now, f.shake_at) / 30) % 2 ? amp : -amp;
    }

    /* The field. */
    draw_field_frame(p, l);
    p.set_backdrop(field_bg());

    /* Garbage on its way: a red bar by the field's left edge. */
    int inc = g.incoming();
    if (inc > 0) {
        int rows = inc < 20 ? inc : 20;
        int bw = s / 3 > 2 ? s / 3 : 2;
        int bx = l.fx - bw - (s / 5 > 2 ? s / 5 : 2) - 1;
        unsigned red = inc >= 8 ? 0xff3030 : 0xe07020;
        p.fill(bx, l.fy + (20 - rows) * s, bw, rows * s, red);
    }

    int dx = 0, dy = 0;
    /* Settled cells. */
    if (neon) {
        draw_neon_cells(p, l, g, dx, dy);
    } else {
        for (int y = FIRST_VISIBLE - 2; y < FIELD_H; y++)
            for (int x = 0; x < FIELD_W; x++) {
                int k = g.cell(x, y);
                if (k)
                    draw_cell(p, l.fx + x * s, l.fy + (y - FIRST_VISIBLE) * s, s, k, 255, false);
            }
    }

    /* Flashing rows, fresh from a clear. */
    int fa = fade(now, f.flash_at, 260);
    if (fa)
        for (int r = 0; r < f.flash_n; r++) {
            int y = l.fy + (f.flash_rows[r] - FIRST_VISIBLE) * s;
            p.fill_alpha(l.fx, y, 10 * s, s, 0xffffff, fa * 3 / 4);
        }

    /* The hard drop's streak. */
    int ta = fade(now, f.trail_at, 180);
    if (ta && f.trail_from > 0) {
        unsigned c = piece_color(style(), f.trail_kind);
        for (int i = 0; i < 4; i++) {
            int cx = f.trail_cells[i][0], cy = f.trail_cells[i][1];
            bool top = true;
            for (int k = 0; k < 4; k++)
                if (f.trail_cells[k][0] == cx && f.trail_cells[k][1] < cy)
                    top = false;
            if (!top)
                continue;
            int y0 = l.fy + (cy - f.trail_from - FIRST_VISIBLE) * s;
            int y1 = l.fy + (cy - FIRST_VISIBLE) * s;
            if (y0 < l.fy)
                y0 = l.fy;
            if (y1 > y0)
                p.fill_alpha(l.fx + cx * s + s / 6, y0, s - s / 3, y1 - y0, c, ta / 3);
        }
    }

    /* The falling piece and its ghost. */
    if (g.piece() != K_NONE && g.playing()) {
        int c[4][2];
        g.piece_cells(c);
        int gd = g.ghost_drop();
        unsigned col = piece_color(style(), g.piece());
        int i;
        if (prefs_ && prefs_->ghost && gd > 0) {
            if (neon) {
                int lw = s / 14 > 1 ? s / 14 : 1;
                unsigned gc = mix(0x000000, col, 110);
                for (i = 0; i < 4; i++) {
                    int px = l.fx + c[i][0] * s, py = l.fy + (c[i][1] + gd - FIRST_VISIBLE) * s;
                    p.frame(px + 2, py + 2, s - 4, s - 4, gc, lw);
                }
            } else {
                for (i = 0; i < 4; i++)
                    draw_cell(p, l.fx + c[i][0] * s, l.fy + (c[i][1] + gd - FIRST_VISIBLE) * s,
                              s, g.piece(), 255, true);
            }
        }
        int lock = g.lock_progress();
        for (i = 0; i < 4; i++) {
            int px = l.fx + c[i][0] * s, py = l.fy + (c[i][1] - FIRST_VISIBLE) * s;
            if (c[i][1] < FIRST_VISIBLE - 2)
                continue;
            if (neon) {
                int lw = s / 10 > 1 ? s / 10 : 1;
                p.fill_alpha(px + 1, py + 1, s - 2, s - 2, col, 80);
                for (int d = 0; d < 4; d++) {
                    int nx = c[i][0] + (d == 0 ? -1 : d == 1 ? 1 : 0);
                    int ny = c[i][1] + (d == 2 ? -1 : d == 3 ? 1 : 0);
                    bool inside = false;
                    for (int k = 0; k < 4; k++)
                        if (c[k][0] == nx && c[k][1] == ny)
                            inside = true;
                    if (inside)
                        continue;
                    unsigned lc = lighter(col, 40);
                    if (d == 0)
                        p.glow_line(px, py, px, py + s, lc, lw);
                    else if (d == 1)
                        p.glow_line(px + s, py, px + s, py + s, lc, lw);
                    else if (d == 2)
                        p.glow_line(px, py, px + s, py, lc, lw);
                    else
                        p.glow_line(px, py + s, px + s, py + s, lc, lw);
                }
            } else {
                draw_cell(p, px, py, s, g.piece(), 255, false);
                if (lock > 0 && p.fancy())
                    p.fill_alpha(px, py, s, s, 0x000000, lock * 120 / LOCK_DELAY);
            }
        }
    }

    /* The piece just locked, a flash of white. */
    int la = fade(now, f.lock_at, 140);
    if (la && prefs_ && prefs_->effects && p.fancy())
        for (int i = 0; i < 4; i++) {
            int px = l.fx + f.lock_cells[i][0] * s;
            int py = l.fy + (f.lock_cells[i][1] - FIRST_VISIBLE) * s;
            if (f.lock_cells[i][1] >= FIRST_VISIBLE - 2)
                p.fill_alpha(px, py, s, s, 0xffffff, la / 3);
        }

    if (g.over() && p.fancy())
        p.fill_alpha(l.fx, l.fy, 10 * s, 20 * s, 0x000000, 150);
    draw_popups(p, l, player, now, true);
    p.set_backdrop(bg());
}

void View::draw_overlay_box(Painter& p, int x, int y, int w, int h)
{
    if (p.fancy()) {
        p.fill_alpha(x, y, w, h, 0x000000, 200);
    } else {
        p.fill(x, y, w, h, style() == ST_NEON ? 0x000000 : 0x14161c);
    }
    p.set_backdrop(style() == ST_NEON ? 0x000000 : 0x14161c);
    int b = h / 80 > 1 ? h / 80 : 1;
    if (style() == ST_NEON) {
        p.glow_line(x, y, x + w, y, accent(), b);
        p.glow_line(x, y + h, x + w, y + h, accent(), b);
        p.glow_line(x, y, x, y + h, accent(), b);
        p.glow_line(x + w, y, x + w, y + h, accent(), b);
    } else {
        p.frame(x, y, w, h, 0x9aa2b2, b + 1);
    }
}

/* The menu in s.items, centred, starting at y = top. */
void View::draw_menu(Painter& p, int w, int h, const Scene& s, int top)
{
    int u = h / 25 < w / 24 ? h / 25 : w / 24;
    int ih = u * 7 / 10;
    bool neon = style() == ST_NEON;
    for (int i = 0; i < s.item_count; i++) {
        int y = top + i * u * 16 / 10;
        bool sel = i == s.selected;
        unsigned c = sel ? accent() : text_color();
        p.text_centered(w / 2, y, ih, s.items[i], c, neon && sel);
        if (sel) {
            int tw = Painter::text_width(ih, s.items[i]);
            p.text(w / 2 - tw / 2 - ih * 2, y, ih, ">", c, neon);
            p.text(w / 2 + tw / 2 + ih, y, ih, "<", c, neon);
        }
    }
}

void View::draw_title(Painter& p, int w, int h, const Scene& s, int64_t now)
{
    int u = h / 25 < w / 24 ? h / 25 : w / 24;
    bool neon = style() == ST_NEON;
    /* Pieces drifting down behind it all (standing still without GL,
     * where every frame costs). */
    for (int i = 0; i < 9; i++) {
        int kind = K_I + (i * 3) % 7;
        int speed = 9000 + (i * 2731) % 7000;
        int64_t t = ((p.fancy() ? now : 4000) + (int64_t)i * 1777) % speed;
        int y = (int)(t * (h + 6 * u) / speed) - 3 * u;
        int x = (i * 2 + 1) * w / 18 - u;
        unsigned c = piece_color(style(), kind);
        int c4[4][2];
        Game::shape(kind, i % 4, c4);
        for (int k = 0; k < 4; k++) {
            int px = x + c4[k][0] * u, py = y + c4[k][1] * u;
            if (neon)
                p.frame(px, py, u, u, darker(c, 140), 1);
            else
                p.fill(px + 1, py + 1, u - 2, u - 2, mix(bg(), c, 70));
        }
    }
    int th = u * 4;
    int ty = h / 2 - u * 9;
    if (ty < u)
        ty = u;
    p.text_centered(w / 2, ty, th, "TTR", accent(), neon);
    p.text_centered(w / 2, ty + th + u, u, "FALLING BLOCK GAME", text_color(), neon);
    draw_menu(p, w, h, s, ty + th + u * 4);
}

void View::draw_scores(Painter& p, int w, int h, const Scene& s)
{
    int u = h / 25 < w / 30 ? h / 25 : w / 30;
    bool neon = style() == ST_NEON;
    int th = u, rh = u * 55 / 100;
    p.text_centered(w / 2, u * 2, th, "HIGH SCORES", accent(), neon);
    for (int m = 0; m < 2; m++) {
        int mode = m == 0 ? M_MARATHON : M_SPRINT;
        int cx = m == 0 ? w / 4 : w * 3 / 4;
        int x0 = cx - u * 6;
        int y = u * 5;
        p.text_centered(cx, y, u * 7 / 10, m == 0 ? "MARATHON" : "40 LINES", text_color(), neon);
        y += u * 2;
        int n = s.scores ? s.scores->count(mode) : 0;
        if (n == 0)
            p.text_centered(cx, y, rh, "NO SCORES YET", dim_text());
        for (int i = 0; i < n; i++) {
            const Score& sc = s.scores->at(mode, i);
            bool fresh = mode == s.new_mode && i == s.new_rank;
            unsigned c = fresh ? accent() : text_color();
            char buf[64];
            sprintf(buf, "%2d", i + 1);
            p.text(x0, y, rh, buf, dim_text());
            p.text(x0 + rh * 3, y, rh, sc.name[0] ? sc.name : "-", c, neon && fresh);
            if (mode == M_SPRINT)
                format_time(buf, sc.ms);
            else
                sprintf(buf, "%ld", sc.score);
            p.text(x0 + u * 12 - Painter::text_width(rh, buf), y, rh, buf, c, neon && fresh);
            y += rh * 2;
        }
    }
}

/* ---- what changed (XPainter draws only that) ---- */

namespace {

unsigned fnv(unsigned h, const void* data, int n)
{
    const unsigned char* b = (const unsigned char*)data;
    for (int i = 0; i < n; i++) {
        h ^= b[i];
        h *= 16777619u;
    }
    return h;
}

unsigned fnv_int(unsigned h, long v)
{
    return fnv(h, &v, (int)sizeof(v));
}

const unsigned k_zones[5] = {1, 2, 8, 16, 32};    /* hold, next, stats, popups, field */

unsigned fnv_str(unsigned h, const char* str)
{
    return str ? fnv(h, str, (int)strlen(str) + 1) : fnv_int(h, -1);
}

} /* namespace */

void View::stats_strings(const Game& g, int wins, const char** lab, char v[4][32]) const
{
    char t[32];
    format_time(t, g.time_ms());
    double secs = g.time_ms() / 1000.0;
    double pps = secs > 0.5 ? g.pieces() / secs : 0.0;
    if (g.mode() == M_MARATHON) {
        lab[0] = "SCORE";
        sprintf(v[0], "%ld", g.score());
        lab[1] = "LEVEL";
        sprintf(v[1], "%d", g.level());
        lab[2] = "LINES";
        sprintf(v[2], "%d", g.lines());
        lab[3] = "TIME";
        sprintf(v[3], "%s", t);
    } else if (g.mode() == M_SPRINT) {
        lab[0] = "TIME";
        sprintf(v[0], "%s", t);
        lab[1] = "LINES LEFT";
        sprintf(v[1], "%d", SPRINT_LINES - g.lines() > 0 ? SPRINT_LINES - g.lines() : 0);
        lab[2] = "PIECES";
        sprintf(v[2], "%d", g.pieces());
        lab[3] = "PER SECOND";
        sprintf(v[3], "%.2f", pps);
    } else {
        lab[0] = "WINS";
        sprintf(v[0], "%d", wins);
        lab[1] = "SENT";
        sprintf(v[1], "%d", g.attack_sent());
        lab[2] = "PER SECOND";
        sprintf(v[2], "%.2f", pps);
        lab[3] = "TIME";
        sprintf(v[3], "%s", t);
    }
}

void View::zone_rect(const Layout& l, unsigned zone, int* x, int* y, int* w, int* h) const
{
    int s = l.s, side = s * 46 / 10, edge = s / 5 > 2 ? s / 5 : 2;
    switch (zone) {
    case Z_HOLD:
        *x = l.hold_x;
        *y = l.fy - s;
        *w = side;
        *h = 4 * s;
        break;
    case Z_NEXT:
        *x = l.next_x;
        *y = l.fy - s;
        *w = side;
        *h = 14 * s;
        break;
    case Z_STATS:
        *x = l.hold_x;
        *y = l.fy + 4 * s;
        *w = l.fx - s * 6 / 10 - l.hold_x;
        *h = s * 72 / 10;
        break;
    case Z_POPUPS:
        *x = l.hold_x;
        *y = l.fy + s * 112 / 10;
        *w = l.fx - s * 6 / 10 - l.hold_x;
        *h = 9 * s;
        break;
    default:    /* Z_FIELD: the walls, the rows above, the garbage bar, room to shake */
        *x = l.fx - s * 6 / 10;
        *y = l.fy - 2 * s - edge;
        *w = 10 * s + s * 6 / 10 + 2 * edge;
        *h = 22 * s + 2 * edge + s / 4;
        break;
    }
    if (zone != Z_FIELD) {
        /* The strokes reach a little past where text starts. */
        int m = s / 4 > 2 ? s / 4 : 2;
        *x -= m;
        *w += m;
        *y -= m / 2;
        *h += m;
    }
}

unsigned View::zone_sig(const Game& g, int player, unsigned zone, int wins, int64_t now) const
{
    unsigned h = 2166136261u;
    int i;
    switch (zone) {
    case Z_HOLD:
        h = fnv_int(h, g.hold());
        h = fnv_int(h, g.hold_used());
        break;
    case Z_NEXT:
        for (i = 0; i < NEXT_SHOWN; i++)
            h = fnv_int(h, g.next(i));
        break;
    case Z_STATS: {
        const char* lab[4];
        char v[4][32];
        stats_strings(g, wins, lab, v);
        for (i = 0; i < 4; i++) {
            h = fnv_str(h, lab[i]);
            /* The clock (and what follows from it) ten times a second. */
            if (strcmp(lab[i], "TIME") && strcmp(lab[i], "PER SECOND"))
                h = fnv_str(h, v[i]);
        }
        h = fnv_int(h, (long)(g.time_ms() / 100));
        break;
    }
    case Z_POPUPS: {
        const Fx& f = fx_[player];
        for (i = 0; i < f.popup_n; i++) {
            const Popup& pp = f.popups[i];
            int a = fade(now, pp.born, pp.life);
            if (!a || pp.big)
                continue;
            h = fnv_int(h, a > 60);
            for (int k = 0; k < 3; k++)
                h = fnv_str(h, pp.text[k]);
        }
        break;
    }
    default: {
        const Fx& f = fx_[player];
        for (int y = FIRST_VISIBLE - 2; y < FIELD_H; y++)
            for (int x = 0; x < FIELD_W; x++)
                h = fnv_int(h, g.cell(x, y));
        h = fnv_int(h, g.piece());
        if (g.piece() != K_NONE) {
            int c[4][2];
            g.piece_cells(c);
            h = fnv(h, c, (int)sizeof(c));
            h = fnv_int(h, prefs_ && prefs_->ghost ? g.ghost_drop() : -1);
        }
        h = fnv_int(h, g.playing());
        h = fnv_int(h, g.over());
        h = fnv_int(h, g.incoming());
        h = fnv_int(h, fade(now, f.flash_at, 260));
        h = fnv_int(h, fade(now, f.trail_at, 180));
        h = fnv_int(h, fade(now, f.shake_at, 160) ? since(now, f.shake_at) : -1);
        for (i = 0; i < f.popup_n; i++)
            if (f.popups[i].big)
                h = fnv_int(h, fade(now, f.popups[i].born, f.popups[i].life));
        break;
    }
    }
    return h;
}

void View::invalidate()
{
    full_key_ = 0;
}

void View::draw_overlays(Painter& p, int w, int h, const Scene& s, int64_t now)
{
    int i;
    Layout l0;
    layout(w, h, s.players, 0, &l0);
    int u = l0.s;
    bool neon = style() == ST_NEON;
    p.set_backdrop(bg());
    if (s.screen == SC_COUNTDOWN) {
        char c[16];
        if (s.countdown > 0)
            sprintf(c, "%d", s.countdown);
        else
            strcpy(c, "GO");
        for (i = 0; i < s.players; i++) {
            Layout l;
            layout(w, h, s.players, i, &l);
            p.set_backdrop(field_bg());
            p.text_centered(l.fx + 5 * u, l.fy + 7 * u, u * 3, c, accent(), neon);
        }
        p.set_backdrop(bg());
    } else if (s.screen == SC_PAUSED || s.screen == SC_OVER || s.screen == SC_NAME) {
        int lines = 0;
        for (i = 0; i < 4; i++)
            if (s.lines[i])
                lines++;
        int items = s.screen == SC_NAME ? 2 : s.item_count;
        int bh = u * 3 + lines * u * 12 / 10 + items * u * 16 / 10 + u * 2;
        int bw = u * 20;
        if (bw > w - 2 * u)
            bw = w - 2 * u;
        int bx = (w - bw) / 2, by = (h - bh) / 2;
        draw_overlay_box(p, bx, by, bw, bh);
        int y = by + u;
        if (s.heading)
            p.text_centered(w / 2, y, u, s.heading, accent(), neon);
        y += u * 2;
        for (i = 0; i < 4; i++)
            if (s.lines[i]) {
                p.text_centered(w / 2, y, u * 55 / 100, s.lines[i], text_color());
                y += u * 12 / 10;
            }
        if (s.screen == SC_NAME) {
            char buf[40];
            sprintf(buf, "%s%s", s.name ? s.name : "", (now / 400) % 2 ? "_" : " ");
            y += u / 2;
            p.text_centered(w / 2, y, u * 8 / 10, buf, accent(), neon);
            y += u * 16 / 10;
            p.text_centered(w / 2, y, u * 45 / 100, "TYPE A NAME, ENTER TO KEEP IT",
                            dim_text());
        } else {
            y += u / 2;
            int ih = u * 7 / 10;
            for (i = 0; i < s.item_count; i++) {
                bool sel = i == s.selected;
                unsigned c = sel ? accent() : text_color();
                p.text_centered(w / 2, y, ih, s.items[i], c, neon && sel);
                if (sel) {
                    int tw = Painter::text_width(ih, s.items[i]);
                    p.text(w / 2 - tw / 2 - ih * 2, y, ih, ">", c, neon);
                    p.text(w / 2 + tw / 2 + ih, y, ih, "<", c, neon);
                }
                y += u * 16 / 10;
            }
        }
        p.set_backdrop(bg());
    }
}

/* Everything that is not a game's moving part: when it changes, all
 * is drawn again. */
unsigned View::scene_key(const Painter& p, int w, int h, const Scene& s, int64_t now) const
{
    unsigned k = 2166136261u;
    int i;
    k = fnv_int(k, (long)(size_t)&p);
    k = fnv_int(k, w);
    k = fnv_int(k, h);
    k = fnv_int(k, style());
    k = fnv_int(k, prefs_ ? (prefs_->effects ? 1 : 0) + (prefs_->ghost ? 2 : 0) : 0);
    k = fnv_int(k, s.screen);
    k = fnv_int(k, s.players);
    k = fnv_int(k, s.selected);
    k = fnv_int(k, s.item_count);
    for (i = 0; i < s.item_count; i++)
        k = fnv_str(k, s.items[i]);
    k = fnv_str(k, s.heading);
    for (i = 0; i < 4; i++)
        k = fnv_str(k, s.lines[i]);
    k = fnv_int(k, s.countdown);
    k = fnv_str(k, s.hint);
    k = fnv_int(k, s.new_mode * 100 + s.new_rank);
    k = fnv_int(k, s.wins[0] * 1000 + s.wins[1]);
    if (s.screen == SC_NAME) {
        k = fnv_str(k, s.name);
        k = fnv_int(k, (long)((now / 400) % 2));
    }
    if (s.screen != SC_PLAY && s.screen != SC_TITLE && s.screen != SC_SCORES)
        for (i = 0; i < s.players && i < 2; i++)
            if (s.game[i])
                k = fnv_int(k, (long)s.game[i]->version());
    return k ? k : 1;
}

bool View::draw(Painter& p, int w, int h, const Scene& s, int64_t now)
{
    int i;
    bool fancy = p.fancy();
    bool play = s.screen == SC_PLAY;
    sparks_ = fancy;
    unsigned key = scene_key(p, w, h, s, now);
    if (!fancy && key == full_key_ && !play)
        return false;       /* nothing to do */
    bool full = fancy || key != full_key_;
    p.begin(w, h);
    if (full) {
        p.damage_all();
        draw_background(p, w, h, now);
        if (s.screen == SC_TITLE) {
            draw_title(p, w, h, s, now);
        } else if (s.screen == SC_SCORES) {
            draw_scores(p, w, h, s);
        } else {
            for (i = 0; i < s.players && i < 2; i++) {
                Layout l;
                layout(w, h, s.players, i, &l);
                last_[i] = l;
                have_layout_[i] = true;
                if (!s.game[i])
                    continue;
                draw_side(p, l, *s.game[i], i, now, s.players, s.wins[i], Z_ALL);
                draw_field(p, l, *s.game[i], i, now);
                for (int z = 0; z < Z_COUNT; z++)
                    zone_sig_[i][z] = zone_sig(*s.game[i], i, k_zones[z], s.wins[i], now);
            }
            if (fancy)
                draw_particles(p, now);
            draw_overlays(p, w, h, s, now);
        }
        if (s.hint) {
            int u = h / 25 < w / 24 ? h / 25 : w / 24;
            int hh = u * 38 / 100 > 6 ? u * 38 / 100 : 6;
            p.set_backdrop(bg());
            p.text_centered(w / 2, h - hh * 2, hh, s.hint, dim_text());
        }
        full_key_ = key;
        p.end();
        return true;
    }
    /* Playing, nothing round it changed: the zones whose contents did. */
    bool any = false;
    for (i = 0; i < s.players && i < 2; i++) {
        if (!s.game[i])
            continue;
        const Layout& l = last_[i];
        for (int z = 0; z < Z_COUNT; z++) {
            unsigned zone = k_zones[z];
            unsigned sig = zone_sig(*s.game[i], i, zone, s.wins[i], now);
            if (sig == zone_sig_[i][z])
                continue;
            zone_sig_[i][z] = sig;
            int x, y, zw, zh;
            zone_rect(l, zone, &x, &y, &zw, &zh);
            p.clip(x, y, zw, zh);
            p.fill(x, y, zw, zh, bg());
            if (zone == Z_FIELD)
                draw_field(p, l, *s.game[i], i, now);
            else
                draw_side(p, l, *s.game[i], i, now, s.players, s.wins[i], zone);
            p.unclip();
            p.damage(x, y, zw, zh);
            any = true;
        }
    }
    p.end();
    return any;
}

} /* namespace ttrf */
