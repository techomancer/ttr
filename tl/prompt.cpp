/*
 * tl/prompt.cpp - an input line drawn under a terminal's output; see
 * prompt.h.
 */
#include "prompt.h"
#include "input.h"
#include "unicode.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace tl {

namespace {

enum { HISTORY_MAX = 100, PREFIX = 2, TAB = 4 };

/* One code point at s[i], its length in *len (1 for a bad byte, which
 * then counts as U+FFFD). */
uint32_t decode(const char* s, size_t n, size_t i, size_t* len)
{
    unsigned char c = (unsigned char)s[i];
    uint32_t cp;
    size_t l, k;
    if (c < 0x80) {
        *len = 1;
        return c;
    }
    if ((c & 0xe0) == 0xc0) {
        cp = c & 0x1f;
        l = 2;
    } else if ((c & 0xf0) == 0xe0) {
        cp = c & 0x0f;
        l = 3;
    } else if ((c & 0xf8) == 0xf0) {
        cp = c & 0x07;
        l = 4;
    } else {
        *len = 1;
        return 0xfffd;
    }
    if (i + l > n) {
        *len = 1;
        return 0xfffd;
    }
    for (k = 1; k < l; k++) {
        unsigned char d = (unsigned char)s[i + k];
        if ((d & 0xc0) != 0x80) {
            *len = 1;
            return 0xfffd;
        }
        cp = (cp << 6) | (d & 0x3f);
    }
    *len = l;
    return cp;
}

bool word_char(uint32_t cp)
{
    return (cp >= '0' && cp <= '9') || (cp >= 'a' && cp <= 'z') || (cp >= 'A' && cp <= 'Z') ||
           cp == '_' || cp >= 0x80;
}

void cup(Buffer& o, long row, long col)
{
    o.append("\033[");
    o.append_int(row + 1);
    o.append_byte(';');
    o.append_int(col + 1);
    o.append_byte('H');
}

} /* namespace */

Prompt::Prompt()
    : term_(0), caret_(0), goal_col_(-1), drawn_(false), hidden_(false), anchor_(0), top_(0), lines_(0),
      nlines_(0), lines_cap_(0), caret_row_(0), caret_col_(0), hist_(0), nhist_(0),
      hist_pos_(0)
{
    memset(&saved_, 0, sizeof(saved_));
}

Prompt::~Prompt()
{
    if (term_ && anchor_)
        term_->grid().anchor_free(anchor_);
    free(lines_);
    for (int i = 0; i < nhist_; i++)
        free(hist_[i]);
    free(hist_);
}

void Prompt::attach(Terminal* t)
{
    if (t == term_)
        return;
    erase();
    if (term_ && anchor_)
        term_->grid().anchor_free(anchor_);
    anchor_ = 0;
    term_ = t;
    draw();
}

void Prompt::output(const char* s, size_t n)
{
    if (!term_)
        return;
    erase();
    term_->feed((const uint8_t*)s, n);
    draw();
}

void Prompt::redraw()
{
    erase();
    draw();
}

void Prompt::hide()
{
    erase();
    hidden_ = true;
}

void Prompt::show()
{
    hidden_ = false;
    draw();
}

void Prompt::forget()
{
    drawn_ = false;
    if (term_ && anchor_)
        term_->grid().anchor_free(anchor_);
    anchor_ = 0;
    draw();
}

void Prompt::changed()
{
    if (drawn_)
        redraw();
}

void Prompt::set_header(const char* utf8, const char* sgr)
{
    header_.clear();
    header_sgr_.clear();
    if (utf8)
        header_.append(utf8);
    if (sgr)
        header_sgr_.append(sgr);
    changed();
}

void Prompt::set_hint(const char* utf8)
{
    hint_.clear();
    if (utf8)
        hint_.append(utf8);
    changed();
}

/* ---- layout ---- */

int Prompt::width_of(uint32_t cp, int col) const
{
    if (cp == '\t')
        return TAB - col % TAB;
    if (cp < 0x20 || cp == 0x7f)
        return 0;
    return unicode_width(cp, term_ ? term_->ambiguous_wide() : false);
}

int Prompt::input_width() const
{
    int w = (term_ ? term_->cols() : 80) - PREFIX;
    return w < 1 ? 1 : w;
}

