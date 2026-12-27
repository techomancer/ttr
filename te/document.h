/*
 * te: the text editing core shared by ttrc's editor (drawn with tu) and
 * ttrcode (drawn with tw). See te/DESIGN.md.
 *
 * te::Document is the text: lines of bytes (UTF-8 or anything else; te
 * never rejects bytes), edits with undo and redo in groups, search and
 * replace. It knows nothing of screens, keys or files: hosts load and
 * save through text() and set_text(). Builds with MIPSpro 7.4 and
 * g++ -std=c++98 -pedantic; no STL, no exceptions.
 */
#ifndef TE_DOCUMENT_H
#define TE_DOCUMENT_H

#include "../tl/port.h"

#include <stddef.h>
#include <stdlib.h>

namespace te {

/* A place in the text: a line and a byte offset in it. */
struct Pos {
    long line;
    size_t col;

    Pos() : line(0), col(0) {}
    Pos(long l, size_t c) : line(l), col(c) {}
    bool operator==(const Pos& o) const { return line == o.line && col == o.col; }
    bool operator!=(const Pos& o) const { return !(*this == o); }
    bool operator<(const Pos& o) const
    {
        return line < o.line || (line == o.line && col < o.col);
    }
    bool operator<=(const Pos& o) const { return !(o < *this); }
};

class Document {
public:
    Document();
    ~Document();

    /* Replace everything (loading a file). Line ends: "\n", or "\r\n"
     * when every line has it (the file is then saved that way again).
     * Clears undo and the modified flag. */
    void set_text(const char* data, size_t n);
    /* The same, but the document takes the malloc'd buffer itself and
     * its lines point into it until they are edited: no copy per line,
     * for big files. */
    void adopt_text(char* data, size_t n);
    /* The whole text with its line ends; malloc'd, *n bytes. */
    char* text(size_t* n) const;
    bool crlf() const { return crlf_; }
    void set_crlf(bool on) { crlf_ = on; }
    /* How the file is written (te/file.h): the text itself is always
     * UTF-8 (or bytes). Kept across set_text(). */
    enum Encoding { UTF8, UTF8_BOM, UTF16LE, UTF16BE };
    Encoding encoding() const { return encoding_; }
    void set_encoding(Encoding e) { encoding_ = e; }

    long lines() const { return n_; }
    const char* line(long i) const { return lines_[i].s; }
    size_t length(long i) const { return lines_[i].len; }
    /* A position moved into the text. */
    Pos clamp(Pos p) const;
    Pos end() const;

    /* Edits. insert() returns the position after the inserted text. */
    Pos insert(Pos at, const char* s, size_t n);
    void erase(Pos a, Pos b);
    /* The text between two positions; malloc'd. */
    char* get(Pos a, Pos b, size_t* n) const;

    /* Undo groups: everything between begin_group() and end_group() is
     * undone at once. Typing merges into one step until the cursor jumps
     * or a line ends. Undo and redo set *cursor to where the change was. */
    void begin_group();
    void end_group();
    /* begin_group() that adds to the last undo step instead, unless that
     * step is the saved state (overtyping a run undoes at once). */
    void join_group();
    bool undo(Pos* cursor);
    bool redo(Pos* cursor);
    bool can_undo() const { return undo_n_ > 0; }
    bool can_redo() const { return redo_n_ > 0; }
    /* Stop merging typing into the last undo step. */
    void break_merge() { merge_ok_ = false; }

    /* Modified since set_text() or the last mark_saved(); undoing back to
     * the saved state counts as unmodified. */
    bool modified() const { return saved_ != state(); }
    void mark_saved()
    {
        saved_ = state();
        merge_ok_ = false;      /* typing after a save is a new undo step */
    }
    /* Changes with every edit, undo and redo (for renderers). */
    unsigned long version() const { return version_; }
    /* The first line changed since the last call, or -1 (for one
     * consumer: the document's syntax colouring). */
    long take_changed();
    /* The lines edited since the last take_edits() (for ttrm, which
     * compares them again): every change lies in lines first ..
     * lines()-tail-1, and the last tail lines were not touched. False
     * when nothing changed. A new text (set_text) counts as no edit. */
    bool take_edits(long* first, long* tail);
    /* The undo step the text is at (0: none); hosts that share one undo
     * order among several documents track it (ttrm). */
    unsigned long undo_step() const { return state(); }

    /* Search, within lines (patterns do not cross line ends). Forward
     * searches start at 'from', backward ones end just before it. False
     * if not found anywhere (the search wraps around). */
    bool find(const char* text, Pos from, bool forward, bool match_case, Pos* a, Pos* b,
              bool* wrapped, bool whole_word = false) const;
    /* Replace every match, as one undo step; returns how many. whole_word:
     * not where the text is part of a longer word. */
    int replace_all(const char* from, const char* to, bool match_case, bool whole_word = false);

private:
    /* cap 0: the line's bytes are in buf_, not its own (own() copies
     * them before they change). */
    struct Line {
        char* s;
        size_t len, cap;
    };
    void own(Line& l);
    static void free_line(Line& l)
    {
        if (l.cap)
            free(l.s);
    }
    void lines_from(char* data, size_t n);
    struct Op {
        bool insert;        /* the change inserted text (undo erases it) */
        Pos at;
        char* text;
        size_t n;
        unsigned long group;
    };

    void reserve_lines(long n);
    void line_insert(long i, size_t at, const char* s, size_t n);
    void raw_insert(Pos at, const char* s, size_t n, Pos* end);
    void raw_erase(Pos a, Pos b);
    void record(bool insert, Pos at, const char* s, size_t n);
    void clear_ops(Op* ops, long* count);
    void touch(long line);
    void edited(long first, long last);
    void push_op(Op** ops, long* count, long* cap, const Op& op);
    /* The group id of the last undo step: identifies the text's state. */
    unsigned long state() const { return undo_n_ ? undo_[undo_n_ - 1].group : 0; }

    Line* lines_;
    long n_, cap_;
    char* buf_;         /* the loaded text, which unedited lines point into */
    bool crlf_;
    Encoding encoding_;
    Op* undo_;
    long undo_n_, undo_cap_;
    Op* redo_;
    long redo_n_, redo_cap_;
    unsigned long group_;       /* current group id */
    int group_depth_;
    bool merge_ok_;
    unsigned long next_group_;  /* ids for new undo groups */
    unsigned long saved_;       /* state() when saved */
    unsigned long version_;
    long changed_from_;
    long edit_first_, edit_tail_;  /* take_edits(); edit_first_ -1: none */

    Document(const Document&);
    Document& operator=(const Document&);
};

} /* namespace te */

#endif
