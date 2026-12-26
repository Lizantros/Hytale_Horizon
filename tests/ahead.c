// Land made ahead, from the files of the add-on to the nodes, and how the add-on gets into a world.
// Usage: ahead <folder of land from addon/test> <new folder>
#include <assert.h>
#include <math.h>
#include <stdarg.h>
#include "../src/horizons/world.c"
#include "hook/addon.c"

int setting[SETTINGS];
void log_line(const char *format, ...) { (void)format; }
char *read_file(const char *name, size_t *size)
{
    *size = 5;
    return strcmp(name, "addon/Horizon-LandAhead.jar") ? NULL : strcpy(malloc(8), "a jar");
}
static void (*tell)(const char *);
void hp_on_opening(void (*to)(const char *)) { tell = to; }
const HpPlace *hp_poll(void) { return NULL; }

static int problems, said;
static void say(const char *format, ...)
{
    va_list values;
    said++;
    problems += !strncmp(format, PROBLEM, sizeof PROBLEM - 1);
    va_start(values, format);
    vprintf(format, values);
    va_end(values);
    putchar('\n');
}

static int height(int x, int z) { return 100 + (int)round(12 * sin(x / 20.0) * cos(z / 25.0)); } // as in LandTest.java

static void switched(const char *config, int offered, const char *expected)
{
    char *text = addon_switch_on(config, offered);
    if (expected ? !text || strcmp(text, expected) : text != NULL) {
        printf("%s\nbecame\n%s\n", config, text ? text : "nothing");
        assert(0);
    }
    free(text);
}

static void write_text(const char *path, const char *text)
{
    FILE *f = fopen(path, "wb");
    assert(f && fputs(text, f) >= 0 && !fclose(f));
}

