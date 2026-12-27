#include "editsource.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace tg {

namespace {

tw::CellStyle style(uint32_t fg, uint32_t bg)
{
    tw::CellStyle s;
    s.fg = fg;
    s.bg = bg;
    s.deco = fg;
    s.flags = 0;
    return s;
}

bool same(const tw::CellData& a, const tw::CellData& b)
{
    return a.cp == b.cp && a.width == b.width && a.style == b.style;
}

} /* namespace */

EditSource::EditSource()
    : v_(0), marks_(0), rs_(0), top_row_(0), show_cursor_(true), numbers_(true), cols_(0), rows_(0), gutter_(0), cur_(0), prev_(0), line_(0), lo_(0),
      hi_(0), full_(true), scroll_(0), prev_valid_(false), prev_top_(0), prev_left_(0),
      prev_gutter_(0), prev_cx_(-1), prev_cy_(-1)
{
    colors_.text = 0x000000;
    colors_.background = 0xffffff;
    colors_.selected_text = 0xffffff;
    colors_.selected_background = 0x000080;
    colors_.gutter_text = 0x808080;
    colors_.gutter_background = 0xf0f0f0;
    colors_.control = 0x800000;
    colors_.found_background = 0xffff80;
    colors_.cursor = 0x000000;
    for (int i = 0; i < te::SYN_COUNT; i++)
        colors_.syntax[i] = colors_.text;
    colors_.current_line = 0xf2f2f2;
    colors_.ruler = 0xd0d0d0;
    colors_.whitespace = 0xb0b0b0;
    diff_.changed = 0xdde8f8;
    diff_.changed_text = 0xa8c4f0;
    diff_.added = 0xd4f2cc;
    diff_.removed = 0xf6d4d4;
    diff_.filler = 0xe2e2e2;
    diff_.ignored_text = 0xa0a0a0;
    diff_.conflict = 0xffd8a8;
    diff_.current = 0xe08000;
}

EditSource::~EditSource()
{
    free(cur_);
    free(prev_);
    free(line_);
    free(lo_);
    free(hi_);
}

void EditSource::set_view(te::View* v)
{
    v_ = v;
    full_ = true;
    prev_valid_ = false;
    set_size(cols_, rows_);
}

void EditSource::set_colors(const EditColors& c)
{
    colors_ = c;
    full_ = true;
}

void EditSource::set_look(const EditLook& l)
{
    look_ = l;
    full_ = true;
}

void EditSource::set_rows(const RowSource* rs)
{
    rs_ = rs;
    full_ = true;
}

void EditSource::set_top(long row)
{
    top_row_ = row < 0 ? 0 : row;
}

long EditSource::top() const
{
    if (rs_)
        return top_row_;
    return v_ ? v_->top() : 0;
}

void EditSource::set_diff_colors(const DiffColors& c)
{
    diff_ = c;
    full_ = true;
}

void EditSource::set_cursor_visible(bool on)
{
    show_cursor_ = on;
}

void EditSource::set_line_numbers(bool on)
{
    numbers_ = on;
    set_size(cols_, rows_);
}

void EditSource::set_marks(const LineMarks* m)
{
    marks_ = m;
    set_size(cols_, rows_);
    full_ = true;
}

int EditSource::gutter_for(long lines) const
{
    if (!numbers_)
        return marks_ ? 2 : 0;      /* the mark and a space */
    int d = 1;
    for (long n = lines; n >= 10; n /= 10)
        d++;
    if (d < 3)
        d = 3;
    return d + 2;           /* a space before and after */
}

