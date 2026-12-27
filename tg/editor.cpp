/*
 * tg/editor.cpp - a text editor in a Motif window (tg/editor.h). The
 * keys, the mouse and the selections are ttrcode's (src/ttrcode/app.cpp),
 * without its debugger, its agent and its tabs.
 */
#include "editor.h"

#include "../tw/grid_widget.h"

#include <stdlib.h>
#include <string.h>
#include <X11/Xatom.h>
#include <X11/Xresource.h>
#include <X11/keysym.h>
#include <Xm/Form.h>
#include <Xm/ScrollBar.h>

namespace tg {

namespace {

XContext g_editors = 0;

Editor* editor_of(Widget w)
{
    XPointer p = 0;
    if (!g_editors || XFindContext(XtDisplay(w), (XID)(unsigned long)w, g_editors, &p) != 0)
        return 0;
    return (Editor*)p;
}

void input_cb(Widget, XtPointer data, XtPointer call)
{
    ((Editor*)data)->key((TwGridCallbackStruct*)call);
}

void pointer_cb(Widget, XtPointer data, XtPointer call)
{
    ((Editor*)data)->pointer((TwGridCallbackStruct*)call);
}

void resize_cb(Widget, XtPointer data, XtPointer call)
{
    ((Editor*)data)->resized((TwGridCallbackStruct*)call);
}

void focus_cb(Widget, XtPointer data, XtPointer call)
{
    ((Editor*)data)->focus_changed(((TwGridCallbackStruct*)call)->reason == TW_CR_FOCUS_IN);
}

void scroll_cb(Widget, XtPointer data, XtPointer call)
{
    ((Editor*)data)->scrolled(((XmScrollBarCallbackStruct*)call)->value);
}

void autoscroll_timeout(XtPointer data, XtIntervalId*)
{
    ((Editor*)data)->autoscroll_step();
}

Boolean convert_sel(Widget w, Atom* sel, Atom* target, Atom* type, XtPointer* value,
                    unsigned long* length, int* format)
{
    Editor* e = editor_of(w);
    return e ? e->convert(*sel, *target, type, value, length, format) : False;
}

void lose_sel(Widget w, Atom* sel)
{
    Editor* e = editor_of(w);
    if (e)
        e->lost(*sel);
}

void got_paste_cb(Widget w, XtPointer data, Atom* sel, Atom* type, XtPointer value,
                  unsigned long* length, int* format)
{
    ((Editor*)data)->got_paste(w, *sel, *type, value, *length, *format, false);
}

void got_paste_string_cb(Widget w, XtPointer data, Atom* sel, Atom* type, XtPointer value,
                         unsigned long* length, int* format)
{
    ((Editor*)data)->got_paste(w, *sel, *type, value, *length, *format, true);
}

} /* namespace */

int key_text(const char* in, int n, char* out, int cap)
{
    bool ascii_or_utf8 = true;
    for (int i = 0; i < n && ascii_or_utf8;) {
        unsigned char c = (unsigned char)in[i];
        int len = c < 0x80 ? 1 : (c & 0xe0) == 0xc0 ? 2 : (c & 0xf0) == 0xe0 ? 3
                : (c & 0xf8) == 0xf0 ? 4 : 0;
        if (!len || i + len > n)
            ascii_or_utf8 = false;
        for (int k = 1; ascii_or_utf8 && k < len; k++)
            if (((unsigned char)in[i + k] & 0xc0) != 0x80)
                ascii_or_utf8 = false;
        i += len ? len : 1;
    }
    int o = 0;
    for (int i = 0; i < n && o + 2 < cap; i++) {
        unsigned char c = (unsigned char)in[i];
        if (ascii_or_utf8 || c < 0x80) {
            out[o++] = (char)c;
        } else {
            out[o++] = (char)(0xc0 | (c >> 6));
            out[o++] = (char)(0x80 | (c & 0x3f));
        }
    }
    return o;
}

Editor::Editor(Widget parent, const char* name, EditorHost* host, const EditorSetup& s)
    : host_(host), form_(0), grid_(0), scroll_(0), in_scroll_update_(false), selecting_(false),
      last_click_(0), click_count_(0), last_col_(-1), last_row_(-1), autoscroll_(0), drag_col_(0), drag_row_(0), overwrite_(false), hscroll_(0),
      autoscroll_id_(0), primary_(0), primary_len_(0), clipboard_(0), clipboard_len_(0)
{
    Display* dpy = XtDisplay(parent);
    a_clipboard_ = XInternAtom(dpy, "CLIPBOARD", False);
    a_utf8_ = XInternAtom(dpy, "UTF8_STRING", False);
    a_targets_ = XInternAtom(dpy, "TARGETS", False);
    a_text_ = XInternAtom(dpy, "TEXT", False);
    if (!g_editors)
        g_editors = XUniqueContext();

    form_ = XtVaCreateWidget(name, xmFormWidgetClass, parent, (char*)0);
    scroll_ = XtVaCreateManagedWidget("scrollBar", xmScrollBarWidgetClass, form_,
                                      XmNorientation, XmVERTICAL,
                                      XmNtraversalOn, False,
                                      XmNtopAttachment, XmATTACH_FORM,
                                      XmNrightAttachment, XmATTACH_FORM,
                                      XmNbottomAttachment, XmATTACH_FORM,
                                      XmNminimum, 0, XmNmaximum, 1, XmNsliderSize, 1, (char*)0);
    XtAddCallback(scroll_, XmNvalueChangedCallback, scroll_cb, this);
    XtAddCallback(scroll_, XmNdragCallback, scroll_cb, this);
    Arg args[16];
    Cardinal n = 0;
    XtSetArg(args[n], TwNfont, s.font); n++;
    if (s.fallback_fonts) {
        XtSetArg(args[n], TwNfallbackFonts, s.fallback_fonts); n++;
    }
    XtSetArg(args[n], TwNsource, (tw::Source*)&src_); n++;
    if (s.renderer && *s.renderer) {
        XtSetArg(args[n], TwNrenderer, s.renderer); n++;
    }
    XtSetArg(args[n], TwNtextRendering, s.text_rendering ? s.text_rendering : "auto"); n++;
    XtSetArg(args[n], TwNcolumns, s.columns); n++;
    XtSetArg(args[n], TwNrows, s.rows); n++;
    XtSetArg(args[n], TwNpointerShape, TwTextPointer(dpy)); n++;
    XtSetArg(args[n], XmNtopAttachment, XmATTACH_FORM); n++;
    XtSetArg(args[n], XmNleftAttachment, XmATTACH_FORM); n++;
    XtSetArg(args[n], XmNbottomAttachment, XmATTACH_FORM); n++;
    XtSetArg(args[n], XmNrightAttachment, XmATTACH_WIDGET); n++;
    XtSetArg(args[n], XmNrightWidget, scroll_); n++;
    grid_ = TwCreateGrid(form_, "grid", args, n);
    XSaveContext(dpy, (XID)(unsigned long)grid_, g_editors, (XPointer)this);
    XtAddCallback(grid_, TwNinputCallback, input_cb, this);
    XtAddCallback(grid_, TwNpointerCallback, pointer_cb, this);
    XtAddCallback(grid_, TwNresizeCallback, resize_cb, this);
    XtAddCallback(grid_, TwNfocusCallback, focus_cb, this);
    XtManageChild(grid_);
    XtVaSetValues(form_, XmNinitialFocus, grid_, (char*)0);
    XtManageChild(form_);
}

Editor::~Editor()
{
    if (autoscroll_id_)
        XtRemoveTimeOut(autoscroll_id_);
    if (grid_)
        XDeleteContext(XtDisplay(grid_), (XID)(unsigned long)grid_, g_editors);
    free(primary_);
    free(clipboard_);
}

void Editor::set_view(te::View* v)
{
    src_.set_view(v);
    if (v) {
        v->overwrite = overwrite_;
        v->set_size(src_.cols() - src_.gutter() > 1 ? src_.cols() - src_.gutter() : 1,
                    src_.rows() > 1 ? src_.rows() : 1);
        v->refit();
    }
    src_.redraw_all();
    changed(false);
}

void Editor::set_overwrite(bool on)
{
    overwrite_ = on;
    if (view())
        view()->overwrite = on;
    src_.redraw_all();
    changed(false);
}

void Editor::changed(bool follow)
{
    te::View* v = view();
    if (v && follow) {
        src_.sync_gutter();
        v->follow();
    }
    TwGridDamage(grid_);
    update_scrollbar();
    if (host_)
        host_->editor_changed(this);
}

void Editor::update_scrollbar()
{
    te::View* v = view();
    int total = v ? (int)v->document().lines() : 1;
    int rows = src_.rows() > 0 ? src_.rows() : 1;
    int value = v ? (int)v->top() : 0;
    /* The last line can scroll to the top, as in ttrcode. */
    int max = total + rows - 1;
    if (value > max - rows)
        value = max - rows;
    if (value < 0)
        value = 0;
    in_scroll_update_ = true;
    XtVaSetValues(scroll_, XmNmaximum, max, XmNsliderSize, rows, XmNvalue, value,
                  XmNpageIncrement, rows > 1 ? rows - 1 : 1, (char*)0);
    in_scroll_update_ = false;
}

void Editor::scrolled(int value)
{
    te::View* v = view();
    if (in_scroll_update_ || !v)
        return;
    v->scroll(value - v->top());
    TwGridDamage(grid_);
    if (host_)
        host_->editor_changed(this);
}

Time Editor::now() const
{
    return XtLastTimestampProcessed(XtDisplay(grid_));
}

void Editor::focus()
{
    XmProcessTraversal(grid_, XmTRAVERSE_CURRENT);
}

void Editor::set_font(const char* xlfd)
{
    XtVaSetValues(grid_, TwNfont, xlfd, (char*)0);
    src_.redraw_all();
    TwGridDamage(grid_);
}

void Editor::cell_size(int* w, int* h)
{
    TwGridGetCellSize(grid_, w, h);
}

/* ---- commands ---- */

void Editor::undo()
{
    if (view() && view()->undo())
        changed(true);
}

void Editor::redo()
{
    if (view() && view()->redo())
        changed(true);
}

void Editor::copy()
{
    te::View* v = view();
    if (!v || !v->has_selection())
        return;
    free(clipboard_);
    clipboard_ = v->copy(&clipboard_len_);
    own(a_clipboard_, now());
}

void Editor::cut()
{
    te::View* v = view();
    if (!v || !v->has_selection())
        return;
    free(clipboard_);
    clipboard_ = v->cut(&clipboard_len_);
    own(a_clipboard_, now());
    changed(true);
}

void Editor::paste()
{
    if (view())
        request_paste(a_clipboard_, now());
}

void Editor::erase()
{
    te::View* v = view();
    if (v && v->has_selection()) {
        v->del();       /* with a selection: the selection */
        changed(true);
    }
}

void Editor::select_all()
{
    te::View* v = view();
    if (!v)
        return;
    v->select_all();
    free(primary_);
    primary_ = v->copy(&primary_len_);
    own(XA_PRIMARY, now());
    changed(false);
}

/* ---- the keys ---- */

void Editor::key(TwGridCallbackStruct* cb)
{
    KeySym ks = cb->keysym;
    unsigned state = cb->state;
    if (ks == XK_Shift_L || ks == XK_Shift_R || ks == XK_Control_L || ks == XK_Control_R ||
        ks == XK_Alt_L || ks == XK_Alt_R || ks == XK_Meta_L || ks == XK_Meta_R ||
        ks == XK_Caps_Lock || ks == XK_Num_Lock || ks == XK_Super_L || ks == XK_Super_R)
        return;
    if (host_ && host_->editor_key(this, ks, state))
        return;
    te::View* vp = view();
    if (!vp)
        return;
    te::View& v = *vp;
    bool ctrl = (state & ControlMask) != 0, shift = (state & ShiftMask) != 0;
    bool alt = (state & Mod1Mask) != 0;
    bool follow = true;
    if (ctrl && !alt) {
        switch (ks) {
        case XK_z: case XK_Z:
            if (shift)
                redo();
            else
                undo();
            return;
        case XK_y: case XK_Y: redo(); return;
        case XK_x: case XK_X: cut(); return;
        case XK_c: case XK_C: copy(); return;
        case XK_v: case XK_V: paste(); return;
        case XK_a: case XK_A: select_all(); return;
        case XK_Insert: case XK_KP_Insert: copy(); return;
        default: break;
        }
    }
    switch (ks) {
    case XK_Left: case XK_KP_Left:
        v.move(ctrl ? te::MOVE_WORD_LEFT : te::MOVE_LEFT, shift);
        break;
    case XK_Right: case XK_KP_Right:
        v.move(ctrl ? te::MOVE_WORD_RIGHT : te::MOVE_RIGHT, shift);
        break;
    case XK_Up: case XK_KP_Up:
        if (ctrl) {
            v.scroll(-1);
            follow = false;
        } else {
            v.move(te::MOVE_UP, shift);
        }
        break;
    case XK_Down: case XK_KP_Down:
        if (ctrl) {
            v.scroll(1);
            follow = false;
        } else {
            v.move(te::MOVE_DOWN, shift);
        }
        break;
    case XK_Home: case XK_KP_Home:
        v.move(ctrl ? te::MOVE_DOC_START : te::MOVE_HOME, shift);
        break;
    case XK_End: case XK_KP_End:
        v.move(ctrl ? te::MOVE_DOC_END : te::MOVE_END, shift);
        break;
    case XK_Prior: case XK_KP_Prior:
        v.move(te::MOVE_PAGE_UP, shift);
        break;
    case XK_Next: case XK_KP_Next:
        v.move(te::MOVE_PAGE_DOWN, shift);
        break;
    case XK_Return: case XK_KP_Enter:
        v.newline();
        break;
    case XK_Tab: case XK_ISO_Left_Tab:
        v.tab(shift || ks == XK_ISO_Left_Tab);
        break;
    case XK_BackSpace:
        if (alt) {
            undo();
            return;
        }
        if (ctrl && !v.has_selection())
            v.move(te::MOVE_WORD_LEFT, true);
        v.backspace();
        break;
    case XK_Delete: case XK_KP_Delete:
        if (shift) {
            cut();
            return;
        }
        if (ctrl && !v.has_selection())
            v.move(te::MOVE_WORD_RIGHT, true);
        v.del();
        break;
    case XK_Insert: case XK_KP_Insert:
        if (shift)
            paste();
        else if (!alt)
            set_overwrite(!overwrite_);
        return;
    case XK_Escape:
        v.clear_selection();
        break;
    default:
        if (ctrl || alt || cb->text_len <= 0)
            return;
        {
            char t[256];
            int n = key_text(cb->text, cb->text_len, t, sizeof(t));
            /* Only printable text: control characters come as keys. */
            if (n <= 0 || (unsigned char)t[0] < 0x20 || t[0] == 0x7f)
                return;
            v.type(t, (size_t)n);
        }
        break;
    }
    changed(follow);
}

/* ---- the mouse ---- */

te::Pos Editor::pos_at(int col, int row)
{
    te::View* v = view();
    int x = col - src_.gutter() + v->left();
    if (x < 0)
        x = 0;
    return v->pos_at(v->top() + row, x);
}

void Editor::autoscroll_step()
{
    autoscroll_id_ = 0;
    te::View* v = view();
    if (!v || !selecting_ || (!autoscroll_ && !hscroll_))
        return;
    if (autoscroll_)
        v->scroll(autoscroll_);
    /* The pointer's column, not the line's end: on a long line that
     * would put the cursor far out of sight. Past the left or right
     * edge it is one column beyond, and following scrolls sideways. */
    int row = autoscroll_ < 0 ? 0 : autoscroll_ > 0 ? src_.rows() - 1 : drag_row_;
    v->set_cursor(pos_at(drag_col_, row), true);
    changed(true);
    autoscroll_id_ = XtAppAddTimeOut(XtWidgetToApplicationContext(grid_), 50, autoscroll_timeout,
                                     this);
}

void Editor::pointer(TwGridCallbackStruct* cb)
{
    te::View* vp = view();
    if (!vp)
        return;
    te::View& v = *vp;
    Time t = cb->event ? cb->event->xbutton.time : CurrentTime;
    if (cb->reason == TW_CR_BUTTON_PRESS) {
        switch (cb->button) {
        case 1: {
            focus();
            bool same = cb->col == last_col_ && cb->row == last_row_;
            Time multi = (Time)XtGetMultiClickTime(XtDisplay(grid_));
            click_count_ = same && t - last_click_ < multi ? click_count_ % 3 + 1 : 1;
            last_click_ = t;
            last_col_ = cb->col;
            last_row_ = cb->row;
            te::Pos p = pos_at(cb->col, cb->row);
            const te::Document& d = v.document();
            if (cb->col < src_.gutter() || click_count_ == 3) {
                /* The gutter (or a triple click) selects the line. */
                long last = d.lines() - 1;
                v.set_cursor(te::Pos(p.line, 0), false);
                v.set_cursor(p.line < last ? te::Pos(p.line + 1, 0)
                                           : te::Pos(p.line, d.length(p.line)),
                             true);
            } else if (click_count_ == 2) {
                v.select_word(p);
            } else {
                v.set_cursor(p, (cb->state & ShiftMask) != 0);
            }
            selecting_ = true;
            changed(false);
            break;
        }
        case 2:
            v.set_cursor(pos_at(cb->col, cb->row), false);
            request_paste(XA_PRIMARY, t);
            break;
        case 4: case 5:
            v.scroll(cb->button == 4 ? -3 : 3);
            changed(false);
            break;
        default:
            break;
        }
        return;
    }
    if (cb->reason == TW_CR_MOTION) {
        if (!selecting_ || !(cb->state & Button1Mask))
            return;
        int cw, ch;
        TwGridGetCellSize(grid_, &cw, &ch);
        int h = src_.rows() * ch + 4;
        int w = src_.cols() * cw + 4;
        autoscroll_ = cb->y < 0 ? -1 : cb->y >= h ? 1 : 0;
        /* The grid gives the nearest cell; past the text's left edge
         * (the gutter included) or the right edge, one column beyond. */
        hscroll_ = cb->x < src_.gutter() * cw ? -1 : cb->x >= w ? 1 : 0;
        if (hscroll_ < 0 && v.left() == 0)
            hscroll_ = 0;
        drag_col_ = hscroll_ < 0 ? src_.gutter() - 1 : hscroll_ > 0 ? src_.cols() : cb->col;
        drag_row_ = cb->row;
        if ((autoscroll_ || hscroll_) && !autoscroll_id_)
            autoscroll_step();
        if (!autoscroll_ && !hscroll_) {
            v.set_cursor(pos_at(cb->col, cb->row), true);
            changed(true);
        }
        return;
    }
    if (cb->reason == TW_CR_BUTTON_RELEASE && cb->button == 1 && selecting_) {
        selecting_ = false;
        autoscroll_ = 0;
        hscroll_ = 0;
        if (autoscroll_id_) {
            XtRemoveTimeOut(autoscroll_id_);
            autoscroll_id_ = 0;
        }
        if (v.has_selection()) {
            free(primary_);
            primary_ = v.copy(&primary_len_);
            own(XA_PRIMARY, t);
        }
    }
}

void Editor::resized(TwGridCallbackStruct* cb)
{
    src_.set_size(cb->cols, cb->rows);
    if (view()) {
        view()->refit();
        view()->follow();
    }
    TwGridDamage(grid_);
    update_scrollbar();
    if (host_)
        host_->editor_changed(this);
}

void Editor::focus_changed(bool in)
{
    src_.set_cursor_visible(in);
    TwGridDamage(grid_);
    if (host_)
        host_->editor_focus(this, in);
}

/* ---- the selections ---- */

void Editor::own(Atom sel, Time t)
{
    if (!XtOwnSelection(grid_, sel, t, convert_sel, lose_sel, 0)) {
        if (sel == XA_PRIMARY) {
            free(primary_);
            primary_ = 0;
        }
    }
}

Boolean Editor::convert(Atom sel, Atom target, Atom* type, XtPointer* value,
                        unsigned long* length, int* format)
{
    const char* src = sel == XA_PRIMARY ? primary_ : clipboard_;
    size_t len = sel == XA_PRIMARY ? primary_len_ : clipboard_len_;
    if (!src)
        return False;
    if (target == a_targets_) {
        Atom* t = (Atom*)XtMalloc(4 * sizeof(Atom));
        t[0] = a_targets_;
        t[1] = a_utf8_;
        t[2] = XA_STRING;
        t[3] = a_text_;
        *value = (XtPointer)t;
        *length = 4;
        *type = XA_ATOM;
        *format = 32;
        return True;
    }
    char* v = XtMalloc((Cardinal)(len + 1));
    size_t o = 0;
    if (target == a_utf8_) {
        memcpy(v, src, len);
        o = len;
        *type = a_utf8_;
    } else if (target == XA_STRING || target == a_text_) {
        /* Latin-1; other characters become '?'. */
        for (size_t i = 0; i < len;) {
            unsigned char c = (unsigned char)src[i];
            if (c < 0x80) {
                v[o++] = (char)c;
                i++;
            } else if ((c & 0xe0) == 0xc0 && i + 1 < len) {
                unsigned cp = ((c & 0x1fu) << 6) | ((unsigned char)src[i + 1] & 0x3f);
                v[o++] = (char)(cp < 256 ? cp : '?');
                i += 2;
            } else {
                v[o++] = '?';
                i += (c & 0xf0) == 0xe0 ? 3 : (c & 0xf8) == 0xf0 ? 4 : 1;
            }
        }
        *type = XA_STRING;
    } else {
        XtFree(v);
        return False;
    }
    v[o] = 0;
    *value = (XtPointer)v;
    *length = o;
    *format = 8;
    return True;
}

void Editor::lost(Atom sel)
{
    if (sel == XA_PRIMARY) {
        free(primary_);
        primary_ = 0;
        primary_len_ = 0;
    }
}

void Editor::request_paste(Atom sel, Time t)
{
    XtGetSelectionValue(grid_, sel, a_utf8_, got_paste_cb, (XtPointer)this, t);
}

void Editor::got_paste(Widget w, Atom sel, Atom type, XtPointer value, unsigned long length,
                       int format, bool second_try)
{
    te::View* v = view();
    if (value && format == 8 && type == a_utf8_ && !second_try) {
        if (v)
            v->paste((const char*)value, (size_t)length);
    } else if (value && format == 8 && (type == XA_STRING || type == a_text_)) {
        char* u = (char*)malloc(length * 2 + 1);
        size_t o = 0;
        const unsigned char* p = (const unsigned char*)value;
        for (unsigned long i = 0; u && i < length; i++) {
            if (p[i] < 0x80) {
                u[o++] = (char)p[i];
            } else {
                u[o++] = (char)(0xc0 | (p[i] >> 6));
                u[o++] = (char)(0x80 | (p[i] & 0x3f));
            }
        }
        if (v && u)
            v->paste(u, o);
        free(u);
    } else if (!second_try) {
        XtGetSelectionValue(w, sel, XA_STRING, got_paste_string_cb, (XtPointer)this,
                            XtLastTimestampProcessed(XtDisplay(w)));
    }
    if (value)
        XtFree((char*)value);
    changed(true);
}

} /* namespace tg */
