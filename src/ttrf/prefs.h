/*
 * ttrf's settings and high scores (ttrf/DESIGN.md section 6), in
 * ~/.config/ttrf/settings and ~/.config/ttrf/scores.
 *
 * Keys come in three sets: one for playing alone and one for each
 * player of a versus game, two keys an action. They are kept by keysym
 * name ("Left", "space", "KP_4"), letters in lower case.
 */
#ifndef TTRF_PREFS_H
#define TTRF_PREFS_H

#include "game.h"

#include "core/str.h"

#include <X11/Xlib.h>

namespace ttrf {

enum KeySet { KS_SINGLE, KS_P1, KS_P2, KS_COUNT };
enum { KEY_SLOTS = 2 };
enum Style { ST_CLASSIC, ST_NEON, ST_COUNT };
enum Renderer { R_AUTO, R_X, R_GL, R_COUNT };

struct Prefs {
    Handling handling;
    int style;
    int renderer;
    bool effects;           /* particles, shaking, flashes */
    bool ghost;
    int start_level;
    ttr::Str ui_scale, ui_theme;
    ttr::Str name;          /* the last name a high score got */
    KeySym keys[KS_COUNT][A_COUNT][KEY_SLOTS];

    Prefs();
    void defaults();
    void default_keys(int set);
    void load();
    bool save() const;
    /* The action key k is bound to in a set, -1 if none. */
    int action_of(int set, KeySym k) const;
};

/* "Move left", for the dialog; "Left", for the settings file. */
const char* action_label(int a);
const char* action_setting(int a);
const char* key_set_setting(int set);
const char* key_set_label(int set);
const char* style_label(int s);
const char* style_setting(int s);
const char* renderer_label(int r);
const char* renderer_setting(int r);

/* A key's name to show ("Left", "Space", "Keypad 4"), "" for none. */
ttr::Str key_label(KeySym k);

/* $XDG_CONFIG_HOME/ttrf/<file>, or ~/.config/ttrf/<file>. */
ttr::Str prefs_path(const char* file);

enum { SCORES_KEPT = 10, NAME_MAX_LEN = 12 };

struct Score {
    int mode;           /* M_MARATHON or M_SPRINT */
    long score;
    int lines;
    int level;
    long ms;            /* the game's length */
    char name[NAME_MAX_LEN + 1];
    char date[12];      /* 2026-12-12 */
};

class Scores {
public:
    Scores();
    void load();
    bool save() const;
    int count(int mode) const;
    const Score& at(int mode, int i) const;
    /* Would it make the table? */
    bool qualifies(const Score& s) const;
    /* Put in: its place from 0, -1 if it did not make it. */
    int add(const Score& s);

private:
    static bool better(const Score& a, const Score& b);
    Score table_[M_MODES][SCORES_KEPT];
    int n_[M_MODES];
};

} /* namespace ttrf */

#endif
