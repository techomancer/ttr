/* Tests for te: the document (edits, undo, search) and the view (moves,
 * editing commands, layout). */
#include "../diff.h"
#include "../document.h"
#include "../file.h"
#include "../syntax.h"
#include "../view.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static int g_checks, g_failures;

#define CHECK(c) check((c), __FILE__, __LINE__, #c)
#define CHECK_TEXT(d, want) check_text((d), (want), __FILE__, __LINE__)
#define CHECK_POS(p, l, c) check_pos((p), (l), (c), __FILE__, __LINE__)

static void check(bool ok, const char* file, int line, const char* what)
{
    g_checks++;
    if (!ok) {
        g_failures++;
        printf("%s:%d: failed: %s\n", file, line, what);
    }
}

static void check_text(const te::Document& d, const char* want, const char* file, int line)
{
    size_t n;
    char* t = d.text(&n);
    g_checks++;
    if (n != strlen(want) || memcmp(t, want, n) != 0) {
        g_failures++;
        printf("%s:%d: got \"%.*s\", want \"%s\"\n", file, line, (int)n, t, want);
    }
    free(t);
}

static void check_pos(te::Pos p, long l, size_t c, const char* file, int line)
{
    g_checks++;
    if (p.line != l || p.col != c) {
        g_failures++;
        printf("%s:%d: got %ld:%lu, want %ld:%lu\n", file, line, p.line, (unsigned long)p.col, l,
               (unsigned long)c);
    }
}

static void load(te::Document& d, const char* s)
{
    d.set_text(s, strlen(s));
}

/* Lines that point into the loaded text are copied before they change;
 * undo brings back the text as loaded. */
static void test_borrowed()
{
    te::Document d;
    const char* text = "alpha\nbeta\ngamma\ndelta";
    char* buf = (char*)malloc(strlen(text) + 1);
    strcpy(buf, text);
    d.adopt_text(buf, strlen(text));
    CHECK(d.lines() == 4 && d.length(1) == 4);
    d.insert(te::Pos(1, 2), "XY", 2);
    CHECK_TEXT(d, "alpha\nbeXYta\ngamma\ndelta");
    CHECK(strcmp(buf, text) == 0);      /* the loaded text is not written */
    d.erase(te::Pos(0, 3), te::Pos(2, 1));
    CHECK_TEXT(d, "alpamma\ndelta");
    d.insert(te::Pos(1, 5), "\nnew", 4);
    CHECK_TEXT(d, "alpamma\ndelta\nnew");
    te::Pos c;
    while (d.undo(&c))
        ;
    CHECK_TEXT(d, text);
    CHECK(!d.modified());
    CHECK(strcmp(buf, text) == 0);
    /* CRLF lines leave out their CR. */
    const char* crlf = "a\r\nbc\r\n";
    buf = (char*)malloc(strlen(crlf) + 1);
    strcpy(buf, crlf);
    d.adopt_text(buf, strlen(crlf));
    CHECK(d.crlf() && d.lines() == 3 && d.length(0) == 1 && d.length(1) == 2);
    d.insert(te::Pos(0, 1), "z", 1);
    CHECK_TEXT(d, "az\r\nbc\r\n");
}

static bool write_raw(const char* path, const char* s, size_t n)
{
    FILE* f = fopen(path, "wb");
    if (!f)
        return false;
    bool ok = fwrite(s, 1, n, f) == n;
    return fclose(f) == 0 && ok;
}

static bool file_is(const char* path, const char* want, size_t n)
{
    char* got;
    size_t gn;
    if (te::read_file(path, &got, &gn, 0) != 0)
        return false;
    bool ok = gn == n && memcmp(got, want, n) == 0;
    free(got);
    return ok;
}

/* Files: byte order marks and UTF-16 come back as they were. */
static void test_files()
{
    char path[64];
    sprintf(path, "/tmp/te_test_%ld", (long)getpid());
    te::Document d;
    time_t t;

    static const char bom8[] = "\xef\xbb\xbfh\xc3\xa9\n";
    CHECK(write_raw(path, bom8, 7));
    CHECK(te::load_file(d, path, &t) == 0 && t != 0);
    CHECK(d.encoding() == te::Document::UTF8_BOM);
    CHECK_TEXT(d, "h\xc3\xa9\n");
    CHECK(te::save_file(d, path, 0) == 0 && file_is(path, bom8, 7));

    /* "a", U+00E9, U+1F600 (a surrogate pair), "\n" */
    static const char le[] = "\xff\xfe" "a\0" "\xe9\0" "\x3d\xd8\x00\xde" "\n\0";
    static const char be[] = "\xfe\xff" "\0a" "\0\xe9" "\xd8\x3d\xde\x00" "\0\n";
    static const char utf8[] = "a\xc3\xa9\xf0\x9f\x98\x80\n";
    CHECK(write_raw(path, le, 12));
    CHECK(te::load_file(d, path, 0) == 0 && d.encoding() == te::Document::UTF16LE);
    CHECK_TEXT(d, utf8);
    CHECK(te::save_file(d, path, 0) == 0 && file_is(path, le, 12));
    CHECK(write_raw(path, be, 12));
    CHECK(te::load_file(d, path, 0) == 0 && d.encoding() == te::Document::UTF16BE);
    CHECK_TEXT(d, utf8);
    d.insert(te::Pos(0, 0), "b", 1);
    static const char be2[] = "\xfe\xff" "\0b" "\0a" "\0\xe9" "\xd8\x3d\xde\x00" "\0\n";
    CHECK(te::save_file(d, path, 0) == 0 && file_is(path, be2, 14));

    /* Plain UTF-8 stays without a mark; a missing file is empty. */
    CHECK(write_raw(path, "x\n", 2));
    CHECK(te::load_file(d, path, 0) == 0 && d.encoding() == te::Document::UTF8);
    unlink(path);
    CHECK(te::load_file(d, path, 0) == ENOENT && d.lines() == 1 && d.length(0) == 0);

    CHECK(te::looks_binary("ab\0c", 4));
    CHECK(!te::looks_binary("abc", 3));
    CHECK(!te::looks_binary(le, 12));
}

