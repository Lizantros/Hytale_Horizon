// The files of the terrain when something goes wrong: damaged, cut, of a later version, left over by a
// crash, or on a disk that takes nothing. Usage: world <new folder>
#include <assert.h>
#include <dirent.h>
#include <stdarg.h>
#include "../src/horizons/crowns.h"
static int grows; // how often leaves were worked out for a chunk
static int count_grow(HvNode *out, const HvNode *const near[27])
{
    __atomic_fetch_add(&grows, 1, __ATOMIC_RELAXED);
    return hc_grow(out, near);
}
#define hc_grow count_grow
#include "../src/horizons/world.c"
#undef hc_grow
#include "trees.h"

static int problems;
static void say(const char *format, ...)
{
    va_list values;
    problems += !strncmp(format, PROBLEM, sizeof PROBLEM - 1);
    va_start(values, format);
    vprintf(format, values);
    va_end(values);
    putchar('\n');
}

static HvVertex vertex[4];
static uint32_t indices[6] = {0, 1, 2, 0, 2, 3};
static char root[4000];

static void give_mesh(int x, int y, int z, int last)
{
    int pending = 1;
    HwJob job = {.x = x, .y = y, .z = z, .mesh = {vertex, indices, 4, 6}, .pending = &pending, .last = last};
    while (!hw_submit(&job)) usleep(100);
    while (__atomic_load_n(&pending, __ATOMIC_ACQUIRE)) usleep(100);
}

static void begin(const char *path)
{
    static uint8_t green[32 * 32 * 4];
    HvAtlas atlas;
    for (int i = 0; i < 32 * 32; i++) green[i * 4 + 1] = green[i * 4 + 3] = 255;
    assert(hv_atlas(&atlas, green, 32, 32, 1));
    hw_start(path, 0, NULL, 0, say);
    hw_atlas(atlas);
}

static void give(int x, int y, int z) { give_mesh(x, y, z, 1); }

// A mesh that comes again as it was is not worked out again, but one with other light is.
static void again(const char *path)
{
    begin(path);
    const int meshes = hw.meshes, alike = hw.alike;
    give_mesh(0, 3, 0, 0);
    give_mesh(0, 3, 0, 0);
    give_mesh(0, 3, 0, 0);
    assert(hw_flush(60) && hw.meshes == meshes + 3 && hw.alike == alike + 2);
    const HvVertex before = vertex[0];
    for (int k = 0; k < 4; k++)
        vertex[k].light ^= 0x0f0f0f00u;
    give_mesh(0, 3, 0, 0);
    assert(hw_flush(60) && hw.alike == alike + 2);
    for (int k = 0; k < 4; k++)
        vertex[k].light = before.light;
    hw_stop(0);
}

// Opens the world, waits until all of it is read, and counts the nodes of the finest level.
static int known(const char *path)
{
    int count = 0;
    begin(path);
    hw_focus(16, 16, 192, 1024, 200);
    for (int reads = 0; !reads; usleep(200)) { // it looks for the player only now and then
        hw_lock();
        reads = hw.blockCount;
        pthread_cond_signal(&hw.wake);
        hw_unlock();
    }
    assert(hw_flush(30));
    hw_lock();
    for (HwNode *n = hw_nodes(0); n; n = n->next) count++;
    hw_unlock();
    hw_stop(0);
    return count;
}

static const char *in(const char *folder, const char *name)
{
    static char path[32][4200];
    static int next;
    char *out = path[next++ % 32];
    snprintf(out, sizeof path[0], "%s/%s", folder, name);
    return out;
}

static long size_of(const char *path)
{
    struct stat info; // of Windows it only knows whether the file is there
    FILE *f = stat(path, &info) ? NULL : fopen(path, "rb");
    if (!f) return -1;
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fclose(f);
    return size;
}

static void change(const char *path, long at, uint32_t value)
{
    FILE *f = fopen(path, "rb+");
    assert(f && !fseek(f, at, SEEK_SET) && fwrite(&value, 4, 1, f) == 1 && !fclose(f));
}

static void cut(const char *path, long length)
{
    char data[8192];
    assert(length < (long)sizeof data);
    FILE *f = fopen(path, "rb");
    assert(f && fread(data, 1, (size_t)length, f) == (size_t)length && !fclose(f));
    f = fopen(path, "wb");
    assert(f && fwrite(data, 1, (size_t)length, f) == (size_t)length && !fclose(f));
}

