/*
 * ta/render.h - the conversation as a terminal shows it: what the agent
 * says, thinks and does, turned into UTF-8 text with ANSI colours (or
 * none), for ttra's own terminal and for ttrcode's Agent pane (a tl
 * terminal without a program). The terminal wraps the lines, so nothing
 * here knows a width. See ta/DESIGN.md section 8.
 */
#ifndef TA_RENDER_H
#define TA_RENDER_H

#include "client.h"

namespace ta {

/* Where the text goes. */
class RenderSink {
public:
    virtual ~RenderSink() {}
    virtual void write(const char* s, size_t n) = 0;
};

struct RenderOptions {
    bool color;         /* ANSI colours and bold; else plain text */
    bool crlf;          /* lines end in CR LF (a terminal without a tty's onlcr) */
    bool thinking;      /* show the model's thinking */
    long diff_lines;    /* changed lines of a diff shown at most; 0: all */

    RenderOptions() : color(true), crlf(false), thinking(false), diff_lines(40) {}
};

class Renderer {
public:
    Renderer(RenderSink* out, const RenderOptions& o);
    ~Renderer();

    RenderOptions& options() { return o_; }

    /* What the user said (a prompt sent, or one replayed). */
    void user(const char* s, size_t n);
    /* The answer as it streams, with a little of Markdown: code blocks
     * (their ``` lines kept, dim) and headings coloured, **bold** and
     * `code` coloured without their marks. */
    void text(const char* s, size_t n);
    void thought(const char* s, size_t n);
    /* A tool call, as ta::Client reports it: a line when it is new, its
     * diff once, and why it failed. */
    void tool_call(const ToolCallInfo& c, bool is_update);
    /* A command's output as it comes (ttra's own commands). */
    void output(const char* s, size_t n);
    /* A question to the user about the call just shown: "Allow ...?".
     * The answer is the host's to get. */
    void question(const char* s);
    /* An aside under what was shown: "(with lines 3-9 of main.c)". */
    void note(const char* s);
    /* A note from the program: "[Compacted.]" */
    void notice(const char* s);
    void error(const char* s);
    /* stop as ClientHandler::turn_ended() has it. */
    void turn_ended(const char* stop, const char* error);
    /* Text that is not part of the conversation: a prompt for an answer,
     * a banner. As it is, in the default colours. */
    void raw(const char* s, size_t n);
    /* Whatever is streaming ends its line. */
    void end_line();
    /* The cursor is at a line's start already (the user typed a line,
     * which the terminal echoed). */
    void at_line_start();
    /* Forget what was shown (a new conversation, a cleared screen). */
    void reset();

private:
    enum Stream { S_NONE, S_TEXT, S_THOUGHT, S_OUTPUT };
    enum Style {
        ST_PLAIN, ST_BOLD, ST_DIM, ST_CODE, ST_HEADING, ST_USER, ST_RED, ST_GREEN,
        ST_YELLOW, ST_CYAN, ST_BLUE, ST_MAGENTA, ST_FENCE, ST_THOUGHT
    };

    void put(const char* s, size_t n);
    void put(const char* s);
    void style(int st);
    void line_start();          /* nothing after the last line end */
    void paragraph();           /* a blank line before what comes */
    void begin(Stream s);
    void md(char c);            /* one byte of the answer */
    void md_inline(char c);
    void md_flush();            /* what was held back, as it is */
    void md_end_line();
    void md_style();
    void diff(const ToolCallInfo& c);
    static int kind_style(const Buf& kind);

    RenderSink* out_;
    RenderOptions o_;
    int cur_style_;
    int newlines_;              /* line ends at the end of the output; -1: nothing yet */
    Stream stream_;
    bool want_para_;            /* what comes next starts a paragraph */
    bool last_tool_;            /* the last thing shown is a tool call */
    /* Markdown, as the answer streams. */
    bool line_head_;            /* at a line's start, deciding what it is */
    Buf head_;                  /* held: "`", "``", "#", "##" ... */
    bool fence_line_;           /* this line is a ``` line */
    bool code_block_;
    bool heading_;
    bool bold_, code_;
    bool star_;                 /* a '*' held: is it "**"? */
    /* Tool calls. */
    Buf call_id_, call_title_;
    Buf diff_shown_;            /* ids whose diff is shown, between newlines */
};

} /* namespace ta */

#endif
