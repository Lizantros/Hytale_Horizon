#include "horizons/place.h"
#include <dirent.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static struct {
    int file, tried, given; // given: with hp_open
    time_t retry;
    char path[1024];
    char line[4096];
    int length;
    char owner[64];  // of the single player server, as "(uuid)"
    char place[256]; // save folder, or address of the server
    char world[256]; // solo: the world the player was last put in
    int solo, connecting;
    int slash; // the name of the save came with one at its end
    HpPlace now;
} hp = {.file = -1};

static void (*opening)(const char *config);
void hp_on_opening(void (*tell)(const char *config)) { __atomic_store_n(&opening, tell, __ATOMIC_RELEASE); }

static void open_log(const char *path)
{
    if (hp.file >= 0)
        close(hp.file);
    memset(&hp, 0, sizeof hp);
    snprintf(hp.path, sizeof hp.path, "%s", path);
    hp.file = open(path, O_RDONLY | O_CLOEXEC);
    hp.now.known = hp.file >= 0;
    hp.tried = 1;
}

void hp_open(const char *path)
{
    open_log(path);
    hp.given = 1;
}

static int is_log(const char *path)
{
    static const char end[] = "_client.log";
    size_t n = strlen(path);
    return n >= sizeof end && !strcmp(path + n - (sizeof end - 1), end);
}

#ifdef _WIN32
// The newest log in the folder the launcher names on the command line of the game. The names begin
// with the date.
static void game_log(char *path, size_t size)
{
    char line[8192], folder[900], newest[256] = "";
    if (!WideCharToMultiByte(CP_UTF8, 0, GetCommandLineW(), -1, line, sizeof line, NULL, NULL))
        return;
    const char *at = strstr(line, "--user-dir");
    if (at) {
        at += 10;
        while (*at == ' ' || *at == '=')
            at++;
        int quoted = *at == '"';
        size_t n = strcspn(at + quoted, quoted ? "\"" : " ");
        // The whole argument may be in quotes, as "--user-dir=C:\\...".
        const char *stop = strchr(at + quoted, '"');
        if (stop && (size_t)(stop - at - quoted) < n)
            n = (size_t)(stop - at - quoted);
        snprintf(folder, sizeof folder, "%.*s/Logs", (int)n, at + quoted);
    } else {
        wchar_t roaming[MAX_PATH];
        char text[MAX_PATH * 3];
        DWORD n = GetEnvironmentVariableW(L"APPDATA", roaming, MAX_PATH);
        if (!n || n >= MAX_PATH || !WideCharToMultiByte(CP_UTF8, 0, roaming, -1, text, sizeof text, NULL, NULL))
            return;
        snprintf(folder, sizeof folder, "%s/Hytale/UserData/Logs", text);
    }
    for (char *c = folder; *c; c++)
        if (*c == '\\')
            *c = '/';
    DIR *d = opendir(folder);
    for (struct dirent *e; d && (e = readdir(d));)
        if (is_log(e->d_name) && strlen(e->d_name) < sizeof newest && strcmp(e->d_name, newest) > 0)
            strcpy(newest, e->d_name);
    if (d)
        closedir(d);
    if (newest[0])
        snprintf(path, size, "%s/%s", folder, newest);
}
#else
// The log is one of the files the game itself holds open.
static void game_log(char *path, size_t size)
{
    char target[1024];
#ifdef __APPLE__
    for (int file = 3; file < 1024; file++) {
        if (fcntl(file, F_GETPATH, target) < 0)
            continue;
        if (is_log(target) && strlen(target) < size)
            strcpy(path, target);
    }
#else
    DIR *d = opendir("/proc/self/fd");
    for (struct dirent *e; d && (e = readdir(d));) {
        char link[300];
        snprintf(link, sizeof link, "/proc/self/fd/%s", e->d_name);
        ssize_t n = readlink(link, target, sizeof target - 1);
        if (n < 0)
            continue;
        target[n] = 0;
        if (is_log(target) && strlen(target) < size)
            strcpy(path, target);
    }
    if (d)
        closedir(d);
#endif
}
#endif

static void find_log(void)
{
    time_t now = time(NULL);
    if (hp.tried && now < hp.retry)
        return;
    hp.tried = 1;
    hp.retry = now + 5;
    char path[1024] = "";
    game_log(path, sizeof path);
    if (path[0])
        open_log(path);
}