void EditSource::set_size(int cols, int rows)
{
    if (cols != cols_ || rows != rows_ || !cur_) {
        size_t n = (size_t)(cols > 0 ? cols : 1) * (size_t)(rows > 0 ? rows : 1);
        free(cur_);
        free(prev_);
        free(line_);
        free(lo_);
        free(hi_);
        cur_ = (tw::CellData*)calloc(n, sizeof(tw::CellData));
        prev_ = (tw::CellData*)calloc(n, sizeof(tw::CellData));
        line_ = (te::Cell*)calloc((size_t)(cols > 0 ? cols : 1), sizeof(te::Cell));
        lo_ = (int*)calloc((size_t)(rows > 0 ? rows : 1), sizeof(int));
        hi_ = (int*)calloc((size_t)(rows > 0 ? rows : 1), sizeof(int));
        cols_ = cols;
        rows_ = rows;
        full_ = true;
        prev_valid_ = false;
    }
    gutter_ = v_ ? gutter_for(v_->document().lines()) : 0;
    if (gutter_ > cols_ / 2)
        gutter_ = 0;
    if (v_)
        v_->set_size(cols_ - gutter_, rows_);
}

void EditSource::layout()
{
    tw::CellStyle text = style(colors_.text, colors_.background);
    tw::CellStyle sel = style(colors_.selected_text, colors_.selected_background);
    tw::CellStyle ctrl = style(colors_.control, colors_.background);
    tw::CellStyle found = style(colors_.text, colors_.found_background);
    tw::CellStyle gut = style(colors_.gutter_text, colors_.gutter_background);
    int tcols = cols_ - gutter_;
    long caret_row = v_ && look_.highlight_line ? v_->cursor().line - v_->top() : -1;
    int ruler_x = look_.ruler > 0 && v_ ? look_.ruler - v_->left() : -1;
    long caret_line = v_ && look_.highlight_line ? v_->cursor().line : -1;
    for (int y = 0; y < rows_; y++) {
        tw::CellData* row = cur_ + (size_t)y * (size_t)cols_;
        RowInfo ri;
        ri.line = -1;
        ri.kind = ROW_PLAIN;
        ri.current = false;
        ri.nspans = 0;
        ri.spans = 0;
        bool have;
        if (rs_) {
            long r = top_row_ + y;
            if (v_ && r < rs_->rows())
                rs_->row(r, &ri);
            else
                ri.kind = ROW_NONE;
            have = ri.line >= 0 && v_->line_cells(ri.line, line_);
        } else {
            have = v_ && v_->row(y, line_);
            ri.line = have ? v_->top() + y : -1;
        }
        int marks = have && marks_ ? marks_->line_marks(v_, ri.line) : 0;
        /* The caret's line, unless a selection covers it. */
        tw::CellStyle base = text;
        if (have && (rs_ ? ri.line == caret_line : y == caret_row) && !v_->has_selection())
            base.bg = colors_.current_line;
        /* What the row is in a comparison. */
        switch (ri.kind) {
        case ROW_CHANGED: base.bg = diff_.changed; break;
        case ROW_ADDED: base.bg = diff_.added; break;
        case ROW_REMOVED: base.bg = diff_.removed; break;
        case ROW_FILLER: base.bg = diff_.filler; break;
        case ROW_CONFLICT: base.bg = diff_.conflict; break;
        case ROW_IGNORED: base.fg = diff_.ignored_text; base.deco = base.fg; break;
        default: break;
        }
        /* Where the program stopped: VC6's yellow. */
        if (marks & MARK_CURRENT) {
            base.bg = 0xffff80;
            base.fg = 0x000000;
        }
        /* The gutter: the line number, right-aligned. */
        char num[24];
        num[0] = 0;
        if (have && gutter_ > 0)
            sprintf(num, "%ld", ri.line + 1);
        int nl = (int)strlen(num);
        for (int x = 0; x < gutter_; x++) {
            int k = x - (gutter_ - 1 - nl);
            row[x].cp = k >= 0 && k < nl ? (uint32_t)num[k] : ' ';
            row[x].width = 1;
            row[x].cluster = 0;
            row[x].style = gut;
        }
        /* The margin: a red dot for a breakpoint, an arrow for where the
         * program is (yellow) or a caller chosen in Call Stack (green). */
        if (marks && gutter_ > 0) {
            tw::CellData& m = row[0];
            if (marks & (MARK_CURRENT | MARK_FRAME)) {
                m.cp = 0x25b6;                  /* black right-pointing triangle */
                m.style.fg = marks & MARK_CURRENT ? 0xc0a000 : 0x00a000;
                if (marks & MARK_BREAKPOINT)
                    m.style.bg = 0xd00000;
            } else if (marks & MARK_BREAKPOINT) {
                m.cp = 0x25cf;                  /* black circle */
                m.style.fg = 0xd00000;
            }
        }
        /* The current difference: a bar in the gutter's last cell. */
        if (ri.current && gutter_ > 1) {
            row[gutter_ - 1].cp = ' ';
            row[gutter_ - 1].style.bg = diff_.current;
        }
        /* The agent's changes: a bar in the gutter's last cell. */
        if ((marks & (MARK_ADDED | MARK_CHANGED | MARK_DELETED)) && gutter_ > 1) {
            tw::CellData& m = row[gutter_ - 1];
            m.cp = ' ';
            m.style.bg = marks & MARK_CHANGED ? 0x3070d0 : marks & MARK_ADDED ? 0x30a030 : 0xd03030;
        }
        for (int x = 0; x < tcols; x++) {
            tw::CellData& c = row[gutter_ + x];
            c.cluster = 0;
            if (!have) {
                c.cp = ' ';
                c.width = 1;
                c.style = text;
                if (ri.kind == ROW_FILLER)
                    c.style.bg = diff_.filler;
                if (x == ruler_x) {
                    c.style.flags |= tw::S_LEFT_LINE;
                    c.style.deco = colors_.ruler;
                }
                continue;
            }
            const te::Cell& e = line_[x];
            c.cp = e.cp;
            c.width = e.width;
            switch (e.kind) {
            case te::CELL_SELECTED:
            case te::CELL_BLOCK:
                c.style = sel;
                break;
            case te::CELL_CONTROL:
                c.style = ctrl;
                c.style.bg = base.bg;
                break;
            case te::CELL_FOUND:
                c.style = found;
                break;
            default:
                c.style = base;
                if (e.syn > 0 && e.syn < te::SYN_COUNT) {
                    c.style.fg = colors_.syntax[e.syn];
                    c.style.deco = c.style.fg;
                }
                break;
            }
            if (e.ws && e.kind == te::CELL_TEXT)
                c.style.fg = colors_.whitespace;
            if (x == ruler_x) {
                c.style.flags |= tw::S_LEFT_LINE;
                c.style.deco = colors_.ruler;
            }
        }
        /* The changed bytes of a changed line, in the stronger tone. */
        if (have && ri.kind == ROW_CHANGED && ri.nspans > 0) {
            int left = v_->left();
            size_t len = v_->document().length(ri.line);
            for (long k = 0; k < ri.nspans; k++) {
                const tv::Span& sp = ri.spans[k];
                size_t a = sp.at < len ? sp.at : len;
                size_t b = sp.at + sp.n < len ? sp.at + sp.n : len;
                int x0 = v_->column_of(te::Pos(ri.line, a)) - left;
                int x1 = b > a ? v_->column_of(te::Pos(ri.line, b)) - left : x0 + 1;
                if (x0 < 0)
                    x0 = 0;
                if (x1 > tcols)
                    x1 = tcols;
                for (int x = x0; x < x1; x++) {
                    tw::CellData& c = row[gutter_ + x];
                    if (c.style.bg == base.bg)
                        c.style.bg = diff_.changed_text;
                }
            }
        }
    }
}

