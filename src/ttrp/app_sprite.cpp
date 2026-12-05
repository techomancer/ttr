/*
 * ttrp's sprite sheets (ttrp/DESIGN.md section 6): the grid, the sprite
 * view and its cells, the Sheet and Preview panes, importing and
 * exporting cells.
 */
#include "app.h"

#include "../../tx/textfield.h"

#include <Xm/Label.h>
#include <Xm/RowColumn.h>
#include <Xm/SelectioB.h>
#include <Xm/TextF.h>

#include <ctype.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace ttrp {

namespace {

void grid_ok_cb(Widget w, XtPointer client, XtPointer)
{
    XtUnmanageChild(w);
    ((App*)client)->grid_dialog_ok();
}

void grid_cancel_cb(Widget w, XtPointer, XtPointer)
{
    XtUnmanageChild(w);
}

/* The first n characters of s. */
ttr::Str prefix(const char* s, size_t n)
{
    char buf[4200];
    if (n >= sizeof(buf))
        n = sizeof(buf) - 1;
    memcpy(buf, s, n);
    buf[n] = 0;
    return ttr::Str(buf);
}

/* A numbered file's name: what comes before the last run of digits in
 * it, the number, and what follows (the extension). False if it has no
 * digits. */
bool split_number(const char* name, ttr::Str* head, long* num, ttr::Str* tail)
{
    const char* dot = strrchr(name, '.');
    const char* end = dot ? dot : name + strlen(name);
    const char* d = end;
    while (d > name && isdigit((unsigned char)d[-1]))
        d--;
    if (d == end)
        return false;
    *head = prefix(name, (size_t)(d - name));
    *num = atol(d);
    *tail = end;
    return true;
}

struct Numbered {
    long num;
    ttr::Str name;
};

} /* namespace */

bool png_text(const unsigned char* d, size_t n, const char* key, char* out, size_t outlen)
{
    static const unsigned char sig[8] = { 137, 80, 78, 71, 13, 10, 26, 10 };
    if (n < 8 || memcmp(d, sig, 8) != 0 || outlen == 0)
        return false;
    size_t kl = strlen(key);
    size_t at = 8;
    while (n - at >= 12) {
        unsigned long len = (unsigned long)d[at] << 24 | (unsigned long)d[at + 1] << 16 |
                            (unsigned long)d[at + 2] << 8 | d[at + 3];
        const unsigned char* type = d + at + 4;
        if (len > n - at - 12)
            return false;
        const unsigned char* data = d + at + 8;
        if (!memcmp(type, "tEXt", 4) && len > kl && !memcmp(data, key, kl) && data[kl] == 0) {
            size_t vl = len - kl - 1;
            if (vl >= outlen)
                vl = outlen - 1;
            memcpy(out, data + kl + 1, vl);
            out[vl] = 0;
            return true;
        }
        if (!memcmp(type, "IDAT", 4) || !memcmp(type, "IEND", 4))
            return false;
        at += 12 + len;
    }
    return false;
}

/* ---- the sprite view ---------------------------------------------------- */

void App::update_clip()
{
    if (doc_ >= 0 && canvas_->sprite()) {
        st_.clip = canvas_->cell();
        st_.wrap = docs_[doc_]->page().view.sprite.arrange == ARR_SELF;
    } else {
        st_.clip = Rect();
        st_.wrap = false;
    }
}

void App::set_sprite(bool on)
{
    settle();
    Page& pg = docs_[doc_]->page();
    Picture& p = pg.pic;
    SpriteView& s = pg.view.sprite;
    if (on) {
        if (!p.grid.on()) {
            sprite_after_grid_ = true;
            message("Set the sprite grid first");
            grid_dialog();
            return;
        }
        int cols = p.grid.cols(p.width()), rows = p.grid.rows(p.height());
        if (!cols || !rows) {
            error("The grid has no whole cell in the picture: Sprite > Grid...");
            return;
        }
        s.col = s.col < 0 ? 0 : s.col >= cols ? cols - 1 : s.col;
        s.row = s.row < 0 ? 0 : s.row >= rows ? rows - 1 : s.row;
    }
    if (on != s.on) {
        /* Each kind of view keeps its own zoom and place. */
        PageView& v = pg.view;
        int t;
        t = v.num, v.num = s.num, s.num = t;
        t = v.den, v.den = s.den, s.den = t;
        t = v.ox, v.ox = s.ox, s.ox = t;
        t = v.oy, v.oy = s.oy, s.oy = t;
        bool b = v.placed;
        v.placed = s.placed, s.placed = b;
        s.on = on;
    }
    canvas_->set_highlight(-1);
    update_clip();
    canvas_->sprite_changed();
    if (on && canvas_->magnifier())
        canvas_->fit_magnifier();
    message(on ? "Sprite view: Ctrl+arrows, PgUp and PgDn go to other cells" : "");
    update_menus();
    update_status();
}

