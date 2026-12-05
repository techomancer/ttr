/* ttrp's window (app.h). */
#include "app.h"
#include "commands.h"
#include "../../tx/textfield.h"
#include "ttrpfile.h"
#include "uiicons.h"

#include "../../ti/ti.h"
#include "../../tx/window.h"

#include <ctype.h>
#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <X11/IntrinsicP.h>
#include <X11/Xatom.h>
#include <X11/keysym.h>
#include <Xm/FileSB.h>
#include <Xm/Form.h>
#include <Xm/Label.h>
#include <Xm/MessageB.h>
#include <Xm/MwmUtil.h>
#include <Xm/Protocols.h>
#include <Xm/PushB.h>
#include <Xm/RowColumn.h>
#include <Xm/SelectioB.h>
#include <Xm/TextF.h>
#include <Xm/ToggleB.h>

namespace ttrp {

namespace {

/* What the prompt asks for. */
enum PromptKind {
    PK_NONE,
    PK_ROTATE,
    PK_SCALE,
    PK_GROW,
    PK_SHRINK,
    PK_BORDER,
    PK_RENAME,
    PK_COMMAND
};

/* After a question about unsaved changes, or a save. */
enum Pending {
    P_NONE,
    P_QUIT,
    P_CLOSE
};

/* Keys by position (the keysym of the key without Shift) and the
 * modifiers that must be down. */
enum {
    M_SHIFT = 1,
    M_CTRL = 2,
    M_ALT = 4,
    M_ANY = 8           /* Shift does not matter */
};

struct KeyBinding {
    KeySym ks;
    int mods;
    int cmd;
};

const KeyBinding k_keys[] = {
    /* The left hand (section 2). */
    { XK_grave, 0, C_UI }, { XK_F10, 0, C_UI },
    { XK_Escape, M_ANY, C_ESC },
    { XK_Tab, 0, C_SCRATCH }, { XK_j, 0, C_SCRATCH },
    { XK_Tab, M_SHIFT, C_CYCLE }, { XK_ISO_Left_Tab, M_ANY, C_CYCLE },
    { XK_Tab, M_CTRL, C_NEXT_PIC },
    { XK_1, 0, C_FG_PREV }, { XK_2, 0, C_FG_NEXT },
    { XK_1, M_SHIFT, C_BG_PREV }, { XK_2, M_SHIFT, C_BG_NEXT },
    { XK_bracketleft, 0, C_FG_PREV }, { XK_bracketright, 0, C_FG_NEXT },
    { XK_bracketleft, M_SHIFT, C_BG_PREV }, { XK_bracketright, M_SHIFT, C_BG_NEXT },
    { XK_3, 0, C_PICK }, { XK_comma, 0, C_PICK },
    { XK_3, M_SHIFT, C_BRUSH_DOT }, { XK_period, 0, C_BRUSH_DOT },
    { XK_4, 0, C_MAG }, { XK_m, 0, C_MAG },
    { XK_4, M_SHIFT, C_MAG_CENTRE }, { XK_n, 0, C_MAG_CENTRE },
    { XK_5, 0, C_MAG_IN }, { XK_5, M_SHIFT, C_MAG_OUT },
    { XK_period, M_SHIFT, C_MAG_IN }, { XK_comma, M_SHIFT, C_MAG_OUT },
    { XK_q, 0, C_TOOL + T_CURVE },
    { XK_w, 0, C_TOOL + T_POLY }, { XK_w, M_SHIFT, C_TOOL + T_FPOLY },
    { XK_e, 0, C_TOOL + T_ELLIPSE }, { XK_e, M_SHIFT, C_TOOL + T_FELLIPSE },
    { XK_r, 0, C_TOOL + T_RECT }, { XK_r, M_SHIFT, C_TOOL + T_FRECT },
    { XK_t, 0, C_TEXT },
    { XK_a, 0, C_TOOL + T_AIRBRUSH },
    { XK_s, 0, C_TOOL + T_DOTS }, { XK_s, M_SHIFT, C_TOOL + T_SEL_RECT },
    { XK_d, 0, C_TOOL + T_FREEHAND }, { XK_d, M_SHIFT, C_TOOL + T_LASSO },
    { XK_f, 0, C_TOOL + T_FILL }, { XK_f, M_SHIFT, C_TOOL + T_WAND },
    { XK_g, 0, C_GRID_SNAP }, { XK_g, M_SHIFT, C_GRID_SHOW },
    { XK_z, 0, C_TURN }, { XK_z, M_SHIFT, C_ROTATE },
    { XK_x, 0, C_FLIP_X }, { XK_x, M_SHIFT, C_FLIP_Y }, { XK_y, 0, C_FLIP_Y },
    { XK_c, 0, C_TOOL + T_CIRCLE }, { XK_c, M_SHIFT, C_TOOL + T_FCIRCLE },
    { XK_v, 0, C_TOOL + T_LINE },
    { XK_b, 0, C_TOOL + T_CUT }, { XK_b, M_SHIFT, C_BRUSH_RESTORE },
    { XK_z, M_CTRL, C_UNDO }, { XK_z, M_CTRL | M_SHIFT, C_REDO },
    { XK_u, 0, C_UNDO }, { XK_u, M_SHIFT, C_REDO },
    { XK_F1, 0, C_MODE + DM_MATTE }, { XK_F2, 0, C_MODE + DM_COLOR },
    { XK_F3, 0, C_MODE + DM_REPLACE }, { XK_F4, 0, C_MODE + DM_SMEAR },
    { XK_Return, M_ALT, C_FULLSCREEN }, { XK_KP_Enter, M_ALT, C_FULLSCREEN },
    /* The right hand and the conventions. */
    { XK_F5, 0, C_MODE + DM_SHADE }, { XK_F6, 0, C_MODE + DM_BLEND },
    { XK_F7, 0, C_MODE + DM_CYCLE }, { XK_F8, 0, C_MODE + DM_SMOOTH },
    { XK_equal, M_ANY, C_BRUSH_BIGGER }, { XK_KP_Add, M_ANY, C_BRUSH_BIGGER },
    { XK_minus, 0, C_BRUSH_SMALLER }, { XK_KP_Subtract, M_ANY, C_BRUSH_SMALLER },
    { XK_h, 0, C_HALVE }, { XK_h, M_SHIFT, C_DOUBLE },
    { XK_o, 0, C_OUTLINE },
    { XK_slash, 0, C_SYM }, { XK_slash, M_SHIFT, C_SYM_NEXT },
    { XK_p, 0, C_PALETTE },
    { XK_k, 0, C_CLEAR },
    { XK_Left, 0, C_PAN_LEFT }, { XK_Right, 0, C_PAN_RIGHT },
    { XK_Up, 0, C_PAN_UP }, { XK_Down, 0, C_PAN_DOWN },
    { XK_Prior, 0, C_CELL_PREV }, { XK_Next, 0, C_CELL_NEXT },
    { XK_t, M_CTRL, C_SPRITE },
    { XK_Left, M_CTRL, C_CELL_LEFT }, { XK_Right, M_CTRL, C_CELL_RIGHT },
    { XK_Up, M_CTRL, C_CELL_UP }, { XK_Down, M_CTRL, C_CELL_DOWN },
    { XK_Insert, 0, C_LAYER_NEW }, { XK_Delete, 0, C_LAYER_DEL },
    { XK_Up, M_ALT, C_LAYER_UP }, { XK_Down, M_ALT, C_LAYER_DOWN },
    { XK_Up, M_ALT | M_SHIFT, C_LAYER_RAISE }, { XK_Down, M_ALT | M_SHIFT, C_LAYER_LOWER },
    { XK_l, 0, C_LAYERS },
    { XK_Home, 0, C_FIT },
    { XK_Return, 0, C_ENTER }, { XK_KP_Enter, 0, C_ENTER },
    { XK_n, M_CTRL, C_NEW }, { XK_o, M_CTRL, C_OPEN }, { XK_s, M_CTRL, C_SAVE },
    { XK_s, M_CTRL | M_SHIFT, C_SAVE_AS }, { XK_w, M_CTRL, C_CLOSE }, { XK_q, M_CTRL, C_QUIT },
    { XK_y, M_CTRL, C_REDO },
    { XK_a, M_CTRL, C_SEL_ALL }, { XK_a, M_CTRL | M_SHIFT, C_SEL_NONE },
    { XK_i, M_CTRL, C_SEL_INVERT },
    { XK_x, M_CTRL, C_CUT }, { XK_c, M_CTRL, C_COPY }, { XK_v, M_CTRL, C_PASTE },
    { XK_v, M_CTRL | M_SHIFT, C_PASTE_NEW },
    { XK_f, M_CTRL, C_FX_REPEAT }
};
const int k_nkeys = (int)(sizeof(k_keys) / sizeof(k_keys[0]));

const MenuItem k_project[] = {
    { MI_PUSH, "New...", 'N', "Ctrl+N", C_NEW },
    { MI_PUSH, "Open...", 'O', "Ctrl+O", C_OPEN },
    { MI_SEP, 0, 0, 0, 0 },
    { MI_PUSH, "Save", 'S', "Ctrl+S", C_SAVE },
    { MI_PUSH, "Save As...", 'A', "Ctrl+Shift+S", C_SAVE_AS },
    { MI_SEP, 0, 0, 0, 0 },
    { MI_PUSH, "Close", 'C', "Ctrl+W", C_CLOSE },
    { MI_PUSH, "Quit", 'Q', "Ctrl+Q", C_QUIT },
    { MI_END, 0, 0, 0, 0 }
};

const MenuItem k_edit[] = {
    { MI_PUSH, "Undo", 'U', "Ctrl+Z", C_UNDO },
    { MI_PUSH, "Redo", 'R', "Ctrl+Shift+Z", C_REDO },
    { MI_SEP, 0, 0, 0, 0 },
    { MI_PUSH, "Cut", 't', "Ctrl+X", C_CUT },
    { MI_PUSH, "Copy", 'C', "Ctrl+C", C_COPY },
    { MI_PUSH, "Paste as Brush", 'P', "Ctrl+V", C_PASTE },
    { MI_PUSH, "Paste as New Picture", 'N', "Ctrl+Shift+V", C_PASTE_NEW },
    { MI_SEP, 0, 0, 0, 0 },
    { MI_PUSH, "Clear to BG", 'B', "K", C_CLEAR },
    { MI_END, 0, 0, 0, 0 }
};

const MenuItem k_select[] = {
    { MI_RADIO, "Rectangle", 'R', "Shift+S", C_TOOL + T_SEL_RECT },
    { MI_RADIO, "Ellipse", 'E', 0, C_TOOL + T_SEL_ELLIPSE },
    { MI_RADIO, "Lasso", 'L', "Shift+D", C_TOOL + T_LASSO },
    { MI_RADIO, "Magic Wand", 'W', "Shift+F", C_TOOL + T_WAND },
    { MI_SEP, 0, 0, 0, 0 },
    { MI_PUSH, "All", 'A', "Ctrl+A", C_SEL_ALL },
    { MI_PUSH, "None", 'N', "Ctrl+Shift+A", C_SEL_NONE },
    { MI_PUSH, "Invert", 'I', "Ctrl+I", C_SEL_INVERT },
    { MI_PUSH, "From Layer", 'F', 0, C_SEL_LAYER },
    { MI_SEP, 0, 0, 0, 0 },
    { MI_PUSH, "Grow...", 'G', 0, C_SEL_GROW },
    { MI_PUSH, "Shrink...", 'S', 0, C_SEL_SHRINK },
    { MI_PUSH, "Border...", 'B', 0, C_SEL_BORDER },
    { MI_END, 0, 0, 0, 0 }
};

const MenuItem k_brush[] = {
    { MI_PUSH, "Cut", 'C', "B", C_TOOL + T_CUT },
    { MI_PUSH, "Text...", 'x', "T", C_TEXT },
    { MI_PUSH, "Built-in Brush", 'B', "Shift+B", C_BRUSH_RESTORE },
    { MI_PUSH, "1-Pixel Brush", '1', "Shift+3", C_BRUSH_DOT },
    { MI_SEP, 0, 0, 0, 0 },
    { MI_PUSH, "Round", 'R', 0, C_BRUSH_ROUND },
    { MI_PUSH, "Square", 'S', 0, C_BRUSH_SQUARE },
    { MI_PUSH, "Dither", 'D', 0, C_BRUSH_DITHER },
    { MI_PUSH, "Larger", 'L', "+", C_BRUSH_BIGGER },
    { MI_PUSH, "Smaller", 'm', "-", C_BRUSH_SMALLER },
    { MI_SEP, 0, 0, 0, 0 },
    { MI_PUSH, "Flip Left-Right", 'F', "X", C_FLIP_X },
    { MI_PUSH, "Flip Top-Bottom", 'T', "Shift+X", C_FLIP_Y },
    { MI_PUSH, "Turn 90 Degrees", '9', "Z", C_TURN },
    { MI_PUSH, "Rotate...", 'o', "Shift+Z", C_ROTATE },
    { MI_PUSH, "Half Size", 'H', "H", C_HALVE },
    { MI_PUSH, "Double Size", 'u', "Shift+H", C_DOUBLE },
    { MI_PUSH, "Scale...", 'a', 0, C_BRUSH_SCALE },
    { MI_PUSH, "Outline", 'O', "O", C_OUTLINE },
    { MI_PUSH, "Trim Outline", 'i', 0, C_BRUSH_TRIM },
    { MI_PUSH, "Remap to Palette", 'e', 0, C_BRUSH_REMAP },
    { MI_SEP, 0, 0, 0, 0 },
    { MI_PUSH, "Load Brush...", 'L', 0, C_BRUSH_LOAD },
    { MI_PUSH, "Save Brush...", 'v', 0, C_BRUSH_SAVE },
    { MI_END, 0, 0, 0, 0 }
};

const MenuItem k_mode[] = {
    { MI_RADIO, "Matte", 'M', "F1", C_MODE + DM_MATTE },
    { MI_RADIO, "Color", 'C', "F2", C_MODE + DM_COLOR },
    { MI_RADIO, "Replace", 'R', "F3", C_MODE + DM_REPLACE },
    { MI_RADIO, "Smear", 'S', "F4", C_MODE + DM_SMEAR },
    { MI_RADIO, "Shade", 'h', "F5", C_MODE + DM_SHADE },
    { MI_RADIO, "Blend", 'B', "F6", C_MODE + DM_BLEND },
    { MI_RADIO, "Cycle", 'y', "F7", C_MODE + DM_CYCLE },
    { MI_RADIO, "Smooth", 'o', "F8", C_MODE + DM_SMOOTH },
    { MI_END, 0, 0, 0, 0 }
};

const MenuItem k_picture[] = {
    { MI_TOGGLE, "Scratch Page", 'S', "Tab", C_SCRATCH },
    { MI_PUSH, "Copy to Scratch Page", 'C', 0, C_TO_SCRATCH },
    { MI_PUSH, "Next Picture", 'N', "Ctrl+Tab", C_NEXT_PIC },
    { MI_SEP, 0, 0, 0, 0 },
    { MI_PUSH, "Palette...", 'e', "P", C_PALETTE },
    { MI_TOGGLE, "Colour Cycling", 'y', "Shift+Tab", C_CYCLE },
    { MI_PUSH, "To RGB", 'R', 0, C_TO_RGB },
    { MI_PUSH, "To Indexed...", 'd', 0, C_TO_INDEXED },
    { MI_SEP, 0, 0, 0, 0 },
    { MI_PUSH, "Zoom In", 'I', "Wheel", C_ZOOM_IN },
    { MI_PUSH, "Zoom Out", 'O', 0, C_ZOOM_OUT },
    { MI_PUSH, "Actual Size", 'A', 0, C_ZOOM_1 },
    { MI_PUSH, "Fit", 'F', "Home", C_FIT },
    { MI_TOGGLE, "Magnifier", 'M', "4", C_MAG },
    { MI_PUSH, "Magnifier on Pointer", 'P', "Shift+4", C_MAG_CENTRE },
    { MI_SEP, 0, 0, 0, 0 },
    { MI_TOGGLE, "Snap to Grid", 'G', "G", C_GRID_SNAP },
    { MI_TOGGLE, "Grid Lines", 'L', "Shift+G", C_GRID_SHOW },
    { MI_SEP, 0, 0, 0, 0 },
    { MI_TOGGLE, "Full Screen", 'u', "Alt+Enter", C_FULLSCREEN },
    { MI_TOGGLE, "Menus and Tools", 'T', "`", C_UI },
    { MI_END, 0, 0, 0, 0 }
};

const MenuItem k_layer[] = {
    { MI_TOGGLE, "Layers Pane", 'L', "L", C_LAYERS },
    { MI_SEP, 0, 0, 0, 0 },
    { MI_PUSH, "New", 'N', "Ins", C_LAYER_NEW },
    { MI_PUSH, "New from Selection", 'S', 0, C_LAYER_FROM_SEL },
    { MI_PUSH, "Duplicate", 'D', 0, C_LAYER_DUP },
    { MI_PUSH, "Delete", 'e', "Del", C_LAYER_DEL },
    { MI_PUSH, "Rename...", 'R', 0, C_LAYER_RENAME },
    { MI_TOGGLE, "Hidden", 'H', 0, C_LAYER_HIDE },
    { MI_SEP, 0, 0, 0, 0 },
    { MI_PUSH, "Merge Down", 'M', 0, C_LAYER_MERGE },
    { MI_PUSH, "Flatten", 'F', 0, C_LAYER_FLATTEN },
    { MI_PUSH, "To New Picture", 'T', 0, C_LAYER_TO_PIC },
    { MI_SEP, 0, 0, 0, 0 },
    { MI_PUSH, "Move Up", 'U', "Alt+Shift+Up", C_LAYER_RAISE },
    { MI_PUSH, "Move Down", 'w', "Alt+Shift+Down", C_LAYER_LOWER },
    { MI_PUSH, "Layer Above", 'A', "Alt+Up", C_LAYER_UP },
    { MI_PUSH, "Layer Below", 'B', "Alt+Down", C_LAYER_DOWN },
    { MI_END, 0, 0, 0, 0 }
};

const MenuItem k_sprite[] = {
    { MI_TOGGLE, "Sprite View", 'V', "Ctrl+T", C_SPRITE },
    { MI_PUSH, "Grid...", 'G', 0, C_SPRITE_GRID },
    { MI_SEP, 0, 0, 0, 0 },
    { MI_RADIO, "Neighbours: the Sheet", 'S', 0, C_ARRANGE + ARR_SHEET },
    { MI_RADIO, "Neighbours: Itself (Tiles)", 'T', 0, C_ARRANGE + ARR_SELF },
    { MI_RADIO, "Neighbours: Chosen", 'C', 0, C_ARRANGE + ARR_CHOSEN },
    { MI_TOGGLE, "Dim Neighbours", 'D', 0, C_DIM },
    { MI_SUB, "Onion Skin", 'O', 0, 0 },
    { MI_RADIO, "Off", 'O', 0, C_ONION + 0 },
    { MI_RADIO, "1 Cell Each Way", '1', 0, C_ONION + 1 },
    { MI_RADIO, "2 Cells Each Way", '2', 0, C_ONION + 2 },
    { MI_RADIO, "3 Cells Each Way", '3', 0, C_ONION + 3 },
    { MI_END, 0, 0, 0, 0 },
    { MI_SEP, 0, 0, 0, 0 },
    { MI_PUSH, "Previous Cell", 'P', "PgUp", C_CELL_PREV },
    { MI_PUSH, "Next Cell", 'N', "PgDn", C_CELL_NEXT },
    { MI_SEP, 0, 0, 0, 0 },
    { MI_TOGGLE, "Sheet Pane", 'h', 0, C_SHEET },
    { MI_TOGGLE, "Preview Pane", 'r', 0, C_PREVIEW },
    { MI_SEP, 0, 0, 0, 0 },
    { MI_PUSH, "Import Cells...", 'I', 0, C_CELLS_IMPORT },
    { MI_PUSH, "Export Cells...", 'E', 0, C_CELLS_EXPORT },
    { MI_END, 0, 0, 0, 0 }
};

const MenuItem k_prefs[] = {
    { MI_TOGGLE, "Symmetry", 'S', "/", C_SYM },
    { MI_SUB, "Symmetry Kind", 'K', 0, 0 },
    { MI_RADIO, "Off", 'O', 0, C_SYM_KIND + 0 },
    { MI_RADIO, "Mirror Left-Right", 'L', 0, C_SYM_KIND + 1 },
    { MI_RADIO, "Mirror Top-Bottom", 'T', 0, C_SYM_KIND + 2 },
    { MI_RADIO, "Mirror Both Ways", 'B', 0, C_SYM_KIND + 3 },
    { MI_RADIO, "Point, 3 Copies", '3', 0, C_SYM_KIND + 4 },
    { MI_RADIO, "Point, 4 Copies", '4', 0, C_SYM_KIND + 5 },
    { MI_RADIO, "Point, 6 Copies", '6', 0, C_SYM_KIND + 6 },
    { MI_RADIO, "Point, 8 Copies", '8', 0, C_SYM_KIND + 7 },
    { MI_END, 0, 0, 0, 0 },
    { MI_TOGGLE, "Pixel Perfect Freehand", 'P', 0, C_PIXEL_PERFECT },
    { MI_SEP, 0, 0, 0, 0 },
    { MI_SUB, "Colour Scheme", 'C', 0, 0 },
    { MI_RADIO, "Stone", 'S', 0, C_SCHEME + SCHEME_STONE },
    { MI_RADIO, "Charcoal", 'C', 0, C_SCHEME + SCHEME_CHARCOAL },
    { MI_RADIO, "Ink", 'I', 0, C_SCHEME + SCHEME_INK },
    { MI_END, 0, 0, 0, 0 },
    { MI_TOGGLE, "Toolbox on the Left", 'L', 0, C_TOOLBOX_LEFT },
    { MI_END, 0, 0, 0, 0 }
};

const UiMenu k_menus[] = {
    { "Project", 'P', k_project }, { "Edit", 'E', k_edit }, { "Select", 'S', k_select },
    { "Brush", 'B', k_brush }, { "Mode", 'M', k_mode }, { "Picture", 'i', k_picture },
    { "Layer", 'L', k_layer }, { "Sprite", 't', k_sprite }, { "Prefs", 'r', k_prefs }
};
const int k_nmenus = (int)(sizeof(k_menus) / sizeof(k_menus[0]));

/* The toolbox's buttons, two a row. */
const UiTool k_tool_buttons[] = {
    { UI_ICON_DOTS, C_TOOL + T_DOTS }, { UI_ICON_FREE, C_TOOL + T_FREEHAND },
    { UI_ICON_LINE, C_TOOL + T_LINE }, { UI_ICON_CURVE, C_TOOL + T_CURVE },
    { UI_ICON_FILL, C_TOOL + T_FILL }, { UI_ICON_AIR, C_TOOL + T_AIRBRUSH },
    { UI_ICON_RECT, C_TOOL + T_RECT }, { UI_ICON_FRECT, C_TOOL + T_FRECT },
    { UI_ICON_CIRCLE, C_TOOL + T_CIRCLE }, { UI_ICON_FCIRCLE, C_TOOL + T_FCIRCLE },
    { UI_ICON_ELLIPSE, C_TOOL + T_ELLIPSE }, { UI_ICON_FELLIPSE, C_TOOL + T_FELLIPSE },
    { UI_ICON_POLY, C_TOOL + T_POLY }, { UI_ICON_FPOLY, C_TOOL + T_FPOLY },
    { UI_ICON_BRUSH, C_TOOL + T_CUT }, { UI_ICON_PICK, C_TOOL + T_PICK },
    { UI_ICON_SEL, C_TOOL + T_SEL_RECT }, { UI_ICON_SELELL, C_TOOL + T_SEL_ELLIPSE },
    { UI_ICON_LASSO, C_TOOL + T_LASSO }, { UI_ICON_WAND, C_TOOL + T_WAND },
    { UI_ICON_TEXT, C_TEXT }, { UI_ICON_PASTE, C_PASTE },
    { UI_ICON_MAG, C_MAG }, { UI_ICON_SYM, C_SYM },
    { UI_ICON_GRID, C_GRID_SNAP }, { UI_ICON_CLEAR, C_CLEAR },
    { UI_ICON_UNDO, C_UNDO }, { UI_ICON_REDO, C_REDO }
};
const int k_ntool_buttons = (int)(sizeof(k_tool_buttons) / sizeof(k_tool_buttons[0]));

void timer_cb(XtPointer client, XtIntervalId*)
{
    ((App*)client)->timer_tick();
}

void cycle_cb(XtPointer client, XtIntervalId*)
{
    ((App*)client)->cycle_tick();
}

double secs_now()
{
    struct timeval t;
    gettimeofday(&t, 0);
    return (double)(t.tv_sec % 1000000) + t.tv_usec / 1e6;
}

void file_ok_cb(Widget w, XtPointer client, XtPointer call)
{
    XmFileSelectionBoxCallbackStruct* cb = (XmFileSelectionBoxCallbackStruct*)call;
    char* path = (char*)XmStringUnparse(cb->value, 0, XmCHARSET_TEXT, XmCHARSET_TEXT, 0, 0,
                                        XmOUTPUT_ALL);
    if (!path)
        return;
    XtUnmanageChild(w);
    ((App*)client)->file_chosen(w, path);
    XtFree(path);
}

void unmanage_cb(Widget w, XtPointer, XtPointer)
{
    XtUnmanageChild(w);
}

void question_cb(Widget w, XtPointer client, XtPointer call)
{
    XmAnyCallbackStruct* cb = (XmAnyCallbackStruct*)call;
    XtUnmanageChild(w);
    int answer = cb->reason == XmCR_OK ? 1 : cb->reason == XmCR_HELP ? 2 : 0;
    ((App*)client)->question_answer(answer);
}

void new_ok_cb(Widget w, XtPointer client, XtPointer)
{
    XtUnmanageChild(w);
    ((App*)client)->new_dialog_ok();
}

void indexed_ok_cb(Widget w, XtPointer client, XtPointer)
{
    XtUnmanageChild(w);
    ((App*)client)->indexed_dialog_ok();
}

void prompt_ok_cb(Widget w, XtPointer client, XtPointer call)
{
    XmSelectionBoxCallbackStruct* cb = (XmSelectionBoxCallbackStruct*)call;
    XtUnmanageChild(w);
    char* text = (char*)XmStringUnparse(cb->value, 0, XmCHARSET_TEXT, XmCHARSET_TEXT, 0, 0,
                                        XmOUTPUT_ALL);
    if (text) {
        ((App*)client)->prompt_ok(text);
        XtFree(text);
    }
}

void wm_delete_cb(Widget, XtPointer client, XtPointer)
{
    ((App*)client)->command(C_QUIT);
}

void shell_event(Widget, XtPointer client, XEvent* ev, Boolean*)
{
    if (ev->type == MapNotify)
        ((App*)client)->map_event();
}

} /* namespace */

const char* base_name(const char* path)
{
    const char* s = strrchr(path, '/');
    return s ? s + 1 : path;
}

bool read_file(const char* path, unsigned char** data, size_t* len, char* err, size_t errlen)
{
    FILE* f = fopen(path, "rb");
    if (!f) {
        snprintf(err, errlen, "%s", strerror(errno));
        return false;
    }
    size_t cap = 65536, n = 0;
    unsigned char* d = (unsigned char*)malloc(cap);
    while (d) {
        size_t got = fread(d + n, 1, cap - n, f);
        n += got;
        if (n < cap)
            break;
        cap *= 2;
        unsigned char* nd = (unsigned char*)realloc(d, cap);
        if (!nd) {
            free(d);
            d = 0;
        } else {
            d = nd;
        }
    }
    bool bad = ferror(f) != 0;
    fclose(f);
    if (!d || bad) {
        free(d);
        snprintf(err, errlen, "%s", d ? "read error" : "out of memory");
        return false;
    }
    *data = d;
    *len = n;
    return true;
}

bool write_file(const char* path, const unsigned char* data, size_t len, char* err,
                size_t errlen)
{
    /* Beside it first, so a failed write leaves the old file. */
    char tmp[4200];
    snprintf(tmp, sizeof(tmp), "%s.ttrp-new", path);
    FILE* f = fopen(tmp, "wb");
    if (!f) {
        snprintf(err, errlen, "%s", strerror(errno));
        return false;
    }
    bool ok = fwrite(data, 1, len, f) == len;
    if (fclose(f) != 0)
        ok = false;
    if (!ok || rename(tmp, path) != 0) {
        snprintf(err, errlen, "%s", strerror(errno));
        unlink(tmp);
        return false;
    }
    return true;
}

/* The name ends in .ttrp (any case). */
bool ttrp_name(const char* path)
{
    size_t n = strlen(path);
    if (n < 5)
        return false;
    const char* e = path + n - 5;
    return e[0] == '.' && tolower((unsigned char)e[1]) == 't' &&
           tolower((unsigned char)e[2]) == 't' && tolower((unsigned char)e[3]) == 'r' &&
           tolower((unsigned char)e[4]) == 'p';
}

void to_file_view(const PageView& p, FileView* v)
{
    v->num = p.num;
    v->den = p.den;
    v->ox = p.ox;
    v->oy = p.oy;
    v->mag_num = p.mag_num;
    v->mag_cx = p.mag_cx;
    v->mag_cy = p.mag_cy;
    v->placed = p.placed;
    const SpriteView& s = p.sprite;
    FileSprite& f = v->sprite;
    f.have = true;
    f.on = s.on, f.dim = s.dim, f.bounce = s.bounce, f.placed = s.placed;
    f.arrange = s.arrange, f.onion = s.onion, f.fps = s.fps;
    f.col = s.col, f.row = s.row, f.from = s.from, f.to = s.to;
    f.num = s.num, f.den = s.den, f.ox = s.ox, f.oy = s.oy;
    for (int i = 0; i < 9; i++) {
        f.chosen_col[i] = s.chosen_col[i];
        f.chosen_row[i] = s.chosen_row[i];
    }
}

void from_file_view(const FileView& v, PageView* p)
{
    if (!v.have)
        return;
    p->num = v.num;
    p->den = v.den;
    p->ox = v.ox;
    p->oy = v.oy;
    p->mag_num = v.mag_num >= 1 && v.mag_num <= 64 ? v.mag_num : 8;
    p->mag_cx = v.mag_cx;
    p->mag_cy = v.mag_cy;
    p->placed = v.placed;
    const FileSprite& f = v.sprite;
    if (!f.have)
        return;
    SpriteView& s = p->sprite;
    s.on = f.on, s.dim = f.dim, s.bounce = f.bounce, s.placed = f.placed;
    s.arrange = f.arrange, s.onion = f.onion, s.fps = f.fps;
    s.col = f.col, s.row = f.row, s.from = f.from, s.to = f.to;
    s.num = f.num, s.den = f.den, s.ox = f.ox, s.oy = f.oy;
    for (int i = 0; i < 9; i++) {
        s.chosen_col[i] = f.chosen_col[i];
        s.chosen_row[i] = f.chosen_row[i];
    }
}

XmString xms(const char* s)
{
    return XmStringCreateLocalized((char*)s);
}

App::App(Widget top, ViewColors& vc, const Options& o)
    : top_(top), form_(0), vc_(vc), opt_(o), canvas_(0), ui_view_(0), tools_(this), doc_(-1), brush_shape_(SHAPE_ROUND),
      brush_size_(1), use_cut_(false), prev_tool_(T_FREEHAND), full_(o.fullscreen), ui_(true),
      space_(false), panning_(false), pan_x_(0), pan_y_(0), pan_mag_(false),
      pan_cx_(0), pan_cy_(0), press_view_(VIEW_MAIN),
      last_press_(0), last_px_(0), last_py_(0), snap_(false), grid_shown_(false), last_sym_(1),
      timer_(0), file_dialog_(0), save_dialog_(0), question_(0), new_dialog_(0), prompt_(0),
      prompt_kind_(0), rename_layer_(-1), opacity_preview_(false), opacity_before_(255),
      brush_open_(0), brush_save_(0), font_dialog_(0), text_dialog_(0),
      text_text_(0), text_fonts_(0), font_(-1), own_clip_(false), paste_new_(false),
      a_clipboard_(0), a_targets_(0), a_png_(0), move_pic_(0), move_step_(0), move_dx_(0),
      move_dy_(0), new_w_(0), new_h_(0), new_rgb_(0), new_clear_(0), ix_dialog_(0), ix_quant_(0), ix_n_(0), pending_(P_NONE), mapped_(false),
      cycling_(false), cycle_t0_(0), cycle_timer_(0), fx_(0), nmenus_(0)
{
    grid_dialog_ = import_dialog_ = export_dialog_ = 0;
    for (int i = 0; i < 6; i++)
        grid_f_[i] = 0;
    sprite_after_grid_ = false;
    grid_.w = grid_.h = 8;
    st_.pixel_perfect = true;
    st_.fg.index = 15;
    st_.bg.index = 0;
    form_ = XtVaCreateManagedWidget("form", xmFormWidgetClass, top_, (char*)0);
    undo_label_[0] = redo_label_[0] = 0;
    canvas_ = new Canvas(form_, "picture", vc_, this);
    XtManageChild(canvas_->widget());
    XtVaSetValues(canvas_->widget(), XmNtopAttachment, XmATTACH_FORM, XmNbottomAttachment,
                  XmATTACH_FORM, XmNleftAttachment, XmATTACH_FORM, XmNrightAttachment,
                  XmATTACH_FORM, (char*)0);
    /* The menus, with the Effects menu (its external effects found now)
     * before Prefs. */
    fx_init(opt_.effects_dir);
    for (int i = 0; i < k_nmenus; i++) {
        if (i == k_nmenus - 1) {
            UiMenu fx = { "Effects", 'f', fx_menu() };
            menus_[nmenus_++] = fx;
        }
        menus_[nmenus_++] = k_menus[i];
    }
    ui_view_ = new Ui(top_, vc_, this, menus_, nmenus_, k_tool_buttons, k_ntool_buttons);
    ui_view_->set_scheme(opt_.scheme);
    ui_view_->set_left(opt_.toolbox_left);
    int px = opt_.ui_pixel;
    if (px <= 0) {
        /* About 400 UI pixels on the screen's height, as DPaint had 200 to 512. */
        px = HeightOfScreen(XtScreen(top_)) / 400;
        if (px > 4)
            px = 4;
    }
    ui_view_->set_scale(px);
    canvas_->set_overlay(ui_view_);
    canvas_->set_grid(0);
    Atom del = XInternAtom(XtDisplay(top_), "WM_DELETE_WINDOW", False);
    XmAddWMProtocolCallback(top_, del, wm_delete_cb, this);
    XtVaSetValues(top_, XmNdeleteResponse, XmDO_NOTHING, (char*)0);
    XtAddEventHandler(top_, StructureNotifyMask, False, shell_event, this);
    relayout(false);
}

App::~App()
{
    fx_free();
    for (int i = 0; i < docs_.size(); i++)
        delete docs_[i];
    canvas_->set_overlay(0);
    delete ui_view_;
    delete canvas_;
}

/* Section 1: the UI lies over the picture, which is fitted to the part
 * it leaves free whether it is shown or not, so the picture does not
 * move when it comes and goes. */
void App::relayout(bool animate)
{
    ui_view_->show(ui_, animate);
    canvas_resized();
}

void App::canvas_resized()
{
    Widget c = canvas_->widget();
    ui_view_->resize(c->core.width, c->core.height);
    canvas_->set_free(ui_view_->free_area());
}

void App::realized()
{
    Display* dpy = XtDisplay(top_);
    a_clipboard_ = XInternAtom(dpy, "CLIPBOARD", False);
    a_targets_ = XInternAtom(dpy, "TARGETS", False);
    a_png_ = XInternAtom(dpy, "image/png", False);
    /* Xt makes the windows of a form's children last first: the canvas
     * goes under the rest. */
    XLowerWindow(dpy, XtWindow(canvas_->widget()));
    if (full_) {
        Screen* scr = XtScreen(top_);
        if (tx::wm_supports(dpy, "_NET_WM_STATE_FULLSCREEN")) {
            Atom state = XInternAtom(dpy, "_NET_WM_STATE", False);
            Atom fs = XInternAtom(dpy, "_NET_WM_STATE_FULLSCREEN", False);
            XChangeProperty(dpy, XtWindow(top_), state, XA_ATOM, 32, PropModeReplace,
                            (unsigned char*)&fs, 1);
        } else {
            XtVaSetValues(top_, XmNmwmDecorations, 0, XmNx, 0, XmNy, 0, XmNwidth,
                          (Dimension)WidthOfScreen(scr), XmNheight,
                          (Dimension)HeightOfScreen(scr), (char*)0);
        }
    }
    if (docs_.size() == 0)
        new_picture(opt_.new_w, opt_.new_h, opt_.new_rgb, false);
    else
        show_doc(0);
    update_menus();
}

void App::map_event()
{
    if (mapped_)
        return;
    mapped_ = true;
    XmProcessTraversal(canvas_->widget(), XmTRAVERSE_CURRENT);
}

void App::set_fullscreen(bool on)
{
    if (on == full_)
        return;
    Display* dpy = XtDisplay(top_);
    Screen* scr = XtScreen(top_);
    full_ = on;
    if (tx::wm_supports(dpy, "_NET_WM_STATE_FULLSCREEN")) {
        XEvent e;
        memset(&e, 0, sizeof(e));
        e.xclient.type = ClientMessage;
        e.xclient.window = XtWindow(top_);
        e.xclient.message_type = XInternAtom(dpy, "_NET_WM_STATE", False);
        e.xclient.format = 32;
        e.xclient.data.l[0] = on ? 1 : 0;
        e.xclient.data.l[1] = (long)XInternAtom(dpy, "_NET_WM_STATE_FULLSCREEN", False);
        e.xclient.data.l[3] = 1;
        XSendEvent(dpy, RootWindowOfScreen(scr), False,
                   SubstructureRedirectMask | SubstructureNotifyMask, &e);
    } else {
        /* mwm and 4Dwm read the decorations when a window is mapped. */
        XtUnmapWidget(top_);
        XWithdrawWindow(dpy, XtWindow(top_), XScreenNumberOfScreen(scr));
        XSync(dpy, False);
        if (on)
            XtVaSetValues(top_, XmNmwmDecorations, 0, XmNx, 0, XmNy, 0, XmNwidth,
                          (Dimension)WidthOfScreen(scr), XmNheight,
                          (Dimension)HeightOfScreen(scr), (char*)0);
        else
            XtVaSetValues(top_, XmNmwmDecorations, (int)MWM_DECOR_ALL, XmNwidth, (Dimension)960,
                          XmNheight, (Dimension)720, (char*)0);
        XtMapWidget(top_);
    }
    relayout(false);
    update_menus();
}

/* ---- documents -------------------------------------------------------- */

void App::new_picture(int w, int h, bool rgb, bool clear)
{
    Doc* d = new Doc;
    if (!d->main.pic.create(w, h, rgb ? MODE_RGB : MODE_INDEXED)) {
        delete d;
        error("Not enough memory for a picture of that size.");
        return;
    }
    /* DPaint's start: the picture in BG. */
    Colour bg = st_.bg;
    if (rgb) {
        if (bg.index >= 0)
            memcpy(bg.rgba, d->main.pic.colors.pal.c[bg.index & 255], 4);
    } else if (bg.index < 0) {
        bg.index = 0;
    }
    if (!clear) {
        PaintState ps;
        Painter p(d->main.pic, ps, false);
        p.clear_to(bg);
    }
    d->main.pic.undo.clear();
    d->blank = true;
    docs_.push_back(d);
    show_doc(docs_.size() - 1);
}

bool App::open_file(const char* path, char* err, size_t errlen)
{
    unsigned char* data = 0;
    size_t len = 0;
    if (!read_file(path, &data, &len, err, errlen))
        return false;
    Doc* d = new Doc;
    if (is_ttrp(data, len)) {
        FileView v, sv;
        bool ok = load_ttrp(data, len, &d->main.pic, &v, &d->scratch.pic, &sv, &d->has_scratch,
                            err, errlen);
        free(data);
        if (!ok) {
            delete d;
            return false;
        }
        from_file_view(v, &d->main.view);
        from_file_view(sv, &d->scratch.view);
    } else {
        ti::Picture tp;
        ti::Info info;
        bool ok = ti::decode_picture(data, len, &tp, &info, err, errlen);
        char grid[100];
        bool has_grid = ok && png_text(data, len, "ttrp:grid", grid, sizeof(grid));
        free(data);
        if (!ok || !d->main.pic.load(tp, info, err, errlen)) {
            delete d;
            return false;
        }
        if (has_grid)
            d->main.pic.grid.parse(grid);
    }
    d->path = path;
    /* A blank picture nobody painted on gives way. */
    if (doc_ >= 0 && doc_ < docs_.size() && docs_[doc_]->blank && !docs_[doc_]->modified()) {
        move_pic_ = 0;
        ui_view_->set_picture(0);
        delete docs_[doc_];
        docs_.remove_at(doc_);
    }
    docs_.push_back(d);
    if (XtIsRealized(top_))
        show_doc(docs_.size() - 1);
    else
        doc_ = docs_.size() - 1;
    return true;
}

void App::show_doc(int i)
{
    settle();
    doc_ = i;
    page_changed();
}

/* The page shown is another (or its mode or palette changed). */
void App::page_changed()
{
    ui_view_->drop_palette();
    Doc* d = docs_[doc_];
    Page& pg = d->page();
    Picture& p = pg.pic;
    /* FG and BG keep their entries; in RGB they take the colours too. */
    if (p.mode() == MODE_INDEXED) {
        if (st_.fg.index < 0)
            st_.fg.index = 15;
        if (st_.bg.index < 0)
            st_.bg.index = 0;
        memcpy(st_.fg.rgba, p.colors.pal.c[st_.fg.index & 255], 4);
        memcpy(st_.bg.rgba, p.colors.pal.c[st_.bg.index & 255], 4);
    }
    view_colors();
    ui_view_->set_picture(&p, &pg.view.sprite);
    canvas_->set_highlight(-1);
    canvas_->set_page(&p, &pg.view);
    canvas_->set_magnifier(canvas_->magnifier(), pg.view.mag_cx, pg.view.mag_cy);
    canvas_->set_grid(grid_shown_ ? shown_grid() : 0);
    update_clip();
    st_.selection = pg.has_sel ? &pg.sel : 0;
    canvas_->set_selection(st_.selection);
    update_brush();
    canvas_->redraw();
    canvas_->flush();
    update_title();
    update_status();
    update_menus();
}

void App::colors_changed()
{
    ui_view_->drop_palette();
    view_colors();
    update_brush();
    canvas_->redraw();
}

void App::view_colors()
{
    Picture& p = docs_[doc_]->page().pic;
    vc_.set_colors(p.mode(), p.colors);
    if (cycling_)
        show_cycle(true);
}

/* ---- colour cycling ---------------------------------------------------- */

void App::set_cycling(bool on)
{
    if (cycle_timer_) {
        XtRemoveTimeOut(cycle_timer_);
        cycle_timer_ = 0;
    }
    if (on == cycling_)
        return;
    cycling_ = on;
    if (on) {
        cycle_t0_ = secs_now();
        for (int k = 0; k < ti::k_max_ranges; k++)
            cycle_shown_[k] = 0;
        cycle_tick();
    } else {
        /* The palette as it is. */
        Picture& p = docs_[doc_]->page().pic;
        if (p.mode() == MODE_INDEXED) {
            vc_.show_entries(p.colors);
            if (!vc_.ci())
                canvas_->redraw();
            canvas_->flush();
        }
    }
    ui_view_->palette_damage();
    update_menus();
}

void App::cycle_tick()
{
    cycle_timer_ = 0;
    if (!cycling_ || doc_ < 0)
        return;
    show_cycle(false);
    /* Again when the next range is to step (60 a second at most), and
     * at least every half second, in case the ranges change. */
    const Colors& c = docs_[doc_]->page().pic.colors;
    double t = secs_now() - cycle_t0_, wait = 0.5;
    for (int k = 0; k < c.nranges; k++) {
        const ti::Range& r = c.ranges[k];
        if (!r.active || r.rate <= 0 || r.high <= r.low)
            continue;
        double period = 16384.0 / (r.rate * 60.0);
        double next = (floor(t / period) + 1) * period - t;
        if (next < wait)
            wait = next;
    }
    unsigned long ms = (unsigned long)(wait * 1000 + 1);
    cycle_timer_ = XtAppAddTimeOut(XtWidgetToApplicationContext(top_), ms, cycle_cb, this);
}

void App::show_cycle(bool force)
{
    Picture& p = docs_[doc_]->page().pic;
    if (p.mode() != MODE_INDEXED)
        return;
    int steps[ti::k_max_ranges];
    p.colors.cycle_steps(secs_now() - cycle_t0_, steps);
    if (!force && memcmp(steps, cycle_shown_, sizeof(steps)) == 0)
        return;
    memcpy(cycle_shown_, steps, sizeof(steps));
    Colors shown;
    p.colors.cycled(steps, &shown);
    vc_.show_entries(shown);
    if (!vc_.ci())
        canvas_->redraw();
    if (!force)
        canvas_->flush();
}

void App::pal_cycle()
{
    ui_command(C_CYCLE);
}

bool App::pal_cycling()
{
    return cycling_;
}

void App::update_title()
{
    if (doc_ < 0)
        return;
    Doc* d = docs_[doc_];
    char t[4300];
    const char* name = d->path.empty() ? "untitled" : base_name(d->path.c_str());
    snprintf(t, sizeof(t), "%s%s%s - ttrp", d->modified() ? "*" : "", name,
             d->cur ? " (scratch page)" : "");
    XtVaSetValues(top_, XmNtitle, t, XmNiconName, name, (char*)0);
    snprintf(t, sizeof(t), "%s%s%s", d->modified() ? "*" : "", name,
             d->cur ? " (scratch)" : "");
    ui_view_->set_title(t);
}

void App::message(const char* text)
{
    message_ = text;
    update_status();
}

void App::error(const char* text)
{
    Widget d = XmCreateErrorDialog(top_, (char*)"error", 0, 0);
    XmString s = xms(text);
    XtVaSetValues(d, XmNmessageString, s, (char*)0);
    XmStringFree(s);
    XtUnmanageChild(XtNameToWidget(d, "Cancel"));
    XtUnmanageChild(XtNameToWidget(d, "Help"));
    XtVaSetValues(XtParent(d), XmNtitle, "ttrp", (char*)0);
    XtManageChild(d);
}

void App::update_status()
{
    if (doc_ < 0)
        return;
    Doc* d = docs_[doc_];
    Picture& p = d->page().pic;
    char buf[600], where[120];
    where[0] = 0;
    if (canvas_->pointer_in()) {
        int x = canvas_->pointer_x(), y = canvas_->pointer_y();
        if (canvas_->source(x, y, &x, &y)) {
            unsigned char px[4];
            p.composite_pixel(x, y, px);
            if (p.mode() == MODE_INDEXED) {
                const unsigned char* e = p.colors.pal.c[px[0]];
                if (px[1])
                    sprintf(where, "%d,%d  #%d %02X %02X %02X", x, y, px[0], e[0], e[1], e[2]);
                else
                    sprintf(where, "%d,%d  clear", x, y);
            } else {
                sprintf(where, "%d,%d  %02X %02X %02X %02X", x, y, px[0], px[1], px[2], px[3]);
            }
        } else {
            sprintf(where, "%d,%d", x, y);
        }
    }
    char zoom[20], sel[80];
    canvas_->geom(VIEW_MAIN).zoom_name(zoom);
    sel[0] = 0;
    if (d->page().has_sel && !d->page().sel.bounds().empty()) {
        Rect b = d->page().sel.bounds();
        sprintf(sel, "  sel %dx%d", b.w, b.h);
    }
    if (p.grid.on()) {
        const SpriteView& s = d->page().view.sprite;
        char c[40];
        sprintf(c, "  %dx%d cell %d,%d", p.grid.w, p.grid.h, s.col, s.row);
        strcat(sel, c);
    }
    snprintf(buf, sizeof(buf), "%-28s  %s  %s  %s  layer %d/%d  %dx%d %s%s%s%s%s", where,
             tool_name(tools_.tool()), draw_mode_name(st_.mode), zoom, p.current() + 1,
             p.nlayers(), p.width(), p.height(), p.mode() == MODE_INDEXED ? "indexed" : "RGB",
             sel, d->cur ? "  scratch" : "", message_.empty() ? "" : "    ", message_.c_str());
    ui_view_->set_status(buf);
}

void App::update_menus()
{
    if (doc_ < 0)
        return;
    Picture& p = docs_[doc_]->page().pic;
    snprintf(undo_label_, sizeof(undo_label_), "Undo %s",
             p.undo.can_undo() ? p.undo.undo_name() : "");
    snprintf(redo_label_, sizeof(redo_label_), "Redo %s",
             p.undo.can_redo() ? p.undo.redo_name() : "");
    ui_view_->changed();
}

bool App::ui_checked(int c)
{
    if (doc_ < 0)
        return false;
    Doc* d = docs_[doc_];
    if (c == C_SCRATCH)
        return d->cur == 1;
    if (c == C_MAG)
        return canvas_->magnifier();
    if (c == C_GRID_SNAP)
        return snap_;
    if (c == C_GRID_SHOW)
        return grid_shown_;
    if (c == C_FULLSCREEN)
        return full_;
    if (c == C_UI)
        return ui_;
    if (c == C_SYM)
        return st_.sym.kind != SYM_NONE;
    if (c == C_PIXEL_PERFECT)
        return st_.pixel_perfect;
    if (c == C_CYCLE)
        return cycling_;
    if (c == C_TOOLBOX_LEFT)
        return ui_view_->left();
    if (c == C_LAYERS)
        return ui_view_->layers_shown();
    if (c == C_LAYER_HIDE)
        return !d->page().pic.cur()->visible;
    const SpriteView& sv = d->page().view.sprite;
    if (c == C_SPRITE)
        return canvas_->sprite();
    if (c == C_DIM)
        return sv.dim;
    if (c >= C_ARRANGE && c < C_ARRANGE + ARR_COUNT)
        return sv.arrange == c - C_ARRANGE;
    if (c >= C_ONION && c < C_ONION + 4)
        return sv.onion == c - C_ONION;
    if (c == C_SHEET)
        return ui_view_->pane_shown(PANE_SHEET);
    if (c == C_PREVIEW)
        return ui_view_->pane_shown(PANE_PREVIEW);
    if (c >= C_SCHEME && c <= C_SCHEME_END)
        return ui_view_->scheme() == c - C_SCHEME;
    if (c >= C_TOOL && c < C_TOOL + T_COUNT)
        return tools_.tool() == c - C_TOOL;
    if (c >= C_MODE && c < C_MODE + DM_COUNT)
        return st_.mode == c - C_MODE;
    if (c >= C_SYM_KIND && c < C_SYM_KIND + 8) {
        int k = c - C_SYM_KIND;
        const Symmetry& s = st_.sym;
        if (k == 0)
            return s.kind == SYM_NONE;
        if (k <= 3)
            return s.kind == SYM_MIRROR && s.mirror_x == (k != 2) && s.mirror_y == (k != 1);
        static const int orders[] = { 3, 4, 6, 8 };
        return s.kind == SYM_POINT && s.order == orders[k - 4];
    }
    return false;
}

bool App::ui_enabled(int c)
{
    if (doc_ < 0)
        return c == C_NEW || c == C_OPEN || c == C_QUIT;
    Picture& p = docs_[doc_]->page().pic;
    if (c == C_UNDO)
        return p.undo.can_undo();
    if (c == C_REDO)
        return p.undo.can_redo();
    if (c == C_TO_RGB)
        return p.mode() == MODE_INDEXED;
    if (c == C_TO_INDEXED)
        return p.mode() == MODE_RGB;
    bool fx_on;
    if (fx_enabled(c, &fx_on))
        return fx_on;
    int cur = p.current(), n = p.nlayers();
    switch (c) {
    case C_LAYER_DEL:
    case C_LAYER_FLATTEN: return n > 1;
    case C_LAYER_MERGE:
    case C_LAYER_LOWER:
    case C_LAYER_DOWN: return cur > 0;
    case C_LAYER_RAISE:
    case C_LAYER_UP: return cur + 1 < n;
    case C_LAYER_FROM_SEL: return docs_[doc_]->page().has_sel;
    case C_CELL_PREV:
    case C_CELL_NEXT:
    case C_CELL_LEFT:
    case C_CELL_RIGHT:
    case C_CELL_UP:
    case C_CELL_DOWN:
    case C_CELLS_EXPORT: return p.grid.on();
    default: return true;
    }
}

const char* App::ui_label(int c)
{
    if (c == C_UNDO && undo_label_[0])
        return undo_label_;
    if (c == C_REDO && redo_label_[0])
        return redo_label_;
    return fx_label(c);
}

void App::ui_command(int c)
{
    command(c);
    canvas_->flush();
}

void App::ui_damage(const Rect& wr)
{
    canvas_->damage_win(wr);
}

void App::ui_flush()
{
    canvas_->flush();
}

/* ---- colours and brushes ---------------------------------------------- */

void App::set_colour(bool fg, int index)
{
    Picture& p = docs_[doc_]->page().pic;
    Colour& c = fg ? st_.fg : st_.bg;
    c.index = index & 255;
    memcpy(c.rgba, p.colors.pal.c[c.index], 4);
    /* In RGB an entry with no alpha is a clear colour. */
    c.clear = p.mode() == MODE_RGB && c.rgba[3] == 0;
    update_brush();
}

/* ---- the palette editor ------------------------------------------------ */

void App::pal_preview(const Colors& c)
{
    Picture& p = docs_[doc_]->page().pic;
    p.colors = c;
    if (p.mode() == MODE_INDEXED) {
        /* FG and BG are entries: their colours follow. */
        memcpy(st_.fg.rgba, p.colors.pal.c[st_.fg.index & 255], 4);
        memcpy(st_.bg.rgba, p.colors.pal.c[st_.bg.index & 255], 4);
        view_colors();
        /* A CI colormap shows it with nothing drawn again. */
        if (!vc_.ci())
            canvas_->redraw();
    }
    update_brush();
}

void App::pal_commit(const Colors& before)
{
    Doc* d = docs_[doc_];
    Picture& p = d->page().pic;
    Colors after = p.colors;
    p.colors = before;
    p.undo.begin("Palette");
    p.undo.save_colors();
    p.colors = after;
    p.undo.end();
    d->changes++;
    d->blank = false;
    update_title();
    update_menus();
}

void App::colour_preview(bool fg, const unsigned char* rgba)
{
    set_colour_rgba(fg, rgba);
}

void App::set_colour_rgba(bool fg, const unsigned char* rgba)
{
    Colour& c = fg ? st_.fg : st_.bg;
    memcpy(c.rgba, rgba, 4);
    c.index = -1;
    c.clear = rgba[3] == 0;
    update_brush();
}

void App::step_colour(bool fg, int d)
{
    Picture& p = docs_[doc_]->page().pic;
    int n = p.colors.pal.n > 0 ? p.colors.pal.n : 256;
    Colour& c = fg ? st_.fg : st_.bg;
    int i = c.index < 0 ? 0 : c.index;
    set_colour(fg, (i + d + n) % n);
}

/* The brush in use: the cut one if it fits the picture's mode. */
void App::update_brush()
{
    if (doc_ < 0)
        return;
    Picture& p = docs_[doc_]->page().pic;
    if (builtin_.mode() != p.mode() || builtin_.shape() != brush_shape_ ||
        builtin_.size() != brush_size_ || !builtin_.width())
        builtin_.builtin(brush_shape_, brush_size_, p.mode());
    bool cut = use_cut_ && cut_.width() > 0 && cut_.mode() == p.mode();
    st_.brush = cut ? &cut_ : &builtin_;
    unsigned long fgpx = p.mode() == MODE_INDEXED
                             ? vc_.index_pixel(st_.fg.index)
                             : vc_.rgb_pixel(st_.fg.rgba[0], st_.fg.rgba[1], st_.fg.rgba[2], 0, 0);
    /* A clear FG (it erases) shows in the UI's highlight. */
    if (st_.fg.clear)
        fgpx = vc_.overlay(OV_UI_ACC);
    bool show = tools_.tool() != T_FILL && tools_.tool() != T_PICK && tools_.tool() != T_CUT &&
                !is_select_tool(tools_.tool());
    /* As the mode paints it (paint.cpp): BG is clear but in Replace,
     * Color paints the shape in FG. */
    unsigned char clear[4];
    if (p.mode() == MODE_INDEXED) {
        clear[0] = (unsigned char)st_.bg.index;
        clear[1] = 255;
    } else {
        memcpy(clear, st_.bg.rgba, 4);
    }
    canvas_->set_brush(show ? st_.brush : 0, fgpx, st_.mode != DM_MATTE && st_.mode != DM_REPLACE,
                       st_.mode == DM_REPLACE || st_.bg.clear ? 0 : clear);
    int which = -1;
    if (!cut)
        for (int i = 0; i < k_nbuiltin_brushes; i++)
            if (k_builtin_brushes[i].shape == brush_shape_ &&
                k_builtin_brushes[i].size == brush_size_)
                which = i;
    ui_view_->set_swatches(p.mode(), &p.colors, st_.fg, st_.bg, which);
}

Brush& App::editable_brush()
{
    if (!use_cut_ || cut_.mode() != builtin_.mode()) {
        cut_.copy(builtin_);
        cut_colors_ = docs_[doc_]->page().pic.colors;
        use_cut_ = true;
    }
    return cut_;
}

void App::brush_changed()
{
    update_brush();
    canvas_->flush();
}

void App::set_tool(int t)
{
    if (t != T_PICK && t != T_CUT)
        prev_tool_ = t;
    else if (tools_.tool() != T_PICK && tools_.tool() != T_CUT)
        prev_tool_ = tools_.tool();
    tools_.set_tool(t);
    update_brush();
    ui_view_->changed();
    update_status();
    canvas_->flush();
}

void App::symmetry(int kind)
{
    Picture& p = docs_[doc_]->page().pic;
    Symmetry& s = st_.sym;
    s.cx2 = p.width();
    s.cy2 = p.height();
    if (kind == 0) {
        s.kind = SYM_NONE;
    } else if (kind <= 3) {
        s.kind = SYM_MIRROR;
        s.mirror_x = kind != 2;
        s.mirror_y = kind != 1;
    } else {
        static const int orders[] = { 3, 4, 6, 8 };
        s.kind = SYM_POINT;
        s.order = orders[(kind - 4) & 3];
        s.point_mirror = false;
    }
    if (kind)
        last_sym_ = kind;
    update_menus();
    static const char* const names[] = { "Symmetry off",       "Mirror left-right",
                                         "Mirror top-bottom",  "Mirror both ways",
                                         "Point, 3 copies",    "Point, 4 copies",
                                         "Point, 6 copies",    "Point, 8 copies" };
    message(names[kind & 7]);
}

/* ---- the page's commands ---------------------------------------------- */

void App::undo_redo(bool redo)
{
    if (tools_.floating()) {
        /* Undoing a move in progress: the pixels go back. */
        tools_.cancel();
        message(redo ? "" : "Undid Move");
        canvas_->flush();
        return;
    }
    tools_.cancel();
    Doc* d = docs_[doc_];
    Picture& p = d->page().pic;
    if (redo ? !p.undo.can_redo() : !p.undo.can_undo())
        return;
    char name[60];
    snprintf(name, sizeof(name), "%s %s", redo ? "Redid" : "Undid",
             redo ? p.undo.redo_name() : p.undo.undo_name());
    bool all = false;
    bool was_move = !redo && &p == move_pic_ && p.undo.top() == move_step_;
    Mode was = p.mode();
    Rect r = redo ? p.undo.redo(&all) : p.undo.undo(&all);
    d->changes += redo ? 1 : -1;
    if (redo && &p == move_pic_ && p.undo.top() == move_step_)
        tools_moved(move_dx_, move_dy_);
    else if (was_move)
        tools_moved(-move_dx_, -move_dy_);
    if (p.mode() != was) {
        /* A mode change: the brush and FG and BG follow. */
        if (p.mode() == MODE_INDEXED) {
            int hi = p.colors.pal.n > 0 ? p.colors.pal.n - 1 : 255;
            st_.fg.index = nearest_entry(p.colors, st_.fg.rgba[0], st_.fg.rgba[1],
                                         st_.fg.rgba[2], 0, hi);
            st_.bg.index = nearest_entry(p.colors, st_.bg.rgba[0], st_.bg.rgba[1],
                                         st_.bg.rgba[2], 0, hi);
        } else {
            set_cycling(false);
        }
        if (use_cut_ && cut_.width() > 0 && cut_.convert(p.mode(), cut_colors_, p.colors))
            cut_colors_ = p.colors;
        page_changed();
    } else if (all) {
        colors_changed();
    } else {
        canvas_->damage(r);
    }
    ui_view_->sheet_changed();
    canvas_->flush();
    message(name);
    update_title();
    update_menus();
}

void App::layer_op(int c)
{
    settle();
    Doc* d = docs_[doc_];
    Page& pg = d->page();
    Picture& p = pg.pic;
    int cur = p.current();
    const char* name = "";
    bool ok = true;
    switch (c) {
    case C_LAYER_NEW: name = "New layer"; break;
    case C_LAYER_FROM_SEL: name = "New layer from selection"; ok = pg.has_sel; break;
    case C_LAYER_DUP: name = "Duplicate layer"; break;
    case C_LAYER_DEL: name = "Delete layer"; ok = p.nlayers() > 1; break;
    case C_LAYER_MERGE: name = "Merge down"; ok = cur > 0; break;
    case C_LAYER_FLATTEN: name = "Flatten"; ok = p.nlayers() > 1; break;
    case C_LAYER_RAISE: name = "Move layer up"; ok = cur + 1 < p.nlayers(); break;
    case C_LAYER_LOWER: name = "Move layer down"; ok = cur > 0; break;
    case C_LAYER_UP: ok = cur + 1 < p.nlayers(); break;
    case C_LAYER_DOWN: ok = cur > 0; break;
    default: return;
    }
    if (!ok) {
        message(c == C_LAYER_FROM_SEL ? "Nothing is selected" : "No layer for that");
        return;
    }
    if (c == C_LAYER_UP || c == C_LAYER_DOWN) {
        layer_select(cur + (c == C_LAYER_UP ? 1 : -1));
        return;
    }
    p.undo.begin(name);
    switch (c) {
    case C_LAYER_NEW:
    case C_LAYER_FROM_SEL: {
        char ln[40];
        sprintf(ln, "Layer %d", p.nlayers() + 1);
        Layer* src = p.cur();
        Layer* l = p.add_layer(cur + 1, ln);
        if (l && c == C_LAYER_FROM_SEL) {
            /* The current layer's pixels in the selection, by how much
             * they are in. */
            Rect b = pg.sel.bounds();
            b.clip(p.bounds());
            int a = p.bpp() - 1;
            for (int y = b.y; y < b.y + b.h; y++)
                for (int x = b.x; x < b.x + b.w; x++) {
                    int m = pg.sel.at(x, y);
                    const unsigned char* s = src->at(x, y);
                    if (!m || !s[a] || (a == 1 && m < 128))
                        continue;
                    unsigned char* o = l->put(x, y, &p.undo);
                    if (!o)
                        continue;
                    memcpy(o, s, (size_t)p.bpp());
                    if (a == 3)
                        o[3] = (unsigned char)((s[3] * m + 127) / 255);
                }
        }
        break;
    }
    case C_LAYER_DUP: p.duplicate_layer(cur); break;
    case C_LAYER_DEL: p.delete_layer(cur); break;
    case C_LAYER_MERGE: p.merge_down(cur); break;
    case C_LAYER_FLATTEN: p.flatten_layers(); break;
    case C_LAYER_RAISE: p.move_layer(cur, cur + 1); break;
    case C_LAYER_LOWER: p.move_layer(cur, cur - 1); break;
    default: break;
    }
    p.undo.end();
    layer_done(name);
}

/* After a recorded change to the layers: drawn again, and said. */
void App::layer_done(const char* what)
{
    Doc* d = docs_[doc_];
    Picture& p = d->page().pic;
    d->changes++;
    d->blank = false;
    canvas_->redraw();
    canvas_->flush();
    ui_view_->sheet_changed();
    char m[120];
    snprintf(m, sizeof(m), "%s: layer %d of %d, %s", what, p.current() + 1, p.nlayers(),
             p.cur()->name);
    message(m);
    update_title();
    update_menus();
}

void App::layer_select(int i)
{
    settle();
    Picture& p = docs_[doc_]->page().pic;
    if (i < 0 || i >= p.nlayers())
        return;
    /* Not an undo step: which layer is current is where you are, as the
     * page is. */
    p.set_current_raw(i);
    char m[120];
    snprintf(m, sizeof(m), "Layer %d of %d, %s%s", i + 1, p.nlayers(), p.cur()->name,
             p.cur()->visible ? "" : " (hidden)");
    message(m);
    update_menus();
    canvas_->flush();
}

void App::layer_set(int i, int prop, int value, bool commit)
{
    Doc* d = docs_[doc_];
    Picture& p = d->page().pic;
    if (i < 0 || i >= p.nlayers())
        return;
    Layer* l = p.layer(i);
    if (prop == LP_OPACITY && !commit) {
        if (!opacity_preview_) {
            opacity_preview_ = true;
            opacity_before_ = l->opacity;
        }
        if (l->opacity != value) {
            l->opacity = value;
            canvas_->redraw();
            canvas_->flush();
        }
        return;
    }
    if (prop == LP_OPACITY && opacity_preview_) {
        l->opacity = opacity_before_;
        opacity_preview_ = false;
    }
    const char* name = "Layer";
    int now = 0;
    switch (prop) {
    case LP_VISIBLE: name = value ? "Show layer" : "Hide layer"; now = l->visible; break;
    case LP_LOCKED: name = value ? "Lock layer" : "Unlock layer"; now = l->locked; break;
    case LP_LOCK_ALPHA: name = value ? "Lock alpha" : "Unlock alpha"; now = l->lock_alpha; break;
    case LP_OPACITY: name = "Layer opacity"; now = l->opacity; break;
    case LP_COMBINE: name = "Combine"; now = l->combine(); break;
    default: return;
    }
    if (now == value) {
        canvas_->redraw();
        canvas_->flush();
        return;
    }
    settle();
    p.undo.begin(name);
    p.undo.save_layers();
    switch (prop) {
    case LP_VISIBLE: l->visible = value != 0; break;
    case LP_LOCKED: l->locked = value != 0; break;
    case LP_LOCK_ALPHA: l->lock_alpha = value != 0; break;
    case LP_OPACITY: l->opacity = value; break;
    default: l->set_combine(value); break;
    }
    p.undo.end();
    if (prop == LP_COMBINE) {
        char m[80];
        snprintf(m, sizeof(m), "Combine: %s", combine_label(value));
        layer_done(m);
    } else {
        layer_done(name);
    }
}

void App::layer_move(int from, int to)
{
    settle();
    Picture& p = docs_[doc_]->page().pic;
    if (from < 0 || to < 0 || from >= p.nlayers() || to >= p.nlayers() || from == to)
        return;
    p.undo.begin("Move layer");
    p.move_layer(from, to);
    p.undo.end();
    layer_done("Move layer");
}

void App::layer_rename(int i)
{
    Picture& p = docs_[doc_]->page().pic;
    if (i < 0 || i >= p.nlayers())
        return;
    rename_layer_ = i;
    prompt(PK_RENAME, "ttrp: Rename Layer", "The layer's name:", p.layer(i)->name);
}

void App::layer_button(int b)
{
    static const int cmds[LB_COUNT] = { C_LAYER_NEW, C_LAYER_DUP, C_LAYER_DEL, C_LAYER_MERGE,
                                        C_LAYER_RAISE, C_LAYER_LOWER };
    if (b >= 0 && b < LB_COUNT)
        layer_op(cmds[b]);
}

void App::layers_pane(bool on)
{
    ui_view_->show_layers(on);
    canvas_resized();
    update_menus();
    canvas_->flush();
}

/* Layer > To New Picture: the current layer as a picture of its own,
 * with the palette (the tiles are shared, not copied). */
void App::layer_to_picture()
{
    settle();
    Picture& p = docs_[doc_]->page().pic;
    Doc* d = new Doc;
    Picture& np = d->main.pic;
    if (!np.create(p.width(), p.height(), p.mode())) {
        delete d;
        error("Not enough memory for a picture of that size.");
        return;
    }
    np.colors = p.colors;
    np.aspect_x = p.aspect_x;
    np.aspect_y = p.aspect_y;
    const Layer* s = p.cur();
    Layer* l = np.layer(0);
    for (int k = 0; k < s->ntiles(); k++) {
        Tile* t = s->tile(k);
        tile_ref(t);
        tile_unref(l->swap_tile(k, t));
    }
    snprintf(l->name, sizeof(l->name), "%s", s->name);
    d->changes = 1;
    docs_.push_back(d);
    show_doc(docs_.size() - 1);
    message("The layer is a new picture (Ctrl+Tab goes back)");
}

void App::swap_scratch()
{
    settle();
    Doc* d = docs_[doc_];
    if (!d->has_scratch) {
        if (!d->scratch.pic.create(d->main.pic.width(), d->main.pic.height(),
                                   d->main.pic.mode())) {
            error("Not enough memory for the scratch page.");
            return;
        }
        d->has_scratch = true;
    }
    /* One palette for both. */
    Page& from = d->page();
    d->cur = 1 - d->cur;
    Page& to = d->page();
    /* The same mode too (undo on one page can leave them apart). */
    if (to.pic.mode() != from.pic.mode() &&
        !to.pic.change_mode(from.pic.mode(), from.pic.colors, ti::DITHER_NONE))
        error("Not enough memory to change the page's mode.");
    to.pic.colors = from.pic.colors;
    if (!to.view.placed) {
        to.view = from.view;
    }
    page_changed();
}

void App::copy_to_scratch()
{
    settle();
    Doc* d = docs_[doc_];
    if (d->cur == 1)
        return;
    if (!d->has_scratch) {
        d->cur = 1;
        swap_scratch();     /* makes it, back to the picture */
        if (!d->has_scratch)
            return;
    }
    Picture& src = d->main.pic;
    Picture& dst = d->scratch.pic;
    dst.colors = src.colors;
    dst.undo.begin("Copy picture");
    dst.set_current(0);
    while (dst.nlayers() > 1)
        dst.delete_layer(dst.nlayers() - 1);
    Layer* l = dst.cur();
    int bpp = src.bpp();
    for (int y = 0; y < src.height(); y++)
        for (int x = 0; x < src.width(); x++) {
            unsigned char px[4];
            src.composite_pixel(x, y, px);
            const unsigned char* was = l->at(x, y);
            if (memcmp(was, px, (size_t)bpp) == 0)
                continue;
            unsigned char* o = l->put(x, y, &dst.undo);
            if (o)
                memcpy(o, px, (size_t)bpp);
        }
    dst.undo.end();
    d->cur = 0;
    swap_scratch();
    message("The picture is on the scratch page");
}

/* ---- files ------------------------------------------------------------- */

bool App::save(const char* path)
{
    Doc* d = docs_[doc_];
    if (ttrp_name(path))
        return save_own(path);
    ti::Format f = ti::format_of_name(path);
    if (f == ti::FMT_UNKNOWN || !ti::encode_caps(f)) {
        char m[300];
        snprintf(m, sizeof(m),
                 "ttrp cannot tell the format from the name \"%s\".\n"
                 "Use .ttrp (keeps everything), .png, .gif, .iff, .pcx, .bmp, .tif, .rgb, .xpm, .jpg ...",
                 base_name(path));
        error(m);
        return false;
    }
    ti::Picture tp;
    char warn[300], err[300];
    warn[0] = err[0] = 0;
    if (!d->main.pic.flatten(&tp, warn, sizeof(warn))) {
        error(warn[0] ? warn : "Not enough memory to save.");
        return false;
    }
    ti::EncodeOptions eo;
    eo.aspect_x = d->main.pic.aspect_x;
    eo.aspect_y = d->main.pic.aspect_y;
    /* The sprite grid survives a PNG round trip (section 6.1). */
    char grid[100];
    const char* text[3] = { "ttrp:grid", grid, 0 };
    if (d->main.pic.grid.on()) {
        d->main.pic.grid.format(grid);
        eo.text = text;
    }
    unsigned char* data = 0;
    size_t len = 0;
    if (!ti::encode(f, tp, eo, &data, &len, err, sizeof(err))) {
        char m[400];
        snprintf(m, sizeof(m), "%s: %s", base_name(path), err);
        error(m);
        return false;
    }
    bool ok = write_file(path, data, len, err, sizeof(err));
    free(data);
    if (!ok) {
        char m[4400];
        snprintf(m, sizeof(m), "%s: %s", path, err);
        error(m);
        return false;
    }
    d->path = path;
    d->saved = d->changes;
    d->blank = false;
    char m[400];
    if (d->main.pic.nlayers() > 1 || warn[0])
        snprintf(m, sizeof(m), "Saved %s%s%s", base_name(path),
                 d->main.pic.nlayers() > 1 ? " (layers flattened: .ttrp keeps them)" : "",
                 warn[0] ? warn : "");
    else
        snprintf(m, sizeof(m), "Saved %s", base_name(path));
    message(m);
    update_title();
    return true;
}

/* A ttrp file: everything, the scratch page and the views too. */
bool App::save_own(const char* path)
{
    Doc* d = docs_[doc_];
    FileView v, sv;
    to_file_view(d->main.view, &v);
    to_file_view(d->scratch.view, &sv);
    unsigned char* data = 0;
    size_t len = 0;
    char err[300];
    if (!save_ttrp(d->main.pic, &v, d->has_scratch ? &d->scratch.pic : 0, &sv, &data, &len,
                   err, sizeof(err))) {
        error(err);
        return false;
    }
    bool ok = write_file(path, data, len, err, sizeof(err));
    free(data);
    if (!ok) {
        char m[4400];
        snprintf(m, sizeof(m), "%s: %s", path, err);
        error(m);
        return false;
    }
    d->path = path;
    d->saved = d->changes;
    d->blank = false;
    char m[400];
    snprintf(m, sizeof(m), "Saved %s (%d layer%s)", base_name(path), d->main.pic.nlayers(),
             d->main.pic.nlayers() == 1 ? "" : "s");
    message(m);
    update_title();
    return true;
}

void App::open_dialog(bool for_save)
{
    Widget& dlg = for_save ? save_dialog_ : file_dialog_;
    if (!dlg) {
        dlg = XmCreateFileSelectionDialog(top_, (char*)(for_save ? "save" : "open"), 0, 0);
        tx::edit_fields(dlg);
        XtAddCallback(dlg, XmNokCallback, file_ok_cb, this);
        XtAddCallback(dlg, XmNcancelCallback, unmanage_cb, 0);
        XtUnmanageChild(XtNameToWidget(dlg, "Help"));
        XtVaSetValues(XtParent(dlg), XmNtitle, for_save ? "ttrp: Save As" : "ttrp: Open",
                      (char*)0);
    }
    if (for_save) {
        Doc* d = docs_[doc_];
        const char* p = !d->path.empty()             ? d->path.c_str()
                        : d->main.pic.nlayers() > 1 ? "untitled.ttrp"
                                                    : "untitled.png";
        char full[4200];
        if (*p != '/') {
            char cwd[2048];
            if (!getcwd(cwd, sizeof(cwd)))
                strcpy(cwd, "/");
            snprintf(full, sizeof(full), "%s/%s", cwd, p);
        } else {
            snprintf(full, sizeof(full), "%s", p);
        }
        XmTextFieldSetString(XtNameToWidget(dlg, "Text"), full);
    }
    XtManageChild(dlg);
}

/* A file dialog of its own for each use, made the first time; pattern
 * (as "*.bdf") or 0 for all files. */
void App::file_dialog(Widget* dlg, const char* name, const char* title, const char* pattern)
{
    if (!*dlg) {
        *dlg = XmCreateFileSelectionDialog(top_, (char*)name, 0, 0);
        tx::edit_fields(*dlg);
        XtAddCallback(*dlg, XmNokCallback, file_ok_cb, this);
        XtAddCallback(*dlg, XmNcancelCallback, unmanage_cb, 0);
        XtUnmanageChild(XtNameToWidget(*dlg, "Help"));
        XtVaSetValues(XtParent(*dlg), XmNtitle, title, (char*)0);
        if (pattern) {
            XmString p = xms(pattern);
            XtVaSetValues(*dlg, XmNpattern, p, (char*)0);
            XmStringFree(p);
        }
    }
    XtManageChild(*dlg);
}

void App::file_chosen(Widget dialog, const char* path)
{
    if (!path || !*path || path[strlen(path) - 1] == '/')
        return;
    if (dialog == brush_open_ || dialog == brush_save_) {
        brush_file(dialog == brush_save_, path);
        return;
    }
    if (dialog == font_dialog_) {
        font_file(path);
        return;
    }
    if (dialog == import_dialog_) {
        import_cells(path);
        return;
    }
    if (dialog == export_dialog_) {
        export_cells(path);
        return;
    }
    if (dialog == file_dialog_) {
        char err[300];
        if (!open_file(path, err, sizeof(err))) {
            char m[4600];
            snprintf(m, sizeof(m), "%s:\n%s", path, err);
            error(m);
        }
        return;
    }
    if (save(path))
        do_pending();
    else
        pending_ = P_NONE;
}

/* Unsaved changes: Save, Discard or Cancel; then 'then'. */
void App::ask_save(int then)
{
    pending_ = then;
    if (!docs_[doc_]->modified()) {
        do_pending();
        return;
    }
    if (!question_) {
        question_ = XmCreateQuestionDialog(top_, (char*)"question", 0, 0);
        XmString ok = xms("Save"), cancel = xms("Cancel"), help = xms("Discard");
        XtVaSetValues(question_, XmNokLabelString, ok, XmNcancelLabelString, cancel,
                      XmNhelpLabelString, help, XmNdialogStyle,
                      XmDIALOG_FULL_APPLICATION_MODAL, (char*)0);
        XmStringFree(ok);
        XmStringFree(cancel);
        XmStringFree(help);
        XtAddCallback(question_, XmNokCallback, question_cb, this);
        XtAddCallback(question_, XmNcancelCallback, question_cb, this);
        XtAddCallback(question_, XmNhelpCallback, question_cb, this);
        XtVaSetValues(XtParent(question_), XmNtitle, "ttrp", (char*)0);
    }
    Doc* d = docs_[doc_];
    char m[4300];
    snprintf(m, sizeof(m), "%s has changes that are not saved.",
             d->path.empty() ? "The picture" : base_name(d->path.c_str()));
    XmString s = xms(m);
    XtVaSetValues(question_, XmNmessageString, s, (char*)0);
    XmStringFree(s);
    XtManageChild(question_);
}

void App::question_answer(int answer)
{
    if (answer == 0) {          /* Cancel */
        pending_ = P_NONE;
        return;
    }
    if (answer == 2) {          /* Discard */
        docs_[doc_]->saved = docs_[doc_]->changes;
        do_pending();
        return;
    }
    Doc* d = docs_[doc_];
    if (d->path.empty())
        open_dialog(true);      /* the pending action follows the save */
    else if (save(d->path.c_str()))
        do_pending();
    else
        pending_ = P_NONE;
}

void App::do_pending()
{
    int p = pending_;
    pending_ = P_NONE;
    if (p == P_CLOSE) {
        close_doc();
    } else if (p == P_QUIT) {
        /* The next one with changes asks too. */
        close_doc();
        for (int i = 0; i < docs_.size(); i++)
            if (docs_[i]->modified()) {
                show_doc(i);
                ask_save(P_QUIT);
                return;
            }
        exit(0);
    }
}

void App::close_doc()
{
    tools_.cancel();
    move_pic_ = 0;
    ui_view_->set_picture(0);
    delete docs_[doc_];
    docs_.remove_at(doc_);
    if (docs_.size() == 0) {
        if (pending_ == P_NONE) {
            doc_ = -1;
            new_picture(opt_.new_w, opt_.new_h, opt_.new_rgb, false);
        }
        return;
    }
    show_doc(doc_ < docs_.size() ? doc_ : docs_.size() - 1);
}

void App::new_dialog()
{
    if (!new_dialog_) {
        new_dialog_ = XmCreatePromptDialog(top_, (char*)"newPicture", 0, 0);
        tx::edit_fields(new_dialog_);
        XtUnmanageChild(XtNameToWidget(new_dialog_, "Help"));
        XtUnmanageChild(XtNameToWidget(new_dialog_, "Text"));
        XtUnmanageChild(XtNameToWidget(new_dialog_, "Selection"));
        Widget rc = XtVaCreateManagedWidget("fields", xmRowColumnWidgetClass, new_dialog_,
                                            XmNorientation, XmHORIZONTAL, XmNpacking,
                                            XmPACK_COLUMN, XmNnumColumns, 4, XmNisAligned,
                                            True, (char*)0);
        XtVaCreateManagedWidget("Width:", xmLabelWidgetClass, rc, (char*)0);
        new_w_ = XtVaCreateManagedWidget("width", xmTextFieldWidgetClass, rc, XmNcolumns, 6,
                                         (char*)0);
        tx::edit_field(new_w_);
        XtVaCreateManagedWidget("Height:", xmLabelWidgetClass, rc, (char*)0);
        new_h_ = XtVaCreateManagedWidget("height", xmTextFieldWidgetClass, rc, XmNcolumns, 6,
                                         (char*)0);
        tx::edit_field(new_h_);
        XtVaCreateManagedWidget("Colours:", xmLabelWidgetClass, rc, (char*)0);
        XmString l = xms("RGB (true colour)");
        new_rgb_ = XtVaCreateManagedWidget("rgb", xmToggleButtonWidgetClass, rc, XmNlabelString,
                                           l, (char*)0);
        XmStringFree(l);
        XtVaCreateManagedWidget("Background:", xmLabelWidgetClass, rc, (char*)0);
        l = xms("Clear (transparent)");
        new_clear_ = XtVaCreateManagedWidget("clear", xmToggleButtonWidgetClass, rc,
                                             XmNlabelString, l, (char*)0);
        XmStringFree(l);
        XtAddCallback(new_dialog_, XmNokCallback, new_ok_cb, this);
        XtAddCallback(new_dialog_, XmNcancelCallback, unmanage_cb, 0);
        XtVaSetValues(XtParent(new_dialog_), XmNtitle, "ttrp: New Picture", (char*)0);
    }
    Picture& p = docs_[doc_]->main.pic;
    char b[20];
    sprintf(b, "%d", p.width());
    XmTextFieldSetString(new_w_, b);
    sprintf(b, "%d", p.height());
    XmTextFieldSetString(new_h_, b);
    XmToggleButtonSetState(new_rgb_, p.mode() == MODE_RGB ? True : False, False);
    XmToggleButtonSetState(new_clear_, st_.bg.clear ? True : False, False);
    XtManageChild(new_dialog_);
}

void App::new_dialog_ok()
{
    char* ws = XmTextFieldGetString(new_w_);
    char* hs = XmTextFieldGetString(new_h_);
    int w = atoi(ws), h = atoi(hs);
    XtFree(ws);
    XtFree(hs);
    if (w < 1 || h < 1 || w > k_max_side || h > k_max_side) {
        char m[100];
        sprintf(m, "A picture is 1 to %d pixels each way.", k_max_side);
        error(m);
        return;
    }
    new_picture(w, h, XmToggleButtonGetState(new_rgb_) == True,
                XmToggleButtonGetState(new_clear_) == True);
}

/* ---- Picture > To RGB, To Indexed -------------------------------------- */

void App::indexed_dialog()
{
    if (!ix_dialog_) {
        ix_dialog_ = XmCreatePromptDialog(top_, (char*)"toIndexed", 0, 0);
        tx::edit_fields(ix_dialog_);
        XtUnmanageChild(XtNameToWidget(ix_dialog_, "Help"));
        XtUnmanageChild(XtNameToWidget(ix_dialog_, "Text"));
        XtUnmanageChild(XtNameToWidget(ix_dialog_, "Selection"));
        Widget col = XtVaCreateManagedWidget("fields", xmRowColumnWidgetClass, ix_dialog_,
                                             XmNorientation, XmVERTICAL, (char*)0);
        XtVaCreateManagedWidget("Palette:", xmLabelWidgetClass, col, (char*)0);
        Widget pal = XtVaCreateManagedWidget("palette", xmRowColumnWidgetClass, col,
                                             XmNorientation, XmVERTICAL, XmNradioBehavior,
                                             True, (char*)0);
        XmString l = xms("A palette of the picture's colours");
        ix_quant_ = XtVaCreateManagedWidget("quant", xmToggleButtonWidgetClass, pal,
                                            XmNlabelString, l, XmNindicatorType,
                                            XmONE_OF_MANY, XmNset, True, (char*)0);
        XmStringFree(l);
        l = xms("The palette as it is (the swatches)");
        XtVaCreateManagedWidget("map", xmToggleButtonWidgetClass, pal, XmNlabelString, l,
                                XmNindicatorType, XmONE_OF_MANY, (char*)0);
        XmStringFree(l);
        Widget row = XtVaCreateManagedWidget("count", xmRowColumnWidgetClass, col,
                                             XmNorientation, XmHORIZONTAL, (char*)0);
        XtVaCreateManagedWidget("Colours, at most:", xmLabelWidgetClass, row, (char*)0);
        ix_n_ = XtVaCreateManagedWidget("colours", xmTextFieldWidgetClass, row, XmNcolumns, 4,
                                        XmNvalue, "256", (char*)0);
        tx::edit_field(ix_n_);
        XtVaCreateManagedWidget("Dither:", xmLabelWidgetClass, col, (char*)0);
        Widget dith = XtVaCreateManagedWidget("dither", xmRowColumnWidgetClass, col,
                                              XmNorientation, XmHORIZONTAL, XmNradioBehavior,
                                              True, (char*)0);
        static const char* const names[3] = { "None", "Ordered", "Floyd-Steinberg" };
        for (int k = 0; k < 3; k++) {
            l = xms(names[k]);
            ix_dither_[k] = XtVaCreateManagedWidget(names[k], xmToggleButtonWidgetClass, dith,
                                                    XmNlabelString, l, XmNindicatorType,
                                                    XmONE_OF_MANY, XmNset, k == 0, (char*)0);
            XmStringFree(l);
        }
        XtAddCallback(ix_dialog_, XmNokCallback, indexed_ok_cb, this);
        XtAddCallback(ix_dialog_, XmNcancelCallback, unmanage_cb, 0);
        XtVaSetValues(XtParent(ix_dialog_), XmNtitle, "ttrp: To Indexed", (char*)0);
    }
    XtManageChild(ix_dialog_);
}

void App::indexed_dialog_ok()
{
    Picture& p = docs_[doc_]->main.pic;
    if (p.mode() != MODE_RGB)
        return;
    int dither = ti::DITHER_NONE;
    for (int k = 0; k < 3; k++)
        if (XmToggleButtonGetState(ix_dither_[k]))
            dither = k == 0 ? ti::DITHER_NONE : k == 1 ? ti::DITHER_ORDERED : ti::DITHER_FS;
    Colors to = p.colors;
    if (XmToggleButtonGetState(ix_quant_)) {
        char* t = XmTextFieldGetString(ix_n_);
        int n = atoi(t);
        XtFree(t);
        if (n < 2 || n > 256) {
            error("The colours are 2 to 256.");
            return;
        }
        ti::Palette q;
        bool exact = false;
        if (!p.quantize(n, &q, &exact)) {
            error("Not enough memory to count the colours.");
            return;
        }
        /* Every colour has its entry: a dither would only add noise. */
        if (exact)
            dither = ti::DITHER_NONE;
        if (q.n > 0) {
            /* A new palette: the old ranges mean nothing in it. */
            to.pal = q;
            to.nranges = 0;
        }
    }
    change_mode(MODE_INDEXED, to, dither, "To Indexed");
}

void App::change_mode(Mode m, const Colors& c, int dither, const char* what)
{
    settle();
    tools_.cancel();
    if (m == MODE_RGB)
        set_cycling(false);
    Doc* d = docs_[doc_];
    Page* pages[2] = { &d->main, d->has_scratch ? &d->scratch : 0 };
    for (int k = 0; k < 2; k++) {
        if (!pages[k])
            continue;
        Picture& p = pages[k]->pic;
        p.undo.begin(what);
        bool ok = p.change_mode(m, c, dither);
        p.undo.end();
        if (!ok) {
            /* The step is empty, or (the scratch page) undoes alone. */
            error("Not enough memory to change the picture's mode.");
            break;
        }
        if (&p == &d->page().pic)
            d->changes++;
    }
    d->blank = false;
    Picture& p = d->page().pic;
    /* FG and BG: the nearest entries to their colours, or the colours. */
    if (p.mode() == MODE_INDEXED) {
        int hi = p.colors.pal.n > 0 ? p.colors.pal.n - 1 : 255;
        st_.fg.index = nearest_entry(p.colors, st_.fg.rgba[0], st_.fg.rgba[1], st_.fg.rgba[2],
                                     0, hi);
        st_.bg.index = nearest_entry(p.colors, st_.bg.rgba[0], st_.bg.rgba[1], st_.bg.rgba[2],
                                     0, hi);
    }
    if (use_cut_ && cut_.width() > 0 && cut_.convert(p.mode(), cut_colors_, p.colors))
        cut_colors_ = p.colors;
    page_changed();
    char msg[80];
    snprintf(msg, sizeof(msg), "%s: %d colours", what,
             p.mode() == MODE_INDEXED ? (p.colors.pal.n > 0 ? p.colors.pal.n : 256) : 0);
    message(p.mode() == MODE_INDEXED ? msg : "To RGB: every colour kept");
    update_title();
}

void App::rotate_dialog()
{
    prompt(PK_ROTATE, "ttrp: Rotate Brush", "Rotate the brush by degrees (clockwise):", "");
}

/* A question with one line of answer; prompt_ok() does what 'kind'
 * asks with it. */
void App::prompt(int kind, const char* title, const char* label, const char* initial)
{
    if (!prompt_) {
        prompt_ = XmCreatePromptDialog(top_, (char*)"prompt", 0, 0);
        tx::edit_fields(prompt_);
        XtUnmanageChild(XtNameToWidget(prompt_, "Help"));
        XtAddCallback(prompt_, XmNokCallback, prompt_ok_cb, this);
        XtAddCallback(prompt_, XmNcancelCallback, unmanage_cb, 0);
    }
    prompt_kind_ = kind;
    XmString l = xms(label);
    XtVaSetValues(prompt_, XmNselectionLabelString, l, (char*)0);
    XmStringFree(l);
    XtVaSetValues(XtParent(prompt_), XmNtitle, title, (char*)0);
    Widget t = XtNameToWidget(prompt_, "Text");
    XmTextFieldSetString(t, (char*)initial);
    XtManageChild(prompt_);
    /* Typing replaces it. */
    XmTextFieldSetSelection(t, 0, XmTextFieldGetLastPosition(t),
                            XtLastTimestampProcessed(XtDisplay(t)));
    XmTextFieldSetInsertionPosition(t, XmTextFieldGetLastPosition(t));
}

void App::prompt_ok(const char* text)
{
    switch (prompt_kind_) {
    case PK_ROTATE: {
        double deg = atof(text);
        if (deg == 0)
            return;
        editable_brush().rotate(deg);
        brush_changed();
        break;
    }
    case PK_SCALE: {
        int w = 0, h = 0;
        if (sscanf(text, "%d%*[ xX,]%d", &w, &h) != 2 || w < 1 || h < 1 || w > 4096 ||
            h > 4096) {
            error("The size is the width and height in pixels, as 32x24.");
            return;
        }
        editable_brush().scale(w, h);
        brush_changed();
        break;
    }
    case PK_GROW:
    case PK_SHRINK:
    case PK_BORDER: {
        Page& pg = docs_[doc_]->page();
        int n = atoi(text);
        if (n < 1 || !pg.has_sel)
            return;
        if (n > 1000)
            n = 1000;
        if (prompt_kind_ == PK_GROW)
            pg.sel.grow(n);
        else if (prompt_kind_ == PK_SHRINK)
            pg.sel.shrink(n);
        else
            pg.sel.border(n);
        selection_changed();
        break;
    }
    case PK_RENAME: {
        Picture& p = docs_[doc_]->page().pic;
        int i = rename_layer_;
        if (i < 0 || i >= p.nlayers() || !strcmp(p.layer(i)->name, text))
            return;
        p.undo.begin("Rename layer");
        p.undo.save_layers();
        snprintf(p.layer(i)->name, sizeof(p.layer(i)->name), "%s", text);
        p.undo.end();
        layer_done("Rename layer");
        break;
    }
    case PK_COMMAND: fx_filter(text); break;
    default:
        break;
    }
    canvas_->flush();
}

/* ---- input ------------------------------------------------------------- */

bool App::key_command(KeySym ks, unsigned state, int* cmd) const
{
    int mods = ((state & ShiftMask) ? M_SHIFT : 0) | ((state & ControlMask) ? M_CTRL : 0) |
               ((state & Mod1Mask) ? M_ALT : 0);
    for (int i = 0; i < k_nkeys; i++) {
        const KeyBinding& k = k_keys[i];
        if (k.ks != ks)
            continue;
        int want = k.mods & ~M_ANY;
        int have = (k.mods & M_ANY) ? mods & ~M_SHIFT : mods;
        if (want == have) {
            *cmd = k.cmd;
            return true;
        }
    }
    return false;
}

void App::key(XEvent* ev)
{
    /* By the key, not the character it types (section 2). */
    KeySym ks = XLookupKeysym(&ev->xkey, 0);
    if (ev->type == KeyRelease) {
        if (ks == XK_space) {
            /* Not the key's auto-repeat: a release followed at once by a
             * press. */
            Display* dpy = ev->xkey.display;
            if (XEventsQueued(dpy, QueuedAfterReading)) {
                XEvent next;
                XPeekEvent(dpy, &next);
                if (next.type == KeyPress && next.xkey.keycode == ev->xkey.keycode &&
                    next.xkey.time == ev->xkey.time)
                    return;
            }
            space_ = false;
        }
        return;
    }
    if (ks == XK_space) {
        space_ = true;
        return;
    }
    int cmd;
    if (key_command(ks, ev->xkey.state, &cmd))
        command(cmd);
}

void App::snap(int* x, int* y) const
{
    const Grid& g = *shown_grid();
    if (!snap_ || g.w <= 0 || g.h <= 0)
        return;
    /* To the cells' corners (the gaps' far side too). */
    int sx = g.w + g.gap_x, sy = g.h + g.gap_y;
    int bx = g.x + floor_div(*x - g.x + sx / 2, sx) * sx;
    int by = g.y + floor_div(*y - g.y + sy / 2, sy) * sy;
    if (g.gap_x && abs(*x - (bx - g.gap_x)) < abs(*x - bx))
        bx -= g.gap_x;
    if (g.gap_y && abs(*y - (by - g.gap_y)) < abs(*y - by))
        by -= g.gap_y;
    *x = bx;
    *y = by;
}

/* The grid snap and the grid lines use: the picture's sprite grid, else
 * 8 x 8. */
const Grid* App::shown_grid() const
{
    if (doc_ >= 0 && docs_[doc_]->page().pic.grid.on())
        return &docs_[doc_]->page().pic.grid;
    return &grid_;
}

/* A window point as a tool's picture point: through the view the drag
 * began in, snapped to the grid. */
void App::tool_point(int wx, int wy, int* px, int* py) const
{
    const ViewGeom& g = canvas_->geom(press_view_ == VIEW_MAG && canvas_->magnifier() ? VIEW_MAG
                                                                                    : VIEW_MAIN);
    *px = g.to_pic_x(wx);
    *py = g.to_pic_y(wy);
    snap(px, py);
}

/* TTRP_TRACE=1: a line on stderr for each drag in the window, from the
 * press to the release: the events handled, the time spent on them
 * (and waiting for the server), the slowest, the window pixels drawn,
 * and how far the program was behind the pointer at the release. */
namespace {

double trace_now()
{
    struct timeval t;
    gettimeofday(&t, 0);
    return (double)(t.tv_sec % 1000000) * 1000.0 + t.tv_usec / 1000.0;
}

struct Trace {
    bool on;
    double wall0, busy, worst, px0, wait0;
    unsigned long time0;
    long events;
    Trace() : on(getenv("TTRP_TRACE") != 0), wall0(0), busy(0), worst(0), px0(0), wait0(0),
              time0(0), events(0)
    {
    }
};
Trace g_trace;

} /* namespace */

void App::canvas_input(XEvent* ev)
{
    if (!g_trace.on) {
        handle_input(ev);
        return;
    }
    Trace& t = g_trace;
    double in = trace_now();
    if (ev->type == ButtonPress) {
        t.wall0 = in;
        t.time0 = ev->xbutton.time;
        t.busy = t.worst = 0;
        t.events = 0;
        t.px0 = canvas_->drawn_px();
        t.wait0 = canvas_->wait_ms();
    }
    handle_input(ev);
    double d = trace_now() - in;
    t.busy += d;
    if (d > t.worst)
        t.worst = d;
    t.events++;
    if (ev->type == ButtonRelease)
        fprintf(stderr,
                "ttrp: %ld events, %.0f ms (%.0f waiting for the server), slowest %.1f ms, "
                "%.1f M pixels drawn, %.0f ms behind at the release\n",
                t.events, t.busy, canvas_->wait_ms() - t.wait0, t.worst,
                (canvas_->drawn_px() - t.px0) / 1e6,
                (in - t.wall0) - (double)(ev->xbutton.time - t.time0));
}

void App::handle_input(XEvent* ev)
{
    if (doc_ < 0)
        return;
    if (fx_busy() && ev->type != KeyPress && ev->type != KeyRelease) {
        if (ev->type == ButtonPress)
            message("An effect is running: Esc stops it");
        return;
    }
    /* Where only the latest position counts, the motion queued after
     * this one replaces it (only what is next: a release stays after). */
    XEvent latest;
    if (ev->type == MotionNotify && !tools_.every_point()) {
        Display* dpy = ev->xany.display;
        latest = *ev;
        while (XEventsQueued(dpy, QueuedAfterReading) > 0) {
            XEvent next;
            XPeekEvent(dpy, &next);
            if (next.type != MotionNotify || next.xmotion.window != latest.xmotion.window)
                break;
            XNextEvent(dpy, &latest);
        }
        ev = &latest;
    }
    /* The UI first, unless a tool or a pan is dragging. */
    if (!tools_.busy() && !panning_ && ui_view_->input(ev)) {
        if (ev->type == MotionNotify || ev->type == ButtonPress) {
            canvas_->set_arrow(true);
            canvas_->pointer(0, 0, false);
            update_status();
        }
        canvas_->flush_soon();
        return;
    }
    if (ev->type == MotionNotify || ev->type == EnterNotify)
        canvas_->set_arrow(false);
    switch (ev->type) {
    case KeyPress:
    case KeyRelease:
        key(ev);
        break;
    case ButtonPress: {
        int b = ev->xbutton.button;
        int wx = ev->xbutton.x, wy = ev->xbutton.y;
        bool shift = (ev->xbutton.state & ShiftMask) != 0;
        if (b == 4 || b == 5) {
            if (shift)
                command(b == 4 ? C_BRUSH_BIGGER : C_BRUSH_SMALLER);
            else
                canvas_->zoom_at(b == 4 ? 1 : -1, wx, wy);
            break;
        }
        if (b == 2 || (b == 1 && space_)) {
            panning_ = true;
            pan_x_ = wx;
            pan_y_ = wy;
            const PageView& pv = docs_[doc_]->page().view;
            pan_mag_ = canvas_->view_at(wx, wy) == VIEW_MAG;
            pan_cx_ = pv.mag_cx;
            pan_cy_ = pv.mag_cy;
            break;
        }
        if (b != 1 && b != 3)
            break;
        int v = canvas_->view_at(wx, wy);
        if (v == VIEW_NONE)
            break;
        if (!tools_.busy())
            press_view_ = v;
        if (!tools_.busy() && choose_slot(wx, wy, v))
            break;
        const ViewGeom& g = canvas_->geom(press_view_);
        int near = g.den * 4 / g.num;
        tools_.set_near(near);
        int px, py;
        tool_point(wx, wy, &px, &py);
        bool dbl = ev->xbutton.time - last_press_ < 400 && abs(px - last_px_) <= near &&
                   abs(py - last_py_) <= near;
        last_press_ = ev->xbutton.time;
        last_px_ = px;
        last_py_ = py;
        message_ = "";
        tools_.press(px, py, b, shift, (ev->xbutton.state & ControlMask) != 0, dbl);
        break;
    }
    case MotionNotify: {
        int wx = ev->xmotion.x, wy = ev->xmotion.y;
        if (panning_ && pan_mag_) {
            /* The picture follows the pointer: a picture pixel for each
             * magnified pixel dragged, counted from the press. */
            Picture& pic = docs_[doc_]->page().pic;
            int z = canvas_->mag_zoom();
            int cx = pan_cx_ - floor_div(wx - pan_x_, z), cy = pan_cy_ - floor_div(wy - pan_y_, z);
            cx = cx < 0 ? 0 : cx >= pic.width() ? pic.width() - 1 : cx;
            cy = cy < 0 ? 0 : cy >= pic.height() ? pic.height() - 1 : cy;
            const PageView& pv = docs_[doc_]->page().view;
            if (cx != pv.mag_cx || cy != pv.mag_cy)
                canvas_->mag_centre(cx, cy);
            break;
        }
        if (panning_) {
            canvas_->pan(wx - pan_x_, wy - pan_y_);
            pan_x_ = wx;
            pan_y_ = wy;
            break;
        }
        int px, py;
        tool_point(wx, wy, &px, &py);
        if (!tools_.busy()) {
            int v = canvas_->view_at(wx, wy);
            if (v != VIEW_NONE) {
                const ViewGeom& g = canvas_->geom(v);
                px = g.to_pic_x(wx);
                py = g.to_pic_y(wy);
                snap(&px, &py);
            }
        }
        canvas_->pointer(wx, wy, true);
        tools_.motion(px, py, (ev->xmotion.state & ShiftMask) != 0);
        update_status();
        break;
    }
    case ButtonRelease: {
        int b = ev->xbutton.button;
        if (panning_ && (b == 1 || b == 2)) {
            panning_ = false;
            break;
        }
        int px, py;
        tool_point(ev->xbutton.x, ev->xbutton.y, &px, &py);
        tools_.release(px, py, b, (ev->xbutton.state & ShiftMask) != 0);
        update_status();
        break;
    }
    case EnterNotify:
        canvas_->pointer(ev->xcrossing.x, ev->xcrossing.y, true);
        break;
    case LeaveNotify:
        canvas_->pointer(0, 0, false);
        update_status();
        break;
    default:
        break;
    }
    canvas_->flush_soon();
}

/* ---- ToolsHost --------------------------------------------------------- */

Picture* App::tools_picture()
{
    return doc_ >= 0 ? &docs_[doc_]->page().pic : 0;
}

const PaintState& App::tools_state()
{
    Picture& p = docs_[doc_]->page().pic;
    /* Mirrors through the middle of the picture, or of the cell in the
     * sprite view. */
    const Rect& c = st_.clip;
    st_.sym.cx2 = c.empty() ? p.width() : 2 * c.x + c.w;
    st_.sym.cy2 = c.empty() ? p.height() : 2 * c.y + c.h;
    st_.seed = st_.seed * 1103515245UL + 12345UL;
    return st_;
}

void App::tools_damage(const Rect& r)
{
    canvas_->damage(r);
}

void App::tools_changed()
{
    Doc* d = docs_[doc_];
    d->changes++;
    d->blank = false;
    ui_view_->sheet_changed();
    update_title();
    update_menus();
}

void App::tools_marquee(const Rect& r)
{
    canvas_->set_marquee(r);
}

void App::tools_picked(int x, int y, int button)
{
    Picture& p = docs_[doc_]->page().pic;
    if (canvas_->source(x, y, &x, &y)) {
        unsigned char px[4];
        p.composite_pixel(x, y, px);
        if (p.mode() == MODE_INDEXED && px[1])
            set_colour(button != 3, px[0]);
        else if (p.mode() == MODE_INDEXED)
            set_clear(button != 3);
        else
            set_colour_rgba(button != 3, px);
    }
    set_tool(prev_tool_);
}

void App::tools_cut(const Rect& r0, bool right)
{
    Picture& p = docs_[doc_]->page().pic;
    Rect r = r0;
    r.clip(p.bounds());
    if (r.empty() || !cut_.cut(p, 0, r, 0)) {
        set_tool(prev_tool_);
        return;
    }
    cut_.set_handle(cut_.width() / 2, cut_.height() / 2);
    cut_colors_ = p.colors;
    use_cut_ = true;
    if (right) {
        /* DPaint: the right button cuts and clears to BG. */
        PaintState ps = st_;
        ps.mode = DM_REPLACE;
        ps.fill = FillSettings();
        ps.selection = 0;
        Painter pt(p, ps, true);
        pt.begin("Cut");
        pt.fill_rect(r);
        pt.end();
        canvas_->damage(pt.dirty());
        tools_changed();
    }
    char m[80];
    sprintf(m, "Brush %dx%d", cut_.width(), cut_.height());
    message(m);
    set_tool(prev_tool_);
}

void App::tools_timer(bool on)
{
    if (timer_) {
        XtRemoveTimeOut(timer_);
        timer_ = 0;
    }
    if (on)
        timer_ = XtAppAddTimeOut(XtWidgetToApplicationContext(top_), 40, timer_cb, this);
}

void App::timer_tick()
{
    timer_ = 0;
    tools_.tick();
    canvas_->flush();
    if (tools_.busy() && tools_.tool() == T_AIRBRUSH)
        timer_ = XtAppAddTimeOut(XtWidgetToApplicationContext(top_), 40, timer_cb, this);
}

/* ---- UiHost: the toolbox's swatches ----------------------------------- */

void App::swatch_entry(int i, int button, bool double_click)
{
    if (double_click) {
        ui_view_->open_palette(i);
        return;
    }
    set_colour(button != 3, i);
    canvas_->flush();
    update_status();
}

void App::swatch_brush(int shape, int size)
{
    brush_shape_ = shape;
    brush_size_ = size;
    use_cut_ = false;
    brush_changed();
}

void App::swatch_clear(int button)
{
    set_clear(button != 3);
}

/* FG or BG clear: painting with it erases. */
void App::set_clear(bool fg)
{
    Colour& c = fg ? st_.fg : st_.bg;
    c.clear = true;
    if (docs_[doc_]->page().pic.mode() == MODE_RGB)
        c.rgba[0] = c.rgba[1] = c.rgba[2] = c.rgba[3] = 0;
    message(fg ? "FG is clear: painting erases" : "BG is clear: the right button erases");
    update_brush();
}

void App::swatch_swap()
{
    Colour t = st_.fg;
    st_.fg = st_.bg;
    st_.bg = t;
    brush_changed();
}

/* ---- commands ---------------------------------------------------------- */

/* The Sprite menu's commands and the cell keys; false if c is not one. */
bool App::sprite_command(int c)
{
    SpriteView& s = docs_[doc_]->page().view.sprite;
    if (c >= C_ARRANGE && c < C_ARRANGE + ARR_COUNT) {
        set_arrange(c - C_ARRANGE);
        return true;
    }
    if (c >= C_ONION && c < C_ONION + 4) {
        s.onion = c - C_ONION;
        canvas_->sprite_changed();
        if (s.onion && !canvas_->sprite())
            message("The onion skin shows in the sprite view (Ctrl+T)");
        update_menus();
        return true;
    }
    switch (c) {
    case C_SPRITE: set_sprite(!s.on || !canvas_->sprite()); break;
    case C_SPRITE_GRID: grid_dialog(); break;
    case C_DIM:
        s.dim = !s.dim;
        canvas_->sprite_changed();
        update_menus();
        break;
    case C_CELL_PREV: step_cell(0, 0, -1); break;
    case C_CELL_NEXT: step_cell(0, 0, 1); break;
    case C_CELL_LEFT: step_cell(-1, 0, 0); break;
    case C_CELL_RIGHT: step_cell(1, 0, 0); break;
    case C_CELL_UP: step_cell(0, -1, 0); break;
    case C_CELL_DOWN: step_cell(0, 1, 0); break;
    case C_SHEET: sprite_pane(PANE_SHEET, !ui_view_->pane_shown(PANE_SHEET)); break;
    case C_PREVIEW: sprite_pane(PANE_PREVIEW, !ui_view_->pane_shown(PANE_PREVIEW)); break;
    case C_CELLS_IMPORT:
        file_dialog(&import_dialog_, "importCells", "ttrp: Import Cells (the first file)", 0);
        break;
    case C_CELLS_EXPORT:
        if (!docs_[doc_]->page().pic.grid.on()) {
            message("Set the grid first: Sprite > Grid...");
            break;
        }
        file_dialog(&export_dialog_, "exportCells", "ttrp: Export Cells (name_000.png ...)", 0);
        break;
    default: return false;
    }
    return true;
}

void App::command(int c)
{
    if (doc_ < 0)
        return;
    if (fx_busy()) {
        /* An external effect is at work on the picture. */
        if (c == C_ESC) {
            fx_stop();
            message("Stopped");
        } else {
            message("An effect is running: Esc stops it");
        }
        return;
    }
    Doc* d = docs_[doc_];
    Picture& p = d->page().pic;
    if (c == C_FX_COMMAND) {
        settle();
        prompt(PK_COMMAND, "ttrp: Filter Through Command",
               "A /bin/sh command line. The selection (else the sprite's cell,\n"
               "else the layer) goes to its standard input as PAM, and it\n"
               "writes the result in any format ttrp reads. For example:\n"
               "    magick pam:- -charcoal 1 pam:-",
               fx_last_command());
        return;
    }
    if (fx_command(c)) {
        canvas_->flush();
        update_status();
        return;
    }
    if (c == C_TOOL + T_CUT && d->page().has_sel) {
        /* b with a selection: the brush is the selection, at once. */
        cut_selection_brush();
        return;
    }
    if (c >= C_TOOL && c < C_TOOL + T_COUNT) {
        set_tool(c - C_TOOL);
        update_menus();
        return;
    }
    if (c >= C_MODE && c < C_MODE + DM_COUNT) {
        st_.mode = c - C_MODE;
        update_brush();
        update_menus();
        update_status();
        return;
    }
    if (c >= C_SYM_KIND && c < C_SYM_KIND + 8) {
        symmetry(c - C_SYM_KIND);
        return;
    }
    if (sprite_command(c)) {
        canvas_->flush();
        update_status();
        return;
    }
    if (c >= C_SCHEME && c <= C_SCHEME_END) {
        ui_view_->set_scheme(c - C_SCHEME);
        view_colors();
        update_brush();
        canvas_->redraw();
        update_menus();
        return;
    }
    switch (c) {
    case C_NEW: new_dialog(); break;
    case C_OPEN: open_dialog(false); break;
    case C_SAVE:
        settle();
        if (d->path.empty() || d->cur == 1)
            open_dialog(true);
        else
            save(d->path.c_str());
        break;
    case C_SAVE_AS: settle(); open_dialog(true); break;
    case C_CLOSE: settle(); ask_save(P_CLOSE); break;
    case C_QUIT: {
        settle();
        for (int i = 0; i < docs_.size(); i++)
            if (docs_[i]->modified()) {
                show_doc(i);
                ask_save(P_QUIT);
                return;
            }
        exit(0);
    }
    case C_UNDO: undo_redo(false); break;
    case C_REDO: undo_redo(true); break;
    case C_CLEAR: {
        settle();
        Painter pt(p, st_, false);
        pt.clear_to(st_.bg);
        canvas_->damage(pt.dirty());
        tools_changed();
        break;
    }
    case C_BRUSH_BIGGER:
    case C_BRUSH_SMALLER:
    {
        int s = brush_size_ + (c == C_BRUSH_BIGGER ? 1 : -1);
        if (s >= 1 && s <= 32)
            brush_size_ = s;
        use_cut_ = false;
        brush_changed();
        break;
    }
    case C_BRUSH_ROUND: brush_shape_ = SHAPE_ROUND; use_cut_ = false; brush_changed(); break;
    case C_BRUSH_SQUARE: brush_shape_ = SHAPE_SQUARE; use_cut_ = false; brush_changed(); break;
    case C_BRUSH_DITHER: brush_shape_ = SHAPE_DITHER; use_cut_ = false; brush_changed(); break;
    case C_BRUSH_DOT:
        brush_shape_ = SHAPE_ROUND;
        brush_size_ = 1;
        use_cut_ = false;
        brush_changed();
        break;
    case C_BRUSH_RESTORE: use_cut_ = false; brush_changed(); break;
    case C_FLIP_X: editable_brush().flip_x(); brush_changed(); break;
    case C_FLIP_Y: editable_brush().flip_y(); brush_changed(); break;
    case C_TURN: editable_brush().rotate90(); brush_changed(); break;
    case C_ROTATE: rotate_dialog(); break;
    case C_HALVE:
        if (!use_cut_) {
            brush_size_ = brush_size_ > 1 ? (brush_size_ + 1) / 2 : 1;
            brush_changed();
        } else {
            cut_.halve();
            brush_changed();
        }
        break;
    case C_DOUBLE:
        if (!use_cut_) {
            brush_size_ = brush_size_ * 2 <= 32 ? brush_size_ * 2 : 32;
            brush_changed();
        } else {
            cut_.twice();
            brush_changed();
        }
        break;
    case C_OUTLINE: {
        unsigned char px[4];
        if (p.mode() == MODE_INDEXED) {
            px[0] = (unsigned char)st_.fg.index;
            px[1] = 255;
        } else {
            memcpy(px, st_.fg.rgba, 4);
        }
        editable_brush().outline(px);
        brush_changed();
        break;
    }
    case C_SCRATCH: swap_scratch(); break;
    case C_TO_SCRATCH: copy_to_scratch(); break;
    case C_TO_RGB:
        if (p.mode() == MODE_INDEXED)
            change_mode(MODE_RGB, p.colors, ti::DITHER_NONE, "To RGB");
        break;
    case C_TO_INDEXED:
        if (p.mode() == MODE_RGB)
            indexed_dialog();
        else
            message("The picture is indexed already");
        break;
    case C_NEXT_PIC:
        if (docs_.size() > 1)
            show_doc((doc_ + 1) % docs_.size());
        break;
    case C_ZOOM_IN:
    case C_ZOOM_OUT: {
        const ViewGeom& g = canvas_->geom(VIEW_MAIN);
        canvas_->zoom_at(c == C_ZOOM_IN ? 1 : -1, g.area.x + g.area.w / 2,
                         g.area.y + g.area.h / 2);
        break;
    }
    case C_ZOOM_1: canvas_->set_zoom(1, 1); break;
    case C_FIT:
        d->page().view.placed = false;
        canvas_->fit();
        break;
    case C_MAG:
    case C_MAG_CENTRE: {
        bool on = c == C_MAG_CENTRE || !canvas_->magnifier();
        int cx = p.width() / 2, cy = p.height() / 2;
        if (canvas_->pointer_in()) {
            cx = canvas_->pointer_x();
            cy = canvas_->pointer_y();
        } else if (c == C_MAG_CENTRE) {
            break;
        }
        if (c == C_MAG_CENTRE && canvas_->magnifier()) {
            canvas_->mag_centre(cx, cy);
        } else {
            canvas_->set_magnifier(on, cx, cy);
            /* In the sprite view: the cell, all of it (section 6.3). */
            if (on && c == C_MAG)
                canvas_->fit_magnifier();
        }
        update_menus();
        break;
    }
    case C_MAG_IN: canvas_->mag_zoom(1); break;
    case C_MAG_OUT: canvas_->mag_zoom(-1); break;
    case C_GRID_SNAP: {
        snap_ = !snap_;
        char m[80];
        sprintf(m, "Snap to the %dx%d grid", shown_grid()->w, shown_grid()->h);
        message(snap_ ? m : "Grid snap off");
        update_menus();
        break;
    }
    case C_GRID_SHOW:
        grid_shown_ = !grid_shown_;
        canvas_->set_grid(grid_shown_ ? shown_grid() : 0);
        canvas_->redraw();
        update_menus();
        break;
    case C_FULLSCREEN: set_fullscreen(!full_); break;
    case C_UI:
        ui_ = !ui_;
        relayout(true);
        update_menus();
        break;
    case C_TOOLBOX_LEFT:
        ui_view_->set_left(!ui_view_->left());
        canvas_resized();
        canvas_->redraw();
        update_menus();
        break;
    case C_LAYER_NEW:
    case C_LAYER_DUP:
    case C_LAYER_DEL:
    case C_LAYER_MERGE:
    case C_LAYER_FLATTEN:
    case C_LAYER_UP:
    case C_LAYER_DOWN:
    case C_LAYER_RAISE:
    case C_LAYER_LOWER:
    case C_LAYER_FROM_SEL:
        layer_op(c);
        break;
    case C_LAYER_RENAME: layer_rename(p.current()); break;
    case C_LAYER_HIDE: layer_set(p.current(), LP_VISIBLE, !p.cur()->visible, true); break;
    case C_LAYER_TO_PIC: layer_to_picture(); break;
    case C_LAYERS: layers_pane(!ui_view_->layers_shown()); break;
    case C_SYM: symmetry(st_.sym.kind == SYM_NONE ? last_sym_ : 0); break;
    case C_SYM_NEXT: {
        int k = last_sym_ + 1;
        if (k > 7)
            k = 1;
        symmetry(k);
        break;
    }
    case C_PIXEL_PERFECT:
        st_.pixel_perfect = !st_.pixel_perfect;
        update_menus();
        break;
    case C_FG_PREV: step_colour(true, -1); break;
    case C_FG_NEXT: step_colour(true, 1); break;
    case C_BG_PREV: step_colour(false, -1); break;
    case C_BG_NEXT: step_colour(false, 1); break;
    case C_PICK: set_tool(T_PICK); break;
    case C_ESC:
        /* The shape being drawn, else the selection, else the cut brush. */
        if (canvas_->highlight() >= 0) {
            canvas_->set_highlight(-1);
            message("");
        } else if (!tools_.cancel()) {
            if (d->page().has_sel) {
                select_op(SO_NONE);
            } else if (use_cut_) {
                use_cut_ = false;
                brush_changed();
            }
        }
        break;
    case C_ENTER: tools_.finish(); break;
    case C_CYCLE:
        if (!cycling_ && p.mode() != MODE_INDEXED) {
            message("Colour cycling shows indexed pictures");
            break;
        }
        if (!cycling_ && !p.colors.cycle_steps(0, cycle_shown_)) {
            message("No range cycles: set one in the palette editor (p)");
            break;
        }
        set_cycling(!cycling_);
        message(cycling_ ? "Colour cycling on" : "Colour cycling off");
        break;
    case C_PALETTE:
        ui_view_->open_palette(st_.fg.index >= 0 ? st_.fg.index : 0);
        break;
    case C_TEXT: text_dialog(); break;
    case C_SEL_ALL: select_op(SO_ALL); break;
    case C_SEL_NONE: select_op(SO_NONE); break;
    case C_SEL_INVERT: select_op(SO_INVERT); break;
    case C_SEL_LAYER: select_op(SO_LAYER); break;
    case C_SEL_GROW:
    case C_SEL_SHRINK:
    case C_SEL_BORDER:
        if (!d->page().has_sel) {
            message("Nothing is selected");
            break;
        }
        settle();
        prompt(c == C_SEL_GROW ? PK_GROW : c == C_SEL_SHRINK ? PK_SHRINK : PK_BORDER,
               "ttrp: Selection",
               c == C_SEL_GROW     ? "Grow the selection by pixels:"
               : c == C_SEL_SHRINK ? "Shrink the selection by pixels:"
                                   : "The selection's border, pixels wide:",
               "1");
        break;
    case C_CUT: copy(true); break;
    case C_COPY: copy(false); break;
    case C_PASTE: paste(false); break;
    case C_PASTE_NEW: paste(true); break;
    case C_BRUSH_SCALE: {
        char b[40];
        Brush& br = use_cut_ ? cut_ : builtin_;
        sprintf(b, "%dx%d", br.width(), br.height());
        prompt(PK_SCALE, "ttrp: Scale Brush", "The brush's new size (width x height):", b);
        break;
    }
    case C_BRUSH_TRIM:
        if (use_cut_) {
            cut_.trim();
            brush_changed();
        }
        break;
    case C_BRUSH_REMAP: remap_brush(); break;
    case C_BRUSH_LOAD: file_dialog(&brush_open_, "loadBrush", "ttrp: Load Brush", 0); break;
    case C_BRUSH_SAVE:
        if (!use_cut_) {
            message("Built-in brushes are not saved; cut one first");
            break;
        }
        file_dialog(&brush_save_, "saveBrush", "ttrp: Save Brush", 0);
        break;

    case C_PAN_LEFT:
    case C_PAN_RIGHT:
    case C_PAN_UP:
    case C_PAN_DOWN: {
        int dx = c == C_PAN_LEFT ? 1 : c == C_PAN_RIGHT ? -1 : 0;
        int dy = c == C_PAN_UP ? 1 : c == C_PAN_DOWN ? -1 : 0;
        if (tools_.floating())
            tools_.nudge(-dx, -dy);     /* the floating pixels a pixel */
        else
            canvas_->pan(dx * 64, dy * 64);
        break;
    }
    default: break;
    }
    canvas_->flush();
    update_status();
}

} /* namespace ttrp */
