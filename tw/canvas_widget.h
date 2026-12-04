/*
 * tw/canvas_widget.h - TwCanvas, a bare Motif widget for a program that
 * draws every pixel itself (ttrp's picture, palette and brushes). It may
 * have a visual and colormap that are not its parent's (TwNvisual with
 * XmNdepth and XmNcolormap, at creation): ttrp's colour index windows on
 * a desktop of another visual. Such a window is put on its shell's
 * WM_COLORMAP_WINDOWS, so the window manager installs its colormap while
 * the pointer is in it.
 *
 * Every key goes to the program (Tab and the arrows too, no Motif
 * traversal), and so do the buttons, motion, crossing and focus; a
 * button press takes the keyboard focus. The window has no background:
 * the program paints what the expose callback asks for.
 */
#ifndef TW_CANVAS_WIDGET_H
#define TW_CANVAS_WIDGET_H

#include <Xm/Xm.h>

extern WidgetClass twCanvasWidgetClass;

#define TwNvisual ((char*)"visual")
#define TwCVisual ((char*)"Visual")
#define TwNcanvasCallback ((char*)"canvasCallback")

enum {
    TW_CANVAS_INPUT = 1,        /* keys, buttons, motion, crossing, focus */
    TW_CANVAS_EXPOSE,           /* x, y, w, h: the area to paint */
    TW_CANVAS_RESIZE            /* w, h: the new size */
};

struct TwCanvasCallbackStruct {
    int reason;
    XEvent* event;
    int x, y, w, h;
};

Widget TwCreateCanvas(Widget parent, const char* name, ArgList args, Cardinal n);

#endif