void App::set_cell(int col, int row)
{
    Page& pg = docs_[doc_]->page();
    Picture& p = pg.pic;
    SpriteView& s = pg.view.sprite;
    int cols = p.grid.cols(p.width()), rows = p.grid.rows(p.height());
    if (!cols || !rows)
        return;
    col = col < 0 ? 0 : col >= cols ? cols - 1 : col;
    row = row < 0 ? 0 : row >= rows ? rows - 1 : row;
    if (col == s.col && row == s.row)
        return;
    settle();
    if (canvas_->sprite()) {
        /* The new cell where the old one was in the window, and in the
         * magnifier. */
        Rect a = p.grid.cell(s.col, s.row), b = p.grid.cell(col, row);
        PageView& v = pg.view;
        v.ox -= floor_div(b.x * v.num, v.den) - floor_div(a.x * v.num, v.den);
        v.oy -= floor_div(b.y * v.num, v.den) - floor_div(a.y * v.num, v.den);
        v.mag_cx += b.x - a.x;
        v.mag_cy += b.y - a.y;
    }
    s.col = col;
    s.row = row;
    canvas_->set_highlight(-1);
    update_clip();
    canvas_->sprite_changed();
    ui_view_->sheet_changed();
    char m[80];
    sprintf(m, "Cell %d,%d (%d of %d)", col, row, row * cols + col + 1, cols * rows);
    message(m);
}

void App::step_cell(int dx, int dy, int di)
{
    Page& pg = docs_[doc_]->page();
    Picture& p = pg.pic;
    SpriteView& s = pg.view.sprite;
    int cols = p.grid.cols(p.width()), rows = p.grid.rows(p.height());
    if (!cols || !rows) {
        message("No cells: Sprite > Grid...");
        return;
    }
    if (di) {
        int i = s.row * cols + s.col + di;
        i = i < 0 ? 0 : i >= cols * rows ? cols * rows - 1 : i;
        set_cell(i % cols, i / cols);
    } else {
        set_cell(s.col + dx, s.row + dy);
    }
}

void App::set_arrange(int a)
{
    SpriteView& s = docs_[doc_]->page().view.sprite;
    s.arrange = a;
    canvas_->set_highlight(-1);
    update_clip();
    canvas_->sprite_changed();
    if (a == ARR_CHOSEN)
        message("Click a neighbour, then the cell for it in the Sheet pane");
    else if (a == ARR_SELF)
        message("Painting wraps around the cell's edges");
    update_menus();
}

bool App::choose_slot(int wx, int wy, int v)
{
    if (!canvas_->sprite() || docs_[doc_]->page().view.sprite.arrange != ARR_CHOSEN)
        return false;
    const ViewGeom& g = canvas_->geom(v);
    int k = canvas_->slot_at(g.to_pic_x(wx), g.to_pic_y(wy));
    if (k < 0 || k == 4)
        return false;
    canvas_->set_highlight(k);
    if (!ui_view_->pane_shown(PANE_SHEET))
        sprite_pane(PANE_SHEET, true);
    message("Click its cell in the Sheet pane (right click: the sheet's own; Esc: none)");
    return true;
}

void App::sheet_cell(int col, int row, int button)
{
    int k = canvas_->highlight();
    if (k >= 0 && canvas_->sprite()) {
        SpriteView& s = docs_[doc_]->page().view.sprite;
        s.chosen_col[k] = button == 3 ? -1 : col;
        s.chosen_row[k] = button == 3 ? -1 : row;
        canvas_->set_highlight(-1);
        canvas_->sprite_changed();
        message("");
    } else {
        set_cell(col, row);
    }
    canvas_->flush();
    update_status();
}

