/*
 * The desktop's wallpaper: an image made the root window's background
 * (ttrv/DESIGN.md section 3.3), as xsetroot and ACDSee's Ctrl+Alt+W
 * did. The pixmap is drawn on a connection of its own that is kept
 * when it closes (RetainPermanent), so the picture stays after ttrv
 * exits, and is named on the root by _XROOTPMAP_ID and ESETROOT_PMAP_ID
 * (Esetroot's convention), so the next program that sets one frees it,
 * and terminals with "transparent" backgrounds find it.
 *
 * The X server forgets it when it stops: `ttrv -wallpaper` sets the
 * saved one again, for a session's start.
 */
#ifndef TTRV_WALLPAPER_H
#define TTRV_WALLPAPER_H

#include <X11/Xlib.h>

#include <stddef.h>

namespace ttrv {

enum WallMode {
    WALL_FILL,      /* the screen covered, proportions kept, the edges cut */
    WALL_TILE       /* at its size (no larger than the screen), repeated */
};

/* "fill" / "tile", and back; unknown names are fill. */
const char* wall_mode_name(int mode);
int wall_mode_of(const char* name);

/* Decode the file (any tf path) and make it the default screen's root
 * background. upright: by its EXIF orientation. False, with why in
 * err, if it could not be read or decoded. */
bool set_wallpaper(Display* dpy, const char* path, int mode, bool upright, char* err,
                   size_t errlen);

/* The server's own background again; the old pixmap is freed. */
void clear_wallpaper(Display* dpy);

} /* namespace ttrv */

#endif
