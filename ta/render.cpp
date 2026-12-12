#include "render.h"

#include "../tv/diff.h"

#include <stdlib.h>
#include <string.h>

namespace ta {

namespace {

/* SGR parameters, by Renderer's Style. */
const char* const k_sgr[] = {
    "0",        /* ST_PLAIN */
    "0;1",      /* ST_BOLD */
    "0;2",      /* ST_DIM */
    "0;36",     /* ST_CODE */
    "0;1",      /* ST_HEADING */
    "0;1",      /* ST_USER */
    "0;31",     /* ST_RED */
    "0;32",     /* ST_GREEN */
    "0;33",     /* ST_YELLOW */
    "0;36",     /* ST_CYAN */
    "0;34",     /* ST_BLUE */
    "0;35",     /* ST_MAGENTA */
    "0;2;36",   /* ST_FENCE */
    "0;2;3"     /* ST_THOUGHT */
};

} /* namespace */

Renderer::Renderer(RenderSink* out, const RenderOptions& o) : out_(out), o_(o)
{
    reset();
}

Renderer::~Renderer() {}

void Renderer::reset()
{
    cur_style_ = ST_PLAIN;
    newlines_ = -1;
    stream_ = S_NONE;
    want_para_ = false;
    last_tool_ = false;
    line_head_ = true;
    head_.clear();
    fence_line_ = code_block_ = heading_ = bold_ = code_ = star_ = false;
    call_id_.clear();
    call_title_.clear();
    diff_shown_.set("\n");    /* each id between line ends */
}

/* ---- output -------------------------------------------------------------- */

void Renderer::put(const char* s, size_t n)
{
    size_t from = 0, i;
    for (i = 0; i < n; i++) {
        if (s[i] != '\n')
            continue;
        if (o_.crlf) {
            if (i > from)
                out_->write(s + from, i - from);
            out_->write("\r\n", 2);
            from = i + 1;
        }
    }
    if (n > from)
        out_->write(s + from, n - from);
    if (!n)
        return;
    /* How many line ends the output ends with. */
    if (s[n - 1] != '\n') {
        newlines_ = 0;
    } else {
        int k = 0;
        while (n > 0 && s[n - 1] == '\n') {
            k++;
            n--;
        }
        newlines_ = n > 0 || newlines_ < 0 ? k : newlines_ + k;
    }
}

void Renderer::put(const char* s) { put(s, strlen(s)); }

void Renderer::style(int st)
{
    Buf e;
    if (!o_.color || st == cur_style_)
        return;
    cur_style_ = st;
    e.appendf("\033[%sm", k_sgr[st]);
    out_->write(e.c_str(), e.size());
}

void Renderer::line_start()
{
    if (newlines_ == 0)
        put("\n", 1);
}

void Renderer::paragraph()
{
    if (newlines_ < 0)
        return;
    line_start();
    if (newlines_ < 2)
        put("\n", 1);
}

void Renderer::end_line()
{
    if (stream_ == S_TEXT) {
        md_flush();
        bold_ = code_ = heading_ = fence_line_ = false;
        line_head_ = true;
    }
    style(ST_PLAIN);
    line_start();
    stream_ = S_NONE;
}

void Renderer::at_line_start()
{
    if (stream_ == S_TEXT)
        md_flush();
    style(ST_PLAIN);
    stream_ = S_NONE;
    line_head_ = true;
    newlines_ = 1;
}

void Renderer::begin(Stream s)
{
    bool after_thought = stream_ == S_THOUGHT;
    if (stream_ == s)
        return;
    end_line();
    if (want_para_ || (s == S_TEXT && (last_tool_ || after_thought)))
        paragraph();
    want_para_ = last_tool_ = false;
    stream_ = s;
}

/* ---- the answer ---------------------------------------------------------- */

void Renderer::text(const char* s, size_t n)
{
    size_t i;
    if (!n)
        return;
    begin(S_TEXT);
    for (i = 0; i < n; i++)
        md(s[i]);
}

void Renderer::md_style()
{
    int st = ST_PLAIN;
    if (fence_line_)
        st = ST_FENCE;
    else if (code_block_ || code_)
        st = ST_CODE;
    else if (heading_)
        st = ST_HEADING;
    else if (bold_)
        st = ST_BOLD;
    style(st);
}

void Renderer::md(char c)
{
    if (c == '\n') {
        md_end_line();
        return;
    }
    if (line_head_) {
        char h = head_.empty() ? 0 : head_.c_str()[0];
        if (c == '`' && (h == 0 || h == '`')) {
            head_.push(c);
            if (head_.size() == 3) {
                fence_line_ = true;
                line_head_ = false;
                md_style();
                put("```", 3);
                head_.clear();
            }
            return;
        }
        if (!code_block_ && c == '#' && (h == 0 || h == '#') && head_.size() < 6) {
            head_.push(c);
            return;
        }
        if (!code_block_ && c == ' ' && h == '#') {
            heading_ = true;
            line_head_ = false;
            md_style();
            put(head_.c_str(), head_.size());
            put(" ", 1);
            head_.clear();
            return;
        }
        if (c == ' ' && h == 0) {
            /* Indentation: a fence may still come. */
            md_style();
            put(" ", 1);
            return;
        }
        line_head_ = false;
        if (!head_.empty()) {
            Buf held = head_;
            size_t i;
            head_.clear();
            for (i = 0; i < held.size(); i++)
                md_inline(held.c_str()[i]);
        }
    }
    md_inline(c);
}

void Renderer::md_inline(char c)
{
    if (fence_line_ || code_block_) {
        md_style();
        put(&c, 1);
        return;
    }
    if (star_) {
        star_ = false;
        if (c == '*') {
            bold_ = !bold_;
            return;
        }
        md_style();
        put("*", 1);
    }
    if (c == '*' && !code_) {
        star_ = true;
        return;
    }
    if (c == '`') {
        code_ = !code_;
        return;
    }
    md_style();
    put(&c, 1);
}

void Renderer::md_flush()
{
    if (star_) {
        star_ = false;
        md_style();
        put("*", 1);
    }
    if (!head_.empty()) {
        md_style();
        put(head_.c_str(), head_.size());
        head_.clear();
    }
}

void Renderer::md_end_line()
{
    md_flush();
    if (fence_line_)
        code_block_ = !code_block_;
    fence_line_ = heading_ = bold_ = code_ = false;
    line_head_ = true;
    style(ST_PLAIN);
    put("\n", 1);
}

void Renderer::thought(const char* s, size_t n)
{
    if (!o_.thinking || !n)
        return;
    begin(S_THOUGHT);
    style(ST_THOUGHT);
    put(s, n);
}

void Renderer::user(const char* s, size_t n)
{
    end_line();
    paragraph();
    style(ST_USER);
    put("> ", 2);
    put(s, n);
    style(ST_PLAIN);
    line_start();
    want_para_ = true;
    last_tool_ = false;
}

/* ---- tool calls ---------------------------------------------------------- */

int Renderer::kind_style(const Buf& kind)
{
    if (kind.equals("read") || kind.equals("search"))
        return ST_BLUE;
    if (kind.equals("edit"))
        return ST_YELLOW;
    if (kind.equals("execute"))
        return ST_MAGENTA;
    return ST_CYAN;
}

void Renderer::tool_call(const ToolCallInfo& c, bool is_update)
{
    end_line();
    code_block_ = false;
    if (!c.title.empty()) {
        call_id_ = c.id;
        call_title_ = c.title;
    }
    if (!is_update) {
        if (!last_tool_)
            paragraph();
        style(kind_style(c.kind));
        put("* ", 2);
        style(ST_PLAIN);
        if (!c.title.empty())
            put(c.title.c_str(), c.title.size());
        else
            put(c.kind.empty() ? "tool" : c.kind.c_str());
        put("\n", 1);
    }
    if (c.has_diff) {
        Buf key;
        key.appendf("\n%s\n", c.id.c_str());
        if (!strstr(diff_shown_.c_str(), key.c_str())) {
            diff(c);
            diff_shown_.appendf("%s\n", c.id.c_str());
        }
    }
    if (c.status.equals("failed")) {
        const char* t = c.text.c_str();
        size_t len = strcspn(t, "\n");
        style(ST_RED);
        put("  ! ", 4);
        if (len)
            put(t, len < 300 ? len : 300);
        else
            put("failed");
        style(ST_PLAIN);
        put("\n", 1);
    }
    want_para_ = false;
    last_tool_ = true;
}

void Renderer::diff(const ToolCallInfo& c)
{
    tv::UnifiedOptions uo;
    size_t n = 0, at = 0;
    char* u;
    uo.old_name = 0;
    uo.new_name = 0;
    uo.context = 2;
    uo.max_lines = o_.diff_lines;
    u = tv::unified(c.diff_is_new ? "" : c.old_text.c_str(), c.diff_is_new ? 0 : c.old_text.size(),
                    c.new_text.c_str(), c.new_text.size(), uo, &n);
    if (!u)
        return;
    while (at < n) {
        const char* l = u + at;
        const char* nl = (const char*)memchr(l, '\n', n - at);
        size_t len = nl ? (size_t)(nl - l) : n - at;
        int st = ST_DIM;
        if (len >= 2 && l[0] == '@' && l[1] == '@')
            st = ST_CYAN;
        else if (len && l[0] == '-')
            st = ST_RED;
        else if (len && l[0] == '+')
            st = ST_GREEN;
        style(st);
        put("  ", 2);
        put(l, len);
        style(ST_PLAIN);
        put("\n", 1);
        at += len + 1;
    }
    free(u);
}

/* ---- the rest ------------------------------------------------------------ */

void Renderer::output(const char* s, size_t n)
{
    if (!n)
        return;
    begin(S_OUTPUT);
    style(ST_PLAIN);
    put(s, n);
}

void Renderer::question(const char* s)
{
    end_line();
    style(ST_YELLOW);
    put(s);
    style(ST_PLAIN);
    put("\n", 1);
}

void Renderer::note(const char* s)
{
    end_line();
    style(ST_DIM);
    put("  ", 2);
    put(s);
    style(ST_PLAIN);
    put("\n", 1);
}

void Renderer::notice(const char* s)
{
    end_line();
    style(ST_DIM);
    put("[", 1);
    put(s);
    put("]", 1);
    style(ST_PLAIN);
    put("\n", 1);
}

void Renderer::error(const char* s)
{
    end_line();
    style(ST_RED);
    put("[Error: ");
    put(s);
    put("]", 1);
    style(ST_PLAIN);
    put("\n", 1);
}

void Renderer::turn_ended(const char* stop, const char* err)
{
    const char* m = 0;
    end_line();
    if (err && *err)
        error(err);
    else if (strcmp(stop, "cancelled") == 0)
        m = "Stopped.";
    else if (strcmp(stop, "max_tokens") == 0)
        m = "The answer was cut off at the model's limit.";
    else if (strcmp(stop, "max_turn_requests") == 0)
        m = "That took too many steps; say \"go on\" to continue.";
    else if (strcmp(stop, "refusal") == 0)
        m = "The model refused.";
    if (m)
        notice(m);
    code_block_ = false;
    last_tool_ = false;
    want_para_ = true;
}

void Renderer::raw(const char* s, size_t n)
{
    if (stream_ == S_TEXT)
        md_flush();
    style(ST_PLAIN);
    stream_ = S_NONE;
    put(s, n);
}

} /* namespace ta */
