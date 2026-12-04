/*
 * ttrp's window, continued (app.h): selections (ttrp/DESIGN.md section
 * 5), the clipboard, the text tool (section 4.6) and brush files
 * (section 4.1).
 */
#include "app.h"

#include "../../ti/ti.h"
#include "../../tw/bdf.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <X11/Xatom.h>
#include <X11/IntrinsicP.h>
#include <Xm/Form.h>
#include <Xm/Label.h>
#include <Xm/List.h>
#include <Xm/PushB.h>
#include <Xm/RowColumn.h>
#include <Xm/Text.h>

namespace ttrp {

namespace {

/* Xt's selection procedures have no client data. */
App* g_clip_app = 0;

Boolean convert_cb(Widget, Atom*, Atom* target, Atom* type, XtPointer* value,
                   unsigned long* length, int* format)
{
    return g_clip_app ? g_clip_app->convert_clip(*target, type, value, length, format) : False;
}

void lose_cb(Widget, Atom*)
{
    if (g_clip_app)
        g_clip_app->lost_clip();
}

void targets_cb(Widget, XtPointer client, Atom*, Atom* type, XtPointer value,
                unsigned long* length, int*)
{
    ((App*)client)->got_targets(*type, value, *length);
}

void image_cb(Widget, XtPointer client, Atom*, Atom* type, XtPointer value,
              unsigned long* length, int*)
{
    ((App*)client)->got_image(*type, value, *length);
}

void text_ok_cb(Widget, XtPointer client, XtPointer)
{
    ((App*)client)->text_ok();
}

void text_cancel_cb(Widget w, XtPointer client, XtPointer)
{
    XtUnmanageChild((Widget)client);
    (void)w;
}

void font_button_cb(Widget, XtPointer client, XtPointer)
{
    ((App*)client)->font_file(0);
}

/* The picture types asked for, best first: what ti reads. */
const char* const k_image_types[] = {
    "image/png", "image/gif", "image/bmp", "image/x-bmp", "image/x-ms-bmp", "image/tiff",
    "image/x-xpixmap", "image/x-pcx", "image/x-ilbm", "image/jpeg", 0
};

/* The tools that paint with the brush. */
bool paints_brush(int t)
{
    return t >= T_DOTS && t <= T_FPOLY && t != T_FILL;
}

/* One code point from UTF-8 (a byte on its own if it is not UTF-8). */
unsigned decode_utf8(const unsigned char** p)
{
    const unsigned char* s = *p;
    unsigned c = s[0];
    int n = c >= 0xf0 ? 3 : c >= 0xe0 ? 2 : c >= 0xc0 ? 1 : 0;
    if (n) {
        unsigned v = c & (0x3f >> n);
        int i;
        for (i = 1; i <= n; i++) {
            if ((s[i] & 0xc0) != 0x80)
                break;
            v = (v << 6) | (s[i] & 0x3f);
        }
        if (i > n) {
            *p = s + n + 1;
            return v;
        }
    }
    *p = s + 1;
    return c;
}

} /* namespace */

/* ---- selections ---------------------------------------------------------- */

/* A floating selection put down, and anything in progress dropped:
 * before whatever changes the page. True if something was put down. */
bool App::settle()
{
    bool f = tools_.floating();
    tools_.drop();
    tools_.cancel();
    return f;
}

void App::selection_changed()
{
    Page& pg = docs_[doc_]->page();
    if (pg.has_sel && pg.sel.empty())
        pg.has_sel = false;
    st_.selection = pg.has_sel ? &pg.sel : 0;
    canvas_->set_selection(st_.selection);
    update_status();
}

const Mask* App::tools_selection()
{
    Page& pg = docs_[doc_]->page();
    return pg.has_sel ? &pg.sel : 0;
}

void App::tools_select(Mask& m, int op)
{
    Page& pg = docs_[doc_]->page();
    if (!pg.has_sel || op == SEL_REPLACE) {
        if (op == SEL_REPLACE || op == SEL_ADD)
            pg.has_sel = pg.sel.copy(m);
    } else {
        pg.sel.combine(m, (SelOp)op);
    }
    selection_changed();
    if (!pg.has_sel)
        message("Nothing selected");
    else
        message_ = "";
}

void App::tools_path(const int* xy, int n, bool closed)
{
    canvas_->set_path(xy, n, closed);
}

void App::tools_moved(int dx, int dy)
{
    Page& pg = docs_[doc_]->page();
    if (!pg.has_sel)
        return;
    pg.sel.translate(dx, dy);
    canvas_->set_selection(&pg.sel);
}

void App::tools_move_done(unsigned step, int dx, int dy)
{
    move_pic_ = &docs_[doc_]->page().pic;
    move_step_ = step;
    move_dx_ = dx;
    move_dy_ = dy;
}

void App::select_op(int op)
{
    settle();
    Page& pg = docs_[doc_]->page();
    Picture& p = pg.pic;
    if (op == SO_NONE) {
        pg.has_sel = false;
    } else {
        if (!pg.has_sel || pg.sel.width() != p.width() || pg.sel.height() != p.height()) {
            if (!pg.sel.create(p.width(), p.height())) {
                error("Not enough memory for a selection.");
                return;
            }
            if (op == SO_INVERT)
                op = SO_ALL;
        }
        if (op == SO_ALL)
            pg.sel.fill();
        else if (op == SO_INVERT)
            pg.sel.invert();
        else if (op == SO_LAYER)
            mask_opaque(&pg.sel, *p.cur());
        pg.has_sel = true;
    }
    selection_changed();
    if (op != SO_NONE && !pg.has_sel)
        message("Nothing selected");
    canvas_->flush();
}

/* b with a selection: the brush has its shape, and the selection goes
 * (painting with the brush would otherwise stay inside it). */
void App::cut_selection_brush()
{
    settle();
    Page& pg = docs_[doc_]->page();
    Picture& p = pg.pic;
    Brush b;
    if (!pg.has_sel || !b.cut(p, 0, pg.sel.bounds(), &pg.sel)) {
        message("Nothing selected");
        return;
    }
    cut_.copy(b);
    cut_.set_handle(cut_.width() / 2, cut_.height() / 2);
    cut_colors_ = p.colors;
    use_cut_ = true;
    pg.has_sel = false;
    selection_changed();
    if (!paints_brush(tools_.tool()))
        set_tool(T_FREEHAND);
    char m[80];
    sprintf(m, "Brush %dx%d from the selection", cut_.width(), cut_.height());
    message(m);
    brush_changed();
}

/* The selection's pixels on the layer gone: BG on the bottom layer, as
 * the right button's cut leaves; clear above. */
void App::erase_selection(const char* name)
{
    Page& pg = docs_[doc_]->page();
    Picture& p = pg.pic;
    if (!pg.has_sel || p.cur()->locked)
        return;
    unsigned before = p.undo.top();
    PaintState ps = st_;
    ps.selection = 0;
    Painter pt(p, ps, false);
    pt.begin(name);
    pt.erase_mask(pg.sel, p.current() == 0 ? &st_.bg : 0);
    pt.end();
    canvas_->damage(pt.dirty());
    if (p.undo.top() != before)
        tools_changed();
}

/* ---- the clipboard ------------------------------------------------------- */

/* Copy: the selection as the picture shows it (all of it when nothing
 * is selected); cut: the selection from the layer, which is then
 * erased. Others get it as a PNG. */
void App::copy(bool cut)
{
    settle();
    Page& pg = docs_[doc_]->page();
    Picture& p = pg.pic;
    if (cut && !pg.has_sel) {
        message("Select something to cut");
        return;
    }
    Rect r = pg.has_sel ? pg.sel.bounds() : p.bounds();
    if (!clip_.cut(p, cut ? p.cur() : 0, r, pg.has_sel ? &pg.sel : 0)) {
        message("Nothing to copy");
        return;
    }
    clip_colors_ = p.colors;
    Widget w = canvas_->widget();
    g_clip_app = this;
    own_clip_ = XtOwnSelection(w, a_clipboard_, XtLastTimestampProcessed(XtDisplay(w)),
                               convert_cb, lose_cb, 0) == True;
    if (cut)
        erase_selection("Cut");
    char m[80];
    sprintf(m, "%s %dx%d", cut ? "Cut" : "Copied", clip_.width(), clip_.height());
    message(m);
    canvas_->flush();
}

Boolean App::convert_clip(Atom target, Atom* type, XtPointer* value, unsigned long* length,
                          int* format)
{
    if (target == a_targets_) {
        Atom* t = (Atom*)XtMalloc(sizeof(Atom) * 2);
        t[0] = a_targets_;
        t[1] = a_png_;
        *type = XA_ATOM;
        *value = (XtPointer)t;
        *length = 2;
        *format = 32;
        return True;
    }
    if (target != a_png_ || !clip_.width())
        return False;
    Picture pic;
    ti::Picture tp;
    char warn[200], err[200];
    if (!clip_.to_picture(&pic, clip_colors_) || !pic.flatten(&tp, warn, sizeof(warn)))
        return False;
    unsigned char* data = 0;
    size_t len = 0;
    if (!ti::encode(ti::FMT_PNG, tp, ti::EncodeOptions(), &data, &len, err, sizeof(err)))
        return False;
    char* v = XtMalloc((Cardinal)len);
    memcpy(v, data, len);
    free(data);
    *type = a_png_;
    *value = (XtPointer)v;
    *length = (unsigned long)len;
    *format = 8;
    return True;
}

void App::lost_clip()
{
    own_clip_ = false;
}

/* Paste: as the brush, or as a new picture. What this program copied
 * comes as it was (its palette's pixels); others' as one of the
 * picture types ti reads. */
void App::paste(bool as_new)
{
    settle();
    paste_new_ = as_new;
    Widget w = canvas_->widget();
    Display* dpy = XtDisplay(w);
    if (own_clip_ && XGetSelectionOwner(dpy, a_clipboard_) == XtWindow(w) && clip_.width()) {
        Picture* from = new Picture;
        if (clip_.to_picture(from, clip_colors_)) {
            if (as_new) {
                Doc* d = new Doc;
                if (clip_.to_picture(&d->main.pic, clip_colors_)) {
                    d->main.pic.undo.clear();
                    d->changes = 1;
                    docs_.push_back(d);
                    show_doc(docs_.size() - 1);
                    message("Pasted as a new picture");
                } else {
                    delete d;
                }
            } else {
                brush_from_picture(*from, "Pasted");
            }
        }
        delete from;
        canvas_->flush();
        return;
    }
    message("Asking the clipboard...");
    XtGetSelectionValue(w, a_clipboard_, a_targets_, targets_cb, (XtPointer)this,
                        XtLastTimestampProcessed(dpy));
}

void App::got_targets(Atom type, XtPointer value, unsigned long length)
{
    Widget w = canvas_->widget();
    Display* dpy = XtDisplay(w);
    Atom want = None;
    if (value && type == XA_ATOM) {
        Atom* t = (Atom*)value;
        for (int k = 0; k_image_types[k] && want == None; k++) {
            Atom a = XInternAtom(dpy, k_image_types[k], False);
            for (unsigned long i = 0; i < length; i++)
                if (t[i] == a) {
                    want = a;
                    break;
                }
        }
    }
    if (value)
        XtFree((char*)value);
    if (want == None) {
        message(type == XA_ATOM ? "The clipboard holds no picture" : "The clipboard is empty");
        return;
    }
    XtGetSelectionValue(w, a_clipboard_, want, image_cb, (XtPointer)this,
                        XtLastTimestampProcessed(dpy));
}

void App::got_image(Atom type, XtPointer value, unsigned long length)
{
    if (!value || type == None || length == 0) {
        if (value)
            XtFree((char*)value);
        message("The clipboard's picture did not come");
        return;
    }
    char err[300];
    if (paste_new_) {
        Doc* d = new Doc;
        if (picture_from_data((const unsigned char*)value, (size_t)length, &d->main.pic, err,
                              sizeof(err))) {
            d->main.pic.undo.clear();
            d->changes = 1;
            docs_.push_back(d);
            show_doc(docs_.size() - 1);
            message("Pasted as a new picture");
        } else {
            delete d;
            error(err);
        }
    } else {
        Picture* from = new Picture;
        if (picture_from_data((const unsigned char*)value, (size_t)length, from, err,
                              sizeof(err)))
            brush_from_picture(*from, "Pasted");
        else
            error(err);
        delete from;
    }
    XtFree((char*)value);
    canvas_->flush();
}

bool App::picture_from_data(const unsigned char* d, size_t n, Picture* out, char* err,
                            size_t errlen)
{
    ti::Picture tp;
    ti::Info info;
    if (!ti::decode_picture(d, n, &tp, &info, err, errlen))
        return false;
    return out->load(tp, info, err, errlen);
}

/* All of 'from' as the brush, in this page's mode and palette. */
bool App::brush_from_picture(Picture& from, const char* what)
{
    Picture& p = docs_[doc_]->page().pic;
    Brush b;
    if (!b.cut(from, 0, from.bounds(), 0) || !b.convert(p.mode(), from.colors, p.colors)) {
        error("Not enough memory for the brush.");
        return false;
    }
    cut_.copy(b);
    cut_.set_handle(cut_.width() / 2, cut_.height() / 2);
    cut_colors_ = p.colors;
    use_cut_ = true;
    if (!paints_brush(tools_.tool()))
        set_tool(T_FREEHAND);
    char m[80];
    sprintf(m, "%s %dx%d as the brush", what, cut_.width(), cut_.height());
    message(m);
    brush_changed();
    return true;
}

/* ---- brushes --------------------------------------------------------------- */

/* The cut brush's pixels made this page's: the nearest colours of its
 * palette (a brush cut on another picture), or its mode. */
void App::remap_brush()
{
    Picture& p = docs_[doc_]->page().pic;
    if (!use_cut_) {
        message("A built-in brush takes FG; there is nothing to remap");
        return;
    }
    if (!cut_.convert(p.mode(), cut_colors_, p.colors)) {
        error("Not enough memory for the brush.");
        return;
    }
    cut_colors_ = p.colors;
    message("The brush is in this picture's palette");
    brush_changed();
}

void App::brush_file(bool save, const char* path)
{
    char err[300];
    if (!save) {
        unsigned char* data = 0;
        size_t len = 0;
        Picture* from = new Picture;
        bool ok = read_file(path, &data, &len, err, sizeof(err)) &&
                  picture_from_data(data, len, from, err, sizeof(err));
        free(data);
        if (ok)
            brush_from_picture(*from, base_name(path));
        delete from;
        if (!ok) {
            char m[4600];
            snprintf(m, sizeof(m), "%s:\n%s", path, err);
            error(m);
        }
        canvas_->flush();
        return;
    }
    ti::Format f = ti::format_of_name(path);
    if (f == ti::FMT_UNKNOWN || !ti::encode_caps(f)) {
        error("ttrp cannot tell the format from the name: use .png, .gif, .iff, .bmp ...");
        return;
    }
    Picture pic;
    ti::Picture tp;
    char warn[300];
    warn[0] = 0;
    const Colors& c = cut_.mode() == MODE_INDEXED ? cut_colors_ : docs_[doc_]->page().pic.colors;
    if (!cut_.to_picture(&pic, c) || !pic.flatten(&tp, warn, sizeof(warn))) {
        error("Not enough memory to save the brush.");
        return;
    }
    unsigned char* data = 0;
    size_t len = 0;
    if (!ti::encode(f, tp, ti::EncodeOptions(), &data, &len, err, sizeof(err)) ||
        !write_file(path, data, len, err, sizeof(err))) {
        free(data);
        char m[4600];
        snprintf(m, sizeof(m), "%s:\n%s", path, err);
        error(m);
        return;
    }
    free(data);
    char m[300];
    snprintf(m, sizeof(m), "Saved the brush as %s", base_name(path));
    message(m);
}

/* ---- text ------------------------------------------------------------------- */

/* The BDF fonts in the font directory, by name. */
void App::scan_fonts()
{
    fonts_.clear();
    DIR* dir = opt_.font_dir ? opendir(opt_.font_dir) : 0;
    if (!dir)
        return;
    struct dirent* e;
    while ((e = readdir(dir)) != 0) {
        size_t l = strlen(e->d_name);
        if (l < 5 || strcmp(e->d_name + l - 4, ".bdf") != 0)
            continue;
        /* In order: by the cell size's numbers, then by name. */
        ttr::Str name(e->d_name);
        int at = fonts_.size();
        fonts_.push_back(name);
        while (at > 0) {
            int aw = atoi(fonts_[at - 1].c_str()), bw = atoi(name.c_str());
            const char* ax = strchr(fonts_[at - 1].c_str(), 'x');
            const char* bx = strchr(name.c_str(), 'x');
            int ah = ax ? atoi(ax + 1) : 0, bh = bx ? atoi(bx + 1) : 0;
            bool before = aw != bw ? bw < aw : ah != bh ? bh < ah
                                                       : strcmp(name.c_str(),
                                                                fonts_[at - 1].c_str()) < 0;
            if (!before)
                break;
            fonts_[at] = fonts_[at - 1];
            at--;
        }
        fonts_[at] = name;
    }
    closedir(dir);
}

void App::text_dialog()
{
    settle();
    if (!text_dialog_) {
        scan_fonts();
        text_dialog_ = XmCreateFormDialog(top_, (char*)"textDialog", 0, 0);
        XtVaSetValues(XtParent(text_dialog_), XmNtitle, "ttrp: Text", (char*)0);
        XtVaSetValues(text_dialog_, XmNmarginWidth, 8, XmNmarginHeight, 8, (char*)0);
        Widget rc = XtVaCreateManagedWidget("rc", xmRowColumnWidgetClass, text_dialog_,
                                            XmNorientation, XmVERTICAL, XmNtopAttachment,
                                            XmATTACH_FORM, XmNleftAttachment, XmATTACH_FORM,
                                            XmNrightAttachment, XmATTACH_FORM,
                                            XmNbottomAttachment, XmATTACH_FORM, (char*)0);
        XmString l = xms("Text (it becomes the brush, in FG):");
        XtVaCreateManagedWidget("label", xmLabelWidgetClass, rc, XmNlabelString, l, (char*)0);
        XmStringFree(l);
        text_text_ = XtVaCreateManagedWidget("text", xmTextWidgetClass, rc, XmNeditMode,
                                             XmMULTI_LINE_EDIT, XmNrows, 3, XmNcolumns, 40,
                                             (char*)0);
        l = xms("Font:");
        XtVaCreateManagedWidget("label", xmLabelWidgetClass, rc, XmNlabelString, l, (char*)0);
        XmStringFree(l);
        Arg a[4];
        int n = 0;
        XtSetArg(a[n], XmNvisibleItemCount, 8); n++;
        XtSetArg(a[n], XmNselectionPolicy, XmBROWSE_SELECT); n++;
        text_fonts_ = XmCreateScrolledList(rc, (char*)"fonts", a, (Cardinal)n);
        XtManageChild(text_fonts_);
        for (int i = 0; i < fonts_.size(); i++) {
            char name[300];
            snprintf(name, sizeof(name), "%s", fonts_[i].c_str());
            char* dot = strrchr(name, '.');
            if (dot)
                *dot = 0;
            XmString item = xms(name);
            XmListAddItemUnselected(text_fonts_, item, 0);
            XmStringFree(item);
            if (font_ < 0 && strcmp(name, "8x13") == 0)
                font_ = i;
        }
        if (font_ < 0 && fonts_.size() > 0)
            font_ = 0;
        if (font_ >= 0) {
            XmListSelectPos(text_fonts_, font_ + 1, False);
            XmListSetPos(text_fonts_, font_ + 1 > 3 ? font_ + 1 - 3 : 1);
        }
        Widget buttons = XtVaCreateManagedWidget("buttons", xmRowColumnWidgetClass, rc,
                                                 XmNorientation, XmHORIZONTAL, (char*)0);
        Widget ok = XtVaCreateManagedWidget("OK", xmPushButtonWidgetClass, buttons, (char*)0);
        XtAddCallback(ok, XmNactivateCallback, text_ok_cb, this);
        Widget cancel = XtVaCreateManagedWidget("Cancel", xmPushButtonWidgetClass, buttons,
                                                (char*)0);
        XtAddCallback(cancel, XmNactivateCallback, text_cancel_cb, text_dialog_);
        Widget other = XtVaCreateManagedWidget("Font File...", xmPushButtonWidgetClass,
                                               buttons, (char*)0);
        XtAddCallback(other, XmNactivateCallback, font_button_cb, this);
        XtVaSetValues(text_dialog_, XmNdefaultButton, ok, XmNcancelButton, cancel, (char*)0);
    }
    XtManageChild(text_dialog_);
    XmProcessTraversal(text_text_, XmTRAVERSE_CURRENT);
}

/* The font file button (path 0: ask for one), and the file chosen. */
void App::font_file(const char* path)
{
    if (!path) {
        file_dialog(&font_dialog_, "fontFile", "ttrp: Font File", "*.bdf");
        return;
    }
    fonts_.push_back(ttr::Str(path));
    XmString item = xms(base_name(path));
    XmListAddItemUnselected(text_fonts_, item, 0);
    XmStringFree(item);
    font_ = fonts_.size() - 1;
    XmListSelectPos(text_fonts_, 0, False);
    XmListSetBottomPos(text_fonts_, 0);
}

/* The text drawn with the font into a brush the size of its lines. */
void App::text_ok()
{
    int* pos = 0;
    int npos = 0;
    XtVaGetValues(text_fonts_, XmNselectedPositions, &pos, XmNselectedPositionCount, &npos,
                  (char*)0);
    if (pos && npos > 0)
        font_ = pos[0] - 1;
    if (font_ < 0 || font_ >= fonts_.size()) {
        error("There is no font to draw with: choose a BDF font file.");
        return;
    }
    const char* f = fonts_[font_].c_str();
    char path[4200];
    if (*f == '/')
        snprintf(path, sizeof(path), "%s", f);
    else
        snprintf(path, sizeof(path), "%s/%s", opt_.font_dir ? opt_.font_dir : ".", f);
    tw::BdfFont font;
    if (!font.load(path)) {
        char m[4300];
        snprintf(m, sizeof(m), "%s:\nnot a BDF font ttrp can read.", path);
        error(m);
        return;
    }
    char* text = XmTextGetString(text_text_);
    if (!text)
        return;
    /* Two passes: the size, then the pixels. */
    int lh = font.cell_height(), asc = font.ascent();
    Picture& p = docs_[doc_]->page().pic;
    Brush b;
    int W = 0, H = 0;
    for (int pass = 0; pass < 2; pass++) {
        int x = 0, line = 0;
        const unsigned char* s = (const unsigned char*)text;
        while (*s) {
            if (*s == '\n') {
                s++;
                line++;
                x = 0;
                continue;
            }
            unsigned cp = decode_utf8(&s);
            const tw::BdfGlyph* g = font.find(cp);
            if (!g)
                g = font.find('?');
            if (!g) {
                x += font.cell_width();
                continue;
            }
            if (pass == 0) {
                int right = x + g->xoff + g->w;
                if (x + g->dwidth > right)
                    right = x + g->dwidth;
                if (right > W)
                    W = right;
            } else {
                const uint8_t* rows = font.rows(g);
                int stride = (g->w + 7) / 8;
                int top = line * lh + asc - g->yoff - g->h;
                for (int gy = 0; gy < g->h; gy++)
                    for (int gx = 0; gx < g->w; gx++) {
                        if (!(rows[gy * stride + gx / 8] & (0x80 >> (gx & 7))))
                            continue;
                        unsigned char* d = b.pixel(x + g->xoff + gx, top + gy);
                        if (!d)
                            continue;
                        if (p.mode() == MODE_INDEXED) {
                            d[0] = (unsigned char)st_.fg.index;
                            d[1] = 255;
                        } else {
                            memcpy(d, st_.fg.rgba, 4);
                        }
                    }
            }
            x += g->dwidth;
        }
        if (pass == 0) {
            H = (line + 1) * lh;
            if (W < 1 || !b.blank(W, H, p.mode()))
                break;
        }
    }
    XtFree(text);
    if (W < 1 || !b.width()) {
        XtUnmanageChild(text_dialog_);
        return;
    }
    XtUnmanageChild(text_dialog_);
    cut_.copy(b);
    cut_colors_ = p.colors;
    use_cut_ = true;
    if (!paints_brush(tools_.tool()))
        set_tool(T_FREEHAND);
    char m[120];
    sprintf(m, "Text %dx%d as the brush", cut_.width(), cut_.height());
    message(m);
    brush_changed();
}

} /* namespace ttrp */
