// See driver.h.
#include "hook/driver.h"
#ifdef _WIN32
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <windows.h>
#include "core/files.h"

// The numbers and layouts are of NVIDIA's public nvapi_interface.h, nvapi.h and NvApiDriverSettings.h.
typedef struct {
    uint32_t version;
    uint16_t name[2048];
    uint32_t id, type, location, isPredefined, isPredefinedValid;
    struct { uint32_t value; uint8_t rest[4096]; } predefined, current;
} Setting;
typedef struct { uint32_t version, isPredefined; uint16_t name[2048], friendly[2048], launcher[2048]; } Application;
_Static_assert(sizeof(Setting) == 12320 && sizeof(Application) == 12296, "as in nvapi.h");

static int filtering;

static void ask(void)
{
    static const struct { uint32_t id; const char *name; } wanted[] = {
        {0x107EFC5B, "antialiasing mode"}, {0x10D773D2, "antialiasing"}, {0x10D48A85, "transparency antialiasing"},
        {0x10ECDB82, "antialiasing behavior"}, {0x0098C1AC, "MFAA"}, {0x1074C972, "FXAA"}, {0x10D2BB16, "anisotropic mode"},
        {0x101E61A9, "anisotropic filtering"}, {0x00738E8F, "texture bias"}, {0x0019BB68, "negative texture bias"},
        {0x20797D6C, "texture quality"}, {0x20D690F8, "present method"}};
    HMODULE library = LoadLibraryExA("nvapi64.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    void *(*query)(uint32_t) = library ? (void *(*)(uint32_t))GetProcAddress(library, "nvapi_QueryInterface") : NULL;
    if (!query) return;
    int (*initialize)(void) = (int (*)(void))query(0x0150E828);
    int (*create)(void **) = (int (*)(void **))query(0x0694D52E), (*load)(void *) = (int (*)(void *))query(0x375DBD6B),
        (*destroy)(void *) = (int (*)(void *))query(0xDAD9CFF8);
    int (*overall)(void *, void **) = (int (*)(void *, void **))query(0x617BFF9F);
    int (*find)(void *, uint16_t *, void **, Application *) = (int (*)(void *, uint16_t *, void **, Application *))query(0xEEE566B2);
    int (*get)(void *, void *, uint32_t, Setting *) = (int (*)(void *, void *, uint32_t, Setting *))query(0x73BF8338);
    void *session = NULL, *profile[2] = {NULL};
    if (!initialize || !create || !load || !destroy || !overall || !find || !get || initialize() || create(&session)) return;
    static Application application = {.version = sizeof(Application) | 1 << 16};
    static uint16_t name[2048];
    for (int i = 0; "hytaleclient.exe"[i]; i++) name[i] = (uint16_t)"hytaleclient.exe"[i];
    int found = 0, chosen = 0;
    if (!load(session)) {
        if (find(session, name, &profile[0], &application)) profile[0] = NULL;
        if (overall(session, &profile[1])) profile[1] = NULL;
        for (int p = 0; p < 2; p++)
            for (unsigned i = 0; profile[p] && i < sizeof wanted / sizeof *wanted; i++) {
                static Setting s;
                memset(&s, 0, sizeof s);
                s.version = sizeof s | 1 << 16;
                if (get(session, profile[p], wanted[i].id, &s)) continue; // not set
                found++;
                // What is set for Hytale goes before what is set for all.
                if (wanted[i].id == 0x10D2BB16 && !chosen++) filtering = s.current.value == 1; // chosen by the player, not by the game
                log_line("check: NVIDIA setting %s, %s: %s = %x", p ? "for all programs" : "for Hytale",
                         s.isPredefined ? "by NVIDIA" : "by the player", wanted[i].name, (unsigned)s.current.value);
            }
        if (!found) log_line("check: the NVIDIA settings leave antialiasing, filtering and the way to the screen to the game; a profile for Hytale: %s", profile[0] ? "yes" : "no");
    }
    destroy(session);
}

int driver_forces_filtering(void)
{
    static pthread_once_t once = PTHREAD_ONCE_INIT;
    pthread_once(&once, ask);
    return filtering;
}
#else
int driver_forces_filtering(void) { return 0; }
#endif