static void test_document()
{
    te::Document d;
    CHECK(d.lines() == 1);
    CHECK_TEXT(d, "");
    load(d, "one\ntwo\nthree\n");
    CHECK(d.lines() == 4);
    CHECK(d.length(2) == 5);
    CHECK(!d.modified());
    CHECK_TEXT(d, "one\ntwo\nthree\n");

    te::Pos e = d.insert(te::Pos(1, 1), "XX\nYY", 5);
    CHECK_POS(e, 2, 2);
    CHECK_TEXT(d, "one\ntXX\nYYwo\nthree\n");
    CHECK(d.modified());
    d.erase(te::Pos(1, 1), te::Pos(2, 2));
    CHECK_TEXT(d, "one\ntwo\nthree\n");

    size_t n;
    char* g = d.get(te::Pos(0, 1), te::Pos(1, 2), &n);
    CHECK(n == 5 && memcmp(g, "ne\ntw", 5) == 0);
    free(g);

    /* Undo and redo; back at the saved state counts as unmodified. */
    te::Pos c;
    CHECK(d.undo(&c));
    CHECK_TEXT(d, "one\ntXX\nYYwo\nthree\n");
    CHECK(d.undo(&c));
    CHECK_TEXT(d, "one\ntwo\nthree\n");
    CHECK(!d.modified());
    CHECK(!d.undo(&c));
    CHECK(d.redo(&c));
    CHECK(d.modified());
    CHECK(d.redo(&c));
    CHECK(!d.redo(&c));
    d.mark_saved();
    CHECK(!d.modified());

    /* CRLF files stay CRLF; mixed ones are taken as LF. */
    load(d, "a\r\nb\r\n");
    CHECK(d.crlf());
    CHECK(d.length(0) == 1);
    CHECK_TEXT(d, "a\r\nb\r\n");
    load(d, "a\r\nb\n");
    CHECK(!d.crlf());

    /* Clamp. */
    load(d, "ab\ncd");
    CHECK_POS(d.clamp(te::Pos(5, 9)), 1, 2);
    CHECK_POS(d.clamp(te::Pos(-1, 9)), 0, 0);
    CHECK_POS(d.end(), 1, 2);
}

static void test_typing_merge()
{
    te::Document d;
    te::View v(d);
    v.type("a", 1);
    v.type("b", 1);
    v.type("c", 1);
    CHECK_TEXT(d, "abc");
    CHECK(v.undo());
    CHECK_TEXT(d, "");
    CHECK(v.redo());
    CHECK_TEXT(d, "abc");
    /* A jump stops merging. */
    v.move(te::MOVE_HOME, false);
    v.type("x", 1);
    CHECK_TEXT(d, "xabc");
    CHECK(v.undo());
    CHECK_TEXT(d, "abc");
}

static void test_overwrite()
{
    te::Document d;
    te::View v(d);
    v.overwrite = true;
    load(d, "abcd\nxy");
    v.set_cursor(te::Pos(0, 1), false);
    v.type("X", 1);
    v.type("Y", 1);
    CHECK_TEXT(d, "aXYd\nxy");
    CHECK_POS(v.cursor(), 0, 3);
    /* At the line's end the line grows; the next line is untouched. */
    v.type("Z", 1);
    v.type("W", 1);
    CHECK_TEXT(d, "aXYZW\nxy");
    /* The run undoes at once. */
    CHECK(v.undo());
    CHECK_TEXT(d, "abcd\nxy");
    CHECK(v.redo());
    CHECK_TEXT(d, "aXYZW\nxy");
    /* A multibyte character replaces one character, and is replaced by one. */
    load(d, "h\xc3\xa9llo");
    v.set_cursor(te::Pos(0, 1), false);
    v.type("\xe2\x82\xac", 3);
    CHECK_TEXT(d, "h\xe2\x82\xacllo");
    v.set_cursor(te::Pos(0, 1), false);
    v.type("e", 1);
    CHECK_TEXT(d, "hello");
    /* A jump starts a new undo step. */
    load(d, "abcd");
    v.set_cursor(te::Pos(0, 0), false);
    v.type("1", 1);
    v.set_cursor(te::Pos(0, 3), false);
    v.type("2", 1);
    CHECK_TEXT(d, "1bc2");
    CHECK(v.undo());
    CHECK_TEXT(d, "1bcd");
    /* A selection is replaced as usual; Enter, Tab and paste insert. */
    load(d, "one two");
    v.set_cursor(te::Pos(0, 4), false);
    v.set_cursor(te::Pos(0, 7), true);
    v.type("2", 1);
    CHECK_TEXT(d, "one 2");
    load(d, "abc");
    v.set_cursor(te::Pos(0, 1), false);
    v.newline();
    v.paste("P", 1);
    CHECK_TEXT(d, "a\nPbc");
    /* Saving ends the run: undo stops at the saved text. */
    load(d, "abcd");
    v.set_cursor(te::Pos(0, 0), false);
    v.type("1", 1);
    d.mark_saved();
    v.type("2", 1);
    CHECK_TEXT(d, "12cd");
    CHECK(v.undo());
    CHECK_TEXT(d, "1bcd");
    CHECK(!d.modified());
}