/* The text in rows of at most width columns, broken at line ends and
 * where the next character does not fit; the caret's row and column. A
 * caret after a full row starts the next. */
int Prompt::layout(int width)
{
    const char* s = text_.c_str();
    size_t n = text_.size(), i = 0, a = 0;
    int col = 0;
    nlines_ = 0;
    caret_row_ = caret_col_ = 0;
    for (;;) {
        if (i == caret_) {
            caret_row_ = nlines_;
            caret_col_ = col;
        }
        uint32_t cp = 0;
        size_t len = 0;
        bool end = i >= n;
        if (!end)
            cp = decode(s, n, i, &len);
        int w = end || cp == '\n' ? 0 : width_of(cp, col);
        bool wrap = !end && cp != '\n' && col > 0 && col + w > width;
        if (end || cp == '\n' || wrap) {
            if (nlines_ == lines_cap_) {
                int nc = lines_cap_ ? lines_cap_ * 2 : 16;
                Line* nl = (Line*)realloc(lines_, (size_t)nc * sizeof(Line));
                if (!nl)
                    return nlines_;
                lines_ = nl;
                lines_cap_ = nc;
            }
            lines_[nlines_].a = a;
            lines_[nlines_].b = i;
            nlines_++;
            if (end)
                break;
            col = 0;
            if (wrap) {
                a = i;      /* the character goes on the next row */
                continue;
            }
            i += len;
            a = i;
            continue;
        }
        col += w;
        i += len;
    }
    /* At the end of a full row: on a new one. */
    if (caret_col_ >= width && caret_row_ == nlines_ - 1) {
        if (nlines_ == lines_cap_) {
            Line* nl = (Line*)realloc(lines_, (size_t)(lines_cap_ + 1) * sizeof(Line));
            if (!nl)
                return nlines_;
            lines_ = nl;
            lines_cap_++;
        }
        lines_[nlines_].a = lines_[nlines_].b = n;
        nlines_++;
        caret_row_++;
        caret_col_ = 0;
    }
    return nlines_;
}

int Prompt::layout_rows(int width, int* caret_row, int* caret_col)
{
    int n = layout(width);
    *caret_row = caret_row_;
    *caret_col = caret_col_;
    return n;
}

/* ---- drawing ---- */

bool Prompt::row_blank(uint64_t abs) const
{
    const Grid& g = term_->grid();
    if (abs < g.base() || abs >= g.base() + g.total_rows())
        return true;
    const Row& r = g.abs_row(abs);
    for (int x = 0; x < r.cols; x++)
        if (!r.cells[x].is_empty() && r.cells[x].cp() != ' ')
            return false;
    return true;
}

