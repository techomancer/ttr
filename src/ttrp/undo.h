/*
 * Undo (ttrp/DESIGN.md section 3.2): steps of records. A stroke's
 * record keeps the tiles it changed as they were, by reference, and the
 * palette and the layer list are snapshots. Undoing a record swaps what
 * it holds with the picture's, so redoing is the same swap again. Steps
 * are kept until their tiles pass a budget of memory, oldest first.
 */
#ifndef TTRP_UNDO_H
#define TTRP_UNDO_H

#include "core.h"

#include "../core/vector.h"

namespace ttrp {

class Layer;
class Picture;
struct UndoStep;

class Undo {
public:
    Undo();
    ~Undo();

    void attach(Picture* p) { pic_ = p; }

    /* A step: everything saved between begin() and end() is undone at
     * once. Nested begin()s join the outer step. Starting a step drops
     * the steps that were undone. */
    void begin(const char* name);
    void end();
    bool recording() const { return depth_ > 0; }
    /* Changes with every begin(): Layer::stamp compares with it. */
    unsigned serial() const { return serial_; }

    /* Before changing: tile i of l (Layer::put calls it), the palette
     * and ranges, the layer list (order, members, the current layer and
     * every layer's properties). Only while recording. */
    void save_tile(Layer* l, int i);
    void save_colors();
    void save_layers();

    /* The step undo() would undo, by an id no other step has had; 0
     * when there is none (or one is being recorded). A tool showing a
     * shape while it is dragged paints it as a step and takes it back
     * with undo() if top() is still that step. */
    unsigned top() const;

    bool can_undo() const { return pos_ > 0; }
    bool can_redo() const { return pos_ < steps_.size(); }
    const char* undo_name() const;
    const char* redo_name() const;
    /* The picture area that changed; *all when the palette or the layers
     * changed (everything is to be drawn again). */
    Rect undo(bool* all);
    Rect redo(bool* all);

    /* Bytes the kept tiles take, and the budget (0: no limit). */
    long bytes() const;
    void set_budget(long b) { budget_ = b; }
    int steps() const { return steps_.size(); }
    void clear();

private:
    Undo(const Undo&);
    Undo& operator=(const Undo&);

    Rect apply(UndoStep* s, bool backwards, bool* all);
    void drop(UndoStep* s);
    void trim();

    Picture* pic_;
    ttr::Vector<UndoStep*> steps_;
    int pos_;                   /* steps done: steps_[0 .. pos_-1] */
    int depth_;
    unsigned serial_;
    unsigned next_id_;
    long budget_;
};

} /* namespace ttrp */

#endif
