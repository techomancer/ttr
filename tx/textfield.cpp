/*
 * tx/textfield.cpp - ttr's text fields (tx/textfield.h).
 */
#include "textfield.h"

#include <Xm/DialogS.h>
#include <Xm/Text.h>
#include <Xm/TextF.h>
#include <Xm/Xm.h>

namespace tx {

namespace {

/* A field's state: whether the next focus from the keyboard selects. */
struct Field {
    Widget w;
    Widget shell;           /* its dialog shell, or 0 */
    bool fresh;
    Time pressed, released; /* the last click on it */
    Field* next;
};

Field* g_fields = 0;
XtTranslations g_keys = 0;

Field* find(Widget w)
{
    for (Field* f = g_fields; f; f = f->next)
        if (f->w == w)
            return f;
    return 0;
}

bool is_text(Widget w)
{
    if (XmIsTextField(w))
        return true;
    if (!XmIsText(w))
        return false;
    int mode = XmMULTI_LINE_EDIT;
    XtVaGetValues(w, XmNeditMode, &mode, NULL);
    return mode == XmSINGLE_LINE_EDIT;
}

Time now(Widget w)
{
    Time t = XtLastTimestampProcessed(XtDisplay(w));
    return t ? t : CurrentTime;
}

bool selection(Widget w, XmTextPosition* left, XmTextPosition* right)
{
    Boolean has = XmIsTextField(w) ? XmTextFieldGetSelectionPosition(w, left, right)
                                   : XmTextGetSelectionPosition(w, left, right);
    return has && *left != *right;
}

/* Drops the selection and puts the cursor at p. */
void collapse(Widget w, XmTextPosition p)
{
    if (XmIsTextField(w)) {
        XmTextFieldClearSelection(w, now(w));
        XmTextFieldSetInsertionPosition(w, p);
    } else {
        XmTextClearSelection(w, now(w));
        XmTextSetInsertionPosition(w, p);
    }
}

/* tx-left(), tx-right(), tx-end(): with text selected, to its start or
 * end; else Motif's own action. */
void move_action(Widget w, XEvent* ev, String* params, Cardinal* n, int which)
{
    XmTextPosition l, r;
    if (selection(w, &l, &r)) {
        if (which == 2)
            r = XmIsTextField(w) ? XmTextFieldGetLastPosition(w) : XmTextGetLastPosition(w);
        collapse(w, which == 0 ? l : r);
        return;
    }
    static const char* const k_motif[] = { "backward-character", "forward-character",
                                           "end-of-line" };
    XtCallActionProc(w, (String)k_motif[which], ev, params, *n);
}

void left_action(Widget w, XEvent* ev, String* params, Cardinal* n)
{
    move_action(w, ev, params, n, 0);
}

void right_action(Widget w, XEvent* ev, String* params, Cardinal* n)
{
    move_action(w, ev, params, n, 1);
}

void end_action(Widget w, XEvent* ev, String* params, Cardinal* n)
{
    move_action(w, ev, params, n, 2);
}

XtActionsRec k_actions[] = {
    { (String) "tx-left", left_action },
    { (String) "tx-right", right_action },
    { (String) "tx-end", end_action },
};

/* A press on the field: the focus it brings (a FocusIn, after the press
 * put the cursor) must not select. */
void press_handler(Widget, XtPointer client, XEvent* ev, Boolean*)
{
    Field* f = (Field*)client;
    if (ev->type == ButtonPress)
        f->pressed = ev->xbutton.time;
    else
        f->released = ev->xbutton.time;
}

void focus_cb(Widget w, XtPointer client, XtPointer)
{
    Field* f = (Field*)client;
    /* The focus follows a click on the field when the last event with a
     * time (FocusIn has none) was that click. */
    Time t = XtLastTimestampProcessed(XtDisplay(w));
    bool clicked = t && (t == f->pressed || t == f->released);
    /* A selection the program made (ttrv's Rename: the name without its
     * extension) stays as it is. */
    XmTextPosition l, r;
    if (f->fresh && !clicked && !selection(w, &l, &r))
        select_all(w);
    f->fresh = false;
}

/* Leaving by Tab or a click elsewhere: coming back selects again. The
 * window losing the focus (FocusOut) keeps the cursor. */
void losing_cb(Widget, XtPointer client, XtPointer call)
{
    Field* f = (Field*)client;
    XmAnyCallbackStruct* cb = (XmAnyCallbackStruct*)call;
    if (!cb || !cb->event || cb->event->type != FocusOut)
        f->fresh = true;
}

/* The program set the text: the next focus selects it. */
void changed_cb(Widget, XtPointer client, XtPointer call)
{
    Field* f = (Field*)client;
    XmAnyCallbackStruct* cb = (XmAnyCallbackStruct*)call;
    if (!cb || !cb->event)
        f->fresh = true;
}

/* The dialog closed: opening it again selects. */
void unmap_handler(Widget, XtPointer client, XEvent* ev, Boolean*)
{
    if (ev->type == UnmapNotify)
        ((Field*)client)->fresh = true;
}

void destroy_cb(Widget w, XtPointer client, XtPointer)
{
    Field* f = (Field*)client;
    if (f->shell)
        XtRemoveEventHandler(f->shell, StructureNotifyMask, False, unmap_handler, f);
    for (Field** p = &g_fields; *p; p = &(*p)->next)
        if (*p == f) {
            *p = f->next;
            break;
        }
    (void)w;
    delete f;
}

} /* namespace */

void edit_field(Widget w)
{
    if (!w || !is_text(w) || find(w))
        return;
    if (!g_keys) {
        XtAppAddActions(XtWidgetToApplicationContext(w), k_actions,
                        sizeof k_actions / sizeof k_actions[0]);
        g_keys = XtParseTranslationTable("~s ~c ~m ~a <Key>osfLeft: tx-left()\n"
                                         "~s ~c ~m ~a <Key>osfRight: tx-right()\n"
                                         "~s ~c ~m ~a <Key>osfEndLine: tx-end()");
    }
    XtOverrideTranslations(w, g_keys);
    Field* f = new Field;
    f->w = w;
    f->shell = 0;
    f->fresh = true;
    f->pressed = f->released = 0;
    f->next = g_fields;
    g_fields = f;
    for (Widget p = XtParent(w); p; p = XtParent(p))
        if (XtIsShell(p)) {
            if (XmIsDialogShell(p)) {
                f->shell = p;
                XtAddEventHandler(p, StructureNotifyMask, False, unmap_handler, f);
            }
            break;
        }
    XtInsertEventHandler(w, ButtonPressMask | ButtonReleaseMask, False, press_handler, f, XtListHead);
    XtAddCallback(w, XmNfocusCallback, focus_cb, f);
    XtAddCallback(w, XmNlosingFocusCallback, losing_cb, f);
    XtAddCallback(w, XmNvalueChangedCallback, changed_cb, f);
    XtAddCallback(w, XmNdestroyCallback, destroy_cb, f);
}

void edit_fields(Widget w)
{
    if (!w)
        return;
    if (is_text(w)) {
        edit_field(w);
        return;
    }
    if (!XtIsComposite(w))
        return;
    WidgetList kids = 0;
    Cardinal n = 0;
    XtVaGetValues(w, XmNchildren, &kids, XmNnumChildren, &n, NULL);
    for (Cardinal i = 0; i < n; i++)
        edit_fields(kids[i]);
}

void select_all(Widget w)
{
    if (XmIsTextField(w)) {
        XmTextPosition end = XmTextFieldGetLastPosition(w);
        if (end > 0)
            XmTextFieldSetSelection(w, 0, end, now(w));
    } else if (XmIsText(w)) {
        XmTextPosition end = XmTextGetLastPosition(w);
        if (end > 0)
            XmTextSetSelection(w, 0, end, now(w));
    }
    Field* f = find(w);
    if (f)
        f->fresh = false;
}

} /* namespace tx */