void Prompt::draw()
{
    if (!term_ || drawn_ || hidden_ || term_->alt_screen())
        return;
    Grid& g = term_->grid();
    int rows = term_->rows(), cols = term_->cols();
    /* Too small to hold a row of it and the output's end. */
    if (rows < 3 || cols < PREFIX + 2)
        return;
    saved_ = term_->cursor();
    uint64_t at = g.active_top() + (uint64_t)saved_.y;
    if (anchor_)
        g.anchor_set(anchor_, at, saved_.x);
    else
        anchor_ = g.anchor_new(at, saved_.x);

    /* What goes between the output's end and the input: a line end,
     * a blank line, the header. The output's end must stay on the
     * screen for erase() to find it, with a row of input under it: the
     * blank line goes if it does not fit, then the header. */
    bool newline = saved_.x > 0 || saved_.pending_wrap;
    uint64_t start = at + (newline ? 1 : 0);
    bool blank = start > g.base() && !row_blank(start - 1);
    int header_rows = 0;
    if (header_.size()) {
        const char* h = header_.c_str();
        size_t hn = header_.size(), i = 0;
        int col = 0;
        header_rows = 1;
        while (i < hn) {
            size_t len;
            uint32_t cp = decode(h, hn, i, &len);
            if (cp == '\n') {
                header_rows++;
                col = 0;
            } else if (cp >= 0x20 && cp != 0x7f) {
                int w = width_of(cp, col);
                if (col + w > cols) {
                    header_rows++;
                    col = 0;
                }
                col += w;
            }
            i += len;
        }
    }
    int pre = (newline ? 1 : 0) + (blank ? 1 : 0);
    if (pre + header_rows + 1 > rows && blank && pre - 1 + header_rows + 1 <= rows) {
        blank = false;
        pre--;
    }
    bool header = header_rows > 0 && pre + header_rows + 1 <= rows;
    if (!header)
        header_rows = 0;
    if (pre + 1 > rows && blank) {
        blank = false;
        pre--;
    }

    Buffer o;
    o.append("\033[0m");
    if (newline)
        o.append("\r\n");
    if (blank)
        o.append("\r\n");
    if (header) {
        const char* h = header_.c_str();
        size_t hn = header_.size(), i = 0;
        o.append("\033[0;");
        o.append(header_sgr_.size() ? header_sgr_.c_str() : "1");
        o.append_byte('m');
        while (i < hn) {
            size_t len;
            uint32_t cp = decode(h, hn, i, &len);
            if (cp == '\n')
                o.append("\033[K\r\n");
            else if (cp >= 0x20 && cp != 0x7f)
                o.append(h + i, len);
            i += len;
        }
        o.append("\033[0m\r\n");
    }

    /* The input: the rows around the caret that fit. */
    int width = input_width();
    int nl = layout(width);
    int fit = rows - header_rows - pre;
    if (fit < 1)
        fit = 1;
    if (caret_row_ < top_)
        top_ = caret_row_;
    if (caret_row_ >= top_ + fit)
        top_ = caret_row_ - fit + 1;
    if (top_ > nl - fit)
        top_ = nl - fit;
    if (top_ < 0)
        top_ = 0;
    int last = top_ + fit < nl ? top_ + fit - 1 : nl - 1;
    const char* s = text_.c_str();
    for (int r = top_; r <= last; r++) {
        if (r > top_)
            o.append("\r\n");
        o.append(r == 0 ? "\033[1m> " : "\033[1m  ");
        int col = 0;
        size_t i = lines_[r].a;
        while (i < lines_[r].b) {
            size_t len;
            uint32_t cp = decode(s, text_.size(), i, &len);
            int w = width_of(cp, col);
            if (cp == '\t') {
                for (int k = 0; k < w; k++)
                    o.append_byte(' ');
            } else if (w > 0 || cp >= 0x20) {
                o.append(s + i, len);
            }
            col += w;
            i += len;
        }
        if (text_.size() == 0 && hint_.size()) {
            /* The hint, cut to the row. */
            const char* h = hint_.c_str();
            size_t hn = hint_.size(), k = 0;
            int hc = 0;
            o.append("\033[0;2m");
            while (k < hn) {
                size_t len;
                uint32_t cp = decode(h, hn, k, &len);
                int w = width_of(cp, hc);
                if (cp < 0x20 || hc + w > width)
                    break;
                o.append(h + k, len);
                hc += w;
                k += len;
            }
        }
        o.append("\033[0m");
    }
    term_->feed((const uint8_t*)o.data(), o.size());

    /* The terminal's cursor at the caret. */
    o.clear();
    int y = term_->cursor().y - (last - caret_row_);
    if (y < 0)
        y = 0;
    int x = PREFIX + caret_col_;
    if (x >= cols)
        x = cols - 1;
    cup(o, y, x);
    o.append("\033[?25h");
    term_->feed((const uint8_t*)o.data(), o.size());
    drawn_ = true;
}

/* The prompt's rows cleared, and the output's cursor back where the
 * output left it (the anchor carries its row through scrolling and
 * reflow). */
