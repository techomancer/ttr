/*
 * src/ttrm/opendlg.h - the Compare dialog that `ttrm` alone opens
 * (DESIGN section 7): two paths, or three and an output for a merge, with
 * Browse buttons, and the comparisons made before.
 */
#ifndef TTRM_OPENDLG_H
#define TTRM_OPENDLG_H

#include <Xm/Xm.h>

namespace ttrm {

enum { CP_LEFT, CP_RIGHT, CP_BASE, CP_OUTPUT, CP_COUNT };
enum { CP_PATH_MAX = 4096 };

/* Shows the dialog in a shell of its own on dpy, with the program's icon
 * (an SVG), and waits. 'given' fills the Left field (a path from the
 * command line or a drop); may be null.
 * On Compare, path[] holds what was typed (Base and Output may be empty)
 * and it returns true; false if the dialog was cancelled or closed. */
bool compare_dialog(Display* dpy, const char* icon_svg, const char* given,
                    char path[CP_COUNT][CP_PATH_MAX]);

/* Puts a comparison first in the list of recent ones,
 * $XDG_CONFIG_HOME/ttrm/recent (base and output may be null or empty). */
void add_recent(const char* left, const char* right, const char* base, const char* output);

} /* namespace ttrm */

#endif
