/*
 * TwCanvas: an XmPrimitive subclass that hands its events to a callback
 * (canvas_widget.h). Xt class records are C structures; this file fills
 * them in C++98, as grid_widget.cpp does.
 */
#include "canvas_widget.h"

#include <stdlib.h>
#include <string.h>
#include <X11/IntrinsicP.h>
#include <X11/StringDefs.h>
#include <X11/Xutil.h>
#include <Xm/PrimitiveP.h>
#include <Xm/XmP.h>

namespace {

struct TwCanvasPart {
    Visual* visual;             /* 0: the parent's */
    XtCallbackList callback;
};

struct TwCanvasRec {
    CorePart core;
    XmPrimitivePart primitive;
    TwCanvasPart canvas;
};

struct TwCanvasClassPart {
    XtPointer extension;
};

struct TwCanvasClassRec {
    CoreClassPart core_class;
    XmPrimitiveClassPart primitive_class;
    TwCanvasClassPart canvas_class;
};

typedef TwCanvasRec* TwCanvasWidget;

#define OFF(f) XtOffsetOf(TwCanvasRec, canvas.f)
XtResource k_resources[] = {
    { (String)TwNvisual, (String)TwCVisual, (String)XtRPointer, sizeof(XtPointer), OFF(visual),
      (String)XtRImmediate, (XtPointer)0 },
    { (String)TwNcanvasCallback, (String)XtCCallback, (String)XtRCallback, sizeof(XtPointer),
      OFF(callback), (String)XtRCallback, (XtPointer)0 },
    /* Nothing of Motif's drawn around it. */
    { (String)XmNhighlightThickness, (String)XmCHighlightThickness, (String)XmRHorizontalDimension,
      sizeof(Dimension), XtOffsetOf(TwCanvasRec, primitive.highlight_thickness),
      (String)XmRImmediate, (XtPointer)0 },
    { (String)XmNshadowThickness, (String)XmCShadowThickness, (String)XmRHorizontalDimension,
      sizeof(Dimension), XtOffsetOf(TwCanvasRec, primitive.shadow_thickness),
      (String)XmRImmediate, (XtPointer)0 },
    { (String)XmNtraversalOn, (String)XmCTraversalOn, (String)XmRBoolean, sizeof(Boolean),
      XtOffsetOf(TwCanvasRec, primitive.traversal_on), (String)XmRImmediate, (XtPointer)True }
};
#undef OFF

void call(Widget w, int reason, XEvent* ev, int x, int y, int cw, int ch)
{
    TwCanvasCallbackStruct cb;
    memset(&cb, 0, sizeof(cb));
    cb.reason = reason;
    cb.event = ev;
    cb.x = x;
    cb.y = y;
    cb.w = cw;
    cb.h = ch;
    XtCallCallbackList(w, ((TwCanvasWidget)w)->canvas.callback, &cb);
}

/* The shell's WM_COLORMAP_WINDOWS: the shell first, then w. */
void add_colormap_window(Widget w)
{
    Widget shell = w;
    while (XtParent(shell) && !XtIsShell(shell))
        shell = XtParent(shell);
    if (!XtIsRealized(shell))
        return;
    Window* old = 0;
    int n = 0;
    Display* dpy = XtDisplay(w);
    XGetWMColormapWindows(dpy, XtWindow(shell), &old, &n);
    Window* list = (Window*)malloc(sizeof(Window) * (size_t)(n + 2));
    if (!list)
        return;
    int k = 0;
    for (int i = 0; i < n; i++)
        if (old[i] != XtWindow(w))
            list[k++] = old[i];
    if (k == 0)
        list[k++] = XtWindow(shell);
    list[k++] = XtWindow(w);
    XSetWMColormapWindows(dpy, XtWindow(shell), list, k);
    free(list);
    if (old)
        XFree(old);
}

void realize(Widget w, XtValueMask* mask, XSetWindowAttributes* attrs)
{
    TwCanvasWidget c = (TwCanvasWidget)w;
    *mask |= CWBitGravity | CWBackPixmap;
    *mask &= ~(XtValueMask)CWBackPixel;
    attrs->bit_gravity = NorthWestGravity;
    attrs->background_pixmap = None;
    Visual* visual = CopyFromParent;
    bool own = false;
    if (c->canvas.visual) {
        XWindowAttributes pa;
        XGetWindowAttributes(XtDisplay(w), XtWindow(XtParent(w)), &pa);
        if (c->canvas.visual != pa.visual) {
            visual = c->canvas.visual;
            attrs->colormap = c->core.colormap;
            attrs->border_pixel = 0;
            *mask |= CWColormap | CWBorderPixel;
            *mask &= ~(XtValueMask)CWBorderPixmap;
            own = true;
        }
    }
    XtCreateWindow(w, InputOutput, visual, *mask, attrs);
    if (own)
        add_colormap_window(w);
}

void expose(Widget w, XEvent* ev, Region)
{
    if (ev && ev->type == Expose)
        call(w, TW_CANVAS_EXPOSE, ev, ev->xexpose.x, ev->xexpose.y, ev->xexpose.width,
             ev->xexpose.height);
    else if (ev && ev->type == GraphicsExpose)
        call(w, TW_CANVAS_EXPOSE, ev, ev->xgraphicsexpose.x, ev->xgraphicsexpose.y,
             ev->xgraphicsexpose.width, ev->xgraphicsexpose.height);
    else
        call(w, TW_CANVAS_EXPOSE, ev, 0, 0, w->core.width, w->core.height);
}

void do_resize(Widget w)
{
    call(w, TW_CANVAS_RESIZE, 0, 0, 0, w->core.width, w->core.height);
}

void act_input(Widget w, XEvent* ev, String*, Cardinal*)
{
    if (ev->type == ButtonPress)
        XmProcessTraversal(w, XmTRAVERSE_CURRENT);
    call(w, TW_CANVAS_INPUT, ev, 0, 0, 0, 0);
}

XtActionsRec k_actions[] = {
    { (String)"TwCanvasInput", act_input }
};

const char k_translations[] =
    "<KeyPress>: TwCanvasInput()\n"
    "<KeyRelease>: TwCanvasInput()\n"
    "<BtnDown>: TwCanvasInput()\n"
    "<BtnUp>: TwCanvasInput()\n"
    "<Motion>: TwCanvasInput()\n"
    "<EnterWindow>: TwCanvasInput()\n"
    "<LeaveWindow>: TwCanvasInput()\n"
    "<FocusIn>: TwCanvasInput()\n"
    "<FocusOut>: TwCanvasInput()";

} /* namespace */