void Prompt::erase()
{
    if (!drawn_ || !term_)
        return;
    drawn_ = false;
    Grid& g = term_->grid();
    int rows = term_->rows(), cols = term_->cols();
    const Anchor* a = anchor_ ? g.anchor(anchor_) : 0;
    Buffer o;
    o.append("\033[?25l\033[0m");
    int x = 0, y = 0;
    bool pending = false;
    if (!a || a->lost || a->row < g.active_top() ||
        a->row >= g.active_top() + (uint64_t)rows) {
        /* Out of reach (it should not be): the output carries on at
         * the last row. */
        y = rows - 1;
        cup(o, y, 0);
        o.append("\033[K");
    } else {
        y = (int)(a->row - g.active_top());
        x = a->col < cols ? a->col : cols - 1;
        pending = saved_.pending_wrap && x == cols - 1;
        if (y + 1 < rows) {
            cup(o, y + 1, 0);
            o.append("\033[J");
        }
        if (!pending) {
            cup(o, y, x);
            o.append("\033[K");
        }
    }
    term_->feed((const uint8_t*)o.data(), o.size());
    Cursor c = saved_;
    c.x = x;
    c.y = y;
    c.pending_wrap = pending;
    term_->put_cursor(c);
}

/* ---- editing ---- */

size_t Prompt::next(size_t i) const
{
    const char* s = text_.c_str();
    size_t n = text_.size(), len;
    if (i >= n)
        return n;
    decode(s, n, i, &len);
    i += len;
    /* Combining marks stay with their character. */
    while (i < n) {
        uint32_t cp = decode(s, n, i, &len);
        if (cp == '\n' || cp == '\t' || width_of(cp, 0) != 0)
            break;
        i += len;
    }
    return i;
}

size_t Prompt::prev(size_t i) const
{
    const char* s = text_.c_str();
    size_t n = text_.size(), len;
    for (;;) {
        if (i == 0)
            return 0;
        i--;
        while (i > 0 && ((unsigned char)s[i] & 0xc0) == 0x80)
            i--;
        uint32_t cp = decode(s, n, i, &len);
        if (cp == '\n' || cp == '\t' || width_of(cp, 0) != 0)
            return i;
    }
}

size_t Prompt::word_left(size_t i) const
{
    const char* s = text_.c_str();
    size_t n = text_.size(), len;
    while (i > 0) {
        size_t p = prev(i);
        if (word_char(decode(s, n, p, &len)))
            break;
        i = p;
    }
    while (i > 0) {
        size_t p = prev(i);
        if (!word_char(decode(s, n, p, &len)))
            break;
        i = p;
    }
    return i;
}

size_t Prompt::word_right(size_t i) const
{
    const char* s = text_.c_str();
    size_t n = text_.size(), len;
    while (i < n && word_char(decode(s, n, i, &len)))
        i = next(i);
    while (i < n && !word_char(decode(s, n, i, &len)))
        i = next(i);
    return i;
}

size_t Prompt::line_start(size_t i) const
{
    const char* s = text_.c_str();
    while (i > 0 && s[i - 1] != '\n')
        i--;
    return i;
}

size_t Prompt::line_end(size_t i) const
{
    const char* s = text_.c_str();
    size_t n = text_.size();
    while (i < n && s[i] != '\n')
        i++;
    return i;
}

void Prompt::remove(size_t a, size_t b)
{
    if (a >= b)
        return;
    size_t n = text_.size();
    Buffer t;
    t.append(text_.c_str(), a);
    t.append(text_.c_str() + b, n - b);
    text_.clear();
    text_.append(t.c_str(), t.size());
    caret_ = a;
}

void Prompt::set_text(const char* utf8, size_t n)
{
    text_.clear();
    text_.append(utf8, n);
    caret_ = text_.size();
    goal_col_ = -1;
    changed();
}

void Prompt::insert(const char* utf8, size_t n)
{
    Buffer add;
    for (size_t i = 0; i < n; i++) {
        unsigned char c = (unsigned char)utf8[i];
        if (c == '\r') {
            add.append_byte('\n');
            if (i + 1 < n && utf8[i + 1] == '\n')
                i++;
        } else if (c == '\n' || c == '\t' || (c >= 0x20 && c != 0x7f)) {
            add.append_byte(c);
        }
    }
    if (!add.size())
        return;
    Buffer t;
    t.append(text_.c_str(), caret_);
    t.append(add.c_str(), add.size());
    t.append(text_.c_str() + caret_, text_.size() - caret_);
    text_.clear();
    text_.append(t.c_str(), t.size());
    caret_ += add.size();
    goal_col_ = -1;
    changed();
}

/* Up or down a row of the layout, keeping to the column the moves
 * started from. */
