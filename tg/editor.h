/*
 * tg/editor.h - a text editor in a Motif window (tg/DESIGN.md): a TwGrid
 * drawing a te::View through EditSource, its scroll bar, and what the
 * keys, the mouse and the X selections do. ttrn is this and its menus;
 * ttrcode's editor and ttrm's panes do the same things their own way, and
 * can move onto it.
 *
 * The keys are those of Windows' editors: arrows, Home and End (Ctrl: the
 * document), Page Up and Down, Ctrl+arrows by word, Shift to select;
 * Ctrl+Z, Ctrl+Y (Ctrl+Shift+Z), Ctrl+X, Ctrl+C, Ctrl+V, Ctrl+A, and
 * Shift+Delete, Ctrl+Insert, Shift+Insert; Ctrl+Backspace and Ctrl+Delete
 * by word; Ctrl+Up and Ctrl+Down scroll; Insert switches between inserting
 * and overwriting (a block caret). The host sees every key first.
 *
 * The mouse: click, Shift+click, drag (scrolling past the edges), double
 * click a word, triple click (or the gutter) a line, button 2 pastes the
 * primary selection, the wheel scrolls three lines.
 */
#ifndef TG_EDITOR_H
#define TG_EDITOR_H

#include "editsource.h"

#include <Xm/Xm.h>

struct TwGridCallbackStruct;

namespace tg {

class Editor;

class EditorHost {
public:
    virtual ~EditorHost() {}
    /* A key, before the editor's own; true when the host took it. */
    virtual bool editor_key(Editor* e, KeySym ks, unsigned state)
    {
        (void)e;
        (void)ks;
        (void)state;
        return false;
    }
    /* After the text, the caret, the selection or the scrolling changed. */
    virtual void editor_changed(Editor* e) = 0;
    virtual void editor_focus(Editor* e, bool in)
    {
        (void)e;
        (void)in;
    }
};

struct EditorSetup {
    const char* font;               /* XLFD */
    const char* fallback_fonts;     /* tt::font_path's folders; 0: none */
    const char* renderer;           /* TwGrid's: auto, core, soft, gl; 0: auto */
    const char* text_rendering;     /* sharp, smooth, auto; kept by pointer */
    int columns, rows;              /* the size asked for at first */

    EditorSetup()
        : font(0), fallback_fonts(0), renderer(0), text_rendering("auto"), columns(80),
          rows(25)
    {
    }
};

class Editor {
public:
    /* A form in 'parent' with the grid and its scroll bar, managed. */
    Editor(Widget parent, const char* name, EditorHost* host, const EditorSetup& s);
    ~Editor();

    Widget widget() const { return form_; }
    Widget grid() const { return grid_; }
    EditSource& source() { return src_; }

    /* The text shown (0: none); the view stays the caller's. */
    void set_view(te::View* v);
    te::View* view() const { return src_.view(); }

    /* After the caller changed the view: the caret into sight (follow),
     * a new frame, the scroll bar, and the host told. */
    void changed(bool follow);

    void undo();
    void redo();
    void cut();
    void copy();
    void paste();           /* the clipboard */
    void erase();           /* the selection */
    void select_all();
    void focus();
    /* Overwrite mode (the Insert key), for every view shown. */
    bool overwrite() const { return overwrite_; }
    void set_overwrite(bool on);

    void set_font(const char* xlfd);
    /* The cell grid's size, for the window's first size. */
    void cell_size(int* w, int* h);

    /* Callbacks (static trampolines in editor.cpp). */
    void key(TwGridCallbackStruct* cb);
    void pointer(TwGridCallbackStruct* cb);
    void resized(TwGridCallbackStruct* cb);
    void focus_changed(bool in);
    void scrolled(int value);
    void autoscroll_step();
    Boolean convert(Atom sel, Atom target, Atom* type, XtPointer* value, unsigned long* length,
                    int* format);
    void lost(Atom sel);
    void got_paste(Widget w, Atom sel, Atom type, XtPointer value, unsigned long length,
                   int format, bool second_try);

private:
    void update_scrollbar();
    te::Pos pos_at(int col, int row);
    void own(Atom sel, Time t);
    void request_paste(Atom sel, Time t);
    Time now() const;

    EditorHost* host_;
    EditSource src_;
    Widget form_, grid_, scroll_;
    bool in_scroll_update_;
    bool selecting_;
    Time last_click_;
    int click_count_, last_col_, last_row_;
    int autoscroll_;
    int drag_col_, drag_row_;   /* the pointer's cell in a drag (the column may be
                                 * one past either edge), for autoscroll */
    bool overwrite_;
    int hscroll_;               /* -1, 1: dragging past the left / right edge */
    XtIntervalId autoscroll_id_;
    char* primary_;
    size_t primary_len_;
    char* clipboard_;
    size_t clipboard_len_;
    Atom a_clipboard_, a_utf8_, a_targets_, a_text_;

    Editor(const Editor&);
    Editor& operator=(const Editor&);
};

/* Text from a key: UTF-8, or Latin-1 made UTF-8 in a locale without it. */
int key_text(const char* in, int n, char* out, int cap);

} /* namespace tg */

#endif