void EditSource::sync_gutter()
{
    if (v_) {
        /* The gutter grows with the line count. */
        int g = gutter_for(v_->document().lines());
        if (g > cols_ / 2)
            g = 0;
        if (g != gutter_)
            set_size(cols_, rows_);
    }
}

void EditSource::frame_begin()
{
    sync_gutter();
    layout();
    scroll_ = 0;
    if (!prev_valid_ || !v_ || v_->left() != prev_left_ || gutter_ != prev_gutter_)
        full_ = true;
    if (full_)
        return;
    long d = top() - prev_top_;
    if (d != 0 && d > -rows_ && d < rows_) {
        scroll_ = (int)d;
    } else if (d != 0) {
        full_ = true;
        return;
    }
    /* Compare with the last frame, moved as tw will move the window. */
    for (int y = 0; y < rows_; y++) {
        int py = y + scroll_;
        tw::CellData* c = cur_ + (size_t)y * (size_t)cols_;
        if (py < 0 || py >= rows_) {
            lo_[y] = 0;
            hi_[y] = cols_ - 1;
            continue;
        }
        tw::CellData* p = prev_ + (size_t)py * (size_t)cols_;
        int lo = -1, hi = -1;
        for (int x = 0; x < cols_; x++)
            if (!same(c[x], p[x])) {
                if (lo < 0)
                    lo = x;
                hi = x;
            }
        /* The cell the caret left. */
        if (py == prev_cy_ && prev_cx_ >= 0 && prev_cx_ < cols_) {
            if (lo < 0 || prev_cx_ < lo)
                lo = prev_cx_;
            if (prev_cx_ > hi)
                hi = prev_cx_;
        }
        lo_[y] = lo;
        hi_[y] = hi;
    }
}

