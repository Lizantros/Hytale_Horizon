// A long journey, to see what the game's thread pays for distant terrain as more and more of it is
// known. There is no graphics card in this: the time is that of the processor alone.
// Usage: session <new folder> <detail in percent> <height of the window> <seconds> <how rough the ground is>
//        <threads that keep the processor busy, for each core> <MB/s of the disk, 0: as it is> <blocks per second>
// With OLD it is built from the sources of v0.1.0-test.2, to compare.
#include <assert.h>
#include <pthread.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include "../src/horizons/native.h"
#include "../src/horizons/pool.c"
#include "../src/horizons/reach.h"
#include "../src/horizons/view.h"

unsigned hz_visit(void) { return 1; } // one stay in one world, and no card to test what is hidden
void cull_choose(void) {}

enum { BATCHES = 6, EACH = 48, NATIVE_END = 200, SIGHT = 2048, LAYERS = 24, QUADS = 32 * 32 * 24 };
struct HzShared hz;
struct HzGl gl;

static struct Batch {
    HvVertex *vertex[EACH];
    uint32_t *indices[EACH];
    int count, pending;
} batch[BATCHES];
double diskSecondsPerByte; // see slow.h
long long diskWritten;
static volatile int over;
static uint8_t asked[512][512]; // columns of chunks the game has shown
static long long uploaded;      // bytes, for this picture

static double seconds(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec + (double)t.tv_nsec / 1e9;
}
static void say(const char *format, ...)
{
    va_list values;
    va_start(values, format);
    vprintf(format, values);
    va_end(values);
    putchar('\n');
}
static void APIENTRY upload(GLuint buffer, GLintptr at, GLsizeiptr size, const void *data)
{
    (void)buffer, (void)at, (void)data;
    uploaded += size;
}

static void APIENTRY names(GLsizei count, GLuint *name) { memset(name, 1, (size_t)count * sizeof *name); }
static void APIENTRY textures(GLenum target, GLsizei count, GLuint *name) { (void)target, names(count, name); }
static void APIENTRY storage(GLuint buffer, GLsizeiptr size, const void *data, GLbitfield how) { (void)buffer, (void)size, (void)data, (void)how; }
static void APIENTRY view_of(GLuint texture, GLenum format, GLuint buffer) { (void)texture, (void)format, (void)buffer; }

static void *busy(void *unused)
{
    (void)unused;
    while (!over) continue;
    return NULL;
}

static float rough; // blocks up or down for each block along, at every size
static float noise(int x, int z)
{
    uint32_t h = (uint32_t)x * 73856093u ^ (uint32_t)z * 83492791u;
    h = (h ^ h >> 15) * 0x85ebca6bu;
    h = (h ^ h >> 13) * 0xc2b2ae35u;
    return (float)((h ^ h >> 16) & 0xffff) / 65535;
}
// As rough at every size, so that the coarse levels are not flat.
static int height(int x, int z)
{
    float y = 0;
    for (int size = 1, k = 0; size <= 64; size *= 2, k++) {
        int a = x >> k, b = z >> k;
        float u = (float)(x - (a << k)) / (float)size, v = (float)(z - (b << k)) / (float)size;
        y += (float)size * rough * ((noise(a, b + k * 977) * (1 - u) + noise(a + 1, b + k * 977) * u) * (1 - v) +
                                   (noise(a, b + 1 + k * 977) * (1 - u) + noise(a + 1, b + 1 + k * 977) * u) * v);
    }
    return 64 + (int)y;
}

static int quads;
static void quad(struct Batch *b, int which, const int at[3], int face)
{
    static const int corner[4][2] = {{0, 0}, {0, 1}, {1, 1}, {1, 0}}, order[6] = {0, 1, 2, 0, 2, 3};
    int axis = face / 2;
    if (quads == QUADS)
        return;
    for (int k = 0; k < 4; k++) {
        int p[3] = {at[0], at[1], at[2]}, n[3] = {128, 128, 128};
        p[axis] += face & 1;
        p[(axis + 1) % 3] += corner[k][0];
        p[(axis + 2) % 3] += corner[k][1];
        n[axis] = face & 1 ? 255 : 0;
        b->vertex[which][quads * 4 + k] = (HvVertex){
            .position = {(int16_t)(p[0] * 512), (int16_t)(p[1] * 512), (int16_t)(p[2] * 512)},
            .uv = {(uint16_t)(corner[k][0] * 32), (uint16_t)(corner[k][1] * 32)},
            .normal = (uint32_t)(n[0] | n[1] << 8 | n[2] << 16), .tint = 0xffffff, .light = 0xff000000u};
    }
    for (int k = 0; k < 6; k++)
        b->indices[which][quads * 6 + k] = (uint32_t)(quads * 4 + order[k]);
    quads++;
}

