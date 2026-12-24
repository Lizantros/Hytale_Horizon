#include "dirent.h"
#include "dlfcn.h"
#include "sys/stat.h"
#include "pthread.h"
#include <errno.h>
#include <fcntl.h>
#include <share.h>
#include <stdint.h>
#undef fopen
#undef open

typedef struct { wchar_t text[PATH_MAX]; } Wide;

static const wchar_t *wide(const char *path, Wide *to)
{
    if (!MultiByteToWideChar(CP_UTF8, 0, path, -1, to->text, PATH_MAX)) to->text[0] = 0;
    return to->text;
}

FILE *port_fopen(const char *path, const char *mode)
{
    Wide file, how;
    return _wfsopen(wide(path, &file), wide(mode, &how), _SH_DENYNO);
}

// Others may go on writing the file meanwhile, as the game does with its log.
int port_open(const char *path, int flags, ...)
{
    Wide file;
    return _wsopen(wide(path, &file), flags | _O_BINARY | _O_NOINHERIT, _SH_DENYNO, 0600);
}

int port_mkdir(const char *path, int mode) { Wide w; (void)mode; return _wmkdir(wide(path, &w)); }
int port_rmdir(const char *path) { Wide w; return _wrmdir(wide(path, &w)); }
int port_unlink(const char *path) { Wide w; return _wunlink(wide(path, &w)); }
int port_exists(const char *path) { Wide w; return GetFileAttributesW(wide(path, &w)) != INVALID_FILE_ATTRIBUTES; }

int port_stat(const char *path, struct port_stat *info)
{
    Wide w;
    WIN32_FILE_ATTRIBUTE_DATA data;
    if (!GetFileAttributesExW(wide(path, &w), GetFileExInfoStandard, &data)) return -1;
    info->st_size = (long long)data.nFileSizeHigh << 32 | data.nFileSizeLow;
    return 0;
}

int port_rename(const char *from, const char *to)
{
    Wide a, b;
    if (MoveFileExW(wide(from, &a), wide(to, &b), MOVEFILE_REPLACE_EXISTING)) return 0;
    errno = GetLastError() == ERROR_FILE_NOT_FOUND ? ENOENT : EACCES;
    return -1;
}

int port_mkstemp(char *path)
{
    static volatile LONG next;
    char *end = path + strlen(path) - 6;
    for (int i = 0; i < 64; i++) {
        unsigned id = (unsigned)InterlockedIncrement(&next) * 7919u + (unsigned)GetTickCount();
        for (int k = 0; k < 6; k++, id /= 36) end[k] = "abcdefghijklmnopqrstuvwxyz0123456789"[id % 36];
        int file = port_open(path, _O_CREAT | _O_EXCL | _O_RDWR);
        if (file >= 0 || errno != EEXIST) return file;
    }
    return -1;
}

int port_clock(int which, struct timespec *now)
{
    if (which == CLOCK_MONOTONIC) {
        static LARGE_INTEGER rate;
        LARGE_INTEGER at;
        if (!rate.QuadPart) QueryPerformanceFrequency(&rate);
        QueryPerformanceCounter(&at);
        now->tv_sec = (time_t)(at.QuadPart / rate.QuadPart);
        now->tv_nsec = (long)(at.QuadPart % rate.QuadPart * 1000000000 / rate.QuadPart);
    } else if (which == CLOCK_THREAD_CPUTIME_ID) {
        FILETIME began, ended, kernel, user;
        GetThreadTimes(GetCurrentThread(), &began, &ended, &kernel, &user);
        uint64_t used = ((uint64_t)kernel.dwHighDateTime << 32 | kernel.dwLowDateTime) + ((uint64_t)user.dwHighDateTime << 32 | user.dwLowDateTime);
        now->tv_sec = (time_t)(used / 10000000);
        now->tv_nsec = (long)(used % 10000000 * 100);
    } else {
        FILETIME file;
        GetSystemTimeAsFileTime(&file);
        uint64_t at = ((uint64_t)file.dwHighDateTime << 32 | file.dwLowDateTime) - 116444736000000000ull; // since 1970
        now->tv_sec = (time_t)(at / 10000000);
        now->tv_nsec = (long)(at % 10000000 * 100);
    }
    return 0;
}

char *port_stpcpy(char *to, const char *from)
{
    size_t length = strlen(from);
    memcpy(to, from, length + 1);
    return to + length;
}

