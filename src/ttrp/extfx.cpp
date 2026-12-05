/* External effects: their files, environment and pictures (extfx.h). */
#include "extfx.h"

#include "../../ti/ti.h"

#include <dirent.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

namespace ttrp {

namespace {

const char* const k_reserved[] = { "PATH", "HOME", "IFS",  "SHELL", "PWD",     "ENV",
                                   "USER", "TERM", "LANG", "TMPDIR", "DISPLAY", "PS1" };

bool is_space(char c)
{
    return c == ' ' || c == '\t' || c == '\r';
}

/* The next word of *s (moved past it) into w; false if none. */
bool word(const char** s, char* w, size_t len)
{
    const char* p = *s;
    while (is_space(*p))
        p++;
    if (!*p)
        return false;
    size_t n = 0;
    while (p[n] && !is_space(p[n]))
        n++;
    if (n >= len)
        n = len - 1;
    memcpy(w, p, n);
    w[n] = 0;
    while (*p && !is_space(*p))
        p++;
    *s = p;
    return true;
}

void copy_trim(char* out, size_t len, const char* s, size_t n)
{
    while (n && is_space(*s))
        s++, n--;
    while (n && is_space(s[n - 1]))
        n--;
    if (n >= len)
        n = len - 1;
    memcpy(out, s, n);
    out[n] = 0;
}

bool good_name(const char* n)
{
    if (!((*n >= 'A' && *n <= 'Z') || (*n >= 'a' && *n <= 'z') || *n == '_'))
        return false;
    for (const char* s = n; *s; s++)
        if (!((*s >= 'A' && *s <= 'Z') || (*s >= 'a' && *s <= 'z') ||
              (*s >= '0' && *s <= '9') || *s == '_'))
            return false;
    for (size_t i = 0; i < sizeof(k_reserved) / sizeof(k_reserved[0]); i++)
        if (strcmp(n, k_reserved[i]) == 0)
            return false;
    return strncmp(n, "TTRP_", 5) != 0;
}

bool number(const char* w, double* v)
{
    char* end;
    *v = strtod(w, &end);
    return end != w && !*end;
}

bool read_text(const char* path, char** out)
{
    FILE* f = fopen(path, "rb");
    if (!f)
        return false;
    size_t cap = 4096, n = 0;
    char* b = (char*)malloc(cap);
    for (;;) {
        if (!b) {
            fclose(f);
            return false;
        }
        size_t got = fread(b + n, 1, cap - n - 1, f);
        n += got;
        if (n < cap - 1)
            break;
        if (cap > 1 << 20)
            break;
        cap *= 2;
        b = (char*)realloc(b, cap);
    }
    fclose(f);
    b[n] = 0;
    *out = b;
    return true;
}

void append(char* out, size_t len, const char* s)
{
    size_t n = strlen(out);
    if (n + 1 < len)
        snprintf(out + n, len - n, "%s", s);
}

} /* namespace */

ExtEffect::ExtEffect() : available(true), anchor_(FXA_TOP_LEFT), n(0)
{
    title[0] = command[0] = needs[0] = path[0] = 0;
    memset(p, 0, sizeof(p));
}

bool ExtEffect::parse(const char* text, char* err, size_t errlen)
{
    title[0] = command[0] = needs[0] = 0;
    anchor_ = FXA_TOP_LEFT;
    n = 0;
    int line = 0;
    for (const char* s = text; *s;) {
        line++;
        const char* e = strchr(s, '\n');
        size_t len = e ? (size_t)(e - s) : strlen(s);
        char buf[2400];
        copy_trim(buf, sizeof(buf), s, len);
        s += len + (e ? 1 : 0);
        if (!buf[0] || buf[0] == '#')
            continue;
        char* colon = strchr(buf, ':');
        if (!colon) {
            snprintf(err, errlen, "line %d: no \"name: value\"", line);
            return false;
        }
        *colon = 0;
        char key[32], val[2400];
        copy_trim(key, sizeof(key), buf, strlen(buf));
        copy_trim(val, sizeof(val), colon + 1, strlen(colon + 1));
        if (strcmp(key, "name") == 0) {
            copy_trim(title, sizeof(title), val, strlen(val));
        } else if (strcmp(key, "command") == 0) {
            if (strlen(val) >= sizeof(command)) {
                snprintf(err, errlen, "line %d: the command is too long", line);
                return false;
            }
            strcpy(command, val);
        } else if (strcmp(key, "needs") == 0) {
            copy_trim(needs, sizeof(needs), val, strlen(val));
        } else if (strcmp(key, "anchor") == 0) {
            if (strcmp(val, "centre") == 0 || strcmp(val, "center") == 0)
                anchor_ = FXA_CENTRE;
            else if (strcmp(val, "top-left") == 0)
                anchor_ = FXA_TOP_LEFT;
            else {
                snprintf(err, errlen, "line %d: anchor is top-left or centre", line);
                return false;
            }
        } else if (strcmp(key, "param") == 0) {
            if (n >= k_fx_params) {
                snprintf(err, errlen, "line %d: at most %d parameters", line, k_fx_params);
                return false;
            }
            const char* q = val;
            char nm[64], kind[16], a[256], b[64], c[64];
            if (!word(&q, nm, sizeof(nm)) || !word(&q, kind, sizeof(kind))) {
                snprintf(err, errlen, "line %d: param NAME KIND ... LABEL", line);
                return false;
            }
            if (!good_name(nm) || strlen(nm) >= sizeof(pname[0])) {
                snprintf(err, errlen,
                         "line %d: %s cannot be a parameter's name (letters, digits, _; not "
                         "PATH, HOME, TTRP_...)",
                         line, nm);
                return false;
            }
            FxParam& fp = p[n];
            memset(&fp, 0, sizeof(fp));
            pchoices[n][0] = 0;
            bool ok = true;
            if (strcmp(kind, "int") == 0 || strcmp(kind, "number") == 0) {
                fp.kind = kind[0] == 'i' ? FXP_INT : FXP_NUMBER;
                ok = word(&q, a, sizeof(a)) && word(&q, b, sizeof(b)) &&
                     word(&q, c, sizeof(c)) && number(a, &fp.min) && number(b, &fp.max) &&
                     number(c, &fp.def) && fp.min < fp.max && fp.def >= fp.min &&
                     fp.def <= fp.max;
            } else if (strcmp(kind, "toggle") == 0) {
                fp.kind = FXP_TOGGLE;
                fp.max = 1;
                ok = word(&q, a, sizeof(a)) && number(a, &fp.def) && (fp.def == 0 || fp.def == 1);
            } else if (strcmp(kind, "choice") == 0) {
                fp.kind = FXP_CHOICE;
                ok = word(&q, a, sizeof(a)) && word(&q, b, sizeof(b)) && number(b, &fp.def);
                if (ok) {
                    strcpy(pchoices[n], a);
                    fp.choices = pchoices[n];
                    fp.max = fx_nchoices(a) - 1;
                    ok = fp.max >= 1 && fp.def >= 0 && fp.def <= fp.max;
                }
            } else if (strcmp(kind, "colour") == 0 || strcmp(kind, "color") == 0) {
                fp.kind = FXP_COLOUR;
                fp.max = 2;
                ok = word(&q, a, sizeof(a));
                if (ok) {
                    fp.def = strcmp(a, "fg") == 0 ? FXC_FG
                             : strcmp(a, "bg") == 0 ? FXC_BG
                             : strcmp(a, "clear") == 0 ? FXC_CLEAR : -1;
                    ok = fp.def >= 0;
                }
            } else {
                snprintf(err, errlen,
                         "line %d: %s: the kinds are int, number, toggle, choice, colour", line,
                         kind);
                return false;
            }
            if (!ok) {
                snprintf(err, errlen, "line %d: see the kind %s's numbers", line, kind);
                return false;
            }
            strcpy(pname[n], nm);
            fp.name = pname[n];
            copy_trim(plabel[n], sizeof(plabel[n]), q, strlen(q));
            if (!plabel[n][0])
                strcpy(plabel[n], nm);
            fp.label = plabel[n];
            n++;
        } else {
            snprintf(err, errlen, "line %d: %s: not name, command, needs, anchor or param", line,
                     key);
            return false;
        }
    }
    if (!title[0] || !command[0]) {
        snprintf(err, errlen, "it needs a name and a command");
        return false;
    }
    available = !needs[0] || ext_have(needs);
    return true;
}

void colour_text(const unsigned char* c, char* out)
{
    if (c[3] == 255)
        sprintf(out, "#%02x%02x%02x", c[0], c[1], c[2]);
    else
        sprintf(out, "#%02x%02x%02x%02x", c[0], c[1], c[2], c[3]);
}

int ExtEffect::environment(const FxEnv& env, int w, int h, char (*out)[k_env_len]) const
{
    int k = 0;
    for (int i = 0; i < n; i++) {
        char v[256];
        const FxParam& fp = p[i];
        double x = env.values.v[i];
        switch (fp.kind) {
        case FXP_INT:
        case FXP_TOGGLE: sprintf(v, "%d", env.values.i(i)); break;
        case FXP_NUMBER: sprintf(v, "%.2f", floor(x * 100 + 0.5) / 100); break;
        case FXP_CHOICE: fx_choice(fp.choices, env.values.i(i), v, sizeof(v)); break;
        default: {
            unsigned char c[4];
            env.colour(i, 4, c);
            colour_text(c, v);
        }
        }
        snprintf(out[k++], k_env_len, "%s=%s", fp.name, v);
    }
    unsigned char c[4];
    char v[16];
    snprintf(out[k++], k_env_len, "TTRP_WIDTH=%d", w);
    snprintf(out[k++], k_env_len, "TTRP_HEIGHT=%d", h);
    FxEnv e2 = env;
    e2.values.v[0] = FXC_FG;
    e2.colour(0, 4, c);
    colour_text(c, v);
    snprintf(out[k++], k_env_len, "TTRP_FG=%s", v);
    e2.values.v[0] = FXC_BG;
    e2.colour(0, 4, c);
    colour_text(c, v);
    snprintf(out[k++], k_env_len, "TTRP_BG=%s", v);
    return k;
}

bool ext_have(const char* program)
{
    if (!program || !*program)
        return true;
    if (strchr(program, '/'))
        return access(program, X_OK) == 0;
    const char* path = getenv("PATH");
    if (!path)
        path = "/usr/bin:/bin";
    for (const char* s = path;;) {
        const char* e = strchr(s, ':');
        size_t n = e ? (size_t)(e - s) : strlen(s);
        char buf[1200];
        if (n + strlen(program) + 2 < sizeof(buf)) {
            if (n)
                sprintf(buf, "%.*s/%s", (int)n, s, program);
            else
                sprintf(buf, "./%s", program);
            struct stat st;
            if (stat(buf, &st) == 0 && S_ISREG(st.st_mode) && access(buf, X_OK) == 0)
                return true;
        }
        if (!e)
            return false;
        s = e + 1;
    }
}

void ext_scan(const char* const* dirs, int ndirs, ttr::Vector<ExtEffect*>* out, char* errs,
              size_t errlen)
{
    if (errlen)
        errs[0] = 0;
    ttr::Vector<char*> seen;
    for (int d = 0; d < ndirs; d++) {
        if (!dirs[d])
            continue;
        DIR* dir = opendir(dirs[d]);
        if (!dir)
            continue;
        struct dirent* de;
        while ((de = readdir(dir)) != 0) {
            const char* nm = de->d_name;
            size_t len = strlen(nm);
            if (len < 8 || strcmp(nm + len - 7, ".effect") != 0 || nm[0] == '.')
                continue;
            bool dup = false;
            for (int i = 0; i < seen.size() && !dup; i++)
                dup = strcmp(seen[i], nm) == 0;
            if (dup)
                continue;
            char* copy = (char*)malloc(len + 1);
            if (!copy)
                continue;
            strcpy(copy, nm);
            seen.push_back(copy);
            ExtEffect* e = new ExtEffect;
            snprintf(e->path, sizeof(e->path), "%s/%s", dirs[d], nm);
            char* text = 0;
            char why[200];
            if (!read_text(e->path, &text)) {
                snprintf(why, sizeof(why), "%s: cannot be read\n", nm);
                append(errs, errlen, why);
                delete e;
                continue;
            }
            char perr[160];
            bool ok = e->parse(text, perr, sizeof(perr));
            free(text);
            if (!ok) {
                snprintf(why, sizeof(why), "%s: %s\n", nm, perr);
                append(errs, errlen, why);
                delete e;
                continue;
            }
            /* In title order. */
            int at = out->size();
            out->push_back(e);
            while (at > 0 && strcmp((*out)[at - 1]->title, e->title) > 0) {
                (*out)[at] = (*out)[at - 1];
                at--;
            }
            (*out)[at] = e;
        }
        closedir(dir);
    }
    for (int i = 0; i < seen.size(); i++)
        free(seen[i]);
}

bool pam_encode(const FxImage& im, unsigned char** out, size_t* len)
{
    char hdr[128];
    sprintf(hdr, "P7\nWIDTH %d\nHEIGHT %d\nDEPTH 4\nMAXVAL 255\nTUPLTYPE RGB_ALPHA\nENDHDR\n",
            im.w, im.h);
    size_t hn = strlen(hdr), pn = (size_t)im.w * im.h * 4;
    unsigned char* b = (unsigned char*)malloc(hn + pn);
    if (!b)
        return false;
    memcpy(b, hdr, hn);
    memcpy(b + hn, im.px, pn);
    *out = b;
    *len = hn + pn;
    return true;
}

bool ext_decode(const unsigned char* d, size_t n, FxImage* out, char* err, size_t errlen)
{
    ti::Image img;
    ti::Info info;
    if (!n) {
        snprintf(err, errlen, "it wrote no picture");
        return false;
    }
    if (!ti::decode(d, n, &img, &info, err, errlen))
        return false;
    if (!out->alloc(img.w, img.h, 4)) {
        snprintf(err, errlen, "Out of memory");
        return false;
    }
    memcpy(out->px, img.rgba, (size_t)img.w * img.h * 4);
    return true;
}

} /* namespace ttrp */
