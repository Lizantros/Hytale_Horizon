// See settings.h.
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>
#include "core/files.h"
#include "core/settings.h"

const Setting settingInfo[SETTINGS] = {
    [SET_TERRAIN] = {"terrain", 2, 3, {0, 1, 2}},          // off, this visit, kept for each world
    [SET_DISTANCE] = {"distance", 2048, 4, {1024, 2048, 4096, 8192}},
    [SET_DETAIL] = {"detail", 100, 4, {50, 100, 150, 200}},    // percent of the usual distance for each level
    [SET_FRAMEGEN] = {"frame_generation", 0, 6, {0, 1, 2, 3, 4, 5}}, // pictures between two frames
    [SET_REFLEX] = {"reflex", 0, 3, {0, 1, 2}},            // off, on, on with boost
    [SET_COUNTER] = {"counter", 0, 2, {0, 1}},
    [SET_KEY] = {"menu_key", 74, 4, {74, 73, 65, 67}},     // scancodes: Home, Insert, F8, F10
    [SET_LANGUAGE] = {"language", 1, 2, {1, 2}},           // English, French
    [SET_SMOOTH] = {"smooth_detail", 1, 2, {0, 1}},
    [SET_WATER] = {"water_reflections", 1, 2, {0, 1}},
    [SET_TARGET] = {"fps_target", 0, 6, {0, 30, 60, 90, 120, 144}}, // of the game; 0: the detail stays as chosen
    [SET_LIGHTS] = {"distant_lights", 1, 2, {0, 1}},
    [SET_SHADOWS] = {"distant_shadows", 1, 2, {0, 1}},
    [SET_AHEAD] = {"land_ahead", 0, 5, {0, 16, 32, 64, 128}}, // chunks around the player, in solo worlds alone
    [SET_HOOK] = {"hook", 1, 2, {0, 1}},       // 0: the game's OpenGL is left alone, only the checks run
    [SET_SHADERS] = {"shaders", 1, 2, {0, 1}}, // 0: the game's shaders stay as they are, without distant terrain
    [SET_OVERLAY] = {"overlay", 1, 2, {0, 1}}, // 0: neither menu nor counter
    [SET_CHECK] = {"check", 1, 3, {0, 1, 2}},  // 1: swaps are timed, 2: every picture is looked at too, see src/hook/watch.c
    [SET_SEAMS] = {"seams", 1, 3, {0, 1, 2}},  // no lines between blocks: never, when the driver forces its filtering, always
};
int setting[SETTINGS] = {2, 2048, 100, 0, 0, 0, 74, 1, 1, 1, 0, 1, 1, 0, 1, 1, 1, 1, 1};

static int allowed(const Setting *info, int value)
{
    for (int i = 0; i < info->count; i++)
        if (info->value[i] == value) return 1;
    return 0;
}

void settings_load(void)
{
    char path[PATH_MAX + 32], line[128], name[64];
    int value;
    snprintf(path, sizeof path, "%s/settings.txt", mod_directory());
    FILE *file = fopen(path, "r");
    while (file && fgets(line, sizeof line, file)) {
        if (sscanf(line, " %63[a-z_] = %d", name, &value) != 2) continue;
        int i = 0;
        while (i < SETTINGS && strcmp(name, settingInfo[i].name)) i++;
        if (i < SETTINGS && allowed(&settingInfo[i], value)) setting[i] = value;
        else log_line("setting: %s = %d is not known and left out", name, value);
    }
    if (file) fclose(file);
}

void settings_save(void)
{
    char path[PATH_MAX + 32], fresh[PATH_MAX + 40];
    snprintf(path, sizeof path, "%s/settings.txt", mod_directory());
    snprintf(fresh, sizeof fresh, "%s.new", path);
    FILE *file = fopen(fresh, "w");
    int ok = file != NULL;
    for (int i = 0; ok && i < SETTINGS; i++) ok = fprintf(file, "%s = %d\n", settingInfo[i].name, setting[i]) > 0;
    if (file) ok = !fclose(file) && ok;
    if (!ok || rename(fresh, path)) log_line(PROBLEM "the settings cannot be saved: %s", strerror(errno));
}