void App::sprite_pane(int pane, bool on)
{
    ui_view_->show_pane(pane, on);
    canvas_resized();
    update_menus();
    canvas_->flush();
}

/* ---- the grid ------------------------------------------------------------- */

void App::grid_dialog()
{
    static const char* const k_labels[6] = { "Cell width:", "Cell height:", "Offset x:",
                                             "Offset y:",   "Gap x:",       "Gap y:" };
    if (!grid_dialog_) {
        grid_dialog_ = XmCreatePromptDialog(top_, (char*)"grid", 0, 0);
        XtUnmanageChild(XtNameToWidget(grid_dialog_, "Help"));
        XtUnmanageChild(XtNameToWidget(grid_dialog_, "Text"));
        XmString l = xms("The cells of the sheet (cell width 0: no grid).\n"
                         "Kept in .ttrp files, and in PNG ones.");
        XtVaSetValues(grid_dialog_, XmNselectionLabelString, l, (char*)0);
        XmStringFree(l);
        Widget rc = XtVaCreateManagedWidget("fields", xmRowColumnWidgetClass, grid_dialog_,
                                            XmNorientation, XmHORIZONTAL, XmNpacking,
                                            XmPACK_COLUMN, XmNnumColumns, 3, XmNisAligned,
                                            True, (char*)0);
        for (int i = 0; i < 6; i++) {
            XtVaCreateManagedWidget(k_labels[i], xmLabelWidgetClass, rc, (char*)0);
            grid_f_[i] = XtVaCreateManagedWidget("value", xmTextFieldWidgetClass, rc,
                                                 XmNcolumns, 5, (char*)0);
            tx::edit_field(grid_f_[i]);
        }
        XtAddCallback(grid_dialog_, XmNokCallback, grid_ok_cb, this);
        XtAddCallback(grid_dialog_, XmNcancelCallback, grid_cancel_cb, this);
        XtVaSetValues(XtParent(grid_dialog_), XmNtitle, "ttrp: Sprite Grid", (char*)0);
    }
    const Grid& g = docs_[doc_]->page().pic.grid;
    int v[6] = { 16, 16, 0, 0, 0, 0 };
    if (g.on())
        v[0] = g.w, v[1] = g.h, v[2] = g.x, v[3] = g.y, v[4] = g.gap_x, v[5] = g.gap_y;
    for (int i = 0; i < 6; i++) {
        char b[20];
        sprintf(b, "%d", v[i]);
        XmTextFieldSetString(grid_f_[i], b);
    }
    XtManageChild(grid_dialog_);
}

void App::grid_dialog_ok()
{
    bool after = sprite_after_grid_;
    sprite_after_grid_ = false;
    int v[6];
    for (int i = 0; i < 6; i++) {
        char* s = XmTextFieldGetString(grid_f_[i]);
        v[i] = atoi(s);
        XtFree(s);
    }
    Doc* d = docs_[doc_];
    Page& pg = d->page();
    Picture& p = pg.pic;
    Grid g;
    if (v[0] > 0 && v[1] > 0) {
        for (int i = 0; i < 6; i++)
            if (v[i] < 0 || v[i] > 65535) {
                error("The grid's numbers are 0 to 65535.");
                return;
            }
        g.w = v[0], g.h = v[1], g.x = v[2], g.y = v[3], g.gap_x = v[4], g.gap_y = v[5];
        if (!g.cols(p.width()) || !g.rows(p.height())) {
            error("A whole cell must fit in the picture.");
            return;
        }
    }
    bool same = g.w == p.grid.w && g.h == p.grid.h && g.x == p.grid.x && g.y == p.grid.y &&
                g.gap_x == p.grid.gap_x && g.gap_y == p.grid.gap_y;
    if (!same) {
        p.grid = g;
        d->changes++;
        update_title();
    }
    SpriteView& s = pg.view.sprite;
    if (!g.on() && s.on)
        set_sprite(false);
    if (g.on()) {
        int cols = g.cols(p.width()), rows = g.rows(p.height());
        if (s.col >= cols)
            s.col = cols - 1;
        if (s.row >= rows)
            s.row = rows - 1;
    }
    canvas_->set_grid(grid_shown_ ? shown_grid() : 0);
    ui_view_->set_picture(&p, &s);
    update_clip();
    canvas_->sprite_changed();
    if (after && g.on())
        set_sprite(true);
    else if (g.on()) {
        char m[80];
        sprintf(m, "%d x %d cells of %dx%d", g.cols(p.width()), g.rows(p.height()), g.w, g.h);
        message(m);
    }
    canvas_->flush();
    update_menus();
    update_status();
}