static HwNode *put(int x, int y, HvNode data, uint8_t leaves)
{
    block_of(0, x, 0);
    HwNode *n = find(0, x, y, 0);
    if (!n) n = insert(0, x, y, 0);
    assert(n);
    store(n, data, leaves);
    if (leaves & HW_OWN) hw.kinds = hc_learn(&n->data);
    queue_wood(n, CHANGED);
    return n;
}

static void settle(void)
{
    do
        hw.lookedAt = -10;
    while (grow_some() || hw.kinds > hw.looked);
    rebuild_some(1 << 30);
}

// Chunks far away come without their leaves. They get some like those of the trees seen whole, into the
// air above as well, until the game shows their own.
static void forest(const char *path)
{
    snprintf(hw.path, sizeof hw.path, "%s", path);
    hw.log = say;
    HwNode *far = put(20, 3, trees(0, 20, 0x305070), 0);
    settle();
    assert(!far->childMask && !leaves_of(&far->data, 0, 32) && !find(0, 20, 4, 0)); // no tree is known yet
    for (int i = 0; i < 8; i++) put(i * 2, 3, trees(1, 0, 0x305070), HW_OWN);
    settle();
    HwNode *above = find(0, 20, 4, 0), *coarse = find(1, 10, 1, 0);
    assert(far->childMask == HW_GROWN && leaves_of(&far->data, 26, 32) > 500 && !leaves_of(&far->data, 0, 26));
    assert(above && above->childMask == HW_GROWN && leaves_of(&above->data, 0, 2) > 100 && coarse && coarse->data.count[HV_LEAF] > 50);
    int guessed = leaves_of(&far->data, 0, 32);
    HwNode *whole = find(0, 0, 3, 0);
    assert(whole->childMask == HW_OWN && leaves_of(&whole->data, 0, 32) == 1904);
    put(20, 3, trees(1, 20, 0x305070), HW_OWN);
    settle();
    assert(far->childMask == HW_OWN && leaves_of(&far->data, 0, 32) != guessed && !above->data.total);
    clean_up();
    printf("forest: %d leaves for trees seen from afar\n", guessed);
}

// Chunks around one that was never recorded: it gets ground that is only a guess, and loses it to the real one.
static void gap(const char *path)
{
    snprintf(hw.path, sizeof hw.path, "%s", path);
    for (int i = 0; i < 9; i++)
        if (i != 4) {
            HvNode flat = {.surfels = malloc(1024 * sizeof(HvSurfel)), .total = 1024, .count = {[HV_YP] = 1024}};
            for (int k = 0; k < 1024; k++)
                flat.surfels[k] = (HvSurfel){(uint32_t)((k & 31) | 9 << 5 | (k >> 5) << 10 | HV_YP << 15 | 15 << 18), 0x55204060u};
            block_of(0, i % 3, i / 3);
            HwNode *n = insert(0, i % 3, 3, i / 3);
            store(n, flat, 0);
            ground_seen(n);
        }
    assert(!mend_one(seconds() - 5) && hw.patchyCount == 1); // more may come
    assert(mend_one(seconds()) && !hw.patchyCount);
    HwNode *n = find(0, 1, 3, 1);
    assert(n && n->childMask == HW_MENDED && n->data.count[HV_YP] == 1024 && n->data.total == 1024);
    assert(hv_y(&n->data.surfels[0]) == 9);
    rebuild_some(1 << 30);
    HwNode *up = find(1, 0, 1, 0);
    assert(up && up->data.count[HV_YP] == 1024);

    // The real ground lies higher up.
    HvNode real = {.surfels = malloc(sizeof(HvSurfel)), .total = 1, .count = {[HV_YP] = 1}};
    real.surfels[0] = (HvSurfel){4u << 5 | HV_YP << 15, 0};
    HwNode *seen = insert(0, 1, 4, 1);
    store(seen, real, 0);
    ground_seen(seen);
    n = find(0, 1, 3, 1);
    assert((!n || !n->data.total) && seen->data.total == 1);
    clean_up();
    puts("gap: filled, and given up for the real ground");
}

// How the only surfel of a chunk is lit, once the worker has nothing left to do.
static uint32_t light_of(int x, int y, int z)
{
    assert(hw_flush(10));
    usleep(300000); // it looks for lamps now and then
    hw_lock();
    HwNode *n = hw_find(0, x, y, z);
    assert(n && n->data.total == 1);
    uint32_t color = n->data.surfels[0].color;
    hw_unlock();
    return color & HV_LIT ? color & (HV_LIT | 0x060707) : 0;
}