static void test_find()
{
    te::Document d;
    load(d, "Foo bar\nfoo baz\nFOO\n");
    te::Pos a, b;
    bool wrapped;
    CHECK(d.find("foo", te::Pos(0, 0), true, false, &a, &b, &wrapped));
    CHECK_POS(a, 0, 0);
    CHECK(!wrapped);
    CHECK(d.find("foo", te::Pos(0, 1), true, true, &a, &b, &wrapped));
    CHECK_POS(a, 1, 0);
    CHECK(d.find("foo", te::Pos(1, 1), true, false, &a, &b, &wrapped));
    CHECK_POS(a, 2, 0);
    CHECK(d.find("foo", te::Pos(2, 1), true, false, &a, &b, &wrapped));
    CHECK_POS(a, 0, 0);
    CHECK(wrapped);
    CHECK(d.find("foo", te::Pos(1, 0), false, false, &a, &b, &wrapped));
    CHECK_POS(a, 0, 0);
    CHECK(!d.find("nope", te::Pos(0, 0), true, false, &a, &b, &wrapped));

    CHECK(d.replace_all("foo", "qux", false) == 3);
    CHECK_TEXT(d, "qux bar\nqux baz\nqux\n");
    te::Pos c;
    CHECK(d.undo(&c));
    CHECK_TEXT(d, "Foo bar\nfoo baz\nFOO\n");
}

static void test_moves()
{
    te::Document d;
    load(d, "    indented line\nshort\n\tx\n");
    te::View v(d);
    v.set_size(40, 10);

    v.move(te::MOVE_END, false);
    CHECK_POS(v.cursor(), 0, 17);
    v.move(te::MOVE_HOME, false);
    CHECK_POS(v.cursor(), 0, 4);
    v.move(te::MOVE_HOME, false);
    CHECK_POS(v.cursor(), 0, 0);

    /* Up and Down keep the column across short lines. */
    v.set_cursor(te::Pos(0, 12), false);
    v.move(te::MOVE_DOWN, false);
    CHECK_POS(v.cursor(), 1, 5);
    v.move(te::MOVE_DOWN, false);
    CHECK_POS(v.cursor(), 2, 2);    /* a tab is 8 columns: past it */
    v.move(te::MOVE_UP, false);
    v.move(te::MOVE_UP, false);
    CHECK_POS(v.cursor(), 0, 12);

    /* Words. */
    v.set_cursor(te::Pos(0, 0), false);
    v.move(te::MOVE_WORD_RIGHT, false);
    CHECK_POS(v.cursor(), 0, 4);
    v.move(te::MOVE_WORD_RIGHT, false);
    CHECK_POS(v.cursor(), 0, 13);
    v.move(te::MOVE_WORD_LEFT, false);
    CHECK_POS(v.cursor(), 0, 4);
    v.move(te::MOVE_WORD_LEFT, false);
    CHECK_POS(v.cursor(), 0, 0);

    /* Left and Right cross lines; UTF-8 is one step. */
    v.move(te::MOVE_LEFT, false);
    CHECK_POS(v.cursor(), 0, 0);
    v.set_cursor(te::Pos(1, 0), false);
    v.move(te::MOVE_LEFT, false);
    CHECK_POS(v.cursor(), 0, 17);
    v.move(te::MOVE_RIGHT, false);
    CHECK_POS(v.cursor(), 1, 0);

    load(d, "a\xc3\xa9z");
    v.set_cursor(te::Pos(0, 1), false);
    v.move(te::MOVE_RIGHT, false);
    CHECK_POS(v.cursor(), 0, 3);
    v.move(te::MOVE_LEFT, false);
    CHECK_POS(v.cursor(), 0, 1);
    v.set_cursor(te::Pos(0, 3), false);
    v.backspace();
    CHECK_TEXT(d, "az");

    /* Selection with Shift; Left collapses to its start. */
    load(d, "hello world");
    v.set_cursor(te::Pos(0, 0), false);
    v.move(te::MOVE_WORD_RIGHT, true);
    CHECK(v.has_selection());
    size_t n;
    char* t = v.copy(&n);
    CHECK(n == 6 && memcmp(t, "hello ", 6) == 0);
    free(t);
    v.move(te::MOVE_LEFT, false);
    CHECK(!v.has_selection());
    CHECK_POS(v.cursor(), 0, 0);
    v.move(te::MOVE_DOC_END, false);
    CHECK_POS(v.cursor(), 0, 11);
}

