/*
 * ttrcode's agent (ta/DESIGN.md section 7): ttra runs as a child,
 * spoken to through ta::Client. The Agent pane shows the conversation
 * and takes prompts; the agent reads and writes files through the open
 * documents, and runs its commands in terminals in the Agent Commands
 * pane, where the user sees them and can type into them.
 *
 * The Motif text widgets get Latin-1 (the fonts are iso8859-1 and
 * ttrcode sets no locale); the agent speaks UTF-8.
 */
#include "app.h"

#include "../../te/file.h"
#include "../../tw/grid_widget.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <X11/keysym.h>
#include <Xm/Form.h>
#include <Xm/Label.h>
#include <Xm/PushB.h>
#include <Xm/RowColumn.h>
#include <Xm/Text.h>

namespace ttrcode {

namespace {

const char* const k_modes[3] = { "ask", "auto", "read" };
const char* const k_mode_labels[3] = { "Ask first", "Automatic", "Read only" };

/* The app, for the translation action (it has no client data). */
App* s_app;

int mode_index(const char* m)
{
    int i;
    for (i = 0; i < 3; i++)
        if (m && strcmp(m, k_modes[i]) == 0)
            return i;
    return 0;
}

/* UTF-8 as Latin-1: what Latin-1 has stays, common punctuation becomes
 * its ASCII look-alike, the rest '?'. Carriage returns go. */
void to_latin1(const char* s, size_t n, ta::Buf* out)
{
    size_t i = 0;
    while (i < n) {
        unsigned char c = (unsigned char)s[i];
        unsigned long cp;
        size_t len, k;
        if (c < 0x80) {
            cp = c;
            len = 1;
        } else if ((c & 0xe0) == 0xc0) {
            cp = c & 0x1f;
            len = 2;
        } else if ((c & 0xf0) == 0xe0) {
            cp = c & 0x0f;
            len = 3;
        } else if ((c & 0xf8) == 0xf0) {
            cp = c & 0x07;
            len = 4;
        } else {
            out->push('?');
            i++;
            continue;
        }
        if (i + len > n) {
            out->push('?');
            break;
        }
        for (k = 1; k < len; k++) {
            unsigned char d = (unsigned char)s[i + k];
            if ((d & 0xc0) != 0x80)
                break;
            cp = (cp << 6) | (d & 0x3f);
        }
        if (k < len) {
            out->push('?');
            i++;
            continue;
        }
        i += len;
        if (cp == '\r')
            continue;
        if (cp < 0x80 || (cp >= 0xa0 && cp < 0x100)) {
            out->push((char)cp);
            continue;
        }
        switch (cp) {
        case 0x2018: case 0x2019: case 0x201a: case 0x2032: out->push('\''); break;
        case 0x201c: case 0x201d: case 0x201e: case 0x2033: out->push('"'); break;
        case 0x2010: case 0x2011: case 0x2012: case 0x2013: case 0x2014: case 0x2015:
        case 0x2212: case 0x2500: out->push('-'); break;
        case 0x2026: out->append("..."); break;
        case 0x2022: case 0x25cf: case 0x25aa: out->push('*'); break;
        case 0x2192: case 0x27f6: out->append("->"); break;
        case 0x2190: out->append("<-"); break;
        case 0x21d2: out->append("=>"); break;
        case 0x2264: out->append("<="); break;
        case 0x2265: out->append(">="); break;
        case 0x2260: out->append("!="); break;
        case 0x2502: out->push('|'); break;
        case 0x2713: case 0x2714: case 0x2705: out->append("[ok]"); break;
        case 0x274c: case 0x2717: out->append("[x]"); break;
        case 0x200b: case 0xfeff: break;
        default: out->push('?'); break;
        }
    }
}

void to_utf8(const char* s, ta::Buf* out)
{
    for (; *s; s++) {
        unsigned char c = (unsigned char)*s;
        if (c < 0x80) {
            out->push((char)c);
        } else {
            out->push((char)(0xc0 | (c >> 6)));
            out->push((char)(0x80 | (c & 0x3f)));
        }
    }
}

XmString xmstr(const char* s)
{
    return XmStringCreateLocalized((char*)s);
}

void set_label(Widget w, const char* s)
{
    XmString x = xmstr(s);
    XtVaSetValues(w, XmNlabelString, x, (char*)0);
    XmStringFree(x);
}

/* "12.3K" */
void tokens(long n, char* out, size_t cap)
{
    if (n >= 10000)
        snprintf(out, cap, "%ldK", (n + 500) / 1000);
    else if (n >= 1000)
        snprintf(out, cap, "%ld.%ldK", n / 1000, (n % 1000) / 100);
    else
        snprintf(out, cap, "%ld", n);
}

void input_cb(XtPointer data, int*, XtInputId*)
{
    ((App*)data)->agent_readable();
}

void send_cb(Widget, XtPointer data, XtPointer)
{
    ((App*)data)->agent_send();
}

void new_cb(Widget, XtPointer data, XtPointer)
{
    ((App*)data)->agent_new();
}

void stop_cb(Widget, XtPointer data, XtPointer)
{
    ((App*)data)->agent_cancel();
}

void mode_cb(Widget w, XtPointer data, XtPointer)
{
    ((App*)data)->agent_mode_chosen(tx::chosen(w));
}

void answer_cb(Widget w, XtPointer data, XtPointer)
{
    XtPointer i = 0;
    XtVaGetValues(w, XmNuserData, &i, (char*)0);
    ((App*)data)->agent_answer((int)(long)i);
}

void cancel_action(Widget, XEvent*, String*, Cardinal*)
{
    if (s_app)
        s_app->agent_cancel();
}

/* After the pane has its size: the end of the conversation in view. */
void scroll_end(XtPointer data, XtIntervalId*)
{
    Widget w = *(Widget*)data;
    if (w) {
        XmTextSetTopCharacter(w, 0);
        XmTextShowPosition(w, XmTextGetLastPosition(w));
    }
}

XtActionsRec k_actions[] = {
    { (String)"ttrcodeAgentCancel", cancel_action }
};

/* Enter sends, Shift+Enter is a new line, Esc stops the agent. */
const char k_input_keys[] =
    "~Shift<Key>Return: activate()\n"
    "~Shift<Key>KP_Enter: activate()\n"
    "Shift<Key>Return: newline()\n"
    "<Key>osfCancel: ttrcodeAgentCancel()\n";
/* (Motif makes Escape osfCancel before translations see it.) */
const char k_log_keys[] = "<Key>osfCancel: ttrcodeAgentCancel()\n";

/* The editor's own keys (Ctrl+`, Alt+0...) from the pane's text. */
void pane_keys(Widget, XtPointer data, XEvent* ev, Boolean* go_on)
{
    if (ev->type != KeyPress)
        return;
    KeySym ks = XLookupKeysym(&ev->xkey, 0);
    unsigned st = ev->xkey.state;
    /* Ctrl+A and the like stay the text's. */
    if (!(st & (ControlMask | Mod1Mask)) && ks != XK_F11)
        return;
    if ((st & ControlMask) && !(st & (ShiftMask | Mod1Mask)) && ks != XK_grave &&
        ks != XK_dead_grave && ks != XK_Tab)
        return;
    if (((App*)data)->global_key(ks, st))
        *go_on = False;
}

Widget attach_all(Widget w)
{
    XtVaSetValues(w, XmNtopAttachment, XmATTACH_FORM, XmNbottomAttachment, XmATTACH_FORM,
                  XmNleftAttachment, XmATTACH_FORM, XmNrightAttachment, XmATTACH_FORM,
                  (char*)0);
    return w;
}

bool same_line(const te::Document& a, long i, const te::Document& b, long j)
{
    return a.length(i) == b.length(j) && memcmp(a.line(i), b.line(j), a.length(i)) == 0;
}

void review_cb(Widget w, XtPointer data, XtPointer)
{
    XtPointer cmd = 0;
    XtVaGetValues(w, XmNuserData, &cmd, (char*)0);
    ((App*)data)->review_button((int)(long)cmd);
}

void copy_text(const te::Document& from, te::Document* to)
{
    size_t n = 0;
    char* t = from.text(&n);
    to->set_text(t ? t : "", t ? n : 0);
    free(t);
}

/* Do two runs of lines share a line? An empty run is a place between
 * lines: inside the other run, or at the same place as another. */
bool overlaps(long a, long an, long b, long bn)
{
    if (an > 0 && bn > 0)
        return a < b + bn && b < a + an;
    if (an == 0 && bn == 0)
        return a == b;
    if (an == 0)
        return b < a && a < b + bn;
    return a < b && b < a + an;
}

void review_end(Doc* d)
{
    delete d->base;
    delete d->last;
    free(d->hunks);
    d->base = d->last = 0;
    d->hunks = 0;
    d->nhunks = 0;
    d->hunks_ok = false;
}

/* Where a hunk is marked: its first line; lines taken out, at the line
 * after them (the last line, at the end). */
long hunk_line(const Doc* d, long k)
{
    const te::Hunk& h = d->hunks[k];
    long last = d->text.lines() - 1;
    return h.bn > 0 || h.b <= last ? h.b : last;
}

/* The hunk with the caret's line in it, or -1. */
long hunk_at(const Doc* d, long line)
{
    for (long k = 0; k < d->nhunks; k++) {
        const te::Hunk& h = d->hunks[k];
        if (h.bn > 0 ? line >= h.b && line < h.b + h.bn : line == hunk_line(d, k))
            return k;
    }
    return -1;
}

} /* namespace */

/* ---- reviewing the agent's changes ---- */

/* What changed since 'last' was taken and is not inside one of the
 * agent's hunks is the user's (typing, a reload): it goes to base too,
 * so it never shows as the agent's, and Revert leaves it. What is
 * inside one stays part of it. An undo of the agent's edit puts the text
 * back to base, and the review of the document ends. */
void review_sync(Doc* d)
{
    if (!d->base)
        return;
    if (d->text.version() != d->last_version) {
        long nh = 0, nu = 0;
        te::Hunk* h = te::diff_lines(*d->base, *d->last, &nh);
        te::Hunk* u = te::diff_lines(*d->last, d->text, &nu);
        for (long i = nu - 1; i >= 0; i--) {
            long shift = 0;
            bool agents = false;
            for (long k = 0; k < nh; k++) {
                if (overlaps(u[i].a, u[i].an, h[k].b, h[k].bn)) {
                    agents = true;
                    break;
                }
                if (h[k].b + h[k].bn <= u[i].a)
                    shift += h[k].bn - h[k].an;
            }
            if (!agents)
                te::replace_lines(*d->base, u[i].a - shift, u[i].an, d->text, u[i].b, u[i].bn);
        }
        free(h);
        free(u);
        copy_text(d->text, d->last);
        d->last_version = d->text.version();
        d->hunks_ok = false;
    }
    if (!d->hunks_ok) {
        free(d->hunks);
        d->hunks = te::diff_lines(*d->base, d->text, &d->nhunks);
        d->hunks_ok = true;
        if (!d->nhunks)
            review_end(d);
    }
}

int review_marks(Doc* d, long line)
{
    if (!d->base)
        return 0;
    review_sync(d);
    for (long k = 0; k < d->nhunks; k++) {
        const te::Hunk& h = d->hunks[k];
        if (h.bn > 0) {
            if (line >= h.b && line < h.b + h.bn)
                return h.an > 0 ? MARK_CHANGED : MARK_ADDED;
        } else if (line == hunk_line(d, k)) {
            return MARK_DELETED;
        }
        if (h.b > line)
            break;
    }
    return 0;
}

/* The open document of a file; with open, a file that is not open is
 * opened in a tab of its own behind the one in front (a file that does
 * not exist yet, empty). */
Doc* App::agent_doc(const char* path, bool open)
{
    int i;
    for (i = 0; i < docs_.size(); i++)
        if (strcmp(docs_[i]->path.c_str(), path) == 0)
            return docs_[i];
    if (!open)
        return 0;
    FILE* f = fopen(path, "rb");
    if (!f && errno != ENOENT)
        return 0;
    if (f)
        fclose(f);
    Doc* d = new_doc();
    int e = load(d, path);
    if (e && e != ENOENT) {
        bool cancelled = false;
        close_doc(docs_.size() - 1, &cancelled);
        return 0;
    }
    if (cur_ < 0)
        show_doc(docs_.size() - 1);
    return d;
}

void App::review_next(bool forward)
{
    int nd = docs_.size();
    if (nd == 0) {
        XBell(XtDisplay(top_), 0);
        return;
    }
    int start = cur_ >= 0 ? cur_ : 0;
    long line = doc() ? doc()->view.cursor().line : forward ? -1 : 0x7fffffffL;
    for (int step = 0; step <= nd; step++) {
        int i = forward ? (start + step) % nd : (start - step % nd + nd) % nd;
        Doc* d = docs_[i];
        review_sync(d);
        if (!d->base)
            continue;
        long target = -1, k;
        if (forward) {
            for (k = 0; k < d->nhunks && target < 0; k++)
                if (step > 0 || hunk_line(d, k) > line)
                    target = hunk_line(d, k);
        } else {
            for (k = d->nhunks - 1; k >= 0 && target < 0; k--)
                if (step > 0 || hunk_line(d, k) < line)
                    target = hunk_line(d, k);
        }
        if (target < 0)
            continue;
        if (i != cur_)
            show_doc(i);
        d->view.goto_line(target + 1);
        after_edit(true);
        return;
    }
    XBell(XtDisplay(top_), 0);
}

/* Accepting a change makes it part of base: it is no longer marked. */
void App::review_accept(bool all)
{
    if (all) {
        for (int i = 0; i < docs_.size(); i++)
            review_end(docs_[i]);
    } else {
        Doc* d = doc();
        long k = -1;
        if (d) {
            review_sync(d);
            if (d->base)
                k = hunk_at(d, d->view.cursor().line);
        }
        if (k < 0) {
            XBell(XtDisplay(top_), 0);
            return;
        }
        const te::Hunk& h = d->hunks[k];
        te::replace_lines(*d->base, h.a, h.an, d->text, h.b, h.bn);
        d->hunks_ok = false;
        review_sync(d);
    }
    TwGridDamage(grid_);
    update_ui();
}

/* Reverting puts base's lines back, as one undo step. A document that
 * was saved is saved again, as the agent's edit was. */
void App::review_revert(bool all)
{
    bool any = false;
    for (int i = 0; i < docs_.size(); i++) {
        Doc* d = docs_[i];
        if (!all && d != doc())
            continue;
        review_sync(d);
        if (!d->base)
            continue;
        long k0 = 0, k1 = d->nhunks;
        if (!all) {
            k0 = hunk_at(d, d->view.cursor().line);
            if (k0 < 0)
                break;
            k1 = k0 + 1;
        }
        any = true;
        bool saved = !d->text.modified();
        te::Pos cur = d->view.cursor();
        d->text.begin_group();
        for (long k = k1 - 1; k >= k0; k--) {
            const te::Hunk& h = d->hunks[k];
            te::replace_lines(d->text, h.b, h.bn, *d->base, h.a, h.an);
        }
        d->text.end_group();
        d->view.set_cursor(d->text.clamp(cur), false);
        copy_text(d->text, d->last);
        d->last_version = d->text.version();
        d->hunks_ok = false;
        review_sync(d);
        if (saved && !d->path.empty()) {
            int e = write_file(d, d->path.c_str());
            if (e)
                error("Cannot write %s", d->path.c_str(), e);
        }
        update_tab(d);
    }
    if (!any)
        XBell(XtDisplay(top_), 0);
    after_edit(true);
}

/* From the pane's buttons: the review goes on in the editor. */
void App::review_button(int cmd)
{
    command(cmd);
    XmProcessTraversal(grid_, XmTRAVERSE_CURRENT);
}

/* The review row of the Agent pane. */
void App::review_status()
{
    if (!ag_review_)
        return;
    long n = 0;
    int files = 0;
    for (int i = 0; i < docs_.size(); i++) {
        review_sync(docs_[i]);
        if (docs_[i]->base) {
            n += docs_[i]->nhunks;
            files++;
        }
    }
    if (n == ag_review_n_ && files == ag_review_files_)
        return;
    ag_review_n_ = n;
    ag_review_files_ = files;
    char b[80];
    if (n == 0)
        snprintf(b, sizeof(b), "No changes to review");
    else if (files == 1)
        snprintf(b, sizeof(b), "%ld change%s to review", n, n == 1 ? "" : "s");
    else
        snprintf(b, sizeof(b), "%ld changes in %d files", n, files);
    set_label(ag_review_, b);
    XtSetSensitive(ag_next_w_, n > 0);
    XtSetSensitive(ag_accept_w_, n > 0);
    XtSetSensitive(ag_revert_w_, n > 0);
}

/* Following: the editor shows the file the agent reads or changes. */
void App::agent_follow(const char* path, long line)
{
    if (!agent_doc(path, false)) {
        struct stat st;
        if (stat(path, &st) != 0 || !S_ISREG(st.st_mode))
            return;
    }
    Doc* d = agent_doc(path, true);
    if (!d)
        return;
    for (int i = 0; i < docs_.size(); i++)
        if (docs_[i] == d && i != cur_)
            show_doc(i);
    if (line > 0)
        d->view.goto_line(line);
    after_edit(true);
}

/* ---- the pane ---- */

Widget App::build_agent(Widget parent)
{
    static bool actions_added = false;
    s_app = this;
    if (!actions_added) {
        XtAppAddActions(XtWidgetToApplicationContext(top_), k_actions, 1);
        actions_added = true;
    }
    /* Its size is the dock's: what changes inside (a question coming)
     * is fitted in it, the conversation giving way. */
    Widget f = XtVaCreateWidget("agent", xmFormWidgetClass, parent, XmNresizePolicy,
                                XmRESIZE_NONE, (char*)0);
    ag_form_ = f;

    /* The mode, Stop and New; the state under them. */
    ag_mode_w_ = tx::drop_down(f, "mode", k_mode_labels, 3, 3, 10);
    XtVaSetValues(ag_mode_w_, XmNtopAttachment, XmATTACH_FORM, XmNleftAttachment,
                  XmATTACH_FORM, (char*)0);
    tx::choose(ag_mode_w_, ag_mode_);
    XtAddCallback(ag_mode_w_, XmNselectionCallback, mode_cb, this);
    Widget nw = XtVaCreateManagedWidget("New", xmPushButtonWidgetClass, f,
                                        XmNtopAttachment, XmATTACH_FORM,
                                        XmNrightAttachment, XmATTACH_FORM, (char*)0);
    XtAddCallback(nw, XmNactivateCallback, new_cb, this);
    ag_stop_ = XtVaCreateManagedWidget("Stop", xmPushButtonWidgetClass, f,
                                       XmNtopAttachment, XmATTACH_FORM,
                                       XmNrightAttachment, XmATTACH_WIDGET,
                                       XmNrightWidget, nw, (char*)0);
    XtAddCallback(ag_stop_, XmNactivateCallback, stop_cb, this);
    ag_status_ = XtVaCreateManagedWidget("status", xmLabelWidgetClass, f,
                                         XmNalignment, XmALIGNMENT_BEGINNING,
                                         XmNtopAttachment, XmATTACH_WIDGET,
                                         XmNtopWidget, ag_mode_w_,
                                         XmNleftAttachment, XmATTACH_FORM,
                                         XmNrightAttachment, XmATTACH_FORM, (char*)0);

    /* The review row: how many changes there are, Next, Accept All and
     * Revert All. */
    static const char* const rnames[3] = { "Revert All", "Accept All", "Next" };
    static const int rcmds[3] = { CMD_AGENT_REVERT_ALL, CMD_AGENT_ACCEPT_ALL,
                                  CMD_AGENT_NEXT_CHANGE };
    Widget rw[3];
    for (int i = 0; i < 3; i++) {
        rw[i] = XtVaCreateManagedWidget(rnames[i], xmPushButtonWidgetClass, f,
                                        XmNuserData, (XtPointer)(long)rcmds[i],
                                        XmNtopAttachment, XmATTACH_WIDGET,
                                        XmNtopWidget, ag_status_, (char*)0);
        if (i == 0)
            XtVaSetValues(rw[i], XmNrightAttachment, XmATTACH_FORM, (char*)0);
        else
            XtVaSetValues(rw[i], XmNrightAttachment, XmATTACH_WIDGET, XmNrightWidget,
                          rw[i - 1], (char*)0);
        XtAddCallback(rw[i], XmNactivateCallback, review_cb, this);
    }
    ag_revert_w_ = rw[0];
    ag_accept_w_ = rw[1];
    ag_next_w_ = rw[2];
    ag_review_ = XtVaCreateManagedWidget("review", xmLabelWidgetClass, f,
                                         XmNalignment, XmALIGNMENT_BEGINNING,
                                         XmNtopAttachment, XmATTACH_OPPOSITE_WIDGET,
                                         XmNtopWidget, ag_next_w_,
                                         XmNbottomAttachment, XmATTACH_OPPOSITE_WIDGET,
                                         XmNbottomWidget, ag_next_w_,
                                         XmNleftAttachment, XmATTACH_FORM,
                                         XmNrightAttachment, XmATTACH_WIDGET,
                                         XmNrightWidget, ag_next_w_, (char*)0);
    ag_review_n_ = -1;
    ag_review_files_ = -1;

    /* The prompt at the bottom, a question over it, the conversation
     * above. */
    Arg args[8];
    Cardinal n = 0;
    XtSetArg(args[n], XmNeditMode, XmMULTI_LINE_EDIT); n++;
    XtSetArg(args[n], XmNrows, 3); n++;
    XtSetArg(args[n], XmNwordWrap, True); n++;
    XtSetArg(args[n], XmNscrollHorizontal, False); n++;
    ag_input_ = XmCreateScrolledText(f, (char*)"prompt", args, n);
    XtOverrideTranslations(ag_input_, XtParseTranslationTable(k_input_keys));
    XtAddCallback(ag_input_, XmNactivateCallback, send_cb, this);
    XtAddEventHandler(ag_input_, KeyPressMask, False, pane_keys, this);
    XmTextSetString(ag_input_, (char*)ag_draft_.c_str());
    XmTextSetInsertionPosition(ag_input_, XmTextGetLastPosition(ag_input_));
    XtManageChild(ag_input_);
    XtVaSetValues(XtParent(ag_input_), XmNbottomAttachment, XmATTACH_FORM,
                  XmNleftAttachment, XmATTACH_FORM, XmNrightAttachment, XmATTACH_FORM,
                  (char*)0);

    /* The question over the prompt: its words and its buttons, one over
     * the other (a row that wraps in a narrow pane changes its height
     * with its width, which a form cannot settle). The box stays managed
     * and empty, and grows when a question comes. */
    ag_ask_ = XtVaCreateManagedWidget("question", xmRowColumnWidgetClass, f,
                                      XmNorientation, XmVERTICAL,
                                      XmNpacking, XmPACK_COLUMN,
                                      XmNnumColumns, 1,
                                      XmNmarginHeight, 0,
                                      XmNbottomAttachment, XmATTACH_WIDGET,
                                      XmNbottomWidget, XtParent(ag_input_),
                                      XmNleftAttachment, XmATTACH_FORM,
                                      XmNrightAttachment, XmATTACH_FORM, (char*)0);
    ag_ask_label_ = XtVaCreateWidget("asks", xmLabelWidgetClass, ag_ask_,
                                     XmNalignment, XmALIGNMENT_BEGINNING, (char*)0);
    Widget rc = ag_ask_;
    ag_ask_buttons_.clear();
    for (int i = 0; i < ag_ask_ids_.size(); i++) {
        Widget b = XtVaCreateManagedWidget("answer", xmPushButtonWidgetClass, rc,
                                           XmNuserData, (XtPointer)(long)i, (char*)0);
        XtAddCallback(b, XmNactivateCallback, answer_cb, this);
        ag_ask_buttons_.push_back(b);
    }

    n = 0;
    XtSetArg(args[n], XmNeditMode, XmMULTI_LINE_EDIT); n++;
    XtSetArg(args[n], XmNeditable, False); n++;
    XtSetArg(args[n], XmNcursorPositionVisible, False); n++;
    XtSetArg(args[n], XmNwordWrap, True); n++;
    XtSetArg(args[n], XmNscrollHorizontal, False); n++;
    /* Small, so the form stretches it rather than squeezing the rest. */
    XtSetArg(args[n], XmNrows, 2); n++;
    ag_log_ = XmCreateScrolledText(f, (char*)"conversation", args, n);
    XtOverrideTranslations(ag_log_, XtParseTranslationTable(k_log_keys));
    XtAddEventHandler(ag_log_, KeyPressMask, False, pane_keys, this);
    XmTextSetString(ag_log_, (char*)ag_text_.c_str());
    XtManageChild(ag_log_);
    XtVaSetValues(XtParent(ag_log_), XmNtopAttachment, XmATTACH_WIDGET,
                  XmNtopWidget, ag_next_w_, XmNbottomAttachment, XmATTACH_WIDGET,
                  XmNbottomWidget, ag_ask_, XmNleftAttachment, XmATTACH_FORM,
                  XmNrightAttachment, XmATTACH_FORM, (char*)0);
    XtAppAddTimeOut(XtWidgetToApplicationContext(f), 0, scroll_end, &ag_log_);

    if (ag_ask_token_ >= 0) {
        long token = ag_ask_token_;
        ag_ask_token_ = -1;
        agent_ask_show(token);
    }
    agent_status();
    review_status();
    XtVaSetValues(f, XmNinitialFocus, XtParent(ag_input_), (char*)0);
    XtManageChild(f);
    return f;
}

void App::drop_agent()
{
    if (!ag_form_)
        return;
    char* s = XmTextGetString(ag_input_);
    ag_draft_.set(s ? s : "");
    XtFree(s);
    XtDestroyWidget(ag_form_);
    ag_form_ = ag_log_ = ag_input_ = ag_mode_w_ = ag_status_ = ag_ask_ = ag_ask_label_ = 0;
    ag_stop_ = 0;
    ag_review_ = ag_next_w_ = ag_accept_w_ = ag_revert_w_ = 0;
    ag_ask_buttons_.clear();
    XmProcessTraversal(grid_, XmTRAVERSE_CURRENT);
}

/* The conversation's text, as the widget shows it. */
void App::agent_show_latin1(const char* s, size_t n)
{
    if (!n)
        return;
    ag_text_.append(s, n);
    /* A long conversation keeps its last part. */
    if (ag_text_.size() > 400000) {
        const char* t = ag_text_.c_str();
        const char* nl = strchr(t + ag_text_.size() - 300000, '\n');
        ag_text_.erase_front(nl ? (size_t)(nl + 1 - t) : ag_text_.size() - 300000);
        if (ag_log_)
            XmTextSetString(ag_log_, (char*)ag_text_.c_str());
    } else if (ag_log_) {
        ta::Buf z;
        z.append(s, n);
        XmTextInsert(ag_log_, XmTextGetLastPosition(ag_log_), (char*)z.c_str());
    }
    if (ag_log_)
        XmTextShowPosition(ag_log_, XmTextGetLastPosition(ag_log_));
}

void App::agent_show(const char* utf8, size_t n)
{
    ta::Buf l;
    to_latin1(utf8, n, &l);
    agent_show_latin1(l.c_str(), l.size());
}

/* The text so far ends a line (blank: and a blank line after it). */
void App::agent_newline(int blank)
{
    size_t n = ag_text_.size();
    const char* t = ag_text_.c_str();
    if (!n)
        return;
    if (t[n - 1] != '\n')
        agent_show_latin1("\n", 1);
    if (blank && (n < 2 || t[n - 2] != '\n' || t[n - 1] != '\n'))
        agent_show_latin1("\n", 1);
}

void App::agent_status()
{
    if (!ag_status_)
        return;
    char b[200], u[32], s[32];
    const char* st = ag_state_.empty() ? "Type a request below; Enter sends it."
                                       : ag_state_.c_str();
    if (ag_used_ > 0 && ag_size_ > 0) {
        tokens(ag_used_, u, sizeof(u));
        tokens(ag_size_, s, sizeof(s));
        snprintf(b, sizeof(b), "%s   (%s of %s)", st, u, s);
    } else {
        snprintf(b, sizeof(b), "%s", st);
    }
    set_label(ag_status_, b);
    XtSetSensitive(ag_stop_, agent_ && agent_->in_turn());
}

/* The change an edit makes, as removed and added lines: what is the same
 * at both ends is left out. */
void App::agent_show_diff(const ta::ToolCallInfo& c)
{
    ag_diff_shown_ = c.id.c_str();
    te::Document a, b;
    a.set_text(c.old_text.c_str(), c.old_text.size());
    b.set_text(c.new_text.c_str(), c.new_text.size());
    long na = c.diff_is_new ? 0 : a.lines(), nb = b.lines();
    long p = 0, s = 0;
    while (p < na && p < nb && same_line(a, p, b, p))
        p++;
    while (s < na - p && s < nb - p && same_line(a, na - 1 - s, b, nb - 1 - s))
        s++;
    if (p == na && p == nb)
        return;
    ta::Buf d;
    d.appendf("  @@ line %ld\n", p + 1);
    const long most = 40;
    long i;
    for (i = p; i < na - s && i < p + most; i++) {
        d.append("  -");
        d.append(a.line(i), a.length(i));
        d.push('\n');
    }
    if (na - s - p > most)
        d.appendf("  - ... %ld more\n", na - s - p - most);
    for (i = p; i < nb - s && i < p + most; i++) {
        d.append("  +");
        d.append(b.line(i), b.length(i));
        d.push('\n');
    }
    if (nb - s - p > most)
        d.appendf("  + ... %ld more\n", nb - s - p - most);
    agent_newline(0);
    agent_show(d.c_str(), d.size());
}

/* ---- commands ---- */

bool App::agent_start(ta::Buf* err)
{
    if (!agent_)
        agent_ = new ta::Client(this);
    ta::Buf e1, e2;
    const char* env[3];
    int n = 0;
    if (!agent_endpoint_.empty()) {
        e1.set("TTRA_ENDPOINT=");
        e1.append(agent_endpoint_.c_str());
        env[n++] = e1.c_str();
    }
    if (!agent_model_.empty()) {
        e2.set("TTRA_MODEL=");
        e2.append(agent_model_.c_str());
        env[n++] = e2.c_str();
    }
    env[n] = 0;
    const char* prog = !agent_program_.empty() ? agent_program_.c_str()
                       : opt_.agent_default && *opt_.agent_default ? opt_.agent_default
                                                                   : "ttra";
    if (!agent_->start(prog, root_.c_str(), ta::CAP_FS_READ | ta::CAP_FS_WRITE | ta::CAP_TERMINAL,
                       env, 0, err))
        return false;
    agent_input_ = XtAppAddInput(XtWidgetToApplicationContext(top_), agent_->fd(),
                                 (XtPointer)XtInputReadMask, input_cb, this);
    ag_state_ = "Starting the agent";
    ag_used_ = ag_size_ = 0;
    agent_status();
    return true;
}

void App::agent_stop()
{
    if (agent_input_) {
        XtRemoveInput(agent_input_);
        agent_input_ = 0;
    }
    if (agent_)
        agent_->stop();
    agent_ask_clear();
    /* Commands still running end with it. */
    for (int i = 0; i < ag_terms_.size(); i++) {
        AgentTerm* t = ag_terms_[i];
        t->waits.clear();
        t->released = true;
        if (t->pane && t->pane->running())
            t->pane->hangup(200);
    }
}

void App::agent_readable()
{
    if (agent_)
        agent_->readable();
}

void App::agent_send()
{
    if (!ag_input_)
        return;
    char* s = XmTextGetString(ag_input_);
    ta::Buf text;
    to_utf8(s ? s : "", &text);
    XtFree(s);
    size_t a = 0, b = text.size();
    const char* t = text.c_str();
    while (a < b && (t[a] == ' ' || t[a] == '\t' || t[a] == '\n'))
        a++;
    while (b > a && (t[b - 1] == ' ' || t[b - 1] == '\t' || t[b - 1] == '\n'))
        b--;
    if (a == b)
        return;
    if (agent_ && (agent_->in_turn() || !ag_pending_.empty())) {
        XBell(XtDisplay(top_), 0);
        return;
    }
    ta::Buf prompt;
    prompt.append(t + a, b - a);
    XmTextSetString(ag_input_, (char*)"");

    /* The document in front, as the file the request is about, and its
     * selection, sent along. */
    Doc* d = doc();
    const char* file = d && !d->path.empty() ? d->path.c_str() : 0;
    ag_pending_sel_.clear();
    ag_pending_sel_uri_ = "";
    ta::Buf with;
    if (d && d->view.has_selection()) {
        te::Pos sa, sb;
        d->view.selection(&sa, &sb);
        size_t sn = 0;
        char* st = d->view.copy(&sn);
        long l1 = sa.line + 1, l2 = sb.line + (sb.col == 0 && sb.line > sa.line ? 0 : 1);
        if (st && sn > 0 && sn <= 256 * 1024) {
            ta::Buf uri;
            if (file)
                uri.appendf("file://%s#L%ld-L%ld", file, l1, l2);
            else
                uri.appendf("untitled:%s#L%ld-L%ld", d->name.c_str(), l1, l2);
            ag_pending_sel_uri_ = uri.c_str();
            ag_pending_sel_.set("");
            ag_pending_sel_.append(st, sn);
            if (l1 == l2)
                with.appendf("  (with line %ld of %s)\n\n", l1, d->name.c_str());
            else
                with.appendf("  (with lines %ld-%ld of %s)\n\n", l1, l2, d->name.c_str());
        }
        free(st);
    }

    /* "> " before each line. */
    agent_newline(1);
    ta::Buf shown("> ");
    for (size_t i = 0; i < prompt.size(); i++) {
        shown.push(prompt.c_str()[i]);
        if (prompt.c_str()[i] == '\n')
            shown.append("> ");
    }
    shown.append(with.empty() ? "\n\n" : "\n");
    agent_show(shown.c_str(), shown.size());
    if (!with.empty())
        agent_show(with.c_str(), with.size());

    if (agent_ && agent_->ready()) {
        ta::PromptText pt;
        pt.uri = ag_pending_sel_uri_.c_str();
        pt.text = ag_pending_sel_.c_str();
        pt.n = ag_pending_sel_.size();
        agent_->prompt(prompt.c_str(), file ? &file : 0, file ? 1 : 0, &pt,
                       ag_pending_sel_uri_.empty() ? 0 : 1);
        ag_state_ = "Working";
        ag_thinking_ = false;
        agent_status();
        return;
    }
    ag_pending_.set(prompt.c_str());
    ag_pending_file_ = file ? file : "";
    if (!agent_ || !agent_->running()) {
        ta::Buf err;
        if (!agent_start(&err)) {
            ag_pending_.clear();
            agent_show("[", 1);
            agent_show(err.c_str(), err.size());
            agent_show("]\n", 2);
            ag_state_ = "Not started";
            agent_status();
        }
    }
}

void App::agent_mode_chosen(int i)
{
    if (i < 0 || i > 2)
        return;
    ag_mode_ = i;
    if (agent_ && agent_->ready())
        agent_->set_mode(k_modes[i]);
}

void App::agent_new()
{
    agent_stop();
    ag_pending_.clear();
    ag_text_.clear();
    ag_diff_shown_ = "";
    if (ag_log_)
        XmTextSetString(ag_log_, (char*)"");
    ag_state_ = "";
    ag_used_ = ag_size_ = 0;
    agent_status();
    if (ag_input_)
        XmProcessTraversal(ag_input_, XmTRAVERSE_CURRENT);
}

void App::agent_cancel()
{
    if (!agent_ || !agent_->in_turn()) {
        /* Waiting to start: forget the prompt. */
        if (!ag_pending_.empty()) {
            ag_pending_.clear();
            agent_stop();
            agent_newline(0);
            agent_show_latin1("[Stopped]\n\n", 11);
            ag_state_ = "";
            agent_status();
        }
        return;
    }
    agent_->cancel();
    if (ag_ask_token_ >= 0) {
        long token = ag_ask_token_;
        agent_ask_clear();
        agent_->answer_permission(token, 0);
    }
    ag_state_ = "Stopping";
    agent_status();
}

/* ---- questions ---- */

void App::agent_ask_show(long token)
{
    ag_ask_token_ = token;
    if (!ag_ask_)
        return;
    set_label(ag_ask_label_, ag_ask_text_.c_str());
    for (int i = 0; i < ag_ask_buttons_.size() && i < ag_ask_names_.size(); i++)
        set_label(ag_ask_buttons_[i], ag_ask_names_[i].c_str());
    XtManageChild(ag_ask_label_);
}

void App::agent_ask_clear()
{
    ag_ask_token_ = -1;
    ag_ask_ids_.clear();
    ag_ask_names_.clear();
    if (ag_ask_) {
        XtUnmanageChild(ag_ask_label_);
        for (int i = 0; i < ag_ask_buttons_.size(); i++)
            XtDestroyWidget(ag_ask_buttons_[i]);
    }
    ag_ask_buttons_.clear();
}

void App::agent_answer(int i)
{
    if (ag_ask_token_ < 0 || i < 0 || i >= ag_ask_ids_.size() || !agent_)
        return;
    long token = ag_ask_token_;
    ttr::Str id = ag_ask_ids_[i], name = ag_ask_names_[i];
    bool focus_in = ag_form_ && XmGetFocusWidget(top_) &&
                    XtParent(XmGetFocusWidget(top_)) == XtParent(ag_ask_buttons_[i]);
    agent_ask_clear();
    agent_newline(0);
    ta::Buf m("  (");
    m.append(name.c_str());
    m.append(")\n");
    agent_show_latin1(m.c_str(), m.size());
    ag_state_ = "Working";
    agent_status();
    if (focus_in && ag_input_)
        XmProcessTraversal(ag_input_, XmTRAVERSE_CURRENT);
    agent_->answer_permission(token, id.c_str());
}

/* ---- ta::ClientHandler ---- */

void App::agent_ready(const char*, const char*)
{
    agent_->set_mode(k_modes[ag_mode_]);
    ag_state_ = "Ready";
    if (!ag_pending_.empty()) {
        const char* file = ag_pending_file_.empty() ? 0 : ag_pending_file_.c_str();
        ta::PromptText pt;
        pt.uri = ag_pending_sel_uri_.c_str();
        pt.text = ag_pending_sel_.c_str();
        pt.n = ag_pending_sel_.size();
        agent_->prompt(ag_pending_.c_str(), file ? &file : 0, file ? 1 : 0, &pt,
                       ag_pending_sel_uri_.empty() ? 0 : 1);
        ag_pending_.clear();
        ag_state_ = "Working";
    }
    agent_status();
}

void App::agent_gone(const char* why)
{
    if (agent_input_) {
        XtRemoveInput(agent_input_);
        agent_input_ = 0;
    }
    agent_ask_clear();
    ag_pending_.clear();
    agent_newline(0);
    ta::Buf m("[");
    m.append(why);
    m.append(": a new request starts it again]\n\n");
    agent_show(m.c_str(), m.size());
    ag_state_ = "Stopped";
    agent_status();
}

void App::agent_text(const char* s, size_t n)
{
    if (ag_thinking_ || strcmp(ag_state_.c_str(), "Working") != 0) {
        ag_thinking_ = false;
        ag_state_ = "Working";
        agent_status();
    }
    /* Words after tool calls start a paragraph. */
    if (ag_after_tool_) {
        ag_after_tool_ = false;
        agent_newline(1);
    }
    agent_show(s, n);
}

void App::agent_thought(const char*, size_t)
{
    if (!ag_thinking_) {
        ag_thinking_ = true;
        ag_state_ = "Thinking";
        agent_status();
    }
}

void App::user_text(const char* s, size_t n)
{
    agent_newline(1);
    agent_show("> ", 2);
    agent_show(s, n);
    agent_show("\n\n", 2);
}

void App::tool_call(const ta::ToolCallInfo& c, bool is_update)
{
    if (!c.title.empty()) {
        ag_call_id_ = c.id.c_str();
        ag_call_title_ = c.title.c_str();
    }
    if (!is_update) {
        agent_newline(0);
        ta::Buf m("* ");
        m.append(c.title.empty() ? c.kind.c_str() : c.title.c_str());
        m.push('\n');
        agent_show(m.c_str(), m.size());
    }
    if (c.has_diff && strcmp(ag_diff_shown_.c_str(), c.id.c_str()) != 0)
        agent_show_diff(c);
    if (agent_follow_ && !c.path.empty() && c.path.c_str()[0] == '/' &&
        (c.kind.equals("read") || c.kind.equals("edit")) && !c.status.equals("failed") &&
        (!is_update || c.line > 0))
        agent_follow(c.path.c_str(), c.line);
    if (c.status.equals("failed")) {
        ta::Buf m("  failed");
        if (!c.text.empty()) {
            const char* t = c.text.c_str();
            const char* nl = strchr(t, '\n');
            size_t len = nl ? (size_t)(nl - t) : strlen(t);
            m.append(": ");
            m.append(t, len < 300 ? len : 300);
        }
        m.push('\n');
        agent_newline(0);
        agent_show(m.c_str(), m.size());
    }
    ag_after_tool_ = true;
    if (c.status.equals("in_progress") && c.kind.equals("execute"))
        ag_state_ = "Running a command";
    else if (!c.status.empty())
        ag_state_ = "Working";
    ag_thinking_ = false;
    agent_status();
}

void App::usage(long used, long size)
{
    ag_used_ = used;
    ag_size_ = size;
    agent_status();
}

void App::mode_changed(const char* mode)
{
    ag_mode_ = mode_index(mode);
    if (ag_mode_w_)
        tx::choose(ag_mode_w_, ag_mode_);
}

void App::turn_ended(const char* stop, const char* error)
{
    agent_ask_clear();
    agent_newline(0);
    const char* m = 0;
    if (error && *error) {
        ta::Buf e("[Error: ");
        e.append(error);
        e.append("]\n");
        agent_show(e.c_str(), e.size());
    } else if (strcmp(stop, "cancelled") == 0) {
        m = "[Stopped]\n";
    } else if (strcmp(stop, "max_tokens") == 0) {
        m = "[The answer was cut off: it reached the model's limit]\n";
    } else if (strcmp(stop, "max_turn_requests") == 0) {
        m = "[That took too many steps; ask it to go on to continue]\n";
    } else if (strcmp(stop, "refusal") == 0) {
        m = "[The model refused]\n";
    }
    if (m)
        agent_show_latin1(m, strlen(m));
    agent_newline(1);
    ag_thinking_ = false;
    ag_state_ = "Ready";
    agent_status();
}

void App::permission(long token, const ta::ToolCallInfo& c, const ta::PermissionOption* options,
                     int count)
{
    agent_ask_clear();
    if (c.has_diff && strcmp(ag_diff_shown_.c_str(), c.id.c_str()) != 0)
        agent_show_diff(c);
    const char* what = !c.title.empty() ? c.title.c_str()
                       : strcmp(ag_call_id_.c_str(), c.id.c_str()) == 0 ? ag_call_title_.c_str()
                                                                         : "go on";
    ta::Buf q("Allow: ");
    q.append(what);
    q.append("?");
    ag_ask_text_.clear();
    to_latin1(q.c_str(), q.size(), &ag_ask_text_);
    for (int i = 0; i < count; i++) {
        ta::Buf l;
        to_latin1(options[i].name.c_str(), options[i].name.size(), &l);
        ag_ask_ids_.push_back(ttr::Str(options[i].id.c_str()));
        ag_ask_names_.push_back(ttr::Str(l.c_str()));
    }
    ag_state_ = "Waiting for your answer";
    /* The pane comes up to ask (without taking the focus from the
     * editor), and the buttons are made for the question. */
    if (!pane_agent_->group)
        docks_->show(pane_agent_);
    if (ag_ask_) {
        Widget rc = ag_ask_;
        for (int i = 0; i < count; i++) {
            Widget b = XtVaCreateManagedWidget("answer", xmPushButtonWidgetClass, rc,
                                               XmNuserData, (XtPointer)(long)i, (char*)0);
            XtAddCallback(b, XmNactivateCallback, answer_cb, this);
            ag_ask_buttons_.push_back(b);
        }
    }
    agent_ask_show(token);
    agent_status();
    XBell(XtDisplay(top_), 0);
}

/* The agent sees what the editor has: an open document's text, saved or
 * not; other files from the disk. */
bool App::read_text_file(const char* path, ta::Buf* out, ta::Buf* err)
{
    for (int i = 0; i < docs_.size(); i++)
        if (strcmp(docs_[i]->path.c_str(), path) == 0) {
            size_t n;
            char* t = docs_[i]->text.text(&n);
            out->set("");
            if (t)
                out->append(t, n);
            free(t);
            return true;
        }
    FILE* f = fopen(path, "rb");
    if (!f) {
        err->set(strerror(errno));
        return false;
    }
    char b[8192];
    size_t n;
    out->set("");
    while ((n = fread(b, 1, sizeof(b), f)) > 0)
        out->append(b, n);
    bool bad = ferror(f) != 0;
    fclose(f);
    if (bad) {
        err->set(strerror(EIO));
        return false;
    }
    return true;
}

/* The file's document (opened behind the one in front if it was not
 * open) changes in one undo step (only the lines that differ, so the
 * cursor and the view stay) and is saved, so the commands the agent runs
 * next see it; Undo and Save put it back. The text from before the
 * agent's first change stays as the base its changes are reviewed
 * against. A file that cannot be read is written as the editor saves. */
bool App::write_text_file(const char* path, const char* text, size_t n, ta::Buf* err)
{
    Doc* d = agent_doc(path, true);
    int e;
    if (!d) {
        te::Document nd;
        nd.set_text(text, n);
        e = te::save_file(nd, path, 0);
        if (e) {
            err->set(strerror(e));
            return false;
        }
        return true;
    }
    review_sync(d);
    if (!d->base) {
        d->base = new te::Document();
        d->last = new te::Document();
        copy_text(d->text, d->base);
    }
    te::Document nd;
    nd.set_text(text, n);
    te::Document& od = d->text;
    long na = od.lines(), nb = nd.lines(), m = na < nb ? na : nb;
    long p = 0, s = 0;
    while (p < m - 1 && same_line(od, p, nd, p))
        p++;
    while (s < m - 1 - p && same_line(od, na - 1 - s, nd, nb - 1 - s))
        s++;
    te::Pos a(p, 0);
    te::Pos ob = s ? te::Pos(na - s, 0) : od.end();
    te::Pos nbp = s ? te::Pos(nb - s, 0) : nd.end();
    size_t len = 0;
    char* rep = nd.get(a, nbp, &len);
    size_t olen = 0;
    char* old = od.get(a, ob, &olen);
    bool same = rep && old && olen == len && memcmp(old, rep, len) == 0;
    free(old);
    if (!same) {
        te::Pos cur = d->view.cursor(), anc = d->view.anchor();
        od.begin_group();
        od.erase(a, ob);
        od.insert(a, rep ? rep : "", len);
        od.end_group();
        d->view.set_cursor(od.clamp(cur), false);
        d->view.set_anchor(od.clamp(anc));
    }
    free(rep);
    od.set_crlf(nd.crlf());
    copy_text(od, d->last);
    d->last_version = od.version();
    d->hunks_ok = false;
    review_sync(d);
    e = write_file(d, path);
    if (agent_follow_ && d->base && d->nhunks > 0) {
        for (int i = 0; i < docs_.size(); i++)
            if (docs_[i] == d && i != cur_)
                show_doc(i);
        d->view.goto_line(hunk_line(d, 0) + 1);
        after_edit(true);
    } else if (d == doc()) {
        TwGridDamage(grid_);
        update_ui();
    } else {
        update_tab(d);
        update_ui();
    }
    if (e) {
        err->set(strerror(e));
        return false;
    }
    return true;
}

/* ---- Agent Commands ---- */

AgentTerm* App::agent_term(const char* id)
{
    for (int i = 0; i < ag_terms_.size(); i++)
        if (strcmp(ag_terms_[i]->id.c_str(), id) == 0)
            return ag_terms_[i];
    return 0;
}

AgentTerm* App::agent_term_of(tt::TermPane* p)
{
    for (int i = 0; i < ag_terms_.size(); i++)
        if (ag_terms_[i]->pane == p)
            return ag_terms_[i];
    return 0;
}

void App::agent_term_delete(AgentTerm* t)
{
    int i = ag_terms_.find(t);
    if (i >= 0)
        ag_terms_.remove_at(i);
    if (ag_shown_ == t)
        ag_shown_ = 0;
    delete t->pane;
    delete t;
}

Widget App::build_agent_commands(Widget parent)
{
    ag_term_box_ = XtVaCreateWidget("agentCommands", xmFormWidgetClass, parent, (char*)0);
    if (ag_shown_ && ag_shown_->pane) {
        attach_all(ag_shown_->pane->rebuild(ag_term_box_));
    } else {
        Widget l = XtVaCreateManagedWidget("none", xmLabelWidgetClass, ag_term_box_, (char*)0);
        set_label(l, "The commands the agent runs show here.");
        attach_all(l);
    }
    XtManageChild(ag_term_box_);
    return ag_term_box_;
}

void App::drop_agent_commands()
{
    /* A command carries on out of sight. */
    if (ag_shown_ && ag_shown_->pane)
        ag_shown_->pane->rebuild(docks_->parking());
    if (ag_term_box_)
        XtDestroyWidget(ag_term_box_);
    ag_term_box_ = 0;
    XmProcessTraversal(grid_, XmTRAVERSE_CURRENT);
}

bool App::terminal_create(const char* command, const char* const* args, int nargs,
                          const char* cwd, long byte_limit, ta::Buf* id, ta::Buf* err)
{
    if (!term_opt_.font) {
        err->set("no terminal yet");
        return false;
    }
    /* Its tab comes to the front (the focus stays where it is). */
    docks_->show(pane_agent_cmds_);
    /* The one before makes way: gone if it is over, else out of sight. */
    if (ag_shown_) {
        AgentTerm* o = ag_shown_;
        ag_shown_ = 0;
        if (o->released && !(o->pane && o->pane->running()))
            agent_term_delete(o);
        else if (o->pane)
            o->pane->rebuild(docks_->parking());
    }
    Widget parent = ag_term_box_ ? ag_term_box_ : docks_->parking();
    if (ag_term_box_) {
        /* The placeholder label. */
        WidgetList kids = 0;
        Cardinal nk = 0;
        XtVaGetValues(ag_term_box_, XmNchildren, &kids, XmNnumChildren, &nk, (char*)0);
        for (Cardinal k = 0; k < nk; k++)
            if (strcmp(XtName(kids[k]), "none") == 0)
                XtDestroyWidget(kids[k]);
    }

    AgentTerm* t = new AgentTerm();
    char name[32];
    sprintf(name, "term-%d", ++ag_term_serial_);
    t->id = name;
    t->byte_limit = byte_limit > 0 ? byte_limit : 65536;
    ag_terms_.push_back(t);

    const char** argv = new const char*[nargs + 2];
    argv[0] = command;
    for (int i = 0; i < nargs; i++)
        argv[i + 1] = args[i];
    argv[nargs + 1] = 0;
    /* Nothing waits for a person to page through it. */
    static const char* const env[] = { "PAGER=cat", "GIT_PAGER=cat", "MANPAGER=cat", 0 };
    tt::PaneOptions po = term_opt_;
    po.argv = argv;
    po.cwd = cwd && *cwd ? cwd : root_.c_str();
    po.env = env;
    po.login = false;
    po.no_program = false;
    po.scrollback = 10000;
    ag_making_ = t;
    t->pane = new tt::TermPane(parent, "agentCommand", po, this);
    ag_shown_ = t;
    attach_all(t->pane->widget());
    if (XtIsRealized(parent))
        t->pane->start();
    ag_making_ = 0;
    delete [] argv;
    id->set(name);
    return true;
}

void App::terminal_output(const char* id, ta::Buf* out, bool* truncated, ta::TerminalStatus* st)
{
    AgentTerm* t = agent_term(id);
    out->set("");
    *truncated = false;
    if (!t || !t->pane)
        return;
    st->exited = t->exited;
    st->has_code = t->exited;
    st->code = t->code;
    tl::Terminal& tm = t->pane->terminal();
    if (tm.cols() <= 0 || tm.rows() <= 0)
        return;
    tl::Buffer b;
    const tl::Grid& g = tm.grid();
    tm.text(g.base(), 0, g.active_top() + tm.rows() - 1, tm.cols() - 1, b);
    const char* s = b.c_str();
    size_t n = b.size();
    while (n > 0 && (s[n - 1] == '\n' || s[n - 1] == ' '))
        n--;
    if (g.base() > 0)
        *truncated = true;
    if ((long)n > t->byte_limit) {
        size_t cut = n - (size_t)t->byte_limit;
        while (cut < n && ((unsigned char)s[cut] & 0xc0) == 0x80)
            cut++;
        s += cut;
        n -= cut;
        *truncated = true;
    }
    out->append(s, n);
    if (n)
        out->push('\n');
}

void App::terminal_wait(long token, const char* id)
{
    AgentTerm* t = agent_term(id);
    if (!t || t->exited) {
        ta::TerminalStatus st;
        st.exited = true;
        st.has_code = t != 0;
        st.code = t ? t->code : 0;
        agent_->terminal_exited(token, st);
        return;
    }
    t->waits.push_back(token);
}

void App::terminal_kill(const char* id)
{
    AgentTerm* t = agent_term(id);
    if (t && t->pane && t->pane->running())
        t->pane->hangup(200);
}

void App::terminal_release(const char* id)
{
    AgentTerm* t = agent_term(id);
    if (!t)
        return;
    if (t->pane && t->pane->running())
        t->pane->hangup(200);
    t->released = true;
    t->waits.clear();
    if (t != ag_shown_) {
        agent_term_delete(t);
        return;
    }
    if (t->pane && t->exited) {
        char m[64];
        snprintf(m, sizeof(m), "\r\n[exit %d]", t->code);
        t->pane->terminal().feed((const uint8_t*)m, strlen(m));
        TwGridDamage(t->pane->grid());
    }
}

/* From pane_exited: inside the pane's own callback, so it stays. */
void App::agent_term_ended(AgentTerm* t, int code)
{
    t->exited = true;
    t->code = code;
    ta::TerminalStatus st;
    st.exited = true;
    st.has_code = true;
    st.code = code;
    while (t->waits.size() > 0) {
        long w = t->waits[0];
        t->waits.remove_at(0);
        if (agent_)
            agent_->terminal_exited(w, st);
    }
}

} /* namespace ttrcode */
