// See log.h.
#include <fcntl.h>
#include <limits.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include "core/files.h"
#include "core/log.h"

enum { LINES = 20000, PROBLEM_LINES = 5000, KINDS = 128, SHOWN = 3 };
static const char ENDED[] = "ended, problems: "; // the last line of a run that was not cut short
static const char CUT[] = "the run before was cut short, "; // in the first line after such a run
static const char FULL[] = "the log is long enough: only problems from here on\n";

// ---- What is written

// The log is written on a thread of its own: the game's must not wait for a slow or busy disk.
static struct {
    pthread_mutex_t lock; // all but the file
    pthread_cond_t wake;
    int started, lines, lost, problems;
    size_t length;
    char text[1 << 16]; // not written yet
    struct {
        const char *format;
        int times;
    } kind[KINDS]; // of problem
    pthread_mutex_t writing; // the file
    int file;
} pages = {.lock = PTHREAD_MUTEX_INITIALIZER, .wake = PTHREAD_COND_INITIALIZER, .writing = PTHREAD_MUTEX_INITIALIZER, .file = -1};

static void put(int file, const char *text, size_t length)
{
    while (file >= 0 && length) {
        ssize_t n = write(file, text, (unsigned)length);
        if (n <= 0) return;
        text += n;
        length -= (size_t)n;
    }
}

// Call with the lock.
static void add(const char *line, size_t length)
{
    if (pages.length + length > sizeof pages.text) {
        pages.lost++;
        return;
    }
    memcpy(pages.text + pages.length, line, length);
    pages.length += length;
}

static size_t stamp(char *line, size_t size)
{
    struct timespec now;
    struct tm local;
    clock_gettime(CLOCK_REALTIME, &now);
    localtime_r(&now.tv_sec, &local);
    return (size_t)snprintf(line, size, "%02d:%02d:%02d.%03ld ", local.tm_hour, local.tm_min, local.tm_sec, now.tv_nsec / 1000000);
}

// ---- The file, and that of the run before

// 1 when that run came to its end, 0 when it did not, -1 when there was none.
static int came_to_end(const char *path)
{
    char text[512];
    FILE *file = fopen(path, "rb");
    if (!file) return -1;
    if (fseek(file, -(long)sizeof text + 1, SEEK_END)) rewind(file);
    text[fread(text, 1, sizeof text - 1, file)] = 0;
    fclose(file);
    return strstr(text, ENDED) != NULL;
}

// Two are kept beside the new one: the last run, and the last that was cut short. Whoever starts the
// game again after a crash still has its log.
static int open_log(void)
{
    char path[PATH_MAX + 32], old[PATH_MAX + 48], line[256];
    snprintf(path, sizeof path, "%s/horizon.log", mod_directory());
    int ended = came_to_end(path);
    const char *name = ended ? "horizon.previous.log" : "horizon.crashed.log";
    snprintf(old, sizeof old, "%s/%s", mod_directory(), name);
    int kept = ended >= 0 && !rename(path, old);
    int file = open(path, O_WRONLY | O_CREAT | O_TRUNC | O_APPEND | O_CLOEXEC, 0644);
    if (!ended && kept) {
        size_t at = stamp(line, sizeof line);
        int more = snprintf(line + at, sizeof line - at, "%sby a crash or by force: its log is now %s\n", CUT, name);
        put(file, line, at + (size_t)more);
    }
    return file;
}

static void *write_log(void *unused)
{
    static char text[sizeof pages.text];
    char line[128];
    (void)unused;
    pthread_mutex_lock(&pages.writing);
    pages.file = open_log();
    pthread_mutex_unlock(&pages.writing);
    for (;;) {
        pthread_mutex_lock(&pages.lock);
        while (!pages.length) pthread_cond_wait(&pages.wake, &pages.lock);
        size_t length = pages.length;
        int lost = pages.lost;
        memcpy(text, pages.text, length);
        pages.length = 0;
        pages.lost = 0;
        pthread_mutex_lock(&pages.writing); // before the other is free, or the last line could overtake these
        pthread_mutex_unlock(&pages.lock);
        put(pages.file, text, length);
        if (lost) put(pages.file, line, (size_t)snprintf(line, sizeof line, PROBLEM "%d lines are missing here, the disk was too slow for them\n", lost));
        pthread_mutex_unlock(&pages.writing);
    }
    return NULL;
}