static void test_editing()
{
    te::Document d;
    te::View v(d);
    v.set_size(40, 10);

    load(d, "    abc");
    v.move(te::MOVE_END, false);
    v.newline();
    CHECK_TEXT(d, "    abc\n    ");
    v.type("d", 1);
    CHECK(v.undo());
    CHECK(v.undo());
    CHECK_TEXT(d, "    abc");

    /* Typing replaces the selection, as one undo step. */
    load(d, "one two");
    v.set_cursor(te::Pos(0, 4), false);
    v.set_cursor(te::Pos(0, 7), true);
    v.type("2", 1);
    CHECK_TEXT(d, "one 2");
    CHECK(v.undo());
    CHECK_TEXT(d, "one two");

    /* Backspace and Delete join lines. */
    load(d, "ab\ncd");
    v.set_cursor(te::Pos(1, 0), false);
    v.backspace();
    CHECK_TEXT(d, "abcd");
    CHECK_POS(v.cursor(), 0, 2);
    v.move(te::MOVE_END, false);
    v.del();
    CHECK_TEXT(d, "abcd");

    /* Tab and indenting lines. */
    load(d, "a\nb\nc");
    v.set_cursor(te::Pos(0, 0), false);
    v.tab(false);
    CHECK_TEXT(d, "\ta\nb\nc");
    v.insert_spaces = true;
    v.tab_width = 4;
    v.tab(false);
    CHECK_TEXT(d, "\t    a\nb\nc");     /* the tab is 4 columns now: 4 to 8 */
    /* Tabs shown 8 wide, indenting by 4 spaces. */
    load(d, "x");
    v.tab_width = 8;
    v.indent_width = 4;
    v.set_cursor(te::Pos(0, 0), false);
    v.tab(false);
    CHECK_TEXT(d, "    x");
    v.tab(false);
    CHECK_TEXT(d, "        x");
    v.tab(true);
    CHECK_TEXT(d, "    x");
    v.indent_width = 0;
    v.insert_spaces = false;
    v.tab_width = 8;
    load(d, "a\nb\nc");
    v.set_cursor(te::Pos(0, 0), false);
    v.set_cursor(te::Pos(2, 0), true);
    v.tab(false);
    CHECK_TEXT(d, "\ta\n\tb\nc");
    v.tab(true);
    CHECK_TEXT(d, "a\nb\nc");
    v.tab(false);
    CHECK(v.undo());
    CHECK_TEXT(d, "a\nb\nc");

    /* Shift+Tab on one line. */
    load(d, "        x");
    v.set_cursor(te::Pos(0, 9), false);
    v.tab(true);
    CHECK_TEXT(d, "x");
    CHECK_POS(v.cursor(), 0, 1);

    /* Delete line. */
    load(d, "1\n2\n3");
    v.set_cursor(te::Pos(1, 0), false);
    v.delete_line();
    CHECK_TEXT(d, "1\n3");
    v.move(te::MOVE_DOC_END, false);
    v.delete_line();
    CHECK_TEXT(d, "1");
    v.delete_line();
    CHECK_TEXT(d, "");

    /* Cut and paste. */
    load(d, "abc def");
    v.set_cursor(te::Pos(0, 0), false);
    v.set_cursor(te::Pos(0, 4), true);
    size_t n;
    char* t = v.cut(&n);
    CHECK_TEXT(d, "def");
    v.move(te::MOVE_END, false);
    v.paste(t, n);
    free(t);
    CHECK_TEXT(d, "defabc ");
    CHECK(v.undo());
    CHECK_TEXT(d, "def");
}

static void test_blocks()
{
    te::Document d;
    te::View v(d);
    v.set_size(40, 10);
    /* Mark "xyz", move the cursor away: the block stays. */
    load(d, "ABC xyz\n");
    v.set_cursor(te::Pos(0, 4), false);
    v.set_cursor(te::Pos(0, 7), true);
    v.mark_block();
    CHECK(v.has_block());
    CHECK(!v.has_selection());
    v.move(te::MOVE_HOME, false);
    v.move(te::MOVE_DOWN, false);
    CHECK(v.has_block());
    CHECK(v.copy_block());
    CHECK_TEXT(d, "ABC xyz\nxyz");
    te::Pos a, b;
    v.block(&a, &b);            /* the copy is the block now */
    CHECK_POS(a, 1, 0);
    CHECK_POS(b, 1, 3);
    CHECK(v.undo());
    CHECK_TEXT(d, "ABC xyz\n");
    CHECK(!v.has_block());      /* undo is an edit */

    /* Move forward and back. */
    load(d, "ab\nCD\nef");
    v.set_cursor(te::Pos(0, 0), false);
    v.set_cursor(te::Pos(1, 0), true);
    v.mark_block();
    v.move(te::MOVE_DOC_END, false);
    CHECK(v.move_block());
    CHECK_TEXT(d, "CD\nefab\n");
    v.block(&a, &b);
    CHECK_POS(a, 1, 2);
    CHECK_POS(b, 2, 0);
    v.move(te::MOVE_DOC_START, false);
    CHECK(v.move_block());
    CHECK_TEXT(d, "ab\nCD\nef");
    CHECK(v.undo());
    CHECK_TEXT(d, "CD\nefab\n");

    /* The cursor inside the block: nothing happens. */
    load(d, "0123456789");
    v.set_cursor(te::Pos(0, 2), false);
    v.set_cursor(te::Pos(0, 6), true);
    v.mark_block();
    v.set_cursor(te::Pos(0, 4), false);
    CHECK(!v.copy_block());
    CHECK(!v.move_block());
    CHECK_TEXT(d, "0123456789");
    v.set_cursor(te::Pos(0, 9), false);
    te::Cell row[40];
    v.row(0, row);
    CHECK(row[1].kind == te::CELL_TEXT);
    CHECK(row[2].kind == te::CELL_BLOCK);
    CHECK(row[5].kind == te::CELL_BLOCK);
    CHECK(row[6].kind == te::CELL_TEXT);
    CHECK(v.erase_block());
    CHECK_TEXT(d, "016789");
    CHECK(!v.has_block());

    /* Typing drops the block. */
    load(d, "abc");
    v.set_cursor(te::Pos(0, 0), false);
    v.set_cursor(te::Pos(0, 1), true);
    v.mark_block();
    v.move(te::MOVE_END, false);
    v.type("x", 1);
    CHECK(!v.has_block());
}