// ---- Folders

struct PortDir {
    HANDLE find;
    int first;
    WIN32_FIND_DATAW data;
    struct dirent entry;
};

DIR *port_opendir(const char *path)
{
    char all[PATH_MAX];
    Wide w;
    DIR *dir = calloc(1, sizeof *dir);
    if (!dir) return NULL;
    snprintf(all, sizeof all, "%s/*", path);
    dir->find = FindFirstFileW(wide(all, &w), &dir->data);
    dir->first = 1;
    if (dir->find != INVALID_HANDLE_VALUE) return dir;
    free(dir);
    return NULL;
}

struct dirent *port_readdir(DIR *dir)
{
    if (!dir->first && !FindNextFileW(dir->find, &dir->data)) return NULL;
    dir->first = 0;
    if (!WideCharToMultiByte(CP_UTF8, 0, dir->data.cFileName, -1, dir->entry.d_name, sizeof dir->entry.d_name, NULL, NULL))
        dir->entry.d_name[0] = 0;
    return &dir->entry;
}

int port_closedir(DIR *dir)
{
    FindClose(dir->find);
    free(dir);
    return 0;
}

// ---- Libraries

// The path of the module that holds an address, with / between folders.
int port_dladdr(const void *address, Dl_info *info)
{
    static char path[PATH_MAX];
    HMODULE module;
    Wide w;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, address, &module))
        return 0;
    DWORD length = GetModuleFileNameW(module, w.text, PATH_MAX);
    if (!length || length >= PATH_MAX || !WideCharToMultiByte(CP_UTF8, 0, w.text, -1, path, sizeof path, NULL, NULL)) return 0;
    for (char *at = path; *at; at++)
        if (*at == '\\') *at = '/';
    info->dli_fname = path;
    return 1;
}

void *port_dlopen(const char *name, int flags)
{
    char path[PATH_MAX];
    Dl_info self;
    Wide w;
    (void)flags;
    if (!port_dladdr((void *)port_dlopen, &self)) return NULL;
    if (strchr(name, ':')) snprintf(path, sizeof path, "%s", name); // with its drive: a whole path
    else snprintf(path, sizeof path, "%.*s%s", (int)(strrchr(self.dli_fname, '/') + 1 - self.dli_fname), self.dli_fname, name);
    for (char *at = path; *at; at++)
        if (*at == '/') *at = '\\';
    return (void *)LoadLibraryExW(wide(path, &w), NULL, LOAD_WITH_ALTERED_SEARCH_PATH);
}

void *port_dlsym(void *library, const char *name) { return (void *)GetProcAddress((HMODULE)library, name); }

// ---- Threads

int pthread_cond_timedwait(pthread_cond_t *c, pthread_mutex_t *m, const struct timespec *until)
{
    struct timespec now;
    port_clock(CLOCK_REALTIME, &now);
    double left = (double)(until->tv_sec - now.tv_sec) * 1000 + (double)(until->tv_nsec - now.tv_nsec) / 1e6;
    return SleepConditionVariableSRW(c, m, left > 0 ? (DWORD)left + 1 : 0, 0) ? 0 : 110;
}

static BOOL CALLBACK run_once(PINIT_ONCE once, void *work, void **unused)
{
    (void)once;
    (void)unused;
    ((void (*)(void))work)();
    return TRUE;
}
int pthread_once(pthread_once_t *once, void (*work)(void)) { return InitOnceExecuteOnce(once, run_once, (void *)work, NULL) ? 0 : 1; }

typedef struct { void *(*work)(void *); void *with; } Start;
static DWORD WINAPI run_thread(void *from)
{
    Start start = *(Start *)from;
    free(from);
    start.work(start.with);
    return 0;
}
int pthread_create(pthread_t *thread, const void *unused, void *(*work)(void *), void *with)
{
    (void)unused;
    Start *start = malloc(sizeof *start);
    if (!start) return 1;
    *start = (Start){work, with};
    if ((*thread = CreateThread(NULL, 0, run_thread, start, 0, NULL))) return 0;
    free(start);
    return 1;
}
int pthread_join(pthread_t thread, void **unused)
{
    (void)unused;
    WaitForSingleObject(thread, INFINITE);
    CloseHandle(thread);
    return 0;
}
