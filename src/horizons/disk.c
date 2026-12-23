// See disk.h.
#include <dirent.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include "core/clock.h"
#include "horizons/disk.h"

enum { PATH = 4300 };
typedef struct {
    char here[PATH], all[PATH], visit[PATH];
} Folders;

static struct {
    pthread_mutex_t lock;
    pthread_cond_t wake;
    int started, wanted;
    unsigned change, counted; // the result is of the change `counted`
    Folders folders;          // to count
    char of[PATH];            // the world the result is of
    HzDisk result;
    double next; // time to count again
} disk = {.lock = PTHREAD_MUTEX_INITIALIZER, .wake = PTHREAD_COND_INITIALIZER, .change = 1};

static long long folder_size(const char *path)
{
    long long bytes = 0;
    DIR *d = opendir(path);
    for (struct dirent *e; d && (e = readdir(d));) {
        char file[PATH + 1100];
        struct stat info;
        if (*e->d_name == '.')
            continue;
        snprintf(file, sizeof file, "%s/%s", path, e->d_name);
        if (!stat(file, &info)) // it may just have been replaced
            bytes += info.st_size;
    }
    if (d)
        closedir(d);
    return bytes;
}

static HzDisk count(const Folders *of)
{
    HzDisk now = {.here = *of->here ? folder_size(of->here) : -1, .all = folder_size(of->visit)};
    DIR *d = opendir(of->all);
    for (struct dirent *e; d && (e = readdir(d));) {
        char path[PATH + 1100];
        if (*e->d_name == '.')
            continue;
        snprintf(path, sizeof path, "%s/%s", of->all, e->d_name);
        now.all += folder_size(path);
    }
    if (d)
        closedir(d);
    return now;
}

static void *work(void *unused)
{
    static Folders folders;
    pthread_mutex_lock(&disk.lock);
    for (;;) {
        while (!disk.wanted)
            pthread_cond_wait(&disk.wake, &disk.lock);
        folders = disk.folders;
        unsigned change = disk.change;
        pthread_mutex_unlock(&disk.lock);
        double from = seconds();
        HzDisk result = count(&folders);
        double took = seconds() - from;
        pthread_mutex_lock(&disk.lock);
        disk.result = result;
        disk.counted = change;
        snprintf(disk.of, sizeof disk.of, "%s", folders.here);
        disk.next = seconds() + 2 + took * 20; // a slow disk has better things to do
        disk.wanted = 0;
    }
    return unused;
}

HzDisk disk_use(const char *here, const char *all, const char *visit)
{
    HzDisk now = {-1, -1};
    if (!here)
        here = "";
    pthread_mutex_lock(&disk.lock);
    int valid = disk.counted == disk.change && !strcmp(disk.of, here);
    if (valid)
        now = disk.result;
    if (!disk.wanted && (!valid || seconds() > disk.next)) {
        snprintf(disk.folders.here, sizeof disk.folders.here, "%s", here);
        snprintf(disk.folders.all, sizeof disk.folders.all, "%s", all);
        snprintf(disk.folders.visit, sizeof disk.folders.visit, "%s", visit);
        if (!disk.started) {
            pthread_t thread;
            disk.started = pthread_create(&thread, NULL, work, NULL) ? -1 : 1;
        }
        disk.wanted = disk.started > 0;
        pthread_cond_signal(&disk.wake);
    }
    pthread_mutex_unlock(&disk.lock);
    return now;
}

void disk_changed(void)
{
    pthread_mutex_lock(&disk.lock);
    disk.change++;
    pthread_mutex_unlock(&disk.lock);
}
