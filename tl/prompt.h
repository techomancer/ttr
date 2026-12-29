/*
 * tl/prompt.h - an input line drawn under a terminal's output, for a
 * terminal with no program that shows a conversation (ttrcode's Agent
 * pane). The host feeds the output through the prompt, which takes its
 * lines away, feeds the bytes and draws them again after the output; the
 * host gives it the keys and the pasted text, and reads the text when it
 * is sent. One grid, one font: the conversation and what is typed into
 * it. See tl/DESIGN.md.
 *
 * The prompt is drawn as
 *
 *     (a blank line, when the output above has text)
 *     header lines, in their own style (a question for the user)
 *     > the input, wrapped at the width,
 *       its next lines indented
 *
 * with the terminal's cursor at the caret. The output's cursor (place,
 * attributes, a pending wrap) is put back before more output comes, so
 * the bytes fed carry on as if the prompt had never been there.
 */
#ifndef TL_PROMPT_H
#define TL_PROMPT_H

#include "buffer.h"
#include "terminal.h"

namespace tl {

class Prompt {
public:
    Prompt();
    ~Prompt();

    /* The terminal it draws in; null: none (the text is kept). The
     * prompt is drawn at once. */
    void attach(Terminal* t);
    /* Output for the terminal, UTF-8 with escape sequences. */
    void output(const char* s, size_t n);
    /* Taken away and drawn again. */
    void redraw();
    /* Taken away, until show(): before the terminal is resized (its
     * reflow would carry the prompt's rows with the output's), then
     * drawn again for the new width. Output fed meanwhile goes through. */
    void hide();
    void show();
    /* The terminal was cleared or reset behind the prompt's back: it is
     * not on the screen any more, and is drawn again. */
    void forget();

    /* Lines over the input, as plain UTF-8 ("\n" between lines), shown
     * in an SGR style such as "1;33"; null or "": none. */
    void set_header(const char* utf8, const char* sgr);
    /* Dim text in the empty input ("Enter sends ..."). */
    void set_hint(const char* utf8);

    const char* text() const { return text_.c_str(); }
    size_t size() const { return text_.size(); }
    size_t caret() const { return caret_; }
    bool empty() const { return text_.size() == 0; }
    /* The input replaced, the caret at its end. */
    void set_text(const char* utf8, size_t n);
    /* Typed or pasted text at the caret: CR LF and CR become LF, other
     * control characters go (tabs stay). */
    void insert(const char* utf8, size_t n);
    /* An editing key (KEY_*, MOD_*): true if the prompt used it.
     * Left/Right (Ctrl: by words), Home/End (Ctrl: of the text), Up/Down
     * (between lines; from the first or last line, through what was
     * sent before), Backspace/Delete (Ctrl or Alt: a word), Shift+Enter
     * (a new line). Plain Enter, Escape and the rest are the host's. */
    bool key(int k, unsigned mods);
    /* Ctrl+K and Ctrl+U: the rest of the line, the line before the caret
     * (at a line's start, the line end before it). */
    void kill_to_end();
    void kill_to_start();
    /* The text was sent: remembered for Up, and the input emptied. */
    void commit();

    /* For tests: the rows of the input as laid out at a width. */
    int layout_rows(int width, int* caret_row, int* caret_col);

private:
    struct Line {
        size_t a, b;        /* bytes of the text on this row */
    };

    void draw();
    void erase();
    void changed();
    int layout(int width);
    int width_of(uint32_t cp, int col) const;
    size_t next(size_t i) const;
    size_t prev(size_t i) const;
    size_t word_left(size_t i) const;
    size_t word_right(size_t i) const;
    size_t line_start(size_t i) const;
    size_t line_end(size_t i) const;
    void remove(size_t a, size_t b);
    void vertical(int dir);
    bool history(int dir);
    int input_width() const;
    bool row_blank(uint64_t abs) const;

    Terminal* term_;
    Buffer text_;
    size_t caret_;
    int goal_col_;          /* Up/Down keep to it; -1: the caret's */
    Buffer header_, header_sgr_, hint_;
    bool drawn_;
    bool hidden_;
    Cursor saved_;          /* the output's cursor, under the prompt */
    int anchor_;            /* where the output ends (a Grid anchor); 0 */
    int top_;               /* the first input row shown */
    /* The layout, from layout(). */
    Line* lines_;
    int nlines_, lines_cap_;
    int caret_row_, caret_col_;
    /* What was sent, oldest first; hist_pos_ == nhist_: the draft. */
    char** hist_;
    int nhist_, hist_pos_;
    Buffer draft_;

    Prompt(const Prompt&);
    Prompt& operator=(const Prompt&);
};

} /* namespace tl */

#endif
