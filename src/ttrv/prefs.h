/*
 * What Tools > Settings sets (ttrv/DESIGN.md section 7), with the X
 * resource names the settings file uses for each (TTRv*name).
 */
#ifndef TTRV_PREFS_H
#define TTRV_PREFS_H

#include "core/str.h"

namespace ttrv {

struct Prefs {
    ttr::Str start_folder;  /* startFolder: "" the current folder, "last", or a folder */
    bool thumbnails;        /* viewMode: thumbnails, else details */
    int thumb_size;         /* thumbnailSize */
    int sort_key;           /* sortKey (SortKey) */
    bool sort_reverse;      /* sortReverse */
    bool show_hidden;       /* showHidden */
    ttr::Str list_font;     /* listFont: an XLFD, "" helvetica 12 */
    bool toolbar;           /* toolbar */
    bool start_maximized;   /* startMaximized: else windowSize, the size it last had */
    bool watch_folder;      /* watchFolder: list the folder again when it changes */
    unsigned long viewer_bg; /* viewerBackground, 0xRRGGBB */
    bool enlarge;           /* enlargeSmall: fit enlarges small images */
    bool fill;              /* fillWindow: fitting fills the window (Z, X) */
    bool show_name;         /* showName: a new image's name for a moment */
    int slide_seconds;      /* slideShowSeconds: Pause's step */
    bool status_bar;        /* statusBar: View > Status Bar, B in the viewer */
    /* The wallpaper ttrv set last (wallpaper, wallpaperMode: fill, tile)
     * and the one before (previousWallpaper...), for Alt+W and
     * ttrv -wallpaper; not in the dialog. */
    ttr::Str wall_path, wall_mode, prev_wall_path, prev_wall_mode;
    bool auto_rotate;       /* autoRotate: EXIF orientation */
    ttr::Str renderer;      /* renderer: auto, gl, soft (next start) */
    int cache_mb;           /* cacheMegabytes: 0 automatic */
    int texture_mb;         /* textureMegabytes: 0 automatic (next start) */
    ttr::Str ui_scale;      /* uiScale: "" ttr's (next start) */
    ttr::Str ui_theme;      /* uiTheme: "" ttr's */

    Prefs()
        : start_folder(""), thumbnails(false), thumb_size(128), sort_key(0),
          sort_reverse(false), show_hidden(false), list_font(""), toolbar(true),
          start_maximized(true), watch_folder(true),
          viewer_bg(0x000000), enlarge(false), fill(false), show_name(true),
          slide_seconds(5), status_bar(true), wall_path(""), wall_mode("fill"),
          prev_wall_path(""), prev_wall_mode("fill"), auto_rotate(true), renderer("auto"),
          cache_mb(0), texture_mb(0), ui_scale(""), ui_theme("")
    {
    }
};

/* "#rrggbb" (or "rrggbb") as 0xRRGGBB; false if it is not one. */
inline bool parse_rgb(const char* s, unsigned long* out)
{
    if (!s)
        return false;
    if (*s == '#')
        s++;
    unsigned long v = 0;
    int n = 0;
    for (; *s; s++, n++) {
        int d;
        if (*s >= '0' && *s <= '9')
            d = *s - '0';
        else if (*s >= 'a' && *s <= 'f')
            d = *s - 'a' + 10;
        else if (*s >= 'A' && *s <= 'F')
            d = *s - 'A' + 10;
        else
            return false;
        v = (v << 4) | (unsigned long)d;
    }
    if (n != 6)
        return false;
    *out = v;
    return true;
}

} /* namespace ttrv */

#endif
