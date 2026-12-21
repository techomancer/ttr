/*
 * ttrv's file operations' dialogs (ttrv/DESIGN.md section 2.4): the
 * questions they ask and the progress of a copy, move or delete. Each
 * is modal and returns its answer; a tf::Job runs in steps on the main
 * thread between events, so the window keeps drawing and Abort works.
 */
#ifndef TTRV_FILEOPS_H
#define TTRV_FILEOPS_H

#include "../../tf/ops.h"
#include "core/str.h"
#include "core/vector.h"

#include <Xm/Xm.h>

namespace ttrv {

class Ops {
public:
    explicit Ops(Widget top);

    /* A name: 'inout' is the start (the part before its extension
     * selected, as Explorer does) and the answer. False: cancelled. */
    bool ask_name(const char* title, const char* label, ttr::Str* inout);
    /* Yes or No; 'yes' is the first button's label. */
    bool confirm(const char* title, const char* message, const char* yes);
    /* One of 'buttons' (0-terminated, the first the default): its index,
     * or -1 if the dialog was closed. */
    int choose(const char* title, const char* message, const char* const* buttons);
    void error(const char* title, const char* message);
    /* Copy or Move to Folder: 'head' says what goes, 'verb' is the
     * first button's label. The recent folders are listed, the first
     * chosen, 1 to 9 picking one at once; the folder can be typed,
     * browsed for or made (New Folder), and a recent one removed from
     * 'recent'. 'base' is where a relative name starts. 'out': the
     * folder, ~ and relative names expanded. False: cancelled. */
    bool pick_folder(const char* title, const char* head, const char* verb, const char* base,
                     ttr::Vector<ttr::Str>* recent, ttr::Str* out);
    /* Runs the job, with a progress dialog if it takes long enough to
     * see, asking what it asks. True if it finished (files skipped on
     * errors or kept from being overwritten included). */
    bool run(tf::Job& job, const char* title);

    /* A dialog or a job is running (its own event loop): the window's
     * rows must stay as they are. */
    bool busy() const { return depth_ > 0; }

    /* Callbacks (public for the C trampolines). */
    void answered(int a) { answer_ = a; }
    Widget top() const { return top_; }

private:
    Ops(const Ops&);
    Ops& operator=(const Ops&);

    int wait(Widget dialog);
    void progress(Widget* d, tf::Job& job, const char* title);

    Widget top_;
    int answer_;
    int depth_;
    Widget p_what_, p_from_, p_to_, p_bar_, p_count_;
};

/* A folder as typed: "~" and "~/..." in the home folder, a relative
 * name in 'base', the slashes at its end dropped. */
ttr::Str expand_folder(const char* typed, const char* base);

} /* namespace ttrv */

#endif
