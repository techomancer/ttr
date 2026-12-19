#include "settings.h"

#include <stdio.h>
#include <stdlib.h>
#include <ctype.h>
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

/* One of the options' lines. False: not one. An empty value unsets. */
static bool option(ChatOptions* o, const char* name, const char* value)
{
    bool set = *value != 0;
    if (strcmp(name, "temperature") == 0) {
        o->has_temperature = set;
        o->temperature = strtod(value, 0);
    } else if (strcmp(name, "topP") == 0) {
        o->has_top_p = set;
        o->top_p = strtod(value, 0);
    } else if (strcmp(name, "topK") == 0) {
        o->has_top_k = set;
        o->top_k = atol(value);
    } else if (strcmp(name, "minP") == 0) {
        o->has_min_p = set;
        o->min_p = strtod(value, 0);
    } else if (strcmp(name, "reasoningEffort") == 0) {
        o->reasoning_effort.set(value);
    } else if (strcmp(name, "sendThinking") == 0) {
        o->send_thinking = !(strcmp(value, "false") == 0 || strcmp(value, "no") == 0 ||
                             strcmp(value, "0") == 0 || strcmp(value, "off") == 0);
    } else {
        return false;
    }
    return true;
}

static bool same_name(const char* a, const char* b)
{
    for (; *a && *b; a++, b++)
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b))
            return false;
    return *a == *b;
}

void Settings::options_for(const char* model, ChatOptions* out) const
{
    const char* p = per_model_.c_str();
    *out = options;
    while (*p) {
        const char* e = strchr(p, '\n');
        const char* a = strchr(p, '\001');
        const char* b = a ? strchr(a + 1, '\001') : 0;
        if (b && b < e) {
            Buf name, key, value;
            name.append(p, (size_t)(a - p));
            key.append(a + 1, (size_t)(b - a - 1));
            value.append(b + 1, (size_t)(e - b - 1));
            if (model && same_name(name.c_str(), model))
                option(out, key.c_str(), value.c_str());
        }
        p = e + 1;
    }
}

void configure(OpenAIProvider* p, const Settings& s)
{
    ChatOptions o;
    Buf name(s.model);
    if (name.empty() && s.has_model_options()) {
        Buf list, err;
        if (p->models(&list, &err))
            name.append(list.c_str(), strcspn(list.c_str(), "\n"));
    }
    s.options_for(name.c_str(), &o);
    p->set_options(o);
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
            else if (strncmp(name.c_str(), "model.", 6) == 0 &&
                     strrchr(name.c_str(), '.') > name.c_str() + 6) {
                /* model.NAME.key: NAME may have dots of its own. */
                const char* dot = strrchr(name.c_str(), '.');
                per_model_.append(name.c_str() + 6, (size_t)(dot - name.c_str() - 6));
                per_model_.push('\001');
                per_model_.append(dot + 1);
                per_model_.push('\001');
                per_model_.append(value.c_str(), value.size());
                per_model_.push('\n');
            } else
                option(&options, name.c_str(), value.c_str());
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