// As the hook does it, again and again: a busy worker is not waited for.
static void tell_lamps(const HzLamp *lamps, int count)
{
    for (int i = 0; i < 20; i++, usleep(10000))
        hw_lamps(lamps, count);
}

// The light of an object, as of a statue: on what is known, on what is recorded again, and gone with it.
static void statue(const char *path)
{
    static const HzLamp lamp = {{8, 100, 5}, {1, 0.5f, 0}}; // the surfel lies at 5, 104, 5
    begin(path);
    give(0, 3, 0);
    give(4, 3, 0);
    assert(!light_of(0, 3, 0));
    tell_lamps(&lamp, 1);
    uint32_t lit = light_of(0, 3, 0);
    assert(lit & HV_LIT && (lit & 7) > (lit >> 8 & 7) && !(lit >> 17 & 3) && !light_of(4, 3, 0));
    give(0, 3, 0);
    assert(light_of(0, 3, 0) == lit);
    tell_lamps(NULL, 0);
    assert(light_of(0, 3, 0) == lit); // until the game shows the place again
    give(0, 3, 0);
    assert(!light_of(0, 3, 0));
    hw_stop(1);
    puts("statue: shines on the land around it, and no longer than it stands there");
}

// Land that is far away by now and cannot be saved is not tried again and again, and is there once it can be.
static void full_disk(const char *path, const char *away)
{
    begin(path);
    for (int i = 0; i < 6; i++) give(i, 3, 0);
    assert(hw_flush(60) && !problems && !rename(path, away));
    hw_focus(200000, 200000, 96, 4096, 320);
    for (double from = seconds(); seconds() - from < 1; usleep(1000))
        give(0, 3, 0); // each wakes the worker
    assert(hw_flush(60));
    int failed = problems;
    printf("%d files could not be saved\n", failed);
    assert(failed > 0 && failed <= 2 * HW_LEVELS && !rename(away, path));
    hw_stop(0);
    assert(problems == failed && known(path) == 6);
    problems = 0;
}

// Changes the version in the head of every file, to that of an earlier version of the mod.
static int age(const char *path, int version)
{
    int count = 0;
    DIR *d = opendir(path);
    assert(d);
    for (struct dirent *e; (e = readdir(d));) {
        char file[4600];
        if (!after_name(e->d_name))
            continue;
        snprintf(file, sizeof file, "%s/%s", path, e->d_name);
        change(file, 4, (uint32_t)version);
        count++;
    }
    closedir(d);
    return count;
}

// A large forest from an earlier version, with trees of many kinds, most of them bare. Each chunk gets its
// leaves about once, not again for every neighbour and every kind of tree, and quitting does not wait for it.
static void woods(const char *path)
{
    enum { WIDTH = 24, KINDS = 64 };
    mkdir(path, 0755);
    snprintf(hw.path, sizeof hw.path, "%s", path);
    int bare = 0;
    for (int i = 0; i < WIDTH * WIDTH; i++) {
        int x = i % WIDTH, z = i / WIDTH, whole = (x + z) % 3 == 0, kind = (x / 3 * 7 + z / 3 * 31) % KINDS;
        block_of(0, x, z);
        bare += !whole;
        store(insert(0, x, 3, z), trees(whole, 6, 0x305070u + (uint32_t)(kind % 16) * 0x000800u + (uint32_t)(kind / 16) * 0x080000u), whole ? HW_OWN : 0);
    }
    rebuild_some(1 << 30);
    for (int i = 0; i < hw.blockCount; i++)
        save_block(&hw.blocks[i]);
    clean_up();
    age(path, 5);

    int before = grows;
    begin(path);
    hw_focus(WIDTH * 16, WIDTH * 16, 192, 4096, 200);
    while (__atomic_load_n(&grows, __ATOMIC_RELAXED) == before) usleep(1000);
    int begun = __atomic_load_n(&grows, __ATOMIC_RELAXED);
    hw_stop(0);
    int late = grows - begun;

    before = grows;
    begin(path);
    hw_focus(WIDTH * 16, WIDTH * 16, 192, 4096, 200);
    double start = seconds(), idle = start;
    while (seconds() - start < 300 && seconds() - idle < 0.6) { // it looks for something to do 4 times a second
        usleep(20000);
        idle = hw_busy() ? seconds() : idle;
    }
    int grown = 0;
    hw_lock();
    for (HwNode *n = hw_nodes(0); n; n = n->next)
        grown += n->y == 3 && n->childMask == HW_GROWN;
    hw_unlock();
    printf("woods: leaves for %d of %d bare chunks, worked out %d times, %d after quitting, %.1f s\n", grown, bare, grows - before, late, idle - start);
    hw_stop(0);
    assert(seconds() - idle >= 0.6 && grown == bare && grows - before < bare * 5 && late < 100);
}

