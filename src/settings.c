// Settings, files and the log of Hytale Horizon, all in the folder .horizon beside the game.
#define _GNU_SOURCE
#include <dlfcn.h>
#include <limits.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "common.h"

const Setting settingInfo[SETTINGS] = {
    [SET_TERRAIN] = {"terrain", 2, 3, {0, 1, 2}},          // off, this visit, kept for each world
    [SET_DISTANCE] = {"distance", 2048, 3, {1024, 2048, 4096}},
    [SET_DETAIL] = {"detail", 100, 4, {50, 100, 150, 200}},    // percent of the usual distance for each level
    [SET_FRAMEGEN] = {"frame_generation", 0, 6, {0, 1, 2, 3, 4, 5}}, // pictures between two frames
    [SET_REFLEX] = {"reflex", 0, 3, {0, 1, 2}},            // off, on, on with boost
    [SET_COUNTER] = {"counter", 0, 2, {0, 1}},
    [SET_KEY] = {"menu_key", 74, 4, {74, 73, 65, 67}},     // scancodes: Home, Insert, F8, F10
    [SET_LANGUAGE] = {"language", 1, 2, {1, 2}},           // English, French
};
int setting[SETTINGS] = {2, 2048, 100, 0, 0, 0, 74, 1};

const char *mod_directory(void)
{
    static char directory[PATH_MAX];
    if (*directory) return directory;
    const char *forced = getenv("HORIZON_DIR");
    Dl_info self;
    if (forced) snprintf(directory, sizeof directory, "%s", forced);
    else if (dladdr((void *)mod_directory, &self) && self.dli_fname) {
        const char *slash = strrchr(self.dli_fname, '/');
#ifdef __APPLE__ // beside Hytale.app: a new file inside would break its signature
        const char *app = strstr(self.dli_fname, "/Hytale.app/");
        if (app) slash = app;
#endif
        snprintf(directory, sizeof directory, "%.*s.horizon", slash ? (int)(slash + 1 - self.dli_fname) : 0, self.dli_fname);
    } else strcpy(directory, ".horizon");
    return directory;
}

void log_line(const char *format, ...)
{
    static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
    static FILE *file;
    static int lines;
    pthread_mutex_lock(&lock);
    if (!file && !lines) {
        char path[PATH_MAX + 32];
        snprintf(path, sizeof path, "%s/horizon.log", mod_directory());
        file = fopen(path, "w");
    }
    if (file && lines++ < 20000) {
        struct timespec now;
        struct tm local;
        clock_gettime(CLOCK_REALTIME, &now);
        localtime_r(&now.tv_sec, &local);
        fprintf(file, "%02d:%02d:%02d.%03ld ", local.tm_hour, local.tm_min, local.tm_sec, now.tv_nsec / 1000000);
        va_list values;
        va_start(values, format);
        vfprintf(file, format, values);
        va_end(values);
        fputc('\n', file);
        fflush(file);
    } else lines++;
    pthread_mutex_unlock(&lock);
}

char *read_file(const char *name, size_t *size)
{
    char path[PATH_MAX + 256];
    snprintf(path, sizeof path, "%s/files/%s", mod_directory(), name);
    FILE *file = fopen(path, "rb");
    if (!file) return NULL;
    char *text = NULL;
    long length;
    if (!fseek(file, 0, SEEK_END) && (length = ftell(file)) >= 0 && !fseek(file, 0, SEEK_SET) && (text = malloc((size_t)length + 1))) {
        length = (long)fread(text, 1, (size_t)length, file);
        text[length] = 0;
        if (size) *size = (size_t)length;
    }
    fclose(file);
    return text;
}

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
    while (file && fgets(line, sizeof line, file))
        if (sscanf(line, " %63[a-z_] = %d", name, &value) == 2)
            for (int i = 0; i < SETTINGS; i++)
                if (!strcmp(name, settingInfo[i].name) && allowed(&settingInfo[i], value)) setting[i] = value;
    if (file) fclose(file);
}

void settings_save(void)
{
    char path[PATH_MAX + 32], fresh[PATH_MAX + 40];
    snprintf(path, sizeof path, "%s/settings.txt", mod_directory());
    snprintf(fresh, sizeof fresh, "%s.new", path);
    FILE *file = fopen(fresh, "w");
    if (!file) return;
    for (int i = 0; i < SETTINGS; i++) fprintf(file, "%s = %d\n", settingInfo[i].name, setting[i]);
    if (!fclose(file)) rename(fresh, path);
}