static void test_more()
{
    te::Document d;
    te::View v(d);
    v.set_size(40, 10);
    /* Whole words. */
    load(d, "int interval = in + in_x;");
    te::Pos a, b;
    bool wrapped;
    CHECK(d.find("in", te::Pos(0, 0), true, true, &a, &b, &wrapped, true));
    CHECK_POS(a, 0, 15);
    CHECK(d.replace_all("in", "IN", true, true) == 1);
    CHECK_TEXT(d, "int interval = IN + in_x;");
    /* A marked block indents with Tab and stays marked, on one line too. */
    load(d, "a\nb\nc");
    v.set_cursor(te::Pos(1, 0), false);
    v.set_cursor(te::Pos(1, 1), true);
    v.mark_block();
    v.move(te::MOVE_DOC_END, false);
    v.tab(false);
    CHECK_TEXT(d, "a\n\tb\nc");
    CHECK(v.has_block());
    v.tab(true);
    CHECK_TEXT(d, "a\nb\nc");
    /* Visible whitespace. */
    load(d, "a b\tc");
    v.show_whitespace = true;
    te::Cell row[40];
    v.row(0, row);
    CHECK(row[1].cp == 0xb7 && row[1].ws);
    CHECK(row[3].cp == 0xbb && row[3].ws);
    CHECK(row[4].cp == ' ' && !row[4].ws);
    CHECK(row[8].cp == 'c');
    v.show_whitespace = false;
}

static void test_layout()
{
    te::Document d;
    load(d, "a\tb\x01" "c\n\xe4\xb8\xad" "x\n");
    te::View v(d);
    v.set_size(12, 3);
    te::Cell row[12];
    CHECK(v.row(0, row));
    CHECK(row[0].cp == 'a');
    CHECK(row[1].cp == ' ');
    CHECK(row[8].cp == 'b');
    CHECK(row[9].cp == '^' && row[9].kind == te::CELL_CONTROL);
    CHECK(row[10].cp == 'A');
    CHECK(row[11].cp == 'c');
    CHECK(v.row(1, row));
    CHECK(row[0].cp == 0x4e2d && row[0].width == 2);
    CHECK(row[1].width == 0);
    CHECK(row[2].cp == 'x');
    CHECK(v.row(2, row));       /* the empty last line */
    CHECK(!v.row(3, row));

    CHECK(v.column_of(te::Pos(0, 2)) == 8);
    CHECK(v.column_of(te::Pos(0, 4)) == 11);
    CHECK_POS(v.pos_at(0, 5), 0, 1);
    CHECK_POS(v.pos_at(0, 8), 0, 2);
    CHECK_POS(v.pos_at(1, 1), 1, 0);

    /* Selection cells, including the line end. */
    v.set_cursor(te::Pos(0, 2), false);
    v.set_cursor(te::Pos(1, 0), true);
    v.row(0, row);
    CHECK(row[0].kind == te::CELL_TEXT);
    CHECK(row[8].kind == te::CELL_SELECTED);
    CHECK(row[11].kind == te::CELL_SELECTED);

    /* Scrolling follows the cursor. */
    load(d, "1\n2\n3\n4\n5\n6\n7\n8\n9\n");
    v.set_cursor(te::Pos(7, 0), false);
    v.follow();
    CHECK(v.top() == 5);
    int x, y;
    CHECK(v.screen_cursor(&x, &y));
    CHECK(x == 0 && y == 2);
    v.move(te::MOVE_DOC_START, false);
    v.follow();
    CHECK(v.top() == 0);
    v.goto_line(9);
    CHECK_POS(v.cursor(), 8, 0);
    v.follow();
    CHECK(v.top() <= 8 && v.top() + 3 > 8);

    /* Horizontal scrolling. */
    load(d, "0123456789abcdefghijklmnopqrstuvwxyz");
    v.move(te::MOVE_END, false);
    v.follow();
    CHECK(v.left() > 0);
    CHECK(v.screen_cursor(&x, &y));
    v.row(0, row);
    CHECK(row[x - 1].cp == 'z');
}

