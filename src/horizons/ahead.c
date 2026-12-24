// See ahead.h.
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include "horizons/ahead.h"

// The folder is new in a new world, and so are up to two above it.
static int make_folder(const char *folder)
{
    char path[1400];
    if ((size_t)snprintf(path, sizeof path, "%s", folder) >= sizeof path)
        return 0;
    if (!mkdir(path, 0755) || errno == EEXIST)
        return 1;
    char *cut[2] = {NULL, NULL};
    for (int i = 0; i < 2; i++) {
        cut[i] = strrchr(path, '/');
        if (!cut[i])
            return 0;
        *cut[i] = 0;
    }
    for (int i = 2; i--;) {
        if (mkdir(path, 0755) && errno != EEXIST)
            return 0;
        *cut[i] = '/';
    }
    return !mkdir(path, 0755) || errno == EEXIST;
}

int ahead_ask(const char *folder, const AheadWish *wish)
{
    static long long number;
    char path[1500], fresh[1500];
    number = number ? number + 1 : (long long)time(NULL);
    if (!make_folder(folder))
        return 0;
    snprintf(path, sizeof path, "%s/progress.txt", folder);
    unlink(path); // it was about the last wish
    if (wish->anew) {
        snprintf(path, sizeof path, "%s/done.txt", folder);
        unlink(path);
    }
    snprintf(path, sizeof path, "%s/request.txt", folder);
    snprintf(fresh, sizeof fresh, "%s/request.new", folder);
    FILE *f = fopen(fresh, "wb");
    if (!f)
        return 0;
    int ok = fprintf(f, "1 %d %d %d %lld\n", wish->x, wish->z, wish->radius, number) > 0;
    ok = !fclose(f) && ok;
    return ok && !rename(fresh, path);
}

int ahead_asked(const char *folder)
{
    char path[1500];
    struct stat info;
    snprintf(path, sizeof path, "%s/request.txt", folder);
    return !stat(path, &info);
}

void ahead_file(char *path, size_t size, const char *folder, int x, int z) { snprintf(path, size, "%s/v0.%d.%d.bin", folder, x, z); }

int ahead_next(const char *folder, int *x, int *z)
{
    int found = 0;
    DIR *d = opendir(folder);
    for (struct dirent *e; d && !found && (e = readdir(d));) {
        int end = 0;
        found = sscanf(e->d_name, "v0.%d.%d.bin%n", x, z, &end) == 2 && end && !e->d_name[end];
    }
    if (d)
        closedir(d);
    return found;
}

AheadState ahead_state(const char *folder)
{
    AheadState s = {0};
    char path[1500];
    snprintf(path, sizeof path, "%s/progress.txt", folder);
    FILE *f = fopen(path, "rb");
    if (f && (fscanf(f, "%d %d", &s.done, &s.all) != 2 || s.done < 0 || s.all < s.done))
        s.done = s.all = 0;
    if (f)
        fclose(f);
    return s;
}
