// See files.h.
#define _GNU_SOURCE
#include <dlfcn.h>
#include <limits.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "core/files.h"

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