static void test_select_word()
{
    te::Document d;
    load(d, "int foo_bar = 1;\n");
    te::View v(d);
    v.select_word(te::Pos(0, 6));
    CHECK_POS(v.anchor(), 0, 4);
    CHECK_POS(v.cursor(), 0, 11);
    v.select_word(te::Pos(0, 12));
    CHECK_POS(v.anchor(), 0, 12);
    CHECK_POS(v.cursor(), 0, 13);
    v.select_word(te::Pos(0, 16));      /* the line end: nothing */
    CHECK(!v.has_selection());
}

static void test_view_find()
{
    te::Document d;
    load(d, "cat dog cat\ncat");
    te::View v(d);
    bool wrapped;
    CHECK(v.find("cat", true, true, &wrapped));
    CHECK_POS(v.anchor(), 0, 0);
    CHECK_POS(v.cursor(), 0, 3);
    CHECK(v.find("cat", true, true, &wrapped));
    CHECK_POS(v.anchor(), 0, 8);
    CHECK(v.find("cat", true, true, &wrapped));
    CHECK_POS(v.anchor(), 1, 0);
    CHECK(v.find("cat", true, true, &wrapped));
    CHECK_POS(v.anchor(), 0, 0);
    CHECK(wrapped);
    CHECK(v.find("cat", false, true, &wrapped));
    CHECK_POS(v.anchor(), 1, 0);
    CHECK(v.replace_all("cat", "ox", true) == 3);
    CHECK_TEXT(d, "ox dog ox\nox");

    /* The hit stays shown while the cursor moves away from it, and goes
     * with any edit: Delete in front of it must not leave it on other
     * text as the text slides under it. */
    {
        te::Document d2;
        load(d2, "one cat here");
        te::View w(d2);
        te::Cell cells[64];
        w.set_size(40, 5);
        CHECK(w.find("cat", true, true, &wrapped));
        w.set_cursor(te::Pos(0, 0), false);
        CHECK(w.row(0, cells));
        CHECK(cells[4].kind == te::CELL_FOUND && cells[3].kind == te::CELL_TEXT);
        w.del();
        CHECK_TEXT(d2, "ne cat here");
        CHECK(w.row(0, cells));
        CHECK(cells[3].kind == te::CELL_TEXT && cells[4].kind == te::CELL_TEXT);
        /* Backspace and paste too. */
        CHECK(w.find("here", true, true, &wrapped));
        w.set_cursor(te::Pos(0, 2), false);
        w.backspace();
        CHECK(w.row(0, cells));
        CHECK(cells[7].kind == te::CELL_TEXT);
        CHECK(w.find("here", true, true, &wrapped));
        w.set_cursor(te::Pos(0, 0), false);
        w.paste("x", 1);
        CHECK(w.row(0, cells));
        CHECK(cells[7].kind == te::CELL_TEXT && cells[8].kind == te::CELL_TEXT);
    }
}

/* Classes of a line lexed from a state, as a string: '.' none, 'c'
 * comment, 'k' keyword, 't' type, 's' string, 'n' number, 'p' preproc. */
static const char* classes(te::Language l, const char* line, unsigned state, unsigned* end)
{
    static char out[256];
    uint8_t cls[256];
    size_t n = strlen(line);
    unsigned e = te::Syntax::lex(l, line, n, state, cls);
    if (end)
        *end = e;
    for (size_t i = 0; i < n; i++)
        out[i] = ".ckts np"[cls[i]] == ' ' ? 'n' : ".cktsnp"[cls[i]];
    out[n] = 0;
    return out;
}

#define CHECK_CLS(l, line, state, want) \
    check_cls((l), (line), (state), (want), __FILE__, __LINE__)
static unsigned check_cls(te::Language l, const char* line, unsigned state, const char* want,
                          const char* file, int ln)
{
    unsigned end;
    const char* got = classes(l, line, state, &end);
    g_checks++;
    if (strcmp(got, want) != 0) {
        g_failures++;
        printf("%s:%d: %s\n  got  %s\n  want %s\n", file, ln, line, got, want);
    }
    return end;
}

