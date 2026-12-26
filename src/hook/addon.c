// See addon.h.
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "core/files.h"
#include "core/settings.h"
#include "hook/addon.h"
#include "horizons/place.h"

static const char NAME[] = "Horizon:LandAhead", FILE_NAME[] = "Horizon-LandAhead.jar";

// The end of a text in quotes.
static const char *after_text(const char *at)
{
    for (at++; *at && *at != '"'; at++)
        if (*at == '\\' && at[1]) at++;
    return *at ? at + 1 : at;
}

static const char *after_space(const char *at) { return at + strspn(at, " \t\r\n"); }

// The value of a key of the object that begins at `at`, or NULL.
static const char *value_of(const char *at, const char *key)
{
    int depth = 0;
    const size_t length = strlen(key);
    for (; *at; at++) {
        if (*at == '{' || *at == '[') depth++;
        else if (*at == '}' || *at == ']') {
            if (!--depth) return NULL;
        } else if (*at == '"') {
            const char *text = at + 1, *end = after_text(at), *next = after_space(end);
            if (depth == 1 && *next == ':' && (size_t)(end - 1 - text) == length && !memcmp(text, key, length)) return after_space(next + 1);
            at = end - 1;
        }
    }
    return NULL;
}

// Whether every bracket has its other half.
static int is_whole(const char *at)
{
    int depth = 0;
    for (; *at; at++) {
        if (*at == '"') {
            const char *end = after_text(at);
            if (!*end) return 0;
            at = end - 1;
        } else if (*at == '{' || *at == '[') depth++;
        else if ((*at == '}' || *at == ']') && !--depth) return !*after_space(at + 1);
    }
    return 0;
}

char *addon_switch_on(const char *config, int offered)
{
    const char *all = after_space(config);
    if (!strncmp(all, "\xEF\xBB\xBF", 3)) all = after_space(all + 3);
    if (*all != '{' || !is_whole(all)) return NULL;
    const char *mods = value_of(all, "Mods");
    if (mods && *mods != '{') return NULL;
    const char *entry = mods ? value_of(mods, NAME) : NULL, *enabled = entry && *entry == '{' ? value_of(entry, "Enabled") : NULL;
    if (entry) {
        static const char OFF[] = "false";
        if (offered || !enabled || strncmp(enabled, OFF, sizeof OFF - 1)) return NULL;
        char *on = malloc(strlen(config));
        if (on) sprintf(on, "%.*strue%s", (int)(enabled - config), config, enabled + sizeof OFF - 1);
        return on;
    }
    const char *into = (mods ? mods : all) + 1;
    const char *comma = *after_space(into) == '}' ? "" : ",";
    const size_t size = strlen(config) + 200;
    char *text = malloc(size);
    if (!text) return NULL;
    snprintf(text, size, mods ? "%.*s\n    \"%s\": {\n      \"Enabled\": true\n    }%s%s" : "%.*s\n  \"Mods\": {\n    \"%s\": {\n      \"Enabled\": true\n    }\n  }%s%s",
             (int)(into - config), config, NAME, comma, into);
    return text;
}

static char *read_all(const char *path, size_t *size)
{
    FILE *f = fopen(path, "rb");
    char *text = NULL;
    long length;
    if (f && !fseek(f, 0, SEEK_END) && (length = ftell(f)) >= 0 && !fseek(f, 0, SEEK_SET) && (text = malloc((size_t)length + 1))) {
        *size = fread(text, 1, (size_t)length, f);
        text[*size] = 0;
    }
    if (f) fclose(f);
    return text;
}

// All at once, so that nobody ever reads half of it.
static int write_all(const char *path, const char *data, size_t size)
{
    char fresh[PATH_MAX + 40];
    snprintf(fresh, sizeof fresh, "%s.horizon", path);
    FILE *f = fopen(fresh, "wb");
    int ok = f && fwrite(data, 1, size, f) == size;
    if (f) ok = !fclose(f) && ok;
    if (ok && !rename(fresh, path)) return 1;
    unlink(fresh);
    return 0;
}

// Among the mods of the game, when it is not there or another version.
static int install(const char *config)
{
    char path[PATH_MAX], name[64];
    size_t size = 0, had = 0;
    snprintf(path, sizeof path, "%.*s/Mods", (int)(strstr(config, "/Saves/") - config), config);
    if (mkdir(path, 0755) && errno != EEXIST) return 0;
    snprintf(path + strlen(path), sizeof path - strlen(path), "/%s", FILE_NAME);
    snprintf(name, sizeof name, "addon/%s", FILE_NAME);
    char *ours = read_file(name, &size), *there = read_all(path, &had);
    int ok = ours && ((there && had == size && !memcmp(ours, there, size)) || write_all(path, ours, size));
    free(ours);
    free(there);
    return ok;
}

// Whether the world has had the add-on before: there is a mark, or what the add-on itself wrote. `path` becomes the mark.
static int was_offered(const char *config, char path[PATH_MAX])
{
    static const char *const names[] = {"done.txt", "progress.txt"};
    const int folder = (int)(strrchr(config, '/') - config);
    snprintf(path, PATH_MAX, "%.*s/mods", folder, config);
    mkdir(path, 0755);
    strcat(path, "/Horizon_LandAhead");
    mkdir(path, 0755);
    const size_t end = strlen(path);
    int found = 0;
    // It writes into a folder for each of the worlds of a save, and the first is always this one.
    for (int i = 0; i < 2; i++) {
        snprintf(path + end, PATH_MAX - end, "/default/%s", names[i]);
        found |= !access(path, F_OK);
    }
    snprintf(path + end, PATH_MAX - end, "/offered.txt");
    return found || !access(path, F_OK);
}

static int companion; // another mod is there, which reads where the player is

// The game has just written the settings of a world, and starts its server half a second later.
static void opening(const char *config)
{
    if (!((setting[SET_AHEAD] && setting[SET_TERRAIN] == 2) || companion) || strlen(config) > PATH_MAX - 64) return;
    size_t size = 0;
    char *text = NULL, *changed = NULL, mark[PATH_MAX];
    const int offered = was_offered(config, mark);
    if (!install(config)) log_line(PROBLEM "land ahead: the add-on cannot be put among the mods of the game: %s", strerror(errno));
    else if (!(text = read_all(config, &size))) log_line(PROBLEM "land ahead: the settings of the world cannot be read: %s", strerror(errno));
    else if (!(changed = addon_switch_on(text, offered))) log_line("land ahead: the add-on is known in this world already, on or off as the player chose");
    else if (!write_all(config, changed, strlen(changed))) log_line(PROBLEM "land ahead: the add-on cannot be switched on in the world: %s", strerror(errno));
    else log_line("land ahead: the add-on is switched on in this world");
    if (text && !offered) write_all(mark, "1\n", 2);
    free(text);
    free(changed);
}

void addon_for_companion(void) { companion = 1; }

void addon_follow(void)
{
    static int following;
    if (!setting[SET_AHEAD] && !companion) return;
    if (!following++) hp_on_opening(opening);
    hp_poll(); // in the menus of the game too, where nothing else asks
}
