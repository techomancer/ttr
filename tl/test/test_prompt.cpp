#include "tltest.h"
#include "../prompt.h"
#include "../input.h"

#include <stdio.h>
#include <string.h>

using namespace tl;

namespace {

struct P {
    Terminal term;
    Prompt prompt;
    Buffer buf;

    P(int cols, int rows, size_t sb = 100)
    {
        term.init(cols, rows, sb);
        prompt.attach(&term);
    }
    P& out(const char* s) { prompt.output(s, strlen(s)); return *this; }
    P& type(const char* s) { prompt.insert(s, strlen(s)); return *this; }
    P& key(int k, unsigned m = 0) { prompt.key(k, m); return *this; }
    const char* screen()
    {
        buf.clear();
        term.screen_text(buf);
        return buf.c_str();
    }
    bool at(int x, int y) const { return term.cursor().x == x && term.cursor().y == y; }
};

#define CHECK_AT(p, cx, cy)                                                     \
    do {                                                                        \
        tl_test_checks++;                                                       \
        if (!(p).at(cx, cy)) {                                                  \
            char m_[96];                                                        \
            sprintf(m_, "cursor at %d,%d, want %d,%d", (p).term.cursor().x,     \
                    (p).term.cursor().y, cx, cy);                               \
            tl_test_fail(__FILE__, __LINE__, m_);                               \
        }                                                                       \
    } while (0)

void drawing()
{
    /* An empty terminal: the prompt at the top, no blank line. */
    P e(20, 6);
    e.prompt.set_hint("Ask");
    TL_CHECK_STR(e.screen(), "> Ask");
    CHECK_AT(e, 2, 0);
    TL_CHECK(e.term.modes().cursor_visible);

    /* After a line in progress: a line end and a blank line first. */
    P p(20, 6);
    p.out("line one\r\nhalf");
    TL_CHECK_STR(p.screen(), "line one\nhalf\n\n> ");
    CHECK_AT(p, 2, 3);
    /* More output carries on the line, the prompt follows it. */
    p.out("ed\r\n");
    TL_CHECK_STR(p.screen(), "line one\nhalfed\n\n> ");
    p.out("next");
    TL_CHECK_STR(p.screen(), "line one\nhalfed\nnext\n\n> ");
    /* After a blank line, no second one. */
    p.out("\r\n\r\n");
    TL_CHECK_STR(p.screen(), "line one\nhalfed\nnext\n\n> ");
    CHECK_AT(p, 2, 4);

    /* The output's attributes survive the prompt's. */
    P s(20, 6);
    s.out("\033[31mred");
    s.type("x");
    s.out("more");
    TL_CHECK_STR(s.screen(), "redmore\n\n> x");
    TL_CHECK(s.term.grid().cell(3, 0).style == s.term.grid().cell(0, 0).style);
    TL_CHECK(s.term.grid().cell(3, 0).style != 0);

    /* A pending wrap: the next output goes to the next row, joined. */
    P w(10, 6);
    w.out("0123456789");
    TL_CHECK_STR(w.screen(), "0123456789\n\n> ");
    w.out("AB");
    TL_CHECK_STR(w.screen(), "0123456789\nAB\n\n> ");
    TL_CHECK((w.term.grid().row(0).flags & ROW_WRAPPED) != 0);

    /* The prompt scrolled the output up: it carries on where it was. */
    P r(20, 4);
    r.out("a\r\nb\r\nc\r\nd");
    TL_CHECK_STR(r.screen(), "c\nd\n\n> ");
    r.out("e\r\nf");
    TL_CHECK_STR(r.screen(), "de\nf\n\n> ");
    r.prompt.set_text("", 0);
    r.out("g");
    TL_CHECK_STR(r.screen(), "de\nfg\n\n> ");

    /* The cursor goes away while output is fed and comes back. */
    P c(20, 6);
    c.out("\033[?25l");
    TL_CHECK(c.term.modes().cursor_visible);

    /* A header over the input. */
    P h(30, 8);
    h.out("text");
    h.prompt.set_header("Allow: run make?\n1 Yes  2 No", "1;33");
    TL_CHECK_STR(h.screen(), "text\n\nAllow: run make?\n1 Yes  2 No\n> ");
    h.prompt.set_header(0, 0);
    TL_CHECK_STR(h.screen(), "text\n\n> ");

    /* forget(): the screen was cleared behind it. */
    P f(20, 6);
    f.out("hello");
    f.term.feed("\033[H\033[2J");
    f.prompt.forget();
    TL_CHECK_STR(f.screen(), "> ");
}

void input_layout()
{
    /* Wrapped at the width, the caret after it. */
    P p(10, 6);
    p.type("abcdefghijk");
    TL_CHECK_STR(p.screen(), "> abcdefgh\n  ijk");
    CHECK_AT(p, 5, 1);
    /* A full row: the caret on the next. */
    P q(10, 6);
    q.type("abcdefgh");
    TL_CHECK_STR(q.screen(), "> abcdefgh\n  ");
    CHECK_AT(q, 2, 1);
    int row, col;
    TL_CHECK(q.prompt.layout_rows(8, &row, &col) == 2);
    TL_CHECK(row == 1 && col == 0);
    /* Line ends and tabs. */
    P l(20, 6);
    l.type("one\ntwo\tx");
    TL_CHECK_STR(l.screen(), "> one\n  two x");
    CHECK_AT(l, 7, 1);
    /* Wide characters do not split. */
    P w(8, 6);
    w.type("ab\xe4\xb8\xad\xe4\xb8\xad\xe4\xb8\xad");
    TL_CHECK(w.prompt.layout_rows(6, &row, &col) == 2);
    TL_CHECK(row == 1 && col == 2);
    /* Taller than the terminal: the rows around the caret. */
    P t(10, 4);
    t.type("1\n2\n3\n4\n5\n6");
    TL_CHECK_STR(t.screen(), "  3\n  4\n  5\n  6");
    t.key(KEY_HOME, MOD_CTRL);
    TL_CHECK_STR(t.screen(), "> 1\n  2\n  3\n  4");
    CHECK_AT(t, 2, 0);
}

void editing()
{
    P p(40, 6);
    p.type("hello world");
    p.key(KEY_LEFT).key(KEY_LEFT).type("X");
    TL_CHECK_STR(p.prompt.text(), "hello worXld");
    p.key(KEY_LEFT, MOD_CTRL);
    TL_CHECK(p.prompt.caret() == 6);
    p.key(KEY_LEFT, MOD_CTRL);
    TL_CHECK(p.prompt.caret() == 0);
    p.key(KEY_RIGHT, MOD_CTRL);
    TL_CHECK(p.prompt.caret() == 6);
    p.key(KEY_END);
    p.key(KEY_BACKSPACE, MOD_CTRL);
    TL_CHECK_STR(p.prompt.text(), "hello ");
    p.key(KEY_HOME).key(KEY_DELETE);
    TL_CHECK_STR(p.prompt.text(), "ello ");
    p.key(KEY_DELETE, MOD_CTRL);
    TL_CHECK_STR(p.prompt.text(), "");
    /* Multibyte and combining characters move as one. */
    p.type("a\xc3\xa9" "e\xcc\x81" "b");
    p.key(KEY_LEFT).key(KEY_LEFT);
    TL_CHECK(p.prompt.caret() == 3);
    p.key(KEY_BACKSPACE);
    TL_CHECK_STR(p.prompt.text(), "ae\xcc\x81" "b");
    p.prompt.set_text("", 0);

    /* Shift+Enter is a new line; plain Enter is the host's. */
    TL_CHECK(!p.prompt.key(KEY_ENTER, 0));
    TL_CHECK(p.prompt.key(KEY_ENTER, MOD_SHIFT));
    TL_CHECK_STR(p.prompt.text(), "\n");
    p.prompt.set_text("", 0);
    TL_CHECK(!p.prompt.key(KEY_ESCAPE, 0));

    /* Pasted text: CR LF to LF, controls dropped. */
    p.type("a\r\nb\rc\x01\x1b" "d");
    TL_CHECK_STR(p.prompt.text(), "a\nb\ncd");

    /* Up and down between lines, keeping the column. */
    p.prompt.set_text("first line\nab\nthird line", 24);
    p.key(KEY_UP);
    TL_CHECK(p.prompt.caret() == 13);       /* end of "ab" */
    p.key(KEY_UP);
    TL_CHECK(p.prompt.caret() == 10);       /* column 10 of the first line */
    p.key(KEY_DOWN).key(KEY_DOWN);
    TL_CHECK(p.prompt.caret() == 24);

    /* Ctrl+K, Ctrl+U. */
    p.prompt.set_text("abc\ndef", 7);
    p.key(KEY_LEFT).key(KEY_LEFT);
    p.prompt.kill_to_start();
    TL_CHECK_STR(p.prompt.text(), "abc\nef");
    p.prompt.kill_to_start();
    TL_CHECK_STR(p.prompt.text(), "abcef");
    p.prompt.kill_to_end();
    TL_CHECK_STR(p.prompt.text(), "abc");

    /* History: what was sent, back with Up; the draft with Down. */
    P h(40, 6);
    h.type("one");
    h.prompt.commit();
    h.type("two");
    h.prompt.commit();
    h.prompt.commit();                      /* nothing to remember */
    TL_CHECK_STR(h.prompt.text(), "");
    h.type("dra");
    h.key(KEY_UP);
    TL_CHECK_STR(h.prompt.text(), "two");
    h.key(KEY_UP);
    TL_CHECK_STR(h.prompt.text(), "one");
    h.key(KEY_UP);
    TL_CHECK_STR(h.prompt.text(), "one");
    h.key(KEY_DOWN).key(KEY_DOWN);
    TL_CHECK_STR(h.prompt.text(), "dra");
    TL_CHECK_STR(h.screen(), "> dra");
}

void resizing()
{
    /* Off the screen while the terminal reflows, back for the new width. */
    P p(20, 6);
    p.out("abcdefghijklmno");
    p.type("typed");
    p.prompt.hide();
    p.term.resize(10, 6);
    p.prompt.show();
    TL_CHECK_STR(p.screen(), "abcdefghij\nklmno\n\n> typed");
    p.out("pq");
    TL_CHECK_STR(p.screen(), "abcdefghij\nklmnopq\n\n> typed");
    p.prompt.hide();
    p.term.resize(30, 6);
    p.prompt.show();
    TL_CHECK_STR(p.screen(), "abcdefghijklmnopq\n\n> typed");
    CHECK_AT(p, 7, 2);
    /* Output while hidden goes straight through. */
    p.prompt.hide();
    p.out("r");
    TL_CHECK_STR(p.screen(), "abcdefghijklmnopqr");
    p.prompt.show();

    /* Too small for it: not drawn, and the output is left alone. */
    p.prompt.hide();
    p.term.resize(1, 1);
    p.prompt.show();
    p.prompt.hide();
    p.term.resize(30, 6);
    p.prompt.show();
    TL_CHECK_STR(p.screen(), "abcdefghijklmnopqr\n\n> typed");

    /* A header taller than the terminal is left out; the input stays. */
    P h(20, 4);
    h.out("x\r\n");
    h.prompt.set_header("one\ntwo\nthree\nfour", "1");
    TL_CHECK_STR(h.screen(), "x\n\n> ");
    h.prompt.set_header("one", "1");
    TL_CHECK_STR(h.screen(), "x\n\none\n> ");
    h.out("y");
    TL_CHECK_STR(h.screen(), "y\n\none\n> ");
    h.out("z");
    TL_CHECK_STR(h.screen(), "yz\n\none\n> ");
}

} /* namespace */

void tl_test_prompt()
{
    drawing();
    input_layout();
    editing();
    resizing();
}