static TwCanvasClassRec twCanvasClassRec = {
    {
        /* superclass */          (WidgetClass)&xmPrimitiveClassRec,
        /* class_name */          (String)"TwCanvas",
        /* widget_size */         sizeof(TwCanvasRec),
        /* class_initialize */    0,
        /* class_part_init */     0,
        /* class_inited */        False,
        /* initialize */          0,
        /* initialize_hook */     0,
        /* realize */             realize,
        /* actions */             k_actions,
        /* num_actions */         XtNumber(k_actions),
        /* resources */           k_resources,
        /* num_resources */       XtNumber(k_resources),
        /* xrm_class */           NULLQUARK,
        /* compress_motion */     False,
        /* compress_exposure */   XtExposeCompressSeries | XtExposeGraphicsExpose,
        /* compress_enterleave */ True,
        /* visible_interest */    False,
        /* destroy */             0,
        /* resize */              do_resize,
        /* expose */              expose,
        /* set_values */          0,
        /* set_values_hook */     0,
        /* set_values_almost */   XtInheritSetValuesAlmost,
        /* get_values_hook */     0,
        /* accept_focus */        0,
        /* version */             XtVersion,
        /* callback_private */    0,
        /* tm_table */            (String)k_translations,
        /* query_geometry */      0,
        /* display_accelerator */ 0,
        /* extension */           0
    },
    {
        /* border_highlight */    XmInheritBorderHighlight,
        /* border_unhighlight */  XmInheritBorderUnhighlight,
        /* translations */        0,
        /* arm_and_activate */    0,
        /* syn_resources */       0,
        /* num_syn_resources */   0,
        /* extension */           0
    },
    {
        /* extension */           0
    }
};

WidgetClass twCanvasWidgetClass = (WidgetClass)&twCanvasClassRec;

Widget TwCreateCanvas(Widget parent, const char* name, ArgList args, Cardinal n)
{
    return XtCreateWidget(name, twCanvasWidgetClass, parent, args, n);
}
