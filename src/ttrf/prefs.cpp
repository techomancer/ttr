/*
 * ttrf's settings and high scores (prefs.h).
 */
#include "prefs.h"

#include "core/settings.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <X11/keysym.h>

namespace ttrf {

namespace {

const char* const k_action_labels[A_COUNT] = {
    "Move left", "Move right", "Soft drop", "Hard drop", "Turn right", "Turn left",
    "Turn around", "Hold"
};

const char* const k_action_settings[A_COUNT] = {
    "Left", "Right", "SoftDrop", "HardDrop", "TurnRight", "TurnLeft", "Turn180", "Hold"
};

const char* const k_set_settings[KS_COUNT] = { "single", "player1", "player2" };
const char* const k_set_labels[KS_COUNT] = { "One player", "Versus: player 1",
                                             "Versus: player 2" };

const char* const k_style_labels[ST_COUNT] = { "Classic blocks", "Neon lines" };
const char* const k_style_settings[ST_COUNT] = { "classic", "neon" };
const char* const k_renderer_labels[R_COUNT] = { "Automatic", "X11", "OpenGL" };
const char* const k_renderer_settings[R_COUNT] = { "auto", "x11", "gl" };

/* Defaults: [set][action] = "key key". */
const char* const k_default_keys[KS_COUNT][A_COUNT] = {
    { "Left", "Right", "Down", "space", "Up x", "z Control_L", "a", "c Shift_L" },
    { "a", "d", "s", "space", "w", "q", "r", "e Shift_L" },
    { "KP_4 Left", "KP_6 Right", "KP_5 Down", "KP_0 Up", "KP_8 Return", "KP_7 Control_R",
      "KP_Add", "KP_9 Shift_R" }
};

const char* const k_header[] = {
    "# ttrf settings: written by its Settings dialog, readable by hand.",
    0
};

KeySym normal(KeySym k)
{
    if (k >= XK_A && k <= XK_Z)
        return k - XK_A + XK_a;
    return k;
}

void parse_keys(const char* v, KeySym* out)
{
    int n = 0;
    for (int i = 0; i < KEY_SLOTS; i++)
        out[i] = NoSymbol;
    while (v && *v && n < KEY_SLOTS) {
        while (*v == ' ' || *v == ',')
            v++;
        char name[64];
        int len = 0;
        while (*v && *v != ' ' && *v != ',' && len < 63)
            name[len++] = *v++;
        name[len] = 0;
        if (len == 0)
            break;
        KeySym k = XStringToKeysym(name);
        if (k != NoSymbol)
            out[n++] = normal(k);
    }
}

int clamp(int v, int lo, int hi)
{
    return v < lo ? lo : v > hi ? hi : v;
}

int index_of(const char* v, const char* const* names, int n, int dflt)
{
    if (!v)
        return dflt;
    for (int i = 0; i < n; i++)
        if (strcmp(v, names[i]) == 0)
            return i;
    return dflt;
}

} /* namespace */

const char* action_label(int a) { return k_action_labels[a]; }
const char* action_setting(int a) { return k_action_settings[a]; }
const char* key_set_setting(int s) { return k_set_settings[s]; }
const char* key_set_label(int s) { return k_set_labels[s]; }
const char* style_label(int s) { return k_style_labels[s]; }
const char* style_setting(int s) { return k_style_settings[s]; }
const char* renderer_label(int r) { return k_renderer_labels[r]; }
const char* renderer_setting(int r) { return k_renderer_settings[r]; }

ttr::Str key_label(KeySym k)
{
    if (k == NoSymbol)
        return ttr::Str("");
    const char* n = XKeysymToString(k);
    if (!n)
        return ttr::Str("?");
    char buf[80];
    if (strncmp(n, "KP_", 3) == 0) {
        sprintf(buf, "Keypad %.60s", n + 3);
    } else if (strcmp(n, "space") == 0) {
        strcpy(buf, "Space");
    } else if (strlen(n) == 1 && n[0] >= 'a' && n[0] <= 'z') {
        buf[0] = (char)(n[0] - 'a' + 'A');
        buf[1] = 0;
    } else {
        sprintf(buf, "%.70s", n);
        /* Control_L -> Control L */
        for (char* p = buf; *p; p++)
            if (*p == '_')
                *p = ' ';
    }
    return ttr::Str(buf);
}

ttr::Str prefs_path(const char* file)
{
    const char* xdg = getenv("XDG_CONFIG_HOME");
    const char* home = getenv("HOME");
    char path[1200];
    if (xdg && *xdg && strlen(xdg) < 1000)
        sprintf(path, "%s/ttrf/%.100s", xdg, file);
    else
        sprintf(path, "%.1000s/.config/ttrf/%.100s", home ? home : ".", file);
    return ttr::Str(path);
}

Prefs::Prefs()
{
    defaults();
}

void Prefs::defaults()
{
    handling = Handling();
    style = ST_CLASSIC;
    renderer = R_AUTO;
    effects = true;
    ghost = true;
    start_level = 1;
    ui_scale = "";
    ui_theme = "";
    name = "";
    for (int s = 0; s < KS_COUNT; s++)
        default_keys(s);
}

void Prefs::default_keys(int set)
{
    for (int a = 0; a < A_COUNT; a++)
        parse_keys(k_default_keys[set][a], keys[set][a]);
}

int Prefs::action_of(int set, KeySym k) const
{
    k = normal(k);
    if (k == NoSymbol)
        return -1;
    for (int a = 0; a < A_COUNT; a++)
        for (int i = 0; i < KEY_SLOTS; i++)
            if (keys[set][a][i] == k)
                return a;
    return -1;
}

void Prefs::load()
{
    defaults();
    ttr::SettingsFile f;
    if (!f.load(prefs_path("settings").c_str()))
        return;
    const char* v;
    if ((v = f.get("das")) != 0)
        handling.das = clamp(atoi(v), 0, 1000);
    if ((v = f.get("arr")) != 0)
        handling.arr = clamp(atoi(v), 0, 500);
    if ((v = f.get("softDrop")) != 0)
        handling.sdf = clamp(atoi(v), 1, SDF_INSTANT);
    style = index_of(f.get("style"), k_style_settings, ST_COUNT, ST_CLASSIC);
    renderer = index_of(f.get("renderer"), k_renderer_settings, R_COUNT, R_AUTO);
    if ((v = f.get("effects")) != 0)
        effects = strcmp(v, "false") != 0;
    if ((v = f.get("ghost")) != 0)
        ghost = strcmp(v, "false") != 0;
    if ((v = f.get("startLevel")) != 0)
        start_level = clamp(atoi(v), 1, 15);
    if ((v = f.get("uiScale")) != 0)
        ui_scale = v;
    if ((v = f.get("uiTheme")) != 0)
        ui_theme = v;
    if ((v = f.get("playerName")) != 0)
        name = v;
    for (int s = 0; s < KS_COUNT; s++)
        for (int a = 0; a < A_COUNT; a++) {
            char key[80];
            sprintf(key, "%s%s", k_set_settings[s], k_action_settings[a]);
            if ((v = f.get(key)) != 0)
                parse_keys(v, keys[s][a]);
        }
}

bool Prefs::save() const
{
    ttr::Str path = prefs_path("settings");
    ttr::SettingsFile f;
    f.set_header(k_header);
    f.load(path.c_str());
    Prefs d;
    char buf[200];
    if (handling.das != d.handling.das) {
        sprintf(buf, "%d", handling.das);
        f.set("das", buf);
    } else {
        f.remove("das");
    }
    if (handling.arr != d.handling.arr) {
        sprintf(buf, "%d", handling.arr);
        f.set("arr", buf);
    } else {
        f.remove("arr");
    }
    if (handling.sdf != d.handling.sdf) {
        sprintf(buf, "%d", handling.sdf);
        f.set("softDrop", buf);
    } else {
        f.remove("softDrop");
    }
    if (style != d.style)
        f.set("style", k_style_settings[style]);
    else
        f.remove("style");
    if (renderer != d.renderer)
        f.set("renderer", k_renderer_settings[renderer]);
    else
        f.remove("renderer");
    if (effects != d.effects)
        f.set("effects", effects ? "true" : "false");
    else
        f.remove("effects");
    if (ghost != d.ghost)
        f.set("ghost", ghost ? "true" : "false");
    else
        f.remove("ghost");
    if (start_level != d.start_level) {
        sprintf(buf, "%d", start_level);
        f.set("startLevel", buf);
    } else {
        f.remove("startLevel");
    }
    if (!ui_scale.empty())
        f.set("uiScale", ui_scale.c_str());
    else
        f.remove("uiScale");
    if (!ui_theme.empty())
        f.set("uiTheme", ui_theme.c_str());
    else
        f.remove("uiTheme");
    if (!name.empty())
        f.set("playerName", name.c_str());
    else
        f.remove("playerName");
    for (int s = 0; s < KS_COUNT; s++)
        for (int a = 0; a < A_COUNT; a++) {
            char key[80];
            sprintf(key, "%s%s", k_set_settings[s], k_action_settings[a]);
            bool same = true;
            buf[0] = 0;
            for (int i = 0; i < KEY_SLOTS; i++) {
                if (keys[s][a][i] != d.keys[s][a][i])
                    same = false;
                const char* n = keys[s][a][i] != NoSymbol ? XKeysymToString(keys[s][a][i]) : 0;
                if (n && strlen(buf) + strlen(n) < 150) {
                    if (buf[0])
                        strcat(buf, " ");
                    strcat(buf, n);
                }
            }
            if (same)
                f.remove(key);
            else
                f.set(key, buf[0] ? buf : "none");
        }
    return f.save(path.c_str());
}

/* ---- high scores ---- */

Scores::Scores()
{
    for (int m = 0; m < M_MODES; m++)
        n_[m] = 0;
    memset(table_, 0, sizeof(table_));
}

int Scores::count(int mode) const
{
    return mode >= 0 && mode < M_MODES ? n_[mode] : 0;
}

const Score& Scores::at(int mode, int i) const
{
    return table_[mode][i];
}

/* Marathon by points, the sprint by time. */
bool Scores::better(const Score& a, const Score& b)
{
    if (a.mode == M_SPRINT)
        return a.ms < b.ms;
    if (a.score != b.score)
        return a.score > b.score;
    return a.lines > b.lines;
}

bool Scores::qualifies(const Score& s) const
{
    if (s.mode != M_MARATHON && s.mode != M_SPRINT)
        return false;
    if (s.mode == M_MARATHON && s.score <= 0)
        return false;
    if (s.mode == M_SPRINT && s.lines < SPRINT_LINES)
        return false;
    if (n_[s.mode] < SCORES_KEPT)
        return true;
    return better(s, table_[s.mode][SCORES_KEPT - 1]);
}

int Scores::add(const Score& s)
{
    if (!qualifies(s))
        return -1;
    Score* t = table_[s.mode];
    int n = n_[s.mode];
    int at = n;
    for (int i = 0; i < n; i++)
        if (better(s, t[i])) {
            at = i;
            break;
        }
    if (at >= SCORES_KEPT)
        return -1;
    int last = n < SCORES_KEPT ? n : SCORES_KEPT - 1;
    for (int j = last; j > at; j--)
        t[j] = t[j - 1];
    t[at] = s;
    if (n < SCORES_KEPT)
        n_[s.mode]++;
    return at;
}

/* One score a line: "marathon 123456 lines level ms date name". */
void Scores::load()
{
    for (int m = 0; m < M_MODES; m++)
        n_[m] = 0;
    FILE* f = fopen(prefs_path("scores").c_str(), "r");
    if (!f)
        return;
    char line[400];
    while (fgets(line, sizeof(line), f)) {
        char mode[20], date[20];
        Score s;
        memset(&s, 0, sizeof(s));
        int used = 0;
        long score = 0, ms = 0;
        int lines = 0, level = 0;
        if (line[0] == '#')
            continue;
        if (sscanf(line, "%19s %ld %d %d %ld %19s %n", mode, &score, &lines, &level, &ms, date,
                   &used) < 6)
            continue;
        if (strcmp(mode, "marathon") == 0)
            s.mode = M_MARATHON;
        else if (strcmp(mode, "sprint") == 0)
            s.mode = M_SPRINT;
        else
            continue;
        s.score = score;
        s.lines = lines;
        s.level = level;
        s.ms = ms;
        sprintf(s.date, "%.10s", date);
        const char* nm = line + used;
        int k = 0;
        while (nm[k] && nm[k] != '\n' && k < NAME_MAX_LEN) {
            s.name[k] = nm[k];
            k++;
        }
        s.name[k] = 0;
        add(s);
    }
    fclose(f);
}

bool Scores::save() const
{
    ttr::Str path = prefs_path("scores");
    ttr::make_parent_dirs(path.c_str());
    char tmp[1300];
    sprintf(tmp, "%.1200s.new", path.c_str());
    FILE* f = fopen(tmp, "w");
    if (!f)
        return false;
    fprintf(f, "# ttrf high scores: mode score lines level ms date name\n");
    for (int m = 0; m < M_MODES; m++)
        for (int i = 0; i < n_[m]; i++) {
            const Score& s = table_[m][i];
            fprintf(f, "%s %ld %d %d %ld %s %s\n", m == M_SPRINT ? "sprint" : "marathon",
                    s.score, s.lines, s.level, s.ms, s.date[0] ? s.date : "-", s.name);
        }
    bool ok = fclose(f) == 0;
    if (ok)
        ok = rename(tmp, path.c_str()) == 0;
    return ok;
}

} /* namespace ttrf */
