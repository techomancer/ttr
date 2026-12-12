/*
 * ta/settings.h - ttra's own settings: "name: value" lines in
 * $XDG_CONFIG_HOME/ttra/settings or ~/.config/ttra/settings, as the
 * other ttr programs keep theirs. See ta/DESIGN.md section 10.
 */
#ifndef TA_SETTINGS_H
#define TA_SETTINGS_H

#include "buf.h"

namespace ta {

struct Settings {
    Buf endpoint;           /* http://host:port/v1 */
    Buf model;              /* "": the server's */
    Buf api_key;
    Buf mode;               /* ask, auto, read */
    long context_size;      /* tokens; 0: ask the server */
    int command_timeout;    /* seconds */

    Settings();
    /* The file, then the environment (TTRA_ENDPOINT, TTRA_MODEL,
     * TTRA_API_KEY) over it. A missing file is not an error. */
    void load();
    /* Text in the file's form; for tests. */
    void parse(const char* text);
};

/* ttra's directory for name ("settings", "sessions"). */
void config_path(const char* name, Buf* out);

} /* namespace ta */

#endif