// The ground of one chunk. Returns its indices.
static int chunk(struct Batch *b, int which, int cx, int cy, int cz)
{
    static int high[34][34], knownX = -1, knownZ;
    for (int z = 0; z < 34 && (cx != knownX || cz != knownZ); z++)
        for (int x = 0; x < 34; x++)
            high[z][x] = height(cx * 32 + x - 1, cz * 32 + z - 1);
    knownX = cx;
    knownZ = cz;
    quads = 0;
    for (int z = 1; z < 33; z++)
        for (int x = 1; x < 33; x++) {
            int low = cy * 32, h = high[z][x] - low, side[4] = {high[z][x - 1] - low, high[z][x + 1] - low, high[z - 1][x] - low, high[z + 1][x] - low};
            static const int face[4] = {HV_XN, HV_XP, HV_ZN, HV_ZP};
            if (h >= 0 && h < 32)
                quad(b, which, (int[3]){x - 1, h, z - 1}, HV_YP);
            for (int k = 0; k < 4; k++)
                for (int y = side[k] + 1 > 0 ? side[k] + 1 : 0; y <= h && y < 32; y++)
                    quad(b, which, (int[3]){x - 1, y, z - 1}, face[k]);
        }
    return quads * 6;
}

static void journey(double way, float eye[3])
{
    double r = sqrt(way * 300 / 3.14159), angle = r * 2 * 3.14159 / 300; // a spiral, 300 blocks between its turns
    eye[0] = (float)(8192 + r * cos(angle));
    eye[1] = 100 + rough * 80;
    eye[2] = (float)(8192 + r * sin(angle));
}

