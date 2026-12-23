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

// The log is written on a thread of its own: the game's must not wait for a slow or busy disk.
static struct {
    pthread_mutex_t lock;
    pthread_cond_t wake;
    int started, lines;
    size_t length;
    char text[1 << 16]; // not written yet
} pages = {.lock = PTHREAD_MUTEX_INITIALIZER, .wake = PTHREAD_COND_INITIALIZER};

static void *write_log(void *unused)
{
    static char text[sizeof pages.text];
    char path[PATH_MAX + 32];
    (void)unused;
    snprintf(path, sizeof path, "%s/horizon.log", mod_directory());
    FILE *file = fopen(path, "w");
    for (;;) {
        pthread_mutex_lock(&pages.lock);
        while (!pages.length) pthread_cond_wait(&pages.wake, &pages.lock);
        size_t length = pages.length;
        memcpy(text, pages.text, length);
        pages.length = 0;
        pthread_mutex_unlock(&pages.lock);
        if (!file) continue;
        fwrite(text, 1, length, file);
        fflush(file);
    }
    return NULL;
}

void log_line(const char *format, ...)
{
    char line[2048];
    struct timespec now;
    struct tm local;
    clock_gettime(CLOCK_REALTIME, &now);
    localtime_r(&now.tv_sec, &local);
    int at = snprintf(line, sizeof line, "%02d:%02d:%02d.%03ld ", local.tm_hour, local.tm_min, local.tm_sec, now.tv_nsec / 1000000);
    va_list values;
    va_start(values, format);
    int more = vsnprintf(line + at, sizeof line - (size_t)at - 1, format, values);
    va_end(values);
    if (more < 0) return;
    size_t length = strlen(line);
    line[length++] = '\n';
    pthread_mutex_lock(&pages.lock);
    if (!pages.started) {
        pthread_t thread;
        pages.started = pthread_create(&thread, NULL, write_log, NULL) ? -1 : 1;
    }
    if (pages.started > 0 && pages.lines++ < 20000 && pages.length + length <= sizeof pages.text) {
        memcpy(pages.text + pages.length, line, length);
        pages.length += length;
        pthread_cond_signal(&pages.wake);
    }
    pthread_mutex_unlock(&pages.lock);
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
