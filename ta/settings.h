/*
 * ta/settings.h - ttra's own settings: "name: value" lines in
 * $XDG_CONFIG_HOME/ttra/settings or ~/.config/ttra/settings, as the
 * other ttr programs keep theirs. See ta/DESIGN.md section 10.
 */
#ifndef TA_SETTINGS_H
#define TA_SETTINGS_H

#include "provider.h"

namespace ta {

struct Settings {
    Buf endpoint;           /* http://host:port/v1 */
    Buf model;              /* "": the server's */
    Buf api_key;
    Buf mode;               /* ask, auto, read */
    long context_size;      /* tokens; 0: ask the server */
    int command_timeout;    /* seconds */
    ChatOptions options;    /* temperature, topP, ..., for every model */


    Settings();
    /* The file, then the environment (TTRA_ENDPOINT, TTRA_MODEL,
     * TTRA_API_KEY) over it. A missing file is not an error. */
    void load();
    /* Text in the file's form; for tests. */
    void parse(const char* text);
    /* options, with the "model.NAME.key" lines for model over them. */
    void options_for(const char* model, ChatOptions* out) const;
    bool has_model_options() const { return !per_model_.empty(); }

private:
    Buf per_model_;         /* "name\001key\001value\n" */
};

/* p's options from s, for s's model, or for the server's first when s
 * names none and has lines for some model. */
void configure(OpenAIProvider* p, const Settings& s);

/* ttra's directory for name ("settings", "sessions"). */
void config_path(const char* name, Buf* out);

} /* namespace ta */

#endif
