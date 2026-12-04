/* The toolbox's icons, 15 x 11 (uiicons.cpp). */
#ifndef TTRP_UIICONS_H
#define TTRP_UIICONS_H

namespace ttrp {

enum UiIcon {
    UI_ICON_DOTS,
    UI_ICON_FREE,
    UI_ICON_LINE,
    UI_ICON_CURVE,
    UI_ICON_FILL,
    UI_ICON_AIR,
    UI_ICON_RECT,
    UI_ICON_FRECT,
    UI_ICON_CIRCLE,
    UI_ICON_FCIRCLE,
    UI_ICON_ELLIPSE,
    UI_ICON_FELLIPSE,
    UI_ICON_POLY,
    UI_ICON_FPOLY,
    UI_ICON_BRUSH,
    UI_ICON_PICK,
    UI_ICON_SEL,
    UI_ICON_SELELL,
    UI_ICON_LASSO,
    UI_ICON_WAND,
    UI_ICON_TEXT,
    UI_ICON_PASTE,
    UI_ICON_MAG,
    UI_ICON_SYM,
    UI_ICON_GRID,
    UI_ICON_CLEAR,
    UI_ICON_UNDO,
    UI_ICON_REDO,
    UI_ICON_COUNT
};

enum {
    k_ui_icon_w = 15,
    k_ui_icon_h = 11
};

extern const char* const k_ui_icons[UI_ICON_COUNT][11];

} /* namespace ttrp */

#endif