void Prompt::vertical(int dir)
{
    int width = input_width();
    layout(width);
    if (goal_col_ < 0)
        goal_col_ = caret_col_;
    int r = caret_row_ + dir;
    const char* s = text_.c_str();
    size_t i = lines_[r].a, end = lines_[r].b;
    int col = 0;
    while (i < end) {
        size_t len;
        int w = width_of(decode(s, text_.size(), i, &len), col);
        if (col + w > goal_col_)
            break;
        col += w;
        i = next(i);
    }
    caret_ = i > end ? end : i;
}

bool Prompt::history(int dir)
{
    int to = hist_pos_ + dir;
    if (to < 0 || to > nhist_)
        return true;
    if (hist_pos_ == nhist_) {
        draft_.clear();
        draft_.append(text_.c_str(), text_.size());
    }
    hist_pos_ = to;
    text_.clear();
    if (to == nhist_)
        text_.append(draft_.c_str(), draft_.size());
    else
        text_.append(hist_[to]);
    caret_ = text_.size();
    goal_col_ = -1;
    return true;
}

bool Prompt::key(int k, unsigned mods)
{
    bool ctrl = (mods & MOD_CTRL) != 0, alt = (mods & MOD_ALT) != 0;
    bool shift = (mods & MOD_SHIFT) != 0;
    size_t n = text_.size();
    if (k != KEY_UP && k != KEY_DOWN)
        goal_col_ = -1;
    switch (k) {
    case KEY_LEFT:
        caret_ = ctrl ? word_left(caret_) : prev(caret_);
        break;
    case KEY_RIGHT:
        caret_ = ctrl ? word_right(caret_) : next(caret_);
        break;
    case KEY_HOME:
        caret_ = ctrl ? 0 : line_start(caret_);
        break;
    case KEY_END:
        caret_ = ctrl ? n : line_end(caret_);
        break;
    case KEY_UP:
    case KEY_DOWN: {
        int dir = k == KEY_UP ? -1 : 1;
        int nl = layout(input_width());
        if ((dir < 0 && caret_row_ == 0) || (dir > 0 && caret_row_ >= nl - 1))
            history(dir);
        else
            vertical(dir);
        break;
    }
    case KEY_BACKSPACE:
        if (caret_ == 0)
            return true;
        remove(ctrl || alt ? word_left(caret_) : prev(caret_), caret_);
        break;
    case KEY_DELETE:
        if (caret_ >= n)
            return true;
        remove(caret_, ctrl ? word_right(caret_) : next(caret_));
        break;
    case KEY_ENTER:
    case KEY_KP_ENTER:
        if (!shift || ctrl || alt)
            return false;
        insert("\n", 1);
        return true;
    case KEY_TAB:
        if (mods)
            return false;
        insert("\t", 1);
        return true;
    default:
        return false;
    }
    changed();
    return true;
}

void Prompt::kill_to_end()
{
    size_t e = line_end(caret_);
    if (e == caret_ && e < text_.size())
        e++;            /* the line end itself */
    remove(caret_, e);
    goal_col_ = -1;
    changed();
}

void Prompt::kill_to_start()
{
    size_t a = line_start(caret_);
    if (a == caret_ && a > 0)
        a--;
    remove(a, caret_);
    goal_col_ = -1;
    changed();
}

void Prompt::commit()
{
    if (text_.size() &&
        (nhist_ == 0 || strcmp(hist_[nhist_ - 1], text_.c_str()) != 0)) {
        if (nhist_ == HISTORY_MAX) {
            free(hist_[0]);
            memmove(hist_, hist_ + 1, (size_t)(nhist_ - 1) * sizeof(char*));
            nhist_--;
        }
        char** nh = (char**)realloc(hist_, (size_t)(nhist_ + 1) * sizeof(char*));
        char* c = (char*)malloc(text_.size() + 1);
        if (nh)
            hist_ = nh;
        if (nh && c) {
            memcpy(c, text_.c_str(), text_.size() + 1);
            hist_[nhist_++] = c;
        } else {
            free(c);
        }
    }
    hist_pos_ = nhist_;
    draft_.clear();
    text_.clear();
    caret_ = 0;
    top_ = 0;
    goal_col_ = -1;
    changed();
}

} /* namespace tl */
