/*
 * External effects (ttrp/DESIGN.md section 10): any program that reads
 * a picture on its standard input and writes one on its standard
 * output. A file NAME.effect in ~/.config/ttrp/effects (or ttr's data
 * directory) describes one:
 *
 *   # Oil paint, by ImageMagick.
 *   name: Oil Paint (ImageMagick)
 *   command: magick pam:- -paint $RADIUS pam:-
 *   needs: magick
 *   param: RADIUS int 1 10 3 Radius
 *
 * - name: the Effects menu's label.
 * - command: a /bin/sh command line, so it can be a pipeline. The
 *   region goes to its standard input as PAM (P7 RGB_ALPHA); what it
 *   writes is read back in any format ti reads (PAM, PNM, PNG, ...).
 * - needs: a program that must be on $PATH, or the effect is not shown.
 * - anchor: where output of another size goes: top-left (the default)
 *   or centre.
 * - param: NAME KIND ... LABEL, up to 8. The value reaches the command
 *   as the environment variable NAME, so $NAME in the command line:
 *     NAME int MIN MAX DEFAULT LABEL
 *     NAME number MIN MAX DEFAULT LABEL     (two decimals)
 *     NAME toggle DEFAULT LABEL             (0 or 1)
 *     NAME choice A|B|C DEFAULT LABEL       (the word chosen; DEFAULT a number)
 *     NAME colour fg|bg|clear LABEL         (#rrggbb, or #rrggbbaa when not opaque)
 *   The command also gets TTRP_WIDTH, TTRP_HEIGHT (the region's size),
 *   TTRP_FG and TTRP_BG (colours, the same way).
 *
 * This part has no X: reading the files, the environment, PAM. app's
 * effects code runs the program.
 */
#ifndef TTRP_EXTFX_H
#define TTRP_EXTFX_H

#include "effect.h"

#include "../core/vector.h"

#include <stddef.h>

namespace ttrp {

class ExtEffect : public Effect {
public:
    ExtEffect();
    const char* name() const { return title; }
    int nparams() const { return n; }
    const FxParam* param(int k) const { return k >= 0 && k < n ? &p[k] : 0; }
    int anchor() const { return anchor_; }
    bool external() const { return true; }
    bool apply(const FxEnv&, const FxImage&, FxImage*) const { return false; }

    /* From an effect file's text: false, with why (and the line), if it
     * is not one. */
    bool parse(const char* text, char* err, size_t errlen);
    /* The command's environment: "NAME=value" strings into out (each
     * k_env_len long), how many. */
    enum { k_env_len = 300, k_env_max = k_fx_params + 4 };
    int environment(const FxEnv& env, int w, int h, char (*out)[k_env_len]) const;

    char title[64];
    char command[2048];
    char needs[128];
    char path[1024];        /* the file it came from ("" for none) */
    bool available;         /* what it needs is there */
    int anchor_;
    int n;
    FxParam p[k_fx_params];
    char pname[k_fx_params][32], plabel[k_fx_params][64], pchoices[k_fx_params][256];
};

/* "#rrggbb" or "#rrggbbaa". */
void colour_text(const unsigned char* rgba, char* out);

/* The effect files (*.effect) in dirs, each name once (the first dir
 * that has it wins), sorted by title; the ones that do not parse are
 * left out, and their names and why are put in errs (one a line, up to
 * errlen). */
void ext_scan(const char* const* dirs, int ndirs, ttr::Vector<ExtEffect*>* out, char* errs,
              size_t errlen);
/* Is program (a name, or a path) there and executable? */
bool ext_have(const char* program);

/* An RGBA image as PAM P7 RGB_ALPHA (malloc'd). */
bool pam_encode(const FxImage& im, unsigned char** out, size_t* len);
/* A program's output (any format ti decodes) to an RGBA image. */
bool ext_decode(const unsigned char* d, size_t n, FxImage* out, char* err, size_t errlen);

} /* namespace ttrp */

#endif
