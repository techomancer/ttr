/*
 * The drawing tools (ttrp/DESIGN.md sections 2 and 4): what a press, a
 * drag and a release do on the picture with each tool. Shapes are shown
 * while they are dragged by painting them as an undo step and taking
 * that step back at the next motion, so what is seen is what will be
 * painted, brush, mode and symmetry included. Points are picture pixels
 * (they may be outside the picture).
 */
#ifndef TTRP_TOOLS_H
#define TTRP_TOOLS_H

#include "core.h"
#include "mask.h"

#include "../core/vector.h"

namespace ttrp {

class Brush;
class Painter;
class Picture;
struct PaintState;

enum ToolId {
    T_DOTS,             /* s: a dab at every point the pointer passes */
    T_FREEHAND,         /* d */
    T_LINE,             /* v */
    T_CURVE,            /* q: drag the line, then bend it and click */
    T_FILL,             /* f */
    T_AIRBRUSH,         /* a */
    T_RECT,             /* r */
    T_FRECT,            /* R */
    T_CIRCLE,           /* c */
    T_FCIRCLE,          /* C */
    T_ELLIPSE,          /* e */
    T_FELLIPSE,         /* E */
    T_POLY,             /* w: click the corners, then the first one again */
    T_FPOLY,            /* W */
    T_CUT,              /* b: drag a rectangle to cut a brush */
    T_PICK,             /* 3: a colour from the picture, then the tool before */
    T_SEL_RECT,         /* S: select a rectangle */
    T_SEL_ELLIPSE,      /* select an ellipse (from its centre) */
    T_LASSO,            /* D: select freehand, or click by click */
    T_WAND,             /* F: select the connected colour; Ctrl: that colour anywhere */
    T_COUNT
};

const char* tool_name(int t);
inline bool is_select_tool(int t)
{
    return t >= T_SEL_RECT && t <= T_WAND;
}

class ToolsHost {
public:
    virtual ~ToolsHost() {}
    virtual Picture* tools_picture() = 0;
    virtual const PaintState& tools_state() = 0;
    /* Picture area r looks different. */
    virtual void tools_damage(const Rect& r) = 0;
    /* A step was added to undo. */
    virtual void tools_changed() = 0;
    /* The rectangle being cut (empty: none). */
    virtual void tools_marquee(const Rect& r) = 0;
    /* T_PICK: the colour at x, y with button 1 or 3. */
    virtual void tools_picked(int x, int y, int button) = 0;
    /* T_CUT: the brush from rectangle r; right: and r cleared to BG. */
    virtual void tools_cut(const Rect& r, bool right) = 0;
    /* The airbrush wants tick() every few milliseconds (or no more). */
    virtual void tools_timer(bool on) = 0;
    /* The page's selection, 0 if none. */
    virtual const Mask* tools_selection() = 0;
    /* A select tool's shape m (the picture's size) combined with the
     * selection by op (SelOp); an empty m with SEL_REPLACE selects
     * nothing. m may be taken over. */
    virtual void tools_select(Mask& m, int op) = 0;
    /* The outline of a shape being selected (n == 0: none). */
    virtual void tools_path(const int* xy, int n, bool closed) = 0;
    /* The selection moved by dx, dy with its pixels (they float). */
    virtual void tools_moved(int dx, int dy) = 0;
    /* They were put down: undo step 'step' moved them by dx, dy. */
    virtual void tools_move_done(unsigned step, int dx, int dy) = 0;
};

class Tools {
public:
    explicit Tools(ToolsHost* host);
    ~Tools();

    int tool() const { return tool_; }
    /* Drops a shape in progress. */
    void set_tool(int t);
    /* Closeness to a polygon's first corner that closes it, in picture
     * pixels (the window's few pixels at its zoom). */
    void set_near(int n) { near_ = n < 1 ? 1 : n; }

    /* Buttons 1 (FG) and 3 (BG). shift: lines at 45 degrees, squares,
     * circles. The select tools: shift adds, ctrl (or button 3) takes
     * away, both keep the overlap; a press inside the selection without
     * them moves its pixels. */
    void press(int x, int y, int button, bool shift, bool ctrl, bool double_click);
    void motion(int x, int y, bool shift);
    void release(int x, int y, int button, bool shift);
    void tick();
    /* Esc: drop what is in progress; false if there was nothing. */
    bool cancel();
    /* Enter: a polygon or curve in progress finished as it is. */
    void finish();
    /* A drag, a curve or a polygon is in progress. */
    bool busy() const;
    /* Every pointer position counts (a freehand stroke, the lasso), not
     * only the latest (a shape, a rectangle, a move, no drag). */
    bool every_point() const;
    /* The selection's pixels are lifted and float. */
    bool floating() const { return float_ != 0; }
    /* Put them down where they are. */
    void drop();
    /* Move them by dx, dy (the arrow keys). */
    void nudge(int dx, int dy);

private:
    Tools(const Tools&);
    Tools& operator=(const Tools&);

    void retract();
    void keep();
    void preview(int x, int y, bool shift);
    void paint_shape(Painter& p, int x, int y, bool shift);
    bool outlined() const;
    void done_painter();
    void finish_poly(bool paint);
    void discard_redo();
    void select_press(int x, int y, int button, bool shift, bool ctrl, bool double_click);
    void select_done(int x, int y);
    void show_select_path(int x, int y);
    void lift();
    void preview_move();
    void unfloat();

    ToolsHost* host_;
    int tool_;
    int button_;            /* the button held, 0: none */
    bool right_;            /* the shape in progress is BG's */
    int ax_, ay_;           /* where the drag began */
    int ex_, ey_;           /* the curve's end */
    int curve_;             /* T_CURVE: 0, 1 dragging the line, 2 bending */
    int near_;
    Painter* painter_;      /* the stroke of dots, freehand, airbrush */
    int lx_, ly_;           /* its last point */
    unsigned stroke_before_;    /* undo's top step before it */
    unsigned preview_;      /* the undo step showing the shape, 0: none */
    ttr::Vector<int> poly_; /* the polygon's corners, x then y; the lasso's points */
    int sel_op_;            /* SelOp of the selection being made */
    bool by_colour_;        /* T_WAND with Ctrl */
    bool lasso_click_;      /* the lasso is a polygon, clicked corner by corner */
    bool moving_;           /* dragging the floating pixels */
    Brush* float_;          /* the pixels lifted, 0: none */
    Mask lifted_;           /* where they were */
    bool hole_bg_;          /* what they leave is BG (else clear) */
    int fx_, fy_;           /* the brush's place before the move */
    int mdx_, mdy_;         /* how far it has moved */
    int grab_x_, grab_y_;   /* the press, less the move so far */
};

} /* namespace ttrp */

#endif