static void test_syntax()
{
    using namespace te;
    CHECK(language_for("a/b.c", 0, 0) == LANG_C);
    CHECK(language_for("x.hpp", 0, 0) == LANG_CPP);
    CHECK(language_for("x.h", 0, 0) == LANG_CPP);
    CHECK(language_for("run.py", 0, 0) == LANG_PYTHON);
    CHECK(language_for("Makefile", 0, 0) == LANG_MAKE);
    CHECK(language_for("build", "#!/bin/sh", 9) == LANG_SHELL);
    CHECK(language_for("tool", "#!/usr/bin/env python3", 22) == LANG_PYTHON);
    CHECK(language_for("README", "hello", 5) == LANG_NONE);

    /* C */
    CHECK_CLS(LANG_C, "int x = 42; // hi", 0, "ttt.....nn..ccccc");
    CHECK_CLS(LANG_C, "return \"a\\\"b\";", 0, "kkkkkk.ssssss.");
    CHECK_CLS(LANG_C, "#include <stdio.h>", 0, "pppppppppppppppppp");
    CHECK(check_cls(LANG_C, "a /* b", 0, "..cccc", __FILE__, __LINE__) == 1);
    CHECK(check_cls(LANG_C, "still */ x", 1, "cccccccc..", __FILE__, __LINE__) == 0);
    CHECK(check_cls(LANG_C, "#define A \\", 0, "ppppppppppp", __FILE__, __LINE__) == 2);
    CHECK_CLS(LANG_C, "  1", 2, "ppp");
    CHECK_CLS(LANG_C, "size_t n = 0x1fU;", 0, "tttttt.....nnnnn.");
    CHECK_CLS(LANG_CPP, "class A : public B {}", 0, "kkkkk.....kkkkkk.....");
    CHECK_CLS(LANG_C, "class A", 0, ".......");

    /* Python */
    CHECK_CLS(LANG_PYTHON, "def f(self): # c", 0, "kkk...tttt...ccc");
    CHECK_CLS(LANG_PYTHON, "x = r'a\\' + 1.5e3", 0, "....sssss...nnnnn");
    CHECK(check_cls(LANG_PYTHON, "s = \"\"\"doc", 0, "....ssssss", __FILE__, __LINE__) == 1);
    CHECK(check_cls(LANG_PYTHON, "more\"\"\" + 1", 1, "sssssss...n", __FILE__, __LINE__) == 0);
    CHECK_CLS(LANG_PYTHON, "  @app.route", 0, "..pppppppppp");

    /* Shell */
    CHECK_CLS(LANG_SHELL, "if [ -f $x ]; then echo \"$HOME/a\"; fi # c", 0,
              "kk......pp....kkkk......spppppsss..kk.ccc");
    CHECK_CLS(LANG_SHELL, "a#b ${c} 2", 0, "....pppp.n");
    CHECK(check_cls(LANG_SHELL, "echo 'multi", 0, ".....ssssss", __FILE__, __LINE__) == 1);
    CHECK(check_cls(LANG_SHELL, "line' done", 1, "sssss.kkkk", __FILE__, __LINE__) == 0);

    /* Make */
    CHECK_CLS(LANG_MAKE, "CC = gcc # c", 0, "tt.......ccc");
    CHECK_CLS(LANG_MAKE, "all: $(B)/x", 0, "ttt..pppp..");
    CHECK_CLS(LANG_MAKE, "\t$(CC) -o $@", 0, ".ppppp....pp");
    CHECK_CLS(LANG_MAKE, "ifeq ($(A),1)", 0, "kkkk..pppp...");

    /* A document's cached states follow edits. */
    Document d;
    load(d, "a /* b\nc\nd */ e\nf");
    Syntax syn(d);
    syn.set_language(LANG_C);
    uint8_t cls[64];
    syn.classify(3, cls);
    CHECK(cls[0] == SYN_NONE);
    syn.classify(1, cls);
    CHECK(cls[0] == SYN_COMMENT);
    d.erase(Pos(0, 2), Pos(0, 4));      /* the comment no longer opens */
    syn.classify(1, cls);
    CHECK(cls[0] == SYN_NONE);
    syn.classify(2, cls);
    CHECK(cls[0] == SYN_NONE && cls[2] == SYN_NONE);
}

/* Apply the hunks of from -> to to a copy of from, last first. */
static void apply_hunks(te::Document& d, const te::Document& to, const te::Hunk* h, long n)
{
    for (long i = n - 1; i >= 0; i--)
        te::replace_lines(d, h[i].a, h[i].an, to, h[i].b, h[i].bn);
}

static bool same_text(const te::Document& a, const te::Document& b)
{
    size_t na, nb;
    char* ta = a.text(&na);
    char* tb = b.text(&nb);
    bool ok = na == nb && memcmp(ta, tb, na) == 0;
    free(ta);
    free(tb);
    return ok;
}

