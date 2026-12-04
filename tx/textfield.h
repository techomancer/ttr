/*
 * tx/textfield.h - text fields that work the same in every ttr program,
 * and like Windows' (tx/DESIGN.md "Text fields"):
 *
 * - a field that gets the focus from the keyboard (Tab, a dialog opening)
 *   has its text selected, so typing replaces it, unless the program
 *   selected part of it; a click puts the cursor where it lands instead;
 * - with the text selected, End and Right put the cursor at its end and
 *   Left at its start, and drop the selection (stock Motif keeps it when
 *   the cursor does not move, so typing would still replace the text);
 * - Home and End go to the start and the end (Motif's own bindings).
 *
 * The focus coming back to a window leaves the cursor where it was.
 */
#ifndef TX_TEXTFIELD_H
#define TX_TEXTFIELD_H

#include <X11/Intrinsic.h>

namespace tx {

/* One XmTextField, or single-line XmText. Calling it again is harmless. */
void edit_field(Widget w);

/* edit_field on every text field in w and under it (a dialog, a form):
 * for Motif's own dialogs (prompt, selection, file selection). */
void edit_fields(Widget w);

/* Select all of the field's text now (it has the focus). */
void select_all(Widget w);

} /* namespace tx */

#endif
