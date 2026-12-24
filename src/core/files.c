// See files.h.
#define _GNU_SOURCE
#include <dlfcn.h>
#include <limits.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "core/files.h"

static char directory[PATH_MAX];

static void find_directory(void)
{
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
}

// The thread of the log asks for it as well as the game's.
const char *mod_directory(void)
{
    static pthread_once_t once = PTHREAD_ONCE_INIT;
    pthread_once(&once, find_directory);
    return directory;
}

static char *read_from(const char *folder, const char *name, size_t *size)
{
    char path[PATH_MAX + 256];
    snprintf(path, sizeof path, "%s/%s/%s", mod_directory(), folder, name);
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

char *read_file(const char *name, size_t *size) { return read_from("files", name, size); }
char *read_interface(const char *name, size_t *size) { return read_from("../Data/Game/Interface/Common", name, size); }
char *read_pack(const char *name) { return read_from("shaderpack", name, NULL); }