static void copy_until(char *out, size_t size, const char *from, const char *stop)
{
    size_t n = strcspn(from, stop);
    if (n >= size)
        n = size - 1;
    memcpy(out, from, n);
    out[n] = 0;
}

// The identifier in the settings of a saved world: another world of the same name has another.
static void world_id(char *out, size_t size)
{
    out[0] = 0;
    char path[1700], text[8192];
    const char *logs = strstr(hp.path, "/Logs/");
    if (!logs || strstr(hp.place, "..") || strchr(hp.world, '/'))
        return;
    snprintf(path, sizeof path, "%.*s/Saves/%s/universe/worlds/%s/config.json", (int)(logs - hp.path), hp.path, hp.place, hp.world);
    FILE *f = fopen(path, "rb");
    if (!f)
        return;
    text[fread(text, 1, sizeof text - 1, f)] = 0;
    fclose(f);
    const char *at = strstr(text, "\"UUID\"");
    if (at && (at = strstr(at, "\"$binary\"")) && (at = strchr(at + 9, '"')))
        copy_until(out, size, at + 1, "\"");
}

// A folder name out of what tells the world from others.
static void name_world(char *out, size_t size, const char *place, const char *world, const char *id)
{
    char key[700];
    snprintf(key, sizeof key, "%s|%s|%s|%s", hp.solo ? "solo" : "server", place, world, id);
    uint32_t hash = 2166136261u;
    for (const char *c = key; *c; c++)
        hash = (hash ^ (unsigned char)*c) * 16777619u;
    int n = snprintf(out, size, "%s-%.48s%s%.48s", hp.solo ? "solo" : "server", place, world[0] ? "-" : "", world);
    for (int i = 0; i < n; i++)
        if (!((out[i] >= 'a' && out[i] <= 'z') || (out[i] >= 'A' && out[i] <= 'Z') || (out[i] >= '0' && out[i] <= '9') || out[i] == '-'))
            out[i] = '_';
    snprintf(out + n, size - (size_t)n, "-%08x", hash);
}

// Where the add-on of ahead.h keeps its files: in the folder that the game gives it in the save.
static void name_ahead(const char *world)
{
    const char *logs = strstr(hp.path, "/Logs/");
    hp.now.ahead[0] = 0;
    if (hp.solo && !hp.now.vague && logs && !strstr(hp.place, "..") && !strstr(world, "..") && !strpbrk(world, "/\\:"))
        snprintf(hp.now.ahead, sizeof hp.now.ahead, "%.*s/Saves/%s/mods/Horizon_LandAhead/%s", (int)(logs - hp.path), hp.path, hp.place, world);
}

static void arrive(void)
{
    hp.connecting = 0;
    if (!hp.place[0])
        return; // nowhere known: better no distant terrain than that of another world
    char id[64] = "", world[256];
    snprintf(world, sizeof world, "%s", hp.solo ? hp.world : "");
    hp.now.vague = !hp.solo || !world[0];
    if (hp.solo && !strncmp(world, "instance-", 9)) {
        // Instances are made anew for each visit, with an identifier at the end.
        size_t n = strlen(world);
        if (n > 37 && world[n - 37] == '-')
            world[n - 37] = 0;
        hp.now.vague = 1;
    } else if (hp.solo && world[0])
        world_id(id, sizeof id);
    name_world(hp.now.name, sizeof hp.now.name, hp.place, world, id);
    hp.now.before[0] = 0;
    if (hp.slash) { // Windows, and not in the first session of a world: it had two names
        char place[sizeof hp.place + 1];
        snprintf(place, sizeof place, "%s\\", hp.place);
        name_world(hp.now.before, sizeof hp.now.before, place, world, id);
    }
    name_ahead(world);
    hp.now.visit++;
    hp.now.ready = 1;
}

static int starts(const char *text, const char *with) { return !strncmp(text, with, strlen(with)); }