#define ENTRY "\n    \"Horizon:LandAhead\": {\n      \"Enabled\": true\n    }"
int main(int argc, char **argv)
{
    assert(argc == 3);
    const char *ahead = argv[1];
    char world[4000], path[4300];
    setvbuf(stdout, NULL, _IONBF, 0);

    // The settings of a world.
    switched("{\n  \"Version\": 4,\n  \"Mods\": {}\n}", 0, "{\n  \"Version\": 4,\n  \"Mods\": {" ENTRY "}\n}");
    switched("{\"Mods\": { \"A:B\": {\"Enabled\": false}}}", 0, "{\"Mods\": {" ENTRY ", \"A:B\": {\"Enabled\": false}}}");
    switched("{\"Backup\": {\"Mods\": {}}}", 0, "{\n  \"Mods\": {" ENTRY "\n  },\"Backup\": {\"Mods\": {}}}");
    switched("{}", 0, "{\n  \"Mods\": {" ENTRY "\n  }}");
    switched("{\"Mods\": {\"Horizon:LandAhead\": {\"Enabled\": false}}}", 1, NULL); // the player's choice
    switched("{\"Mods\": {\"Horizon:LandAhead\": {\"Enabled\": false}}}", 0, "{\"Mods\": {\"Horizon:LandAhead\": {\"Enabled\": true}}}");
    switched("{\"Mods\": {\"Horizon:LandAhead\": {\"Enabled\": true}}}", 0, NULL);
    switched("{\"Name\": \"\\\"Mods\\\": {}\", \"Mods\": 3}", 0, NULL);
    switched("{\"Mods\": {}", 0, NULL); // cut
    switched("", 0, NULL);
    snprintf(path, sizeof path, "%s/Saves", argv[2]);
    mkdir(argv[2], 0755), mkdir(path, 0755);
    strcat(path, "/one");
    mkdir(path, 0755);
    strcat(path, "/config.json");
    write_text(path, "{\"Mods\": {}}");
    addon_follow();
    assert(!tell); // not chosen
    companion = 1; // but another mod wants to know where the player is, even without any distant terrain
    addon_follow();
    assert(tell);
    tell(path);
    size_t length;
    char *shared = read_all(path, &length);
    assert(shared && !strcmp(shared, "{\"Mods\": {" ENTRY "}}"));
    free(shared);
    write_text(path, "{\"Mods\": {}}");
    companion = 0;
    tell(path); // without one, and without a choice, nothing
    shared = read_all(path, &length);
    assert(shared && !strcmp(shared, "{\"Mods\": {}}"));
    free(shared);
    setting[SET_AHEAD] = 32, setting[SET_TERRAIN] = 2;
    addon_follow();
    tell(path);
    size_t size;
    char *text = read_all(path, &size);
    assert(text && !strcmp(text, "{\"Mods\": {" ENTRY "}}"));
    free(text);
    snprintf(path, sizeof path, "%s/Mods/Horizon-LandAhead.jar", argv[2]);
    text = read_all(path, &size);
    assert(text && size == 5);
    free(text);

    // One chunk was recorded already.
    snprintf(world, sizeof world, "%s/world", argv[2]);
    hw_start(world, 0, NULL, 0, say);
    HvSurfel own = {(uint32_t)(3 | 4 << 5 | 5 << 10 | HV_YP << 15 | 15 << 18), 0x55123456};
    HvAtlas atlas;
    static uint8_t green[32 * 32 * 4];
    memset(green, 255, sizeof green);
    for (int i = 0; i < 16; i++) // one corner is darker, as nothing the add-on makes
        memset(green + i * 32 * 4, 90, 16 * 3);
    assert(hv_atlas(&atlas, green, 32, 32, 1));
    hw_atlas(atlas);
    static HvVertex v[4];
    static const uint32_t index[6] = {0, 1, 2, 0, 2, 3};
    for (int k = 0; k < 4; k++)
        v[k] = (HvVertex){.position = {(int16_t)((hv_x(&own) + (k == 1 || k == 2)) * 512), 5 * 512, (int16_t)((hv_z(&own) + (k >= 2)) * 512)},
                          .uv = {(uint16_t)((k == 1 || k == 2) * 32), (uint16_t)((k >= 2) * 32)}, .normal = 128 | 255 << 8 | 128 << 16, .tint = 0xffffff, .light = 0xff000000u};
    int pending = 1;
    HwJob job = {.x = 2, .y = 3, .z = 3, .mesh = {v, index, 4, 6}, .pending = &pending, .last = 1};
    while (!hw_submit(&job))
        usleep(100);
    assert(hw_flush(60));

    // All areas are taken in, and the wish is written.
    hw_focus(130, 130, 192, 4096, 200);
    snprintf(path, sizeof path, "%s/request.txt", ahead);
    unlink(path);
    int x, z;
    assert(ahead_next(ahead, &x, &z));
    snprintf(path, sizeof path, "%s/v0.3.0.bin", ahead);
    write_text(path, "damaged");
    // While nothing can be saved, as on a full disk, it does not try all the time.
    char gone[4200];
    snprintf(gone, sizeof gone, "%s.gone", world);
    assert(!rename(world, gone));
    problems = 0;
    hw_ahead(ahead, 16);
    sleep(3);
    printf("%d tries without a place to save\n", problems);
    assert(problems == 1 && ahead_next(ahead, &x, &z) && !rename(gone, world));
    problems = 0;
    hw_ahead(ahead, 0);
    assert(hw_flush(60));
    for (int i = 0; ahead_next(ahead, &x, &z); i++) {
        assert(i < 6000);
        hw_ahead(ahead, 16);
        usleep(10000);
    }
    assert(hw_flush(60) && problems == 1);
    int cx = 0, cz = 0, radius = 0;
    snprintf(path, sizeof path, "%s/request.txt", ahead);
    FILE *f = fopen(path, "rb");
    assert(f && fscanf(f, "1 %d %d %d", &cx, &cz, &radius) == 3 && cx == 4 && cz == 4 && radius == 16);
    fclose(f);
    int columns = 0, wrong = 0;
    hw_lock();
    for (int i = 0; i < 24 * 32 * 24 * 32; i++) {
        int bx = i % (24 * 32) - 256, bz = i / (24 * 32) - 256, top = height(bx, bz), found = 0;
        if (bx >> 5 == 2 && bz >> 5 == 3)
            continue;
        int up = top < 96 ? 96 : top; // a lake
        const HwNode *n = hw_find(0, bx >> 5, up >> 5, bz >> 5);
        found = n && n->columns[bz & 31] >> (bx & 31) & 1;
        columns += found;
        wrong += !found;
    }
    printf("%d columns of land, %d without\n", columns, wrong);
    assert(!wrong);
    const HwNode *n = hw_find(0, 2, 3, 3), *coarse = hw_find(3, 0, 0, 0);
    int real = 0;
    for (int i = 0; n && i < n->data.total; i++) // what was recorded stays as it is, but for guesses around it
        real += !hv_guessed(&n->data.surfels[i]);
    printf("the recorded chunk has %d faces, %d of them no guess\n", n ? n->data.total : 0, real);
    assert(real == 1);
    assert(coarse && coarse->data.total > 1000);
    int slope = 0;
    n = hw_find(0, 0, 3, 0);
    for (int i = 0; i < n->data.total; i++) { // each piece of ground at its height
        const HvSurfel *s = &n->data.surfels[i];
        if (hv_kind(s) == HV_YP) {
            assert(hv_y(s) + 96 == height(hv_x(s), hv_z(s)) && hv_rgb(s) == 0x20c040);
            slope++;
        }
    }
    hw_unlock();
    assert(slope > 500);

    HvNode made = {.surfels = malloc(sizeof own), .total = 1};
    made.count[HV_YP] = 1;
    made.surfels[0] = own;
    // Water that has no color yet takes that of the place, though the ground was drawn.
    HvSurfel gray = {(uint32_t)(3 | 4 << 5 | 5 << 10 | HV_WATER << 15) | (uint32_t)HV_WATER_FIRST << 22, 0xffeeefef};
    HvNode lake = {.surfels = &gray, .total = 1};
    lake.count[HV_WATER] = 1;
    assert(hk_gray_water(&lake));
    gray.color = 0xffd88319;
    assert(!hk_gray_water(&lake));

    // And the log tells what looked otherwise.
    HvNode drawn = {.surfels = malloc(sizeof own), .total = 1};
    drawn.count[HV_YP] = 1;
    made.surfels[0] = drawn.surfels[0] = own;
    drawn.surfels[0].color = 0x12ff0000;
    for (int i = 0; i < 40000; i++) hk_note(&made, &drawn, HV_MESH_BLOCKS);
    said = 0;
    hk_tell(say);
    hk_tell(say);
    assert(said == 2);
    hv_free(&made);
    hv_free(&drawn);

    // It is saved, and not asked for any more once the player does not want it.
    snprintf(path, sizeof path, "%s/v0.0.0.bin", world);
    assert(!access(path, F_OK));
    hw_ahead(ahead, 0);
    snprintf(path, sizeof path, "%s/request.txt", ahead);
    for (int i = 0; i < 400 && radius; i++) { // the worker may be at something else
        usleep(50000);
        f = fopen(path, "rb");
        assert(f && fscanf(f, "1 %d %d %d", &cx, &cz, &radius) == 3);
        fclose(f);
    }
    assert(!radius);
    hw_stop(0);
    puts("PASS: ahead");
    return 0;
}
