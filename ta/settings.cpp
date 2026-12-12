#include "settings.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace ta {

Settings::Settings()
    : endpoint("http://127.0.0.1:8000/v1"), mode("ask"), context_size(0), command_timeout(120)
{
}

void config_path(const char* name, Buf* out)
{
    const char* xdg = getenv("XDG_CONFIG_HOME");
    const char* home = getenv("HOME");
    out->clear();
    if (xdg && *xdg)
        out->appendf("%s/ttra/%s", xdg, name);
    else
        out->appendf("%s/.config/ttra/%s", home && *home ? home : ".", name);
}

void Settings::parse(const char* text)
{
    const char* p = text;
    while (*p) {
        const char* e = p + strcspn(p, "\n");
        const char* colon = (const char*)memchr(p, ':', (size_t)(e - p));
        if (*p != '#' && colon) {
            Buf name, value;
            const char* v = colon + 1;
            const char* ve = e;
            name.append(p, (size_t)(colon - p));
            while (v < ve && (*v == ' ' || *v == '\t'))
                v++;
            while (ve > v && (ve[-1] == ' ' || ve[-1] == '\t' || ve[-1] == '\r'))
                ve--;
            value.append(v, (size_t)(ve - v));
            if (name.equals("endpoint") && !value.empty())
                endpoint = value;
            else if (name.equals("model"))
                model = value;
            else if (name.equals("apiKey"))
                api_key = value;
            else if (name.equals("mode") && !value.empty())
                mode = value;
            else if (name.equals("contextSize"))
                context_size = atol(value.c_str());
            else if (name.equals("commandTimeout") && atoi(value.c_str()) > 0)
                command_timeout = atoi(value.c_str());
        }
        p = *e ? e + 1 : e;
    }
}

void Settings::load()
{
    Buf path, text;
    FILE* f;
    const char* v;
    config_path("settings", &path);
    f = fopen(path.c_str(), "r");
    if (f) {
        char tmp[4096];
        size_t n;
        while ((n = fread(tmp, 1, sizeof(tmp), f)) > 0)
            text.append(tmp, n);
        fclose(f);
        parse(text.c_str());
    }
    if ((v = getenv("TTRA_ENDPOINT")) != 0 && *v)
        endpoint.set(v);
    if ((v = getenv("TTRA_MODEL")) != 0 && *v)
        model.set(v);
    if ((v = getenv("TTRA_API_KEY")) != 0 && *v)
        api_key.set(v);
}

} /* namespace ta */
