/*
 * ttrp's commands: what the keys, the menus and the toolbox ask for
 * (app.cpp has the tables; app_effects.cpp the Effects menu's).
 */
#ifndef TTRP_COMMANDS_H
#define TTRP_COMMANDS_H

#include "canvas.h"
#include "paint.h"
#include "tools.h"
#include "ui.h"

namespace ttrp {

enum Command {
    C_NONE,
    C_NEW, C_OPEN, C_SAVE, C_SAVE_AS, C_CLOSE, C_QUIT,
    C_UNDO, C_REDO, C_CLEAR,
    C_BRUSH_BIGGER, C_BRUSH_SMALLER, C_BRUSH_ROUND, C_BRUSH_SQUARE, C_BRUSH_DITHER,
    C_BRUSH_DOT, C_BRUSH_RESTORE, C_FLIP_X, C_FLIP_Y, C_TURN, C_ROTATE, C_HALVE, C_DOUBLE,
    C_OUTLINE,
    C_SCRATCH, C_TO_SCRATCH, C_NEXT_PIC, C_TO_RGB, C_TO_INDEXED,
    C_ZOOM_IN, C_ZOOM_OUT, C_ZOOM_1, C_FIT, C_MAG, C_MAG_CENTRE, C_MAG_IN, C_MAG_OUT,
    C_GRID_SNAP, C_GRID_SHOW, C_FULLSCREEN, C_UI,
    C_LAYER_NEW, C_LAYER_DUP, C_LAYER_DEL, C_LAYER_MERGE, C_LAYER_FLATTEN, C_LAYER_UP,
    C_LAYER_DOWN, C_LAYER_RAISE, C_LAYER_LOWER, C_LAYER_FROM_SEL, C_LAYER_RENAME, C_LAYER_HIDE,
    C_LAYER_TO_PIC, C_LAYERS,
    C_SYM, C_SYM_NEXT, C_PIXEL_PERFECT,
    C_FG_PREV, C_FG_NEXT, C_BG_PREV, C_BG_NEXT, C_PICK, C_ESC, C_ENTER, C_CYCLE, C_PALETTE,
    C_TEXT,
    C_SEL_ALL, C_SEL_NONE, C_SEL_INVERT, C_SEL_GROW, C_SEL_SHRINK, C_SEL_BORDER, C_SEL_LAYER,
    C_CUT, C_COPY, C_PASTE, C_PASTE_NEW,
    C_BRUSH_SCALE, C_BRUSH_TRIM, C_BRUSH_REMAP, C_BRUSH_LOAD, C_BRUSH_SAVE,
    C_PAN_LEFT, C_PAN_RIGHT, C_PAN_UP, C_PAN_DOWN, C_CELL_PREV, C_CELL_NEXT,
    C_SPRITE, C_SPRITE_GRID, C_DIM, C_CELL_LEFT, C_CELL_RIGHT, C_CELL_UP, C_CELL_DOWN,
    C_SHEET, C_PREVIEW, C_CELLS_IMPORT, C_CELLS_EXPORT,
    C_FX_REPEAT, C_FX_COMMAND, C_FX_EDIT, C_FX_RELOAD, C_FX_NONE,
    C_TOOLBOX_LEFT,
    C_SCHEME,                       /* + the scheme (ui.h) */
    C_SCHEME_END = C_SCHEME + SCHEME_COUNT - 1,
    C_MODE,                         /* + DrawMode */
    C_SYM_KIND = C_MODE + DM_COUNT, /* + 0 off, 1 left-right, 2 top-bottom, 3 both, 4.. point */
    C_ARRANGE = C_SYM_KIND + 8,     /* + Arrange */
    C_ONION = C_ARRANGE + ARR_COUNT, /* + cells each way, 0 to 3 */
    C_TOOL = C_ONION + 4,           /* + ToolId */
    C_FX = C_TOOL + T_COUNT,        /* + built-in effect (effect.h's order) */
    C_FX_EXT = C_FX + 64,           /* + external effect */
    C_COUNT = C_FX_EXT + 64
};

} /* namespace ttrp */

#endif
