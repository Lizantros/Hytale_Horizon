// What the log holds, what it leaves out, and what remains of it after a crash.
// Usage: log <new folder> [part]; without a part it runs itself once for each.
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/core/log.c"
#include "../src/core/crash.h"

static char text[1 << 22];

static const char *content(const char *folder, const char *name)
{
    char path[PATH_MAX];
    snprintf(path, sizeof path, "%s/%s", folder, name);
    FILE *file = fopen(path, "rb");
    if (!file) return NULL;
    text[fread(text, 1, sizeof text - 1, file)] = 0;
    fclose(file);
    return text;
}

static int count(const char *what)
{
    int n = 0;
    for (const char *at = text; (at = strstr(at, what)); at++) n++;
    return n;
}

static void hides(const char *from, const char *expected)
{
    char line[256];
    snprintf(line, sizeof line, "%s", from);
    hide_own(line);
    if (strcmp(line, expected)) printf("%s became %s, not %s\n", from, line, expected), exit(1);
}

static void hide(void)
{
    char none[] = "";
    hide_own(none); // learns the real ones, once
    strcpy(own.mod, "D:/Games/Zoe/Client/.horizon");
    strcpy(own.home, "C:\\Users\\Zoe");
    strcpy(own.user, "Zoe");
    hides("cannot open D:\\games\\zoe\\client\\.horizon\\files/a.vert", "cannot open <mod>\\files/a.vert");
    hides("C:/Users/Zoe/AppData and c:\\users\\zoe\\x", "~/AppData and ~\\x");
    hides("\"C:\\Users\\Zoe Doe\\x\"", "\"~ Doe\\x\""); // of another account
    hides("/var/home/another/x \\\\?\\E:\\Users\\Long Name\\y", "/var/home/?/x \\\\?\\E:\\Users\\?\\y");
    hides("/run/media/zoe/disk /zoeland Zoe", "/run/media/?/disk /zoeland Zoe");
    hides("60 fps, 1/2 shown", "60 fps, 1/2 shown");
    hides("", "");
    hides("/home/", "/home/");
}

// A copy to paste: whole lines, no names, and not too long.
static void copy(const char *folder)
{
    char path[PATH_MAX];
    snprintf(path, sizeof path, "%s/horizon.log", folder);
    char *all = log_copy();
    assert(!all); // there is none yet
    FILE *file = fopen(path, "wb");
    assert(file && fputs("one C:\\Users\\Zoe\\x\ntwo\nnot finis", file) >= 0 && !fclose(file));
    assert((all = log_copy()) && !strcmp(all, "== horizon.log\none ~\\x\ntwo\n"));
    free(all);
    file = fopen(path, "wb");
    assert(file && fprintf(file, "10:00:00.000 %sby a crash\n", CUT) > 0);
    for (int i = 0; i < 20000; i++) fprintf(file, "line %d of /home/someone/x\n", i);
    assert(!fclose(file));
    snprintf(path, sizeof path, "%s/horizon.crashed.log", folder);
    file = fopen(path, "wb");
    assert(file && fputs("before /home/someone/y\n", file) >= 0);
    for (int i = 0; i < 5000; i++) fprintf(file, "old %d\n", i);
    assert(!fclose(file));
    all = log_copy();
    assert(all && strlen(all) > 40000 && strlen(all) < 65000 && !strstr(all, "someone"));
    assert(strstr(all, "\nline 0 of /home/?/x\n") && strstr(all, "\n[...]\nline 1") && strstr(all, "\nline 19999 of /home/?/x\n== horizon.crashed.log\nbefore /home/?/y\n"));
    assert(strstr(all, "\nold 4999\n") && all[strlen(all) - 1] == '\n');
    free(all);
    snprintf(path, sizeof path, "%s/horizon.log", folder);
    assert(!unlink(path));
    snprintf(path, sizeof path, "%s/horizon.crashed.log", folder);
    assert(!unlink(path));
}