/* ---- importing and exporting cells ----------------------------------------- */

/* The first file and the numbered ones after it (walk_000.png,
 * walk_001.png ...) into consecutive cells from the current one. With no
 * grid, the grid is the first file's size; a blank new picture gives way
 * to a sheet made for all of them. */
void App::import_cells(const char* first)
{
    settle();
    ttr::Str dir = prefix(first, (size_t)(base_name(first) - first));
    /* The files, in order of their numbers. */
    ttr::Vector<Numbered> files;
    ttr::Str head, tail;
    long num0;
    if (split_number(base_name(first), &head, &num0, &tail)) {
        DIR* dd = opendir(dir.empty() ? "." : dir.c_str());
        struct dirent* e;
        while (dd && (e = readdir(dd)) != 0) {
            ttr::Str h, t;
            long n;
            if (!split_number(e->d_name, &h, &n, &t) || strcmp(h.c_str(), head.c_str()) ||
                strcmp(t.c_str(), tail.c_str()) || n < num0)
                continue;
            Numbered f;
            f.num = n;
            char full[4200];
            snprintf(full, sizeof(full), "%s%s", dir.c_str(), e->d_name);
            f.name = full;
            /* In order (few files: insertion). */
            int at = files.size();
            files.push_back(f);
            while (at > 0 && files[at - 1].num > n) {
                files[at] = files[at - 1];
                at--;
            }
            files[at] = f;
        }
        if (dd)
            closedir(dd);
    }
    if (files.size() == 0) {
        Numbered f;
        f.num = 0;
        f.name = first;
        files.push_back(f);
    }

    /* The first file sets the cell size where there is no grid. */
    char err[300];
    Picture fp;
    unsigned char* data = 0;
    size_t len = 0;
    if (!read_file(files[0].name.c_str(), &data, &len, err, sizeof(err)) ||
        !picture_from_data(data, len, &fp, err, sizeof(err))) {
        free(data);
        char m[4600];
        snprintf(m, sizeof(m), "%s:\n%s", files[0].name.c_str(), err);
        error(m);
        return;
    }
    free(data);
    Doc* d = docs_[doc_];
    Picture* p = &d->page().pic;
    int n = files.size();
    if (!p->grid.on() && d->blank && !d->modified() && d->cur == 0) {
        /* A sheet for all of them: up to 16 across. */
        int cols = n < 16 ? n : 16, rows = (n + cols - 1) / cols;
        long w = (long)fp.width() * cols, h = (long)fp.height() * rows;
        if (w > k_max_side || h > k_max_side) {
            error("The cells would make a sheet too large.");
            return;
        }
        Doc* nd = new Doc;
        if (!nd->main.pic.create((int)w, (int)h, fp.mode())) {
            delete nd;
            error("Not enough memory for the sheet.");
            return;
        }
        nd->main.pic.colors = fp.colors;
        nd->main.pic.undo.clear();
        nd->main.pic.grid.w = fp.width();
        nd->main.pic.grid.h = fp.height();
        move_pic_ = 0;
        ui_view_->set_picture(0);
        delete d;
        docs_[doc_] = nd;
        d = nd;
        p = &d->main.pic;
        page_changed();
    } else if (!p->grid.on()) {
        Grid g;
        g.w = fp.width();
        g.h = fp.height();
        if (!g.cols(p->width()) || !g.rows(p->height())) {
            error("The first file is larger than the picture: no cell would hold it.");
            return;
        }
        p->grid = g;
    }
    const Grid& g = p->grid;
    int cols = g.cols(p->width()), ncells = cols * g.rows(p->height());
    SpriteView& s = d->page().view.sprite;
    int at = s.row * cols + s.col;
    PaintState ps;
    Painter pt(*p, ps, false);
    pt.begin("Import Cells");
    int done = 0, failed = 0;
    for (int i = 0; i < n && at + done < ncells; i++) {
        Picture one;
        const Picture* src = &fp;
        if (i > 0) {
            data = 0;
            if (!read_file(files[i].name.c_str(), &data, &len, err, sizeof(err)) ||
                !picture_from_data(data, len, &one, err, sizeof(err))) {
                free(data);
                failed++;
                continue;
            }
            free(data);
            src = &one;
        }
        Brush b;
        if (!b.cut(*src, 0, src->bounds(), 0) || !b.convert(p->mode(), src->colors, p->colors)) {
            failed++;
            continue;
        }
        int c = at + done;
        Rect cell = g.cell(c % cols, c / cols);
        /* Cropped to the cell. */
        PaintState cs;
        cs.clip = cell;
        Painter cp(*p, cs, false);
        cp.stamp(b, cell.x, cell.y);
        done++;
    }
    pt.end();
    d->changes++;
    d->blank = false;
    canvas_->set_grid(grid_shown_ ? shown_grid() : 0);
    ui_view_->set_picture(p, &s);
    update_clip();
    canvas_->sprite_changed();
    canvas_->redraw();
    canvas_->flush();
    char m[200];
    int left = n - done - failed;
    snprintf(m, sizeof(m), "Imported %d cell%s%s", done, done == 1 ? "" : "s",
             left > 0 ? " (the sheet had no room for the rest)" : failed ? " (some unreadable)" : "");
    message(m);
    update_title();
    update_menus();
    update_status();
}

