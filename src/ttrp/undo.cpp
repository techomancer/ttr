/* Undo (undo.h). */
#include "undo.h"
#include "picture.h"

#include <stdlib.h>
#include <string.h>

namespace ttrp {

namespace {

enum { REC_TILE, REC_COLORS, REC_LAYERS };

/* A layer's properties, as save_layers() keeps them. */
struct Props {
    char name[64];
    bool visible, locked, lock_alpha, screendoor;
    int opacity, blend;
};

void get_props(const Layer* l, Props* p)
{
    memcpy(p->name, l->name, sizeof(p->name));
    p->visible = l->visible;
    p->locked = l->locked;
    p->lock_alpha = l->lock_alpha;
    p->screendoor = l->screendoor;
    p->opacity = l->opacity;
    p->blend = l->blend;
}

void set_props(Layer* l, const Props* p)
{
    memcpy(l->name, p->name, sizeof(l->name));
    l->visible = p->visible;
    l->locked = p->locked;
    l->lock_alpha = p->lock_alpha;
    l->screendoor = p->screendoor;
    l->opacity = p->opacity;
    l->blend = p->blend;
}

/* The layer list as it was: the layers (one reference each), their
 * properties, the current one. */
struct Snap {
    int n, current;
    Mode mode;          /* the picture's: a mode change replaces every layer */
    Layer** list;
    Props* props;
};

Snap* take_snap(Picture* pic)
{
    Snap* s = (Snap*)malloc(sizeof(Snap));
    if (!s)
        return 0;
    ttr::Vector<Layer*>& v = pic->layer_list();
    s->n = v.size();
    s->current = pic->current();
    s->mode = pic->mode();
    s->list = (Layer**)malloc(sizeof(Layer*) * (size_t)(s->n ? s->n : 1));
    s->props = (Props*)malloc(sizeof(Props) * (size_t)(s->n ? s->n : 1));
    if (!s->list || !s->props) {
        free(s->list);
        free(s->props);
        free(s);
        return 0;
    }
    for (int i = 0; i < s->n; i++) {
        s->list[i] = v[i];
        v[i]->ref();
        get_props(v[i], &s->props[i]);
    }
    return s;
}

void free_snap(Snap* s)
{
    if (!s)
        return;
    for (int i = 0; i < s->n; i++)
        s->list[i]->unref();
    free(s->list);
    free(s->props);
    free(s);
}

} /* namespace */

struct UndoRec {
    int kind;
    Layer* layer;       /* REC_TILE, one reference */
    int index;
    Tile* tile;         /* REC_TILE: the other state's tile (one reference) */
    Colors* colors;     /* REC_COLORS */
    Snap* snap;         /* REC_LAYERS */
};

struct UndoStep {
    char name[48];
    unsigned id;
    UndoRec* recs;
    int n, cap;
    long bytes;
};

namespace {

bool push(UndoStep* s, const UndoRec& r)
{
    if (s->n == s->cap) {
        int nc = s->cap ? s->cap * 2 : 16;
        UndoRec* nr = (UndoRec*)realloc(s->recs, sizeof(UndoRec) * (size_t)nc);
        if (!nr)
            return false;
        s->recs = nr;
        s->cap = nc;
    }
    s->recs[s->n++] = r;
    return true;
}

long tile_size(const Layer* l)
{
    return (long)k_tile * k_tile * l->bpp();
}

} /* namespace */

Undo::Undo() : pic_(0), pos_(0), depth_(0), serial_(1), next_id_(1), budget_(64L << 20) {}

Undo::~Undo()
{
    clear();
}

void Undo::drop(UndoStep* s)
{
    for (int i = 0; i < s->n; i++) {
        UndoRec& r = s->recs[i];
        if (r.kind == REC_TILE) {
            tile_unref(r.tile);
            r.layer->unref();
        } else if (r.kind == REC_COLORS) {
            delete r.colors;
        } else {
            free_snap(r.snap);
        }
    }
    free(s->recs);
    free(s);
}

void Undo::clear()
{
    for (int i = 0; i < steps_.size(); i++)
        drop(steps_[i]);
    steps_.clear();
    pos_ = 0;
}

void Undo::begin(const char* name)
{
    if (depth_++ > 0)
        return;
    serial_++;
    if (serial_ == 0)
        serial_ = 1;
    while (steps_.size() > pos_) {
        drop(steps_.back());
        steps_.remove_at(steps_.size() - 1);
    }
    UndoStep* s = (UndoStep*)calloc(1, sizeof(UndoStep));
    if (!s) {
        depth_ = 0;
        return;
    }
    strncpy(s->name, name ? name : "", sizeof(s->name) - 1);
    s->id = next_id_++;
    if (next_id_ == 0)
        next_id_ = 1;
    steps_.push_back(s);
    pos_ = steps_.size();
}

void Undo::end()
{
    if (depth_ == 0 || --depth_ > 0)
        return;
    serial_++;
    if (serial_ == 0)
        serial_ = 1;
    /* A step that changed nothing is no step. */
    if (pos_ > 0 && steps_[pos_ - 1]->n == 0) {
        drop(steps_[pos_ - 1]);
        steps_.remove_at(pos_ - 1);
        pos_--;
    }
    trim();
}

void Undo::trim()
{
    if (budget_ <= 0)
        return;
    long total = bytes();
    while (steps_.size() > 1 && pos_ > 1 && total > budget_) {
        total -= steps_[0]->bytes;
        drop(steps_[0]);
        steps_.remove_at(0);
        pos_--;
    }
}

unsigned Undo::top() const
{
    return pos_ > 0 && depth_ == 0 ? steps_[pos_ - 1]->id : 0;
}

long Undo::bytes() const
{
    long n = 0;
    for (int i = 0; i < steps_.size(); i++)
        n += steps_[i]->bytes;
    return n;
}

void Undo::save_tile(Layer* l, int i)
{
    if (!recording() || pos_ == 0)
        return;
    UndoStep* s = steps_[pos_ - 1];
    UndoRec r;
    memset(&r, 0, sizeof(r));
    r.kind = REC_TILE;
    r.layer = l;
    r.index = i;
    r.tile = l->tile(i);
    if (!push(s, r))
        return;
    l->ref();
    tile_ref(r.tile);
    if (r.tile)
        s->bytes += tile_size(l);
}

void Undo::save_colors()
{
    if (!recording() || pos_ == 0 || !pic_)
        return;
    UndoStep* s = steps_[pos_ - 1];
    for (int i = 0; i < s->n; i++)
        if (s->recs[i].kind == REC_COLORS)
            return;         /* the step's first state is the one to keep */
    UndoRec r;
    memset(&r, 0, sizeof(r));
    r.kind = REC_COLORS;
    r.colors = new Colors(pic_->colors);
    if (!push(s, r))
        delete r.colors;
}

void Undo::save_layers()
{
    if (!recording() || pos_ == 0 || !pic_)
        return;
    UndoStep* s = steps_[pos_ - 1];
    for (int i = 0; i < s->n; i++)
        if (s->recs[i].kind == REC_LAYERS)
            return;
    UndoRec r;
    memset(&r, 0, sizeof(r));
    r.kind = REC_LAYERS;
    r.snap = take_snap(pic_);
    if (r.snap && !push(s, r))
        free_snap(r.snap);
}

Rect Undo::apply(UndoStep* s, bool backwards, bool* all)
{
    Rect area;
    *all = false;
    for (int k = 0; k < s->n; k++) {
        UndoRec& r = s->recs[backwards ? s->n - 1 - k : k];
        if (r.kind == REC_TILE) {
            r.tile = r.layer->swap_tile(r.index, r.tile);
            area.unite(r.layer->tile_rect(r.index));
        } else if (r.kind == REC_COLORS) {
            Colors tmp = pic_->colors;
            pic_->colors = *r.colors;
            *r.colors = tmp;
            *all = true;
        } else {
            Snap* now = take_snap(pic_);
            if (!now)
                continue;
            ttr::Vector<Layer*>& v = pic_->layer_list();
            for (int i = 0; i < v.size(); i++)
                v[i]->unref();
            v.clear();
            for (int i = 0; i < r.snap->n; i++) {
                v.push_back(r.snap->list[i]);
                r.snap->list[i]->ref();
                set_props(r.snap->list[i], &r.snap->props[i]);
            }
            pic_->set_current_raw(r.snap->current);
            pic_->set_mode_raw(r.snap->mode);
            free_snap(r.snap);
            r.snap = now;
            *all = true;
        }
    }
    return area;
}

Rect Undo::undo(bool* all)
{
    *all = false;
    if (!can_undo() || recording())
        return Rect();
    pos_--;
    return apply(steps_[pos_], true, all);
}

Rect Undo::redo(bool* all)
{
    *all = false;
    if (!can_redo() || recording())
        return Rect();
    Rect r = apply(steps_[pos_], false, all);
    pos_++;
    return r;
}

const char* Undo::undo_name() const
{
    return can_undo() ? steps_[pos_ - 1]->name : "";
}

const char* Undo::redo_name() const
{
    return can_redo() ? steps_[pos_]->name : "";
}

} /* namespace ttrp */