static void test_diff()
{
    te::Document a, b;
    long n;
    load(a, "one\ntwo\nthree\n");
    load(b, "one\ntwo\nthree\n");
    te::Hunk* h = te::diff_lines(a, b, &n);
    CHECK(h == 0 && n == 0);

    /* A changed line. */
    load(b, "one\nTWO\nthree\n");
    h = te::diff_lines(a, b, &n);
    CHECK(n == 1 && h[0].a == 1 && h[0].an == 1 && h[0].b == 1 && h[0].bn == 1);
    free(h);

    /* Added at the end without a line end, and taken out at the start. */
    load(a, "x");
    load(b, "x\ny");
    h = te::diff_lines(a, b, &n);
    CHECK(n == 1 && h[0].a == 1 && h[0].an == 0 && h[0].b == 1 && h[0].bn == 1);
    te::replace_lines(a, h[0].a, h[0].an, b, h[0].b, h[0].bn);
    CHECK_TEXT(a, "x\ny");
    free(h);
    load(a, "a\nb\nc\n");
    load(b, "b\nc\n");
    h = te::diff_lines(a, b, &n);
    CHECK(n == 1 && h[0].a == 0 && h[0].an == 1 && h[0].b == 0 && h[0].bn == 0);
    te::replace_lines(a, h[0].a, h[0].an, b, h[0].b, h[0].bn);
    CHECK_TEXT(a, "b\nc\n");
    free(h);

    /* Two changes apart, in order. */
    load(a, "1\n2\n3\n4\n5\n6\n7\n");
    load(b, "1\nnew\n2\n3\n4\n6\n7\n");
    h = te::diff_lines(a, b, &n);
    CHECK(n == 2);
    if (n == 2) {
        CHECK(h[0].a == 1 && h[0].an == 0 && h[0].b == 1 && h[0].bn == 1);
        CHECK(h[1].a == 4 && h[1].an == 1 && h[1].b == 5 && h[1].bn == 0);
    }
    apply_hunks(a, b, h, n);
    CHECK(same_text(a, b));
    free(h);

    /* Taking out the last lines and the whole text. */
    load(a, "a\nb\nc");
    load(b, "a");
    h = te::diff_lines(a, b, &n);
    apply_hunks(a, b, h, n);
    CHECK_TEXT(a, "a");
    free(h);
    load(a, "a\nb\n");
    load(b, "");
    h = te::diff_lines(a, b, &n);
    apply_hunks(a, b, h, n);
    CHECK_TEXT(a, "");
    free(h);

    /* Random texts: the hunks turn one into the other, are in order,
     * and do not touch. */
    unsigned long seed = 12345;
    int bad = 0, unordered = 0;
    for (int round = 0; round < 400; round++) {
        char sa[400], sb[400];
        size_t la = 0, lb = 0;
        int lines_a = (int)(seed % 30);
        for (int i = 0; i < lines_a; i++) {
            seed = seed * 1103515245 + 12345;
            sa[la++] = (char)('a' + (seed >> 16) % 5);
            sa[la++] = '\n';
        }
        /* b: a with a few lines changed, added and taken out. */
        for (size_t i = 0; i < la; i += 2) {
            seed = seed * 1103515245 + 12345;
            int r = (int)((seed >> 16) % 10);
            if (r == 0)
                continue;
            if (r == 1) {
                sb[lb++] = 'z';
                sb[lb++] = '\n';
            }
            sb[lb++] = r == 2 ? 'y' : sa[i];
            sb[lb++] = '\n';
        }
        a.set_text(sa, la);
        b.set_text(sb, lb);
        h = te::diff_lines(a, b, &n);
        for (long i = 1; i < n; i++)
            if (h[i].a <= h[i - 1].a + h[i - 1].an - (h[i - 1].an ? 0 : 1) ||
                h[i].b <= h[i - 1].b + h[i - 1].bn - (h[i - 1].bn ? 0 : 1))
                unordered++;
        te::Document c;
        c.set_text(sa, la);
        apply_hunks(c, b, h, n);
        if (!same_text(c, b))
            bad++;
        free(h);
        seed = seed * 1103515245 + 12345;
    }
    CHECK(bad == 0);
    CHECK(unordered == 0);
}

/* take_edits(): the lines outside first .. lines()-tail-1 are the old
 * text's first and last lines, after any mix of edits, undo and redo. */
static void test_edits()
{
    te::Document d;
    d.set_text("a\nb\nc\nd\ne\nf\ng\nh", 15);
    long first = -1, tail = -1;
    CHECK(!d.take_edits(&first, &tail));
    d.insert(te::Pos(2, 1), "x\ny", 3);
    CHECK(d.take_edits(&first, &tail));
    CHECK(first == 2 && tail == 5);
    CHECK(!d.take_edits(&first, &tail));
    srand(7);
    for (int round = 0; round < 300; round++) {
        size_t n;
        char* before = d.text(&n);
        te::Document old;
        old.set_text(before, n);
        free(before);
        d.take_edits(&first, &tail);
        int edits = 1 + rand() % 3;
        for (int e = 0; e < edits; e++) {
            long l = rand() % d.lines();
            te::Pos p(l, (size_t)(rand() % (d.length(l) + 1)));
            int what = rand() % 4;
            if (what == 0)
                d.insert(p, "q\nr", 3);
            else if (what == 1)
                d.insert(p, "z", 1);
            else if (what == 2) {
                long l2 = l + rand() % 3;
                d.erase(p, d.clamp(te::Pos(l2, (size_t)(rand() % 3))));
            } else if (d.can_undo())
                d.undo(0);
        }
        if (!d.take_edits(&first, &tail))
            continue;
        bool ok = first >= 0 && tail >= 0 && first + tail <= d.lines() &&
                  first + tail <= old.lines();
        for (long i = 0; ok && i < first; i++)
            ok = d.length(i) == old.length(i) && memcmp(d.line(i), old.line(i), d.length(i)) == 0;
        for (long i = 1; ok && i <= tail; i++) {
            long a = d.lines() - i, b = old.lines() - i;
            ok = d.length(a) == old.length(b) && memcmp(d.line(a), old.line(b), d.length(a)) == 0;
        }
        CHECK(ok);
    }
}

int main()
{
    test_edits();
    test_document();
    test_borrowed();
    test_files();
    test_typing_merge();
    test_overwrite();
    test_find();
    test_moves();
    test_editing();
    test_blocks();
    test_layout();
    test_select_word();
    test_more();
    test_view_find();
    test_syntax();
    test_diff();
    printf("te: %d checks, %d failures\n", g_checks, g_failures);
    return g_failures ? 1 : 0;
}