/* Each cell as a file of its own: name_000.ext on, in the format of the
 * name chosen. */
void App::export_cells(const char* path)
{
    settle();
    Picture& p = docs_[doc_]->page().pic;
    const Grid& g = p.grid;
    int cols = g.cols(p.width()), n = cols * g.rows(p.height());
    if (!n)
        return;
    ti::Format f = ti::format_of_name(path);
    if (f == ti::FMT_UNKNOWN || !ti::encode_caps(f)) {
        error("Name the first file with the format's extension: walk.png makes walk_000.png ...");
        return;
    }
    const char* dot = strrchr(base_name(path), '.');
    ttr::Str stem = prefix(path, dot ? (size_t)(dot - path) : strlen(path)), ext(dot ? dot : "");
    int written = 0;
    char err[300];
    for (int i = 0; i < n; i++) {
        Rect c = g.cell(i % cols, i / cols);
        Picture cell;
        if (!cell.create(c.w, c.h, p.mode())) {
            error("Not enough memory.");
            return;
        }
        cell.colors = p.colors;
        for (int y = 0; y < c.h; y++)
            for (int x = 0; x < c.w; x++) {
                unsigned char px[4];
                p.composite_pixel(c.x + x, c.y + y, px);
                unsigned char* d = cell.layer(0)->put(x, y, 0);
                if (d)
                    memcpy(d, px, (size_t)p.bpp());
            }
        ti::Picture tp;
        char warn[300];
        warn[0] = 0;
        unsigned char* data = 0;
        size_t len = 0;
        ti::EncodeOptions eo;
        eo.aspect_x = p.aspect_x;
        eo.aspect_y = p.aspect_y;
        char name[4200];
        snprintf(name, sizeof(name), "%s_%03d%s", stem.c_str(), i, ext.c_str());
        if (!cell.flatten(&tp, warn, sizeof(warn)) ||
            !ti::encode(f, tp, eo, &data, &len, err, sizeof(err)) ||
            !write_file(name, data, len, err, sizeof(err))) {
            free(data);
            char m[4600];
            snprintf(m, sizeof(m), "%s: %s", name, err[0] ? err : warn);
            error(m);
            return;
        }
        free(data);
        written++;
    }
    char m[4400];
    snprintf(m, sizeof(m), "Exported %d cells: %s_000%s on", written, base_name(stem.c_str()),
             ext.c_str());
    message(m);
}

} /* namespace ttrp */