// "time|LEVEL|Logger.Name|message"
static void read_line(char *line)
{
    char *logger = strchr(line, '|');
    if (!logger || !(logger = strchr(logger + 1, '|')))
        return;
    char *text = strchr(++logger, '|');
    if (!text)
        return;
    *text++ = 0;
    const char *from = strrchr(logger, '.');
    from = from ? from + 1 : logger;
    if (!strcmp(from, "SingleplayerServer")) {
        char *at = strstr(text, "Singleplayer mode, owner: ");
        if (at && (at = strchr(at, '('))) {
            copy_until(hp.owner, sizeof hp.owner - 1, at, ")");
            strcat(hp.owner, ")");
        }
        // "[World|name] Adding player 'who' to world 'name' at location ... (uuid)"
        static const char adding[] = "] Adding player '";
        char *world = strstr(text, "[World|"), *end = world ? strchr(world, ']') : NULL;
        if (end && starts(end, adding) && hp.owner[0] && strstr(end, hp.owner)) {
            *end = 0;
            snprintf(hp.world, sizeof hp.world, "%s", world + 7);
        }
    } else if (starts(text, "Connecting to singleplayer world \"")) {
        copy_until(hp.place, sizeof hp.place, strchr(text, '"') + 1, "/\"");
        size_t length = strlen(hp.place);
        hp.slash = length && hp.place[length - 1] == '\\';
        if (hp.slash)
            hp.place[length - 1] = 0;
        hp.solo = hp.connecting = 1;
        hp.world[0] = hp.now.ready = 0;
    } else if (starts(text, "Saved mod configuration to ")) {
        void (*tell)(const char *) = __atomic_load_n(&opening, __ATOMIC_ACQUIRE);
        char *config = text + strlen("Saved mod configuration to "), *end = config + strlen(config);
        while (end > config && (end[-1] == ' ' || end[-1] == '\r'))
            *--end = 0;
        for (char *c = config; *c; c++)
            *c = *c == '\\' ? '/' : *c;
        if (tell && strstr(config, "/Saves/"))
            tell(config);
    } else if (starts(text, "Connecting to server ") || starts(text, "Connecting to multiplayer server ") ||
               starts(text, "Connecting to the assigned match at ")) {
        // Written from several places of the game. The address comes last.
        char *end = text + strlen(text);
        while (end > text && (end[-1] == ' ' || end[-1] == '\r' || end[-1] == '.'))
            *--end = 0;
        char *address = strrchr(text, ' ');
        snprintf(hp.place, sizeof hp.place, "%s", address ? address + 1 : "");
        hp.solo = 0;
        hp.connecting = 1;
        hp.now.ready = 0;
    } else if (!strcmp(from, "PacketHandler") && starts(text, "Received JoinWorldPacket"))
        hp.now.ready = 0;
    else if (!strcmp(from, "Program") && starts(text, "Changing from Stage ")) {
        // On the way to another world without a word about which one: the old one is over.
        if (!strstr(text, " to InGame")) {
            hp.now.ready = 0;
            if (!hp.connecting || !strstr(text, " to GameLoading"))
                hp.place[0] = hp.connecting = 0;
        }
    }
    if (!strcmp(from, "AppGameLoading") && starts(text, "GameInstance.OnWorldJoined"))
        arrive();
}

static void read_on(void)
{
    if (hp.file < 0)
        find_log();
    if (hp.file < 0)
        return;
    char data[65536];
    for (ssize_t n; (n = read(hp.file, data, sizeof data)) > 0;)
        for (ssize_t i = 0; i < n; i++) {
            if (data[i] == '\n') {
                hp.line[hp.length] = 0;
                read_line(hp.line);
                hp.length = 0;
            } else if (hp.length < (int)sizeof hp.line - 1)
                hp.line[hp.length++] = data[i];
        }
}

static struct {
    pthread_mutex_t lock;
    HpPlace now; // what the thread below has read
} told = {.lock = PTHREAD_MUTEX_INITIALIZER};

static void *follow(void *unused)
{
    (void)unused;
    for (;;) {
        read_on();
        pthread_mutex_lock(&told.lock);
        told.now = hp.now;
        pthread_mutex_unlock(&told.lock);
        usleep(5000);
    }
    return NULL;
}

// The game writes its log while the disk may be busy, and reading it can take as long as that. Only
// the first time is on the game's own thread: nothing may be recorded before the world is known.
const HpPlace *hp_poll(void)
{
    static HpPlace now;
    static int following;
    if (hp.given || following < 0) {
        read_on();
        return &hp.now;
    }
    if (!following) {
        pthread_t thread;
        read_on();
        now = told.now = hp.now;
        following = pthread_create(&thread, NULL, follow, NULL) ? -1 : 1;
    } else if (!pthread_mutex_trylock(&told.lock)) {
        now = told.now;
        pthread_mutex_unlock(&told.lock);
    }
    return &now;
}