static void *talk(void *unused)
{
    for (int i = 0; i < 2000; i++) {
        log_line("line %d", i);
        if (i % 50 == 0) usleep(1000);
    }
    return unused;
}

// One part of this test, in a process of its own.
static int run(const char *part)
{
    if (!strcmp(part, "end")) {
        pthread_t thread[4];
        for (int i = 0; i < 4; i++) assert(!pthread_create(&thread[i], NULL, talk, NULL));
        for (int i = 0; i < 4; i++) pthread_join(thread[i], NULL);
        for (int i = 0; i < 1000; i++) log_line(PROBLEM "it fails with %d", i);
        log_line(PROBLEM "something else");
        return 0; // at once: the last lines must still be written
    }
    if (!strcmp(part, "long")) {
        for (int i = 0; i < 30000; i++) {
            log_line("much to say %d", i);
            if (i % 500 == 0) usleep(5000);
        }
        log_line(PROBLEM "late");
        return 0;
    }
    if (!strcmp(part, "flood")) { // while the disk takes nothing
        static char much[1500];
        memset(much, 'x', sizeof much - 1);
        pages.started = 1; // it only seems so
        for (int i = 0; i < 100; i++) log_line("%s", much);
        pages.started = 0;
        log_line("starts it");
        usleep(200000);
        log_line("after it");
        return 0;
    }
    if (!strcmp(part, "crash")) {
#ifdef _WIN32
        SetErrorMode(SEM_NOGPFAULTERRORBOX); // no window that waits for somebody
#endif
        crash_watch();
        log_line("just before");
        usleep(200000);
        static volatile int *volatile nowhere = (int *)(uintptr_t)0x10;
        *nowhere = 1;
    }
    return 2;
}

int main(int argc, char **argv)
{
    static char variable[PATH_MAX + 32], command[PATH_MAX * 2 + 64];
    assert(argc > 1);
    snprintf(variable, sizeof variable, "HORIZON_DIR=%s", argv[1]);
    putenv(variable);
    if (argc > 2) return run(argv[2]);
    hide();
    copy(argv[1]);
    static const char *const part[] = {"end", "crash", "end", "long", "flood"};
    for (int i = 0; i < 5; i++) {
#ifdef _WIN32
        snprintf(command, sizeof command, "\"\"%s\" \"%s\" %s\"", argv[0], argv[1], part[i]);
#else
        snprintf(command, sizeof command, "ulimit -c 0; { '%s' '%s' %s; } %s", argv[0], argv[1], part[i], i == 1 ? "2> /dev/null" : "");
#endif
        int crashed = system(command) != 0;
        assert(crashed == !strcmp(part[i], "crash"));
        assert(content(argv[1], "horizon.log"));
        if (i == 0) {
            assert(count("line 1999\n") == 4 && count("missing") == 0 && count("cut short") == 0);
            // The first three, then each time it has doubled: 4 to 512.
            assert(count(PROBLEM "it fails") == 11 && strstr(text, "it fails with 511 (512 times now)") && count("something else") == 1);
            assert(strstr(text, "ended, problems: 1001\n") && !content(argv[1], "horizon.crashed.log"));
        } else if (i == 1) {
            assert(strstr(text, "just before\n") && strstr(text, PROBLEM "the mod crashed at 0x") && strstr(text, "touching 0x10\n"));
            assert(count("ended, ") == 0 && content(argv[1], "horizon.previous.log") && count("something else") == 1);
        } else if (i == 2) {
            assert(count("cut short") == 1 && content(argv[1], "horizon.crashed.log") && count("the mod crashed") == 1);
        } else if (i == 3) {
            assert(count("much to say") <= LINES && count("much to say") > LINES / 2);
            assert(count("long enough") == 1 && count(PROBLEM "late") == 1);
            assert(content(argv[1], "horizon.crashed.log") && count("the mod crashed") == 1); // kept
        } else
            assert(count("lines are missing here") == 1 && count("after it\n") == 1);
    }
    puts("PASS: log");
    return 0;
}