// ---- What nobody else has to know

static struct {
    char mod[PATH_MAX], home[PATH_MAX], user[64];
} own;

static void copy_variable(char *to, size_t size, const char *name)
{
    const char *value = getenv(name);
    if (value && !*to) snprintf(to, size, "%s", value);
}

static void learn_own(void)
{
    snprintf(own.mod, sizeof own.mod, "%s", mod_directory());
    copy_variable(own.home, sizeof own.home, "HOME");
    copy_variable(own.home, sizeof own.home, "USERPROFILE");
    copy_variable(own.user, sizeof own.user, "USER");
    copy_variable(own.user, sizeof own.user, "USERNAME");
}

static int plain(char c) { return c == '\\' ? '/' : c >= 'A' && c <= 'Z' ? c + 32 : c; }

// Length of `with` where the text begins with it, whatever its case and slashes, or 0.
static size_t begins(const char *text, const char *with)
{
    size_t n = 0;
    while (with[n] && plain(text[n]) == plain(with[n])) n++;
    return with[n] ? 0 : n;
}

// Length of the name of a folder that stands here.
static size_t folder(const char *text) { return strcspn(text, "/\\\"'\r\n"); }

// Puts something shorter in place of the folder of the mod, that of the player, and the player's name.
static void hide_own(char *text)
{
    static pthread_once_t once = PTHREAD_ONCE_INIT;
    pthread_once(&once, learn_own);
    char *to = text;
    for (const char *from = text; *from;) {
        size_t n;
        if (strlen(own.mod) > 5 && (n = begins(from, own.mod))) {
            to = memcpy(to, "<mod>", 5), to += 5;
            from += n;
        } else if (strlen(own.home) > 2 && (n = begins(from, own.home))) {
            *to++ = '~';
            from += n;
        } else if ((n = begins(from, "/home/")) || (n = begins(from, "/users/"))) { // written in another way than known
            memmove(to, from, n);
            to += n;
            from += n;
            if ((n = folder(from))) *to++ = '?';
            from += n;
        } else if (plain(*from) == '/' && *own.user && (n = begins(from + 1, own.user)) && folder(from + 1) == n) {
            *to++ = *from;
            *to++ = '?';
            from += n + 1;
        } else
            *to++ = *from++;
    }
    *to = 0;
}

// ---- A copy to paste

// Adds a log to a text: whole lines, with a gap where it has more than `head` and `tail` bytes. Returns the new end.
static char *add_file(char *to, const char *name, size_t head, size_t tail)
{
    char path[PATH_MAX + 48];
    snprintf(path, sizeof path, "%s/%s", mod_directory(), name);
    FILE *file = fopen(path, "rb");
    if (!file) return to;
    to += sprintf(to, "== %s\n", name);
    fseek(file, 0, SEEK_END);
    long size = ftell(file);
    rewind(file);
    int whole = size <= (long)(head + tail);
    char *from = to, *end = to + fread(to, 1, whole ? head + tail : head, file);
    while (end > from && end[-1] != '\n') end--; // the last line may not be finished
    if (!whole) {
        end += sprintf(end, "[...]\n");
        fseek(file, -(long)tail, SEEK_END);
        size_t length = fread(end, 1, tail, file);
        const char *line = memchr(end, '\n', length);
        size_t skipped = line ? (size_t)(line + 1 - end) : length;
        length -= skipped;
        memmove(end, end + skipped, length);
        from = end;
        end += length;
        while (end > from && end[-1] != '\n') end--;
    }
    fclose(file);
    return end;
}