void EditSource::scroll(int, int* top, int* bottom, int* count) const
{
    *top = 0;
    *bottom = rows_ - 1;
    *count = scroll_;
}

bool EditSource::row_dirty(int y, int* lo, int* hi) const
{
    if (y < 0 || y >= rows_ || lo_[y] < 0)
        return false;
    *lo = lo_[y];
    *hi = hi_[y];
    return true;
}

void EditSource::cells(int y, int lo, int hi, tw::CellData* out) const
{
    if (y < 0 || y >= rows_)
        return;
    memcpy(out, cur_ + (size_t)y * (size_t)cols_ + lo, sizeof(tw::CellData) * (size_t)(hi - lo + 1));
}

tw::Cursor EditSource::cursor() const
{
    tw::Cursor c;
    c.x = c.y = 0;
    c.visible = false;
    c.blink = look_.blink;
    c.wide = false;
    c.shape = look_.cursor;
    /* Overwriting: a block, or an underline where the block is usual. */
    if (v_ && v_->overwrite)
        c.shape = look_.cursor == tw::CURSOR_BLOCK ? tw::CURSOR_UNDERLINE : tw::CURSOR_BLOCK;
    int x, y;
    if (!show_cursor_ || !v_)
        return c;
    bool on;
    if (rs_) {
        long r = rs_->row_of(v_->cursor().line);
        x = v_->column_of(v_->cursor()) - v_->left();
        y = (int)(r - top_row_);
        on = r >= 0 && r >= top_row_ && r - top_row_ < rows_ && x >= 0 && x < cols_ - gutter_;
    } else {
        on = v_->screen_cursor(&x, &y);
    }
    if (on && x + gutter_ < cols_) {
        c.x = x + gutter_;
        c.y = y;
        c.visible = true;
    }
    return c;
}

void EditSource::frame_done()
{
    tw::CellData* t = prev_;
    prev_ = cur_;
    cur_ = t;
    prev_valid_ = v_ != 0;
    full_ = false;
    scroll_ = 0;
    if (v_) {
        prev_top_ = top();
        prev_left_ = v_->left();
    }
    prev_gutter_ = gutter_;
    tw::Cursor c = cursor();
    prev_cx_ = c.visible ? c.x : -1;
    prev_cy_ = c.visible ? c.y : -1;
}

} /* namespace tg */