int main(int argc, char **argv)
{
    static uint8_t green[32 * 32 * 4];
    HvAtlas atlas;
    if (argc != 9)
        return 2;
    int detail = atoi(argv[2]), window = atoi(argv[3]), length = atoi(argv[4]);
    rough = (float)atof(argv[5]);
    for (int i = 0; i < 32 * 32; i++)
        green[i * 4 + 1] = green[i * 4 + 3] = 255;
    assert(hv_atlas(&atlas, green, 32, 32, 1));
    for (int i = 0; i < BATCHES; i++)
        for (int k = 0; k < EACH; k++) {
            batch[i].vertex[k] = malloc(QUADS * 4 * sizeof(HvVertex));
            batch[i].indices[k] = malloc(QUADS * 6 * 4);
            assert(batch[i].vertex[k] && batch[i].indices[k]);
        }
    gl.NamedBufferSubData = upload;
    gl.CreateBuffers = names;
    gl.CreateTextures = textures;
    gl.NamedBufferStorage = storage;
    gl.TextureBuffer = view_of;
    hz.log = say;
    hz.mode = hz.started = hz.available = 1;
    hz.plain = 1; // the commands need no buffer
    pool_setup(POOL);
    hw_start(argv[1], 1, NULL, 0, say);
    hw_atlas(atlas);
    static float scene[208];
    scene[64 + 15] = 1; // everything is in view
    printf("detail %d, window %d high\n", detail, window);
    printf("  time  chunks   nodes  used MB  parts  choose ms: mean, worst  submit ms  over 10 ms  without nodes ms  upload MB  no room\n");
    SYSTEM_INFO info;
    GetSystemInfo(&info);
    int crowd = (int)(atof(argv[6]) * info.dwNumberOfProcessors);
    if (atof(argv[7]) > 0)
        diskSecondsPerByte = 1e-6 / atof(argv[7]);
    printf("%d busy threads on %d cores, disk %s MB/s\n", crowd, (int)info.dwNumberOfProcessors, argv[7]);
    for (int i = 0; i < crowd; i++) {
        pthread_t thread;
        assert(!pthread_create(&thread, NULL, busy, NULL));
    }
    // What is measured is the waiting, not the turns this thread itself loses to the others.
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
    double seen = seconds(), blind = 0;
    int given = 0, filled = -1, hitches = 0;
    double start = seconds(), told = start, sum = 0, worst = 0, slowest = 0;
    int pictures = 0, chunks = 0, full = 0;
    long long sent = 0;
    for (double now = start; now - start < length; now = seconds()) {
        float eye[3];
        journey((now - start) * atof(argv[8]), eye);
        memcpy(scene + 132, eye, sizeof eye);
        int ex = (int)eye[0] >> 5, ez = (int)eye[2] >> 5;
        native_begin();
        for (int z = -6; z <= 6; z++)
            for (int x = -6; x <= 6; x++)
                for (int y = 0; y < LAYERS && x * x + z * z <= 36; y++)
                    if (asked[ez + z][ex + x])
                        native_add((int[3]){ex + x, y, ez + z}, HV_MESH_BLOCKS,
                                   (float[3]){(float)((ex + x) * 32) - eye[0], 0, (float)((ez + z) * 32) - eye[2]});
        static HwJob job[EACH];
        double submitting = 0;
        for (int i = 0; i < BATCHES && filled < 0; i++) {
            struct Batch *b = &batch[i];
            if (__atomic_load_n(&b->pending, __ATOMIC_ACQUIRE))
                continue;
            b->count = 0;
            for (int z = -6; z <= 6; z++)
                for (int x = -6; x <= 6; x++) {
                    if (x * x + z * z > 36 || asked[ez + z][ex + x] || b->count + LAYERS > EACH)
                        continue;
                    asked[ez + z][ex + x] = 1;
                    for (int y = 2; y < 2 + LAYERS; y++) {
                        int count = chunk(b, b->count, ex + x, y, ez + z);
                        if (count)
                            job[b->count] = (HwJob){.x = ex + x, .y = y, .z = ez + z, .pending = &b->pending,
                                                    .mesh = {b->vertex[b->count], b->indices[b->count], count / 6 * 4, count}},
                            b->count++;
                    }
                }
            __atomic_store_n(&b->pending, b->count, __ATOMIC_RELEASE);
            chunks += b->count;
            filled = i;
            given = 0;
        }
        if (filled >= 0) {
            double before = seconds();
#ifdef OLD
            for (; given < batch[filled].count; given++)
                hw_submit(&job[given]);
#else
            while (given < batch[filled].count && hw_submit(&job[given]))
                given++;
#endif
            submitting = seconds() - before;
            slowest = fmax(slowest, submitting);
            if (given == batch[filled].count)
                filled = -1;
        }
        double at = seconds();
        if (hw_try_lock()) {
            hw_unlock();
            seen = at;
        }
        blind = fmax(blind, at - seen);
        hz.rendered++;
        uploaded = 0;
        native_update_edge(NATIVE_END);
        double before = seconds();
#ifdef OLD
        view_choose(scene, window, NATIVE_END, SIGHT, detail, 0);
#else
        view_choose(scene, window, NATIVE_END, SIGHT, &(HzLooks){.detail = detail, .smooth = 1}, 0);
#endif
        double took = seconds() - before;
        hw_focus(eye[0], eye[2], NATIVE_END, SIGHT, view.base);
        pictures++;
        hitches += took + submitting > 0.01;
        sum += took;
        worst = fmax(worst, took);
        sent += uploaded;
        full += pool.full;
        if (now - told > (double)length / 15) {
            long long left = 0;
            for (int i = 0; i < pool.count; i++)
                left += pool.free[i].size;
            printf("%6.0f %7d %7d %8.0f %6d %16.2f, %5.1f %10.1f %11d %17.0f %10.1f %7d%%\n", now - start, chunks, view.nodes, (double)(POOL - left) * 8 / 1e6,
                   pool.count, sum * 1000 / pictures, worst * 1000, slowest * 1000, hitches, blind * 1000, (double)sent / 1e6, full * 100 / pictures);
            fflush(stdout);
            told = now;
            sum = worst = slowest = 0;
            pictures = full = hitches = 0;
            blind = 0;
            sent = 0;
        }
        usleep(4000);
    }
    hw_lock();
    long long surfels[HW_LEVELS] = {0};
    int columns = 0;
    for (HwNode *n = hw_nodes(0); n; n = n->next)
        for (int z = 0; z < 32; z++)
            columns += __builtin_popcount(n->columns[z]);
    int nodes[HW_LEVELS] = {0};
    for (int l = 0; l < HW_LEVELS; l++)
        for (HwNode *n = hw_nodes(l); n; n = n->next)
            nodes[l]++, surfels[l] += n->data.total;
    hw_unlock();
    printf("%.1f surfels for each column of blocks\n", (double)surfels[0] / columns);
    for (int l = 0; l < HW_LEVELS; l++)
        printf("level %d: %d nodes in memory, %.1f MB\n", l, nodes[l], (double)surfels[l] * 8 / 1e6);
    over = 1;
    double before = seconds();
    double longest = 0;
#ifdef OLD
    hw_stop(0);
    longest = seconds() - before;
#else
    for (int closed = 0; !closed; usleep(4000)) {
        double from = seconds();
        closed = hw_close(0);
        longest = fmax(longest, seconds() - from);
    }
#endif
    printf("the game waits %.3f s to leave; leaving the world takes %.1f s; %.0f MB written in all\n", longest, seconds() - before, (double)diskWritten / 1e6);
    return 0;
}