char *log_copy(void)
{
    enum { HEAD = 6000, TAIL = 38000, OLD_HEAD = 1000, OLD_TAIL = 14000 }; // GitHub takes 65,536
    char *text = malloc(HEAD + TAIL + OLD_HEAD + OLD_TAIL + 256);
    if (!text) return NULL;
    char *end = add_file(text, "horizon.log", HEAD, TAIL);
    *end = 0;
    if (strstr(text, CUT)) end = add_file(end, "horizon.crashed.log", OLD_HEAD, OLD_TAIL);
    *end = 0;
    if (end == text) {
        free(text);
        return NULL;
    }
    for (char *c = text; c < end; c++)
        if (!*c) *c = '?'; // a disk that failed: the rest is still worth reading
    hide_own(text); // once more: the older log may be of an earlier version
    return text;
}

// ---- Writing

// How often this problem has come, or 0 when it need not be written again. Call with the lock.
static int count_problem(const char *format)
{
    pages.problems++;
    for (int i = 0; i < KINDS; i++) {
        if (!pages.kind[i].format) pages.kind[i].format = format;
        if (pages.kind[i].format != format) continue;
        int times = ++pages.kind[i].times;
        return times <= SHOWN || !(times & (times - 1)) ? times : 0;
    }
    return 1;
}

void log_line(const char *format, ...)
{
    char line[2048];
    int times = 0, problem = !strncmp(format, PROBLEM, sizeof PROBLEM - 1);
    pthread_mutex_lock(&pages.lock);
    if (problem) times = count_problem(format);
    int most = problem ? LINES + PROBLEM_LINES : LINES, wanted = (times || !problem) && pages.lines < most;
    if (wanted && ++pages.lines == LINES) add(FULL, sizeof FULL - 1);
    pthread_mutex_unlock(&pages.lock);
    if (!wanted) return;

    size_t at = stamp(line, sizeof line), room = sizeof line - at - 32;
    va_list values;
    va_start(values, format);
    int more = vsnprintf(line + at, room, format, values);
    va_end(values);
    if (more < 0) return;
    hide_own(line + at);
    size_t length = strlen(line);
    if (times > SHOWN) length += (size_t)snprintf(line + length, sizeof line - length - 1, " (%d times now)", times);
    line[length++] = '\n';

    pthread_mutex_lock(&pages.lock);
    if (!pages.started) {
        pthread_t thread;
        pages.started = pthread_create(&thread, NULL, write_log, NULL) ? -1 : 1;
    }
    if (pages.started > 0) {
        add(line, length);
        pthread_cond_signal(&pages.wake);
    }
    pthread_mutex_unlock(&pages.lock);
}

// Whoever has the locks may never give them back.
void log_last_words(const char *text, size_t length)
{
    put(pages.file, pages.text, pages.length <= sizeof pages.text ? pages.length : 0);
    put(pages.file, text, length);
}

// On Windows all other threads are gone by now, perhaps with a lock in their hands.
static int lock_soon(pthread_mutex_t *lock)
{
    for (int i = 0; i < 200; i++) {
        if (!pthread_mutex_trylock(lock)) return 1;
        usleep(1000);
    }
    return 0;
}

// When the game ends in the proper way.
__attribute__((destructor)) static void end_log(void)
{
    char line[128];
    if (pages.started <= 0 || !lock_soon(&pages.lock)) return;
    if (lock_soon(&pages.writing)) {
        size_t at = stamp(line, sizeof line);
        at += (size_t)snprintf(line + at, sizeof line - at, "%s%d\n", ENDED, pages.problems);
        put(pages.file, pages.text, pages.length);
        put(pages.file, line, at);
        pages.length = 0;
        pages.file = -1;
        pthread_mutex_unlock(&pages.writing);
    }
    pthread_mutex_unlock(&pages.lock);
}