int main(int argc, char **argv)
{
    assert(argc == 2);
    setvbuf(stdout, NULL, _IONBF, 0);
    snprintf(root, sizeof root, "%s", argv[1]);
    for (int k = 0; k < 4; k++)
        vertex[k] = (HvVertex){.position = {(int16_t)((5 + (k == 1 || k == 2)) * 512), 9 * 512, (int16_t)((5 + (k >= 2)) * 512)},
                               .uv = {(uint16_t)((k == 1 || k == 2) * 32), (uint16_t)((k >= 2) * 32), 0, 0},
                               .normal = 128 | 255 << 8 | 128 << 16, .tint = 0xffffff, .light = 0xff000000u};
    const char *world = in(root, "world"), *file = in(root, "world/v0.0.0.bin"), *aside = in(root, "world/v0.0.0.bin.damaged");

    again(in(root, "again"));
    forest(in(root, "forest"));
    gap(in(root, "gap"));
    woods(in(root, "woods"));
    statue(in(root, "statue"));
    full_disk(in(root, "full"), in(root, "away"));

    // Three chunks, saved and read again.
    begin(world);
    for (int i = 0; i < 3; i++) give(i, 3, 0);
    hw_stop(0);
    long whole = size_of(file), node = (long)sizeof(Record) + 8;
    printf("%ld bytes, %ld for a node\n", whole, node);
    assert(whole == 16 + 3 * node && known(world) == 3 && !problems);

    // Cut in the middle, as after a power failure: two remain, and nothing is lost unnoticed.
    cut(file, whole - node - 4);
    long rest = size_of(file);
    assert(known(world) == 1 && problems == 1 && size_of(aside) == rest && size_of(file) == 16 + node);
    assert(known(world) == 1 && problems == 1);

    // A count that cannot be, no header, and a later version of the mod.
    change(file, 16 + (long)offsetof(Record, count), 0x7fffffff);
    assert(known(world) == 0 && problems == 2 && size_of(aside) == 16 + node);
    cut(aside, 7);
    assert(!rename(aside, file) && known(world) == 0 && problems == 3 && size_of(aside) == 7);
    begin(world);
    give(1, 3, 0);
    hw_stop(0);
    change(file, 4, VERSION + 1);
    assert(known(world) == 0 && problems == 4 && size_of(aside) == 16 + node && size_of(file) < 0);

    // What a crash leaves half written goes with the next visit; a world that is discarded goes as a whole.
    static const char *const left[] = {"world/v0.0.0.bin.a1B2c3", "world/v3.-4.12.bin.zzzzzz", "world/notes.txt"};
    for (int i = 0; i < 3; i++) {
        FILE *f = fopen(in(root, left[i]), "wb");
        assert(f && !fclose(f));
    }
    known(world);
    assert(size_of(in(root, left[0])) < 0 && size_of(in(root, left[1])) < 0 && size_of(in(root, left[2])) == 0 && size_of(aside) > 0);
    assert(!unlink(in(root, left[2])));
    begin(world);
    hw_stop(1);
    assert(size_of(world) < 0 && !opendir(world) && problems == 4);

    // A folder that cannot be made: told once for it, and once for each file.
    const char *blocked = in(root, "file");
    FILE *f = fopen(blocked, "wb");
    assert(f && !fclose(f));
    begin(in(root, "file/world"));
    give(0, 3, 0);
    hw_stop(0);
    assert(problems == 4 + 1 + HW_LEVELS);

    // Rubbish of every kind: it must neither crash nor hang. The same each time.
    unsigned random = 1;
    for (int round = 0; round < 50; round++) {
        begin(world);
        for (int i = 0; i < 3; i++) give(i, 3, 0);
        hw_stop(0);
        for (int i = 0; i < 1 + round % 8; i++) {
            random = random * 1103515245u + 12345;
            change(file, (long)(random >> 16) % (size_of(file) / 4) * 4, round & 1 ? random : random >> 28);
        }
        known(world);
        begin(world);
        hw_stop(1);
    }
    puts("PASS: world");
    return 0;
}
