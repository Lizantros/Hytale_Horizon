#include "horizons/world.h"
#include "core/clock.h"
#include "core/log.h"
#include "horizons/crowns.h"
#include "horizons/falls.h"
#include "horizons/likeness.h"
#include "horizons/gaps.h"
#include "horizons/glow.h"
#include "horizons/lakes.h"
#include <dirent.h>
#include <errno.h>
#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#ifdef __linux__
#include <sys/resource.h>
#include <sys/syscall.h>
#endif

enum { REGION = 8, MAGIC = 0x56485541, VERSION = 11, SAVE_SECONDS = 60 };

enum { WIDE = REGION * 2 }; // chunks along a file of level 1
enum { GUESS_BLOCKS = 32 };

// A block of another folder, read to compare it.
typedef struct {
    int used, candidate, x, z, count;
    struct {
        int x, y, z;
        HvNode data;
    } *node;
} Guess;

// A file: 8x8 columns of nodes of one level.
typedef struct {
    int level, x, z, unsaved;
    double changed, failed; // failed: when it could not be saved, 0 once it was
} Block;

typedef struct {
    int x, z;
} Column;

typedef struct {
    int x, z, version;
} Old; // a file of an earlier version

enum { HW_REFUSED = 1024 };
// An area of 16 by 16 chunks, and when ground was last recorded there.
typedef struct {
    int x, z;
    double changed;
} Patch;

static struct {
    pthread_mutex_t lock; // the nodes, for whoever does not own them; the queue; the focus
    pthread_cond_t wake;
    pthread_t thread;
    int running, quit, discard, busy, closed;
    char path[4200];
    void (*log)(const char *, ...);
    HwNode *bucket[HW_BUCKETS], *list[HW_LEVELS];
    HwJob *jobs;
    int jobAt, jobCount, jobCapacity; // those from jobAt on are waiting
    HwRange *released;
    int releasedCount, releasedCapacity;
    HvAtlas atlas, nextAtlas;
    int atlases;         // how many there were
    int meshes, alike;   // worker only: how many came, and how many of those were as before
    HzLamp lamp[HW_LAMPS]; // see hw_lamps
    int lampCount, lampsChanged;
    float x, z;
    int nativeRadius, farRadius, base, focused;
    // Folders of worlds that this one may be.
    char candidate[HW_CANDIDATES][4200];
    int candidates, match;
    struct {
        char folder[1200];
        int radius, begins, anew; // begins: with a new wish; anew: nothing of this world is known yet
        AheadState state;
    } ahead;
    // Worker only.
    HzLamp shining[HW_LAMPS];
    int shiningCount;
    Guess guess[GUESS_BLOCKS];
    HwSaved saved; // under the lock
    int guessAt, compared, same[HW_CANDIDATES], different[HW_CANDIDATES];
    Block *blocks;
    int blockCount, blockCapacity;
    HwNode **rebuild[HW_LEVELS];
    int rebuildCount[HW_LEVELS], rebuildCapacity[HW_LEVELS];
    HwJob refused[HW_REFUSED];
    int refusedCount;
    Old *outdated;
    int outdatedCount, outdatedCapacity, filled;
    Old renewed; // the one that is worked on
    int unlit;      // columns of chunks in it that are still to be done
    // Where ground was recorded: there may be gaps to fill, or to fill in another way.
    Patch *patchy;
    int patchyCount, patchyCapacity;
    // Trees without leaves, see crowns.h: chunks whose wood is to be looked at, then those it reaches.
    struct {
        HwNode **node;
        int count, capacity;
    } wood, bare;
    int kinds, looked, looking; // of trees that are known; those all wood was seen with; those it will be, once the queue is empty
    double lookedAt;
} hw = {.lock = PTHREAD_MUTEX_INITIALIZER, .wake = PTHREAD_COND_INITIALIZER};

static int grow(void *array, int count, int *capacity, size_t size)
{
    if (count < *capacity)
        return 1;
    int next = *capacity ? *capacity * 2 : 64;
    void *grown = realloc(*(void **)array, (size_t)next * size);
    if (!grown)
        return 0;
    *(void **)array = grown;
    *capacity = next;
    return 1;
}

static unsigned hash(int level, int x, int y, int z)
{
    return ((unsigned)x * 73856093u ^ (unsigned)y * 19349663u ^ (unsigned)z * 83492791u ^ (unsigned)level * 2654435761u) % HW_BUCKETS;
}

static HwNode *find(int level, int x, int y, int z)
{
    for (HwNode *n = hw.bucket[hash(level, x, y, z)]; n; n = n->hashNext)
        if (n->level == level && n->x == x && n->y == y && n->z == z)
            return n;
    return NULL;
}

static int child_index(const HwNode *n) { return (n->x & 1) | (n->y & 1) << 1 | (n->z & 1) << 2; }

// Call with the lock.
static HwNode *insert(int level, int x, int y, int z)
{
    HwNode *n = calloc(1, sizeof *n);
    if (!n)
        return NULL;
    n->level = level;
    n->x = x;
    n->y = y;
    n->z = z;
    HwNode **bucket = &hw.bucket[hash(level, x, y, z)];
    n->hashNext = *bucket;
    *bucket = n;
    n->next = hw.list[level];
    if (n->next)
        n->next->previous = n;
    hw.list[level] = n;
    if (level < HW_TOP && (n->parent = find(level + 1, x >> 1, y >> 1, z >> 1)))
        n->parent->child[child_index(n)] = n;
    for (int i = 0; level && i < 8; i++)
        if ((n->child[i] = find(level - 1, x * 2 + (i & 1), y * 2 + (i >> 1 & 1), z * 2 + (i >> 2))))
            n->child[i]->parent = n;
    return n;
}

static void release(HwNode *n)
{
    if (n->gpuSize && grow(&hw.released, hw.releasedCount, &hw.releasedCapacity, sizeof *hw.released))
        hw.released[hw.releasedCount++] = (HwRange){n->gpuAt, n->gpuSize};
    n->gpuSize = 0;
}

// Call with the lock.
static void drop(HwNode *n)
{
    HwNode **at = &hw.bucket[hash(n->level, n->x, n->y, n->z)];
    while (*at != n)
        at = &(*at)->hashNext;
    *at = n->hashNext;
    if (n->previous)
        n->previous->next = n->next;
    else
        hw.list[n->level] = n->next;
    if (n->next)
        n->next->previous = n->previous;
    if (n->parent)
        n->parent->child[child_index(n)] = NULL;
    for (int i = 0; i < 8; i++)
        if (n->child[i])
            n->child[i]->parent = NULL;
    release(n);
    hv_free(&n->data);
    free(n);
}

// ---- Files

static const char DAMAGED[] = ".damaged";

typedef struct {
    int x, y, z, childMask, count[HV_KINDS];
    uint32_t columns[HV_SIDE];
} Record;

static void block_path(char *out, size_t size, int level, int x, int z)
{
    snprintf(out, size, "%s/v%d.%d.%d.bin", hw.path, level, x, z);
}

// What follows in the name of a file after that of a block, or of a region of the first versions: an
// end of six letters while it is written, or DAMAGED. NULL for other files.
static const char *after_name(const char *name)
{
    int level, x, z, end = 0;
    if (sscanf(name, "v%d.%d.%d.bin%n", &level, &x, &z, &end) == 3 && end)
        return name + end;
    end = 0;
    return sscanf(name, "r.%d.%d.bin%n", &x, &z, &end) == 2 && end ? name + end : NULL;
}

static int in_block(const HwNode *n, const Block *b)
{
    return n->level == b->level && n->x >> 3 == b->x && n->z >> 3 == b->z;
}

static void not_saved(Block *b, const char *path)
{
    hw.log(PROBLEM "horizons: cannot save %s: %s", strrchr(path, '/') + 1, strerror(errno));
    b->changed = b->failed = seconds(); // try again later
}

static void save_block(Block *b)
{
    double from = seconds();
    char path[4300], temp[4320];
    block_path(path, sizeof path, b->level, b->x, b->z);
    snprintf(temp, sizeof temp, "%s.XXXXXX", path);
    int fd = mkstemp(temp);
    FILE *f = fd < 0 ? NULL : fdopen(fd, "wb");
    if (!f) {
        not_saved(b, path);
        if (fd >= 0) {
            close(fd);
            unlink(temp);
        }
        return;
    }
    int count = 0;
    long long bytes = 0;
    for (HwNode *n = hw.list[b->level]; n; n = n->next)
        count += in_block(n, b) && n->data.total;
    uint32_t head[4] = {MAGIC, VERSION, sizeof(Record), (uint32_t)count};
    int ok = fwrite(head, sizeof head, 1, f) == 1;
    for (HwNode *n = hw.list[b->level]; ok && n; n = n->next) {
        if (!in_block(n, b) || !n->data.total)
            continue;
        Record r = {.x = n->x, .y = n->y, .z = n->z, .childMask = n->childMask};
        memcpy(r.count, n->data.count, sizeof r.count);
        memcpy(r.columns, n->columns, sizeof r.columns);
        ok = fwrite(&r, sizeof r, 1, f) == 1 &&
             fwrite(n->data.surfels, sizeof *n->data.surfels, (size_t)n->data.total, f) == (size_t)n->data.total;
        bytes += (long long)sizeof r + n->data.total * (long long)sizeof *n->data.surfels;
    }
    ok = fclose(f) == 0 && ok;
    if (ok && rename(temp, path) == 0) {
        b->unsaved = 0;
        b->failed = 0;
        double took = seconds() - from;
        pthread_mutex_lock(&hw.lock);
        hw.saved.files++;
        hw.saved.bytes += bytes;
        hw.saved.longest = fmax(hw.saved.longest, took);
        pthread_mutex_unlock(&hw.lock);
    } else {
        not_saved(b, path);
        unlink(temp);
    }
}

// Opens a file and tells how many nodes it holds, and of which version.
static FILE *open_block(const char *path, uint32_t *count, int *version)
{
    FILE *f = fopen(path, "rb");
    uint32_t head[4];
    if (f && fread(head, sizeof head, 1, f) == 1 && head[0] == MAGIC && head[1] >= 1 && head[1] <= VERSION && head[2] == sizeof(Record)) {
        *count = head[3];
        *version = (int)head[1];
        return f;
    }
    if (f)
        fclose(f);
    return NULL;
}

static int read_node(FILE *f, int version, int finest, int blockX, int blockZ, Record *r, HvNode *data)
{
    memset(data, 0, sizeof *data);
    if (fread(r, sizeof *r, 1, f) != 1 || r->x >> 3 != blockX || r->z >> 3 != blockZ)
        return 0;
    for (int k = 0; k < HV_KINDS; k++) {
        if (r->count[k] < 0 || r->count[k] > HV_SIDE * HV_SIDE * HV_SIDE * 2)
            return 0;
        data->total += data->count[k] = r->count[k];
    }
    data->surfels = malloc((size_t)data->total * sizeof *data->surfels + 1);
    if (data->surfels && fread(data->surfels, sizeof *data->surfels, (size_t)data->total, f) == (size_t)data->total) {
        if (version < VERSION)
            hv_modernize(data, version, finest);
        return 1;
    }
    hv_free(data);
    return 0;
}

// The next save would write over a file that cannot be read, or not as a whole. The old one stays
// beside it: it may be of a later version, or its disk may be about to fail.
static void put_aside(const char *path, uint32_t read, uint32_t count)
{
    char aside[4320];
    snprintf(aside, sizeof aside, "%s%s", path, DAMAGED);
    hw.log(PROBLEM "horizons: %s is damaged or of a later version, %u of %u nodes read", strrchr(path, '/') + 1, (unsigned)read, (unsigned)count);
    rename(path, aside);
}

enum { NEWS = 1, LOADED, CHANGED }; // why wood is looked at
static void queue_wood(HwNode *n, int why);

// A chunk out of a file. Those of earlier versions do not tell where their leaves are from.
static void welcome(HwNode *n)
{
    pthread_mutex_lock(&hw.lock);
    hv_bushes(&n->data);
    pthread_mutex_unlock(&hw.lock);
    for (int i = 0; !(n->childMask & (HW_OWN | HW_GROWN)) && i < n->data.total; i++) {
        const HvSurfel *s = &n->data.surfels[i];
        if (hv_kind(s) == HV_LEAF || (hv_kind(s) < HV_LEAF && s->place >> 22 & 1 && !hv_falls(s, 1)))
            n->childMask |= HW_OWN;
    }
    if (n->childMask & HW_OWN)
        hw.kinds = hc_learn(&n->data);
    else if (!(n->childMask & HW_GROWN))
        queue_wood(n, LOADED);
}

static int beside(const HwNode *n, const Block *b)
{
    int x = n->x - b->x * REGION, z = n->z - b->z * REGION;
    return x >= -1 && z >= -1 && x <= REGION && z <= REGION && !in_block(n, b);
}

static void read_block(Block *b)
{
    char path[4300];
    block_path(path, sizeof path, b->level, b->x, b->z);
    uint32_t count = 0;
    int version = 0;
    FILE *f = open_block(path, &count, &version);
    Record r;
    HvNode data;
    uint32_t i = 0;
    for (; f && i < count && read_node(f, version, !b->level, b->x, b->z, &r, &data); i++) {
        pthread_mutex_lock(&hw.lock);
        HwNode *n = find(b->level, r.x, r.y, r.z) ? NULL : insert(b->level, r.x, r.y, r.z);
        if (n) {
            n->data = data;
            n->childMask = (uint8_t)r.childMask;
            memcpy(n->columns, r.columns, sizeof n->columns);
        }
        pthread_mutex_unlock(&hw.lock);
        if (!n)
            hv_free(&data);
        else if (!n->level)
            welcome(n);
    }
    if (f)
        fclose(f);
    // Crowns end where nothing was read yet: now they can go on.
    for (HwNode *n = b->level ? NULL : hw.list[0]; n; n = n->next)
        if (!(n->childMask & HW_OWN) && beside(n, b))
            queue_wood(n, LOADED);
    struct stat info;
    if ((f && i == count) || stat(path, &info))
        return;
    put_aside(path, i, count);
    if (i) { // what could be read is written again
        b->unsaved = 1;
        b->changed = seconds();
    }
}

static int is_open(int level, int nodeX, int nodeZ)
{
    for (int i = 0; i < hw.blockCount; i++)
        if (hw.blocks[i].level == level && hw.blocks[i].x == nodeX >> 3 && hw.blocks[i].z == nodeZ >> 3)
            return 1;
    return 0;
}

// The block that holds a column of nodes, read from its file the first time.
static Block *block_of(int level, int nodeX, int nodeZ)
{
    int x = nodeX >> 3, z = nodeZ >> 3;
    for (int i = 0; i < hw.blockCount; i++)
        if (hw.blocks[i].level == level && hw.blocks[i].x == x && hw.blocks[i].z == z)
            return &hw.blocks[i];
    if (!grow(&hw.blocks, hw.blockCount, &hw.blockCapacity, sizeof *hw.blocks))
        return NULL;
    Block *b = &hw.blocks[hw.blockCount++];
    *b = (Block){.level = level, .x = x, .z = z};
    read_block(b);
    return b;
}

// ---- Recognising a world

// Servers do not name their worlds to the player. The terrain tells which of the known ones this
// is: the shape of its chunks is compared with those kept at the same place.
static int is_block_face(const HvSurfel *s) { return hv_kind(s) < HV_LEAF && !(s->place >> 22 & 1); }

static void forget_guesses(void)
{
    for (int i = 0; i < GUESS_BLOCKS; i++) {
        for (int k = 0; k < hw.guess[i].count; k++)
            hv_free(&hw.guess[i].node[k].data);
        free(hw.guess[i].node);
    }
    memset(hw.guess, 0, sizeof hw.guess);
    hw.guessAt = 0;
}

static const HvNode *guess_node(int candidate, int x, int y, int z)
{
    Guess *g = NULL;
    for (int i = 0; i < GUESS_BLOCKS && !g; i++)
        if (hw.guess[i].used && hw.guess[i].candidate == candidate && hw.guess[i].x == x >> 3 && hw.guess[i].z == z >> 3)
            g = &hw.guess[i];
    if (!g) {
        g = &hw.guess[hw.guessAt++ % GUESS_BLOCKS];
        for (int k = 0; k < g->count; k++)
            hv_free(&g->node[k].data);
        free(g->node);
        *g = (Guess){.used = 1, .candidate = candidate, .x = x >> 3, .z = z >> 3};
        char path[4300];
        snprintf(path, sizeof path, "%s/v0.%d.%d.bin", hw.candidate[candidate], g->x, g->z);
        uint32_t count = 0;
        int version = 0;
        FILE *f = open_block(path, &count, &version);
        Record r;
        HvNode data;
        int capacity = 0;
        for (uint32_t i = 0; f && i < count && read_node(f, version, 1, g->x, g->z, &r, &data); i++) {
            if (!grow(&g->node, g->count, &capacity, sizeof *g->node)) {
                hv_free(&data);
                break;
            }
            g->node[g->count].x = r.x;
            g->node[g->count].y = r.y;
            g->node[g->count].z = r.z;
            g->node[g->count++].data = data;
        }
        if (f)
            fclose(f);
    }
    for (int k = 0; k < g->count; k++)
        if (g->node[k].x == x && g->node[k].y == y && g->node[k].z == z)
            return &g->node[k].data;
    return NULL;
}

static void compare(const HwJob *job, const HvNode *fresh)
{
    static uint8_t set[HV_LEAF << 12];
    memset(set, 0, sizeof set);
    int faces = 0, heights = 0;
    uint32_t rows = 0;
    for (int i = 0; i < fresh->total; i++) {
        const HvSurfel *s = &fresh->surfels[i];
        if (!is_block_face(s))
            continue;
        unsigned at = s->place & 0x3ffff;
        set[at >> 3] |= (uint8_t)(1 << (at & 7));
        rows |= 1u << hv_y(s);
        faces++;
    }
    for (; rows; rows &= rows - 1)
        heights++;
    if (!faces)
        return;
    // Flat ground looks the same in many worlds and says little.
    int weight = faces >= 300 && heights >= 6 ? 16 : 1;
    for (int c = 0; c < hw.candidates; c++) {
        const HvNode *old = guess_node(c, job->x, job->y, job->z);
        int others = 0, common = 0;
        for (int i = 0; old && i < old->total; i++) {
            const HvSurfel *s = &old->surfels[i];
            if (!is_block_face(s))
                continue;
            unsigned at = s->place & 0x3ffff;
            others++;
            common += set[at >> 3] >> (at & 7) & 1;
        }
        if (!others)
            continue;
        float alike = (float)common / (float)(faces + others - common);
        if (alike > 0.8f)
            hw.same[c] += weight;
        else if (alike < 0.4f)
            hw.different[c] += weight;
        if (hw.same[c] >= 48 && hw.same[c] >= 3 * hw.different[c]) {
            __atomic_store_n(&hw.match, c, __ATOMIC_RELEASE);
            hw.candidates = 0;
            break;
        }
    }
    if (++hw.compared > 2000)
        hw.candidates = 0; // a new one
    if (!hw.candidates)
        forget_guesses();
}

// ---- Nodes

static void queue_rebuild(HwNode *n)
{
    int l = n->level;
    if (n->queued || !grow(&hw.rebuild[l], hw.rebuildCount[l], &hw.rebuildCapacity[l], sizeof **hw.rebuild))
        return;
    n->queued = 1;
    hw.rebuild[l][hw.rebuildCount[l]++] = n;
}

static void mark(HwNode *n)
{
    Block *b = block_of(n->level, n->x, n->z);
    if (b && !b->unsaved) {
        b->unsaved = 1;
        b->changed = seconds();
    }
    if (n->level == HW_TOP)
        return;
    int x = n->x >> 1, y = n->y >> 1, z = n->z >> 1;
    block_of(n->level + 1, x, z);
    HwNode *parent = find(n->level + 1, x, y, z);
    if (!parent) {
        pthread_mutex_lock(&hw.lock);
        parent = insert(n->level + 1, x, y, z);
        pthread_mutex_unlock(&hw.lock);
    }
    if (parent)
        queue_rebuild(parent);
}

static void replace(HwNode *n, HvNode data, const uint32_t columns[HV_SIDE], uint8_t childMask)
{
    pthread_mutex_lock(&hw.lock);
    HvNode old = n->data;
    n->data = data;
    n->childMask = childMask;
    memcpy(n->columns, columns, sizeof n->columns);
    n->gpuStale = 1;
    if (!data.total)
        release(n);
    pthread_mutex_unlock(&hw.lock);
    hv_free(&old);
}

static void store(HwNode *n, HvNode data, uint8_t leaves)
{
    int guessed = 0;
    uint32_t columns[HV_SIDE] = {0};
    for (int i = 0; i < data.total; i++) {
        const HvSurfel *s = &data.surfels[i];
        int kind = hv_kind(s);
        if (kind == HV_YP || kind >= HV_LEAF)
            columns[hv_z(s)] |= 1u << hv_x(s);
        guessed |= hv_guessed(s);
    }
    replace(n, data, columns, (uint8_t)((leaves & ~HW_MENDED) | (guessed ? HW_MENDED : 0)));
    mark(n);
}

static void ground_seen(const HwNode *n);
static void look_again(const HwNode *n);
static const HvNode *finest(int x, int y, int z);

static uint64_t mix(uint64_t sum, const void *data, size_t size)
{
    enum { LANES = 4 };
    uint64_t lane[LANES] = {sum, sum ^ 0x9e3779b97f4a7c15u, sum + 0x2545f4914f6cdd1du, ~sum}, word[LANES] = {0};
    const char *at = data;
    while (size) {
        size_t part = size < sizeof word ? size : sizeof word;
        memcpy(word, at, part); // the last ones keep some of those before
        for (int i = 0; i < LANES; i++)
            lane[i] = (lane[i] ^ word[i]) * 0xff51afd7ed558ccdu, lane[i] ^= lane[i] >> 32;
        at += part;
        size -= part;
    }
    for (int i = 0; i < LANES; i++)
        sum = (sum ^ lane[i]) * 0xc4ceb9fe1a85ec53u, sum ^= sum >> 29;
    return sum;
}

// Most meshes come again as they were: telling that takes a small part of what working them out does.
static uint64_t sum_of(const HwJob *job)
{
    if (job->kind == HV_MESH_FLUIDS || job->last || job->gone) // the first may be in several parts
        return 0;
    const HvMesh *m = &job->mesh;
    uint64_t sum = (uint64_t)hw.atlases << 32 ^ (uint64_t)m->indexCount;
    sum = mix(sum, m->vertices, (size_t)m->vertexCount * sizeof *m->vertices);
    return mix(sum, m->indices, (size_t)m->indexCount * sizeof *m->indices) | 1;
}

static void take(HwJob *job)
{
    block_of(0, job->x, job->z);
    HwNode *n = find(0, job->x, job->y, job->z);
    const uint64_t sum = sum_of(job);
    hw.meshes++;
    if (n && sum && n->mesh[job->kind] == sum) {
        __atomic_fetch_sub(job->pending, 1, __ATOMIC_ACQ_REL);
        hw.alike++;
        return;
    }
    HvNode fresh, merged;
    HvMesh mesh[HV_MESHES] = {{0}};
    mesh[job->kind] = job->mesh;
    int ok = hv_chunk(&fresh, mesh, &hw.atlas, !job->last);
    __atomic_fetch_sub(job->pending, 1, __ATOMIC_ACQ_REL);
    if (!ok) {
        pthread_mutex_lock(&hw.lock);
        if (hw.refusedCount < HW_REFUSED)
            hw.refused[hw.refusedCount++] = *job;
        pthread_mutex_unlock(&hw.lock);
        return;
    }
    if (job->last && !job->gone && !fresh.total && n && n->data.total) // nothing to see: keep what is known
        return;
    if (hw.candidates && job->kind == HV_MESH_BLOCKS && !n)
        compare(job, &fresh);
    if (!n) {
        if (!fresh.total)
            return;
        pthread_mutex_lock(&hw.lock);
        n = insert(0, job->x, job->y, job->z);
        pthread_mutex_unlock(&hw.lock);
    }
    if (n && !job->part && n->childMask & HW_AHEAD)
        hk_note(&n->data, &fresh, job->kind);
    // A chunk has several transparent meshes at times, and they come one after the other.
    ok = n && (job->part ? hv_add(&merged, &n->data, &fresh) : hv_merge(&merged, &n->data, &fresh, job->kind));
    hv_free(&fresh);
    if (!ok)
        return;
    n->mesh[job->kind] = sum;
    const int unsounded = hv_keep_depth(&merged, &n->data);
    HvNode still;
    if (job->kind == HV_MESH_FLUIDS && hs_curtains(&still, &merged, job->x, job->y, job->z, finest)) {
        hv_free(&merged);
        merged = still;
    }
    hv_bushes(&merged);
    hg_lamps(&merged, job->x, job->y, job->z, hw.shining, hw.shiningCount);
    uint8_t leaves = job->kind == HV_MESH_MODELS ? HW_OWN : n->childMask & (HW_OWN | HW_GROWN);
    if (leaves == (n->childMask & (HW_OWN | HW_GROWN)) && merged.total == n->data.total &&
        (!merged.total || !memcmp(merged.surfels, n->data.surfels, (size_t)merged.total * sizeof *merged.surfels))) {
        hv_free(&merged);
        return;
    }
    store(n, merged, leaves);
    if (leaves & HW_OWN && job->kind != HV_MESH_FLUIDS)
        hw.kinds = hc_learn(&n->data);
    if (job->kind != HV_MESH_FLUIDS)
        queue_wood(n, CHANGED);
    if (job->kind == HV_MESH_BLOCKS)
        ground_seen(n);
    else if (job->kind == HV_MESH_FLUIDS && unsounded)
        look_again(n);
}

// ---- Leaves for bare trees

// It keeps the strongest reason.
static void queue_wood(HwNode *n, int why)
{
    if (!n->queued) {
        if (!grow(&hw.wood.node, hw.wood.count, &hw.wood.capacity, sizeof *hw.wood.node))
            return;
        hw.wood.node[hw.wood.count++] = n;
    }
    n->queued = n->queued > why ? n->queued : (uint8_t)why;
}

static int has_blocks(const HvNode *data)
{
    for (int i = 0; i < data->total; i++)
        if (is_block_face(&data->surfels[i]))
            return 1;
    return 0;
}

// Gives leaves to a chunk whose own were never seen.
static void grow_leaves(HwNode *n)
{
    if (n->childMask & HW_OWN)
        return;
    int x = n->x, y = n->y, z = n->z, blocks = has_blocks(&n->data);
    const HvNode *near[27];
    for (int i = 0; i < 27; i++) {
        const HwNode *o = find(0, x + i % 3 - 1, y + i / 3 % 3 - 1, z + i / 9 - 1);
        // Where nothing at all was seen beside a chunk that was seen whole, there is nothing.
        near[i] = o && o->data.total && (blocks || !(o->childMask & HW_OWN)) ? &o->data : NULL;
    }
    HvNode grown;
    if (!hc_grow(&grown, near)) {
        static const HvNode none;
        if (!(n->childMask & HW_GROWN) || !hv_merge(&grown, &n->data, &none, HV_MESH_MODELS))
            return;
        store(n, grown, 0);
        return;
    }
    if (grown.total != n->data.total || memcmp(grown.surfels, n->data.surfels, (size_t)grown.total * sizeof *grown.surfels))
        store(n, grown, HW_GROWN);
    else
        hv_free(&grown);
}

// The wood of a chunk may carry leaves in all around it. Those need not exist: crowns grow into the air.
static void look_at_wood(HwNode *n)
{
    int why = n->queued, reached = hc_reaches(&n->data, why == NEWS ? hw.looked : 0);
    n->queued = 0;
    for (int i = 0; i < 27; i++) {
        int x = n->x + i % 3 - 1, y = n->y + i / 3 % 3 - 1, z = n->z + i / 9 - 1;
        HwNode *o = find(0, x, y, z);
        if (!(reached >> i & 1) && !(why == CHANGED && o && o->childMask & HW_GROWN))
            continue;
        if (!o && is_open(0, x, z)) {
            pthread_mutex_lock(&hw.lock);
            o = insert(0, x, y, z);
            pthread_mutex_unlock(&hw.lock);
        }
        // Each of them only once, however much wood there is around it.
        if (!o || o->bare || o->childMask & HW_OWN || !grow(&hw.bare.node, hw.bare.count, &hw.bare.capacity, sizeof *hw.bare.node))
            continue;
        o->bare = 1;
        hw.bare.node[hw.bare.count++] = o;
    }
}

static int leaves_wait(void) { return hw.wood.count + hw.bare.count; }

// Takes a few milliseconds at most, as everything else waits meanwhile. Returns whether there is more.
static int grow_some(void)
{
    // More kinds of trees are known by now. Only what has wood of these is looked at again.
    if (!leaves_wait() && hw.kinds > hw.looked && seconds() - hw.lookedAt > 5) {
        for (HwNode *n = hw.list[0]; n; n = n->next)
            if (!(n->childMask & HW_OWN))
                queue_wood(n, NEWS);
        hw.lookedAt = seconds();
        hw.looking = hw.kinds;
    }
    double end = seconds() + 0.01;
    while (leaves_wait() && seconds() < end) {
        if (hw.wood.count) {
            look_at_wood(hw.wood.node[--hw.wood.count]);
            continue;
        }
        HwNode *n = hw.bare.node[--hw.bare.count];
        n->bare = 0;
        grow_leaves(n);
    }
    if (!hw.wood.count)
        hw.looked = hw.looking;
    return leaves_wait();
}

// Before its chunks go.
static void forget_leaves(const Block *b)
{
    int kept = 0;
    for (int i = 0; i < hw.wood.count; i++)
        if (!in_block(hw.wood.node[i], b))
            hw.wood.node[kept++] = hw.wood.node[i];
    hw.wood.count = kept;
    kept = 0;
    for (int i = 0; i < hw.bare.count; i++)
        if (!in_block(hw.bare.node[i], b))
            hw.bare.node[kept++] = hw.bare.node[i];
    hw.bare.count = kept;
}

static void rebuild(HwNode *n)
{
    // The children lie in one block of theirs.
    block_of(n->level - 1, n->x * 2, n->z * 2);
    const HvNode *part[8];
    uint8_t mask = 0;
    uint32_t columns[HV_SIDE] = {0};
    for (int i = 0; i < 8; i++) {
        HwNode *c = n->child[i];
        part[i] = c && c->data.total ? &c->data : NULL;
        if (!part[i])
            continue;
        mask |= (uint8_t)(1 << i);
        for (int z = 0; z < HV_SIDE; z++) {
            uint32_t row = c->columns[z] | c->columns[z] >> 1, half = 0;
            for (int x = 0; x < HV_SIDE / 2; x++)
                half |= (row >> (x * 2) & 1) << x;
            columns[z / 2 + (i >> 2) * 16] |= half << (i & 1) * 16;
        }
    }
    HvNode data;
    if (!hv_parent(&data, part, n->level == 1))
        return;
    replace(n, data, columns, mask);
    mark(n);
}

// ---- Worker

static int load_radius(int level)
{
    int shown = hw.base << level, needed = hw.nativeRadius + 32;
    if (shown > hw.farRadius)
        shown = hw.farRadius;
    return (shown > needed ? shown : needed) + (48 << level) + 32;
}

static float block_distance(int level, int x, int z)
{
    float side = (float)(REGION * HV_SIDE << level);
    float dx = fmaxf(fmaxf((float)x * side - hw.x, hw.x - (float)(x + 1) * side), 0);
    float dz = fmaxf(fmaxf((float)z * side - hw.z, hw.z - (float)(z + 1) * side), 0);
    return sqrtf(dx * dx + dz * dz);
}

// Reads the nearest missing block, coarse levels first. Returns whether there was one.
static int load_one(void)
{
    for (int level = HW_TOP; level >= 0; level--) {
        int radius = load_radius(level), side = REGION * HV_SIDE << level, bestX = 0, bestZ = 0;
        float best = 1e9f;
        for (int z = (int)floorf((hw.z - (float)radius) / (float)side); z <= (int)floorf((hw.z + (float)radius) / (float)side); z++)
            for (int x = (int)floorf((hw.x - (float)radius) / (float)side); x <= (int)floorf((hw.x + (float)radius) / (float)side); x++) {
                float d = block_distance(level, x, z);
                int known = d > (float)radius || d >= best;
                for (int i = 0; !known && i < hw.blockCount; i++)
                    known = hw.blocks[i].level == level && hw.blocks[i].x == x && hw.blocks[i].z == z;
                if (known)
                    continue;
                best = d;
                bestX = x;
                bestZ = z;
            }
        if (best < 1e9f) {
            block_of(level, bestX * REGION, bestZ * REGION);
            return 1;
        }
    }
    return 0;
}

static void unload_far(void)
{
    for (int i = 0; i < hw.blockCount; i++) {
        Block *b = &hw.blocks[i];
        if (block_distance(b->level, b->x, b->z) < (float)(load_radius(b->level) + (128 << b->level)))
            continue;
        if (b->unsaved && (!b->failed || seconds() - b->failed > SAVE_SECONDS)) // or a full disk gets no rest
            save_block(b);
        if (b->unsaved)
            continue;
        if (!b->level)
            forget_leaves(b);
        pthread_mutex_lock(&hw.lock);
        for (HwNode *n = hw.list[b->level], *next; n; n = next) {
            next = n->next;
            if (in_block(n, b))
                drop(n);
        }
        pthread_mutex_unlock(&hw.lock);
        *b = hw.blocks[--hw.blockCount];
        i--;
    }
}

static int rebuild_some(int limit)
{
    for (int level = 1; level < HW_LEVELS; level++)
        while (hw.rebuildCount[level]) {
            if (!limit--)
                return 1;
            HwNode *n = hw.rebuild[level][--hw.rebuildCount[level]];
            n->queued = 0;
            rebuild(n);
        }
    return 0;
}

static int rebuilds(void)
{
    int n = 0;
    for (int level = 1; level < HW_LEVELS; level++)
        n += hw.rebuildCount[level];
    return n;
}

// The game comes first.
static void stay_behind(void)
{
#if defined(__linux__)
    setpriority(PRIO_PROCESS, (id_t)syscall(SYS_gettid), 10);
#elif defined(__APPLE__)
    pthread_set_qos_class_self_np(QOS_CLASS_UTILITY, 0);
#elif defined(_WIN32)
    // Once only: each change takes away what Windows adds for a thread that has waited long, and
    // while the game keeps every core busy this one would never run.
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
#endif
}

// Coarse levels of earlier versions have objects as large blocks and grass as large leaves, and before
// that their ground and water rounded up to whole voxels. Their files are still good to look at, and are made anew from the finest level one after the other.
// Files that were never finished, because the game crashed, go.
static void find_outdated(void)
{
    hw.outdatedCount = hw.filled = hw.unlit = 0;
    DIR *d = opendir(hw.path);
    for (struct dirent *e; d && (e = readdir(d));) {
        Column c;
        char path[4600];
        uint32_t head[2] = {0};
        const char *rest = after_name(e->d_name);
        if (rest && *rest == '.' && strcmp(rest, DAMAGED)) {
            snprintf(path, sizeof path, "%s/%s", hw.path, e->d_name);
            unlink(path);
        }
        if (!rest || *rest || sscanf(e->d_name, "v1.%d.%d", &c.x, &c.z) != 2)
            continue;
        block_path(path, sizeof path, 1, c.x, c.z);
        FILE *f = fopen(path, "rb");
        if (f && fread(head, sizeof head, 1, f) == 1 && head[0] == MAGIC && head[1] < VERSION &&
            grow(&hw.outdated, hw.outdatedCount, &hw.outdatedCapacity, sizeof *hw.outdated))
            hw.outdated[hw.outdatedCount++] = (Old){c.x, c.z, (int)head[1]};
        if (f)
            fclose(f);
    }
    if (d)
        closedir(d);
    if (hw.outdatedCount)
        hw.log("horizons: %d files of an earlier version to bring up to date", hw.outdatedCount);
}

static const HvNode *finest(int x, int y, int z)
{
    HwNode *n = find(0, x, y, z);
    return n && n->data.total ? &n->data : NULL;
}

static void put_water(int x, int y, int z, const HvSurfel *water, int count)
{
    HwNode *n = find(0, x, y, z);
    HvNode merged, fresh = {.surfels = (HvSurfel *)water, .total = count};
    fresh.count[HV_WATER] = count;
    if (n && hv_merge(&merged, &n->data, &fresh, HV_MESH_FLUIDS)) {
        store(n, merged, n->childMask);
        hw.filled += count;
    }
}

// Earlier versions lost the water of many chunks, where a crystal in the same chunk replaced it.
static void fill_lakes(int x, int z, int side)
{
    for (int bz = z - HL_MARGIN; bz < z + side + HL_MARGIN; bz += REGION)
        for (int bx = x - HL_MARGIN; bx < x + side + HL_MARGIN; bx += REGION)
            block_of(0, bx, bz);
    hl_fill(x, z, side, finest, put_water);
}

static void put_falls(int x, int y, int z, const HvSurfel *sides, int count)
{
    HwNode *n = find(0, x, y, z);
    HvNode merged, more = {.surfels = (HvSurfel *)sides, .total = count};
    if (n && hv_add(&merged, &n->data, &more))
        store(n, merged, n->childMask);
}

// Earlier versions kept the walls in which water ends where the game had not loaded more.
static void draw_curtains(int x, int z)
{
    for (int bz = z - REGION; bz <= z + WIDE; bz += REGION)
        for (int bx = x - REGION; bx <= x + WIDE; bx += REGION)
            block_of(0, bx, bz);
    for (int i = 0; i < WIDE * WIDE * HL_UP; i++) {
        const int cx = x + i % WIDE, y = i / (WIDE * WIDE), cz = z + i / WIDE % WIDE;
        HwNode *n = find(0, cx, y, cz);
        HvNode still;
        if (n && hs_curtains(&still, &n->data, cx, y, cz, finest))
            store(n, still, n->childMask);
    }
}

// ---- Ground for gaps

static void put_ground(int x, int y, int z, const HvSurfel *ground, int count)
{
    static const HvNode nothing;
    HwNode *n = find(0, x, y, z);
    HvNode data;
    if (!hv_guess(&data, n ? &n->data : &nothing, ground, count))
        return;
    if (!n) {
        pthread_mutex_lock(&hw.lock);
        n = insert(0, x, y, z);
        pthread_mutex_unlock(&hw.lock);
    }
    if (n && (data.total != n->data.total || memcmp(data.surfels, n->data.surfels, (size_t)data.total * sizeof *data.surfels)))
        store(n, data, n->childMask);
    else
        hv_free(&data);
}

static void put_depth(int x, int z, const HmWater *water)
{
    for (int y = 0; y < HL_UP; y++) {
        HwNode *n = find(0, x, y, z);
        HvNode data;
        int changed = 0;
        if (!n || !n->data.count[HV_WATER])
            continue;
        data = n->data;
        data.surfels = malloc((size_t)data.total * sizeof *data.surfels);
        if (!data.surfels)
            return;
        memcpy(data.surfels, n->data.surfels, (size_t)data.total * sizeof *data.surfels);
        for (int i = data.total - data.count[HV_WATER]; i < data.total; i++) {
            HvSurfel *s = &data.surfels[i];
            const int column = hv_x(s) | hv_z(s) << 5, depth = water->depth[column];
            if (hv_effect(s) >= HV_LAVA || water->surface[column] != y * HV_SIDE + hv_y(s) || !depth || depth == hv_depth(s))
                continue;
            s->place = (s->place & ((1u << 27) - 1)) | (uint32_t)depth << 27;
            changed = 1;
        }
        if (changed)
            store(n, data, n->childMask);
        else
            hv_free(&data);
    }
}

static void fill_gaps(int x, int z)
{
    for (int bz = z * WIDE - HM_MARGIN; bz < (z + 1) * WIDE + HM_MARGIN; bz += REGION)
        for (int bx = x * WIDE - HM_MARGIN; bx < (x + 1) * WIDE + HM_MARGIN; bx += REGION)
            block_of(0, bx, bz);
    hm_fill(x * WIDE, z * WIDE, WIDE, finest, put_ground, put_depth);
}

// The real ground of a chunk: what was guessed above or below it goes.
static void ground_seen(const HwNode *seen)
{
    for (int y = 0; y < HV_SIDE / 2; y++) {
        HwNode *n = find(0, seen->x, y, seen->z);
        HvNode data;
        if (n && n->childMask & HW_MENDED && hv_guess(&data, &n->data, NULL, 0))
            store(n, data, n->childMask);
    }
    look_again(seen);
}

// The gaps of that area, and the depth of its water, once nothing has come for it for a while.
static void look_again(const HwNode *seen)
{
    Patch p = {seen->x >> 4, seen->z >> 4, seconds()};
    for (int i = 0; i < hw.patchyCount; i++)
        if (hw.patchy[i].x == p.x && hw.patchy[i].z == p.z) {
            hw.patchy[i].changed = p.changed;
            return;
        }
    if (grow(&hw.patchy, hw.patchyCount, &hw.patchyCapacity, sizeof *hw.patchy))
        hw.patchy[hw.patchyCount++] = p;
}

// One area that nothing came for since that time. What a visit leaves undone is not found again by the next one.
static int mend_one(double since)
{
    for (int i = 0; i < hw.patchyCount; i++) {
        Patch p = hw.patchy[i];
        if (p.changed > since)
            continue;
        hw.patchy[i] = hw.patchy[--hw.patchyCount];
        fill_gaps(p.x, p.z);
        return 1;
    }
    return 0;
}

// So that the chunks around a lamp are worked out again, though their meshes are the same.
static void forget_meshes(const HzLamp *lamp)
{
    int from[3], to[3];
    for (int c = 0; c < 3; c++) {
        from[c] = (int)floorf((lamp->at[c] - hg_reach(lamp)) / HV_SIDE);
        to[c] = (int)floorf((lamp->at[c] + hg_reach(lamp)) / HV_SIDE);
    }
    for (int z = from[2]; z <= to[2]; z++)
        for (int y = from[1]; y <= to[1]; y++)
            for (int x = from[0]; x <= to[0]; x++) {
                HwNode *n = find(0, x, y, z);
                if (n)
                    memset(n->mesh, 0, sizeof n->mesh);
            }
}

// Lamps that were not there before shine on the chunks around them. What one that is gone has left there goes
// when the game shows the place again.
static void shine(const HzLamp *lamps, int count)
{
    for (int i = 0; i < hw.shiningCount; i++) {
        int stays = 0;
        for (int l = 0; l < count; l++)
            stays |= !memcmp(&hw.shining[i], &lamps[l], sizeof *lamps);
        if (!stays)
            forget_meshes(&hw.shining[i]);
    }
    for (int l = 0; l < count; l++) {
        const HzLamp *lamp = &lamps[l];
        int known = 0, from[3], to[3];
        for (int i = 0; i < hw.shiningCount; i++)
            known |= !memcmp(&hw.shining[i], lamp, sizeof *lamp);
        for (int c = 0; c < 3; c++) {
            from[c] = (int)floorf((lamp->at[c] - hg_reach(lamp)) / HV_SIDE);
            to[c] = (int)floorf((lamp->at[c] + hg_reach(lamp)) / HV_SIDE);
        }
        for (int z = from[2]; !known && z <= to[2]; z++)
            for (int y = from[1]; y <= to[1]; y++)
                for (int x = from[0]; x <= to[0]; x++) {
                    HwNode *n = find(0, x, y, z);
                    HvNode lit = n ? n->data : (HvNode){0};
                    if (!lit.total || !(lit.surfels = malloc((size_t)lit.total * sizeof *lit.surfels)))
                        continue;
                    memcpy(lit.surfels, n->data.surfels, (size_t)lit.total * sizeof *lit.surfels);
                    if (hg_lamps(&lit, x, y, z, lamp, 1))
                        store(n, lit, n->childMask);
                    else
                        hv_free(&lit);
                }
    }
    if (count)
        memcpy(hw.shining, lamps, (size_t)count * sizeof *lamps);
    hw.shiningCount = count;
}

static void light_chunk(int x, int y, int z)
{
    HwNode *n = find(0, x, y, z);
    const HvNode *near[27];
    HvNode lit;
    for (int i = 0; n && i < 27; i++)
        near[i] = finest(x + i % 3 - 1, y + i / 3 % 3 - 1, z + i / 9 - 1);
    if (n && hg_light(&lit, near))
        store(n, lit, n->childMask);
}

// The nearest file. Its nodes pull in the finer ones, and the coarser ones follow.
static void renew_one(void)
{
    int best = 0;
    for (int i = 1; i < hw.outdatedCount; i++)
        if (block_distance(1, hw.outdated[i].x, hw.outdated[i].z) < block_distance(1, hw.outdated[best].x, hw.outdated[best].z))
            best = i;
    hw.renewed = hw.outdated[best];
    hw.outdated[best] = hw.outdated[--hw.outdatedCount];
    if (hw.renewed.version < 9) {
        fill_lakes(hw.renewed.x * WIDE, hw.renewed.z * WIDE, WIDE);
        hs_fill(hw.renewed.x * WIDE, hw.renewed.z * WIDE, WIDE, finest, put_falls);
    }
    if (hw.renewed.version < 11)
        draw_curtains(hw.renewed.x * WIDE, hw.renewed.z * WIDE);
    fill_gaps(hw.renewed.x, hw.renewed.z);
    // Only files from before version 9 lack water, the sides of falls and light.
    hw.unlit = hw.renewed.version < 9 ? WIDE * WIDE : 0;
}

// Goes on with that file. Earlier versions kept no light, so that of lava is worked out: for a few
// milliseconds at a time, as everything else waits meanwhile.
static void renew_more(void)
{
    for (double end = seconds() + 0.01; hw.unlit && seconds() < end;) {
        int i = --hw.unlit, x = hw.renewed.x * WIDE + i % WIDE, z = hw.renewed.z * WIDE + i / WIDE;
        for (int k = 0; k < 9; k++)
            block_of(0, x + k % 3 - 1, z + k / 3 - 1);
        for (int y = 0; y < HL_UP; y++)
            light_chunk(x, y, z);
    }
    Block *b = hw.unlit ? NULL : block_of(1, hw.renewed.x * REGION, hw.renewed.z * REGION);
    if (!b)
        return;
    b->unsaved = 1;
    b->changed = seconds();
    Block block = *b;
    for (HwNode *n = hw.list[1]; n; n = n->next)
        if (in_block(n, &block))
            queue_rebuild(n);
    if (!hw.outdatedCount)
        hw.log("horizons: the last file of an earlier version is being brought up to date, %d columns of water were missing", hw.filled);
}

// ---- Land made ahead, see ahead.h

static int only_guessed(const HvNode *data)
{
    for (int i = 0; i < data->total; i++)
        if (!hv_guessed(&data->surfels[i]))
            return 0;
    return 1;
}

// Takes in an area of land made ahead, where nothing was recorded, in place of what an earlier version made. The file goes once all of it is saved:
// returns 0 while it stays.
static int take_ahead(const char *folder, int x, int z)
{
    char path[1500];
    ahead_file(path, sizeof path, folder, x, z);
    uint32_t count = 0, i = 0;
    int version = 0, lit = 0;
    FILE *f = open_block(path, &count, &version);
    Record r;
    HvNode data;
    if (!block_of(0, x * REGION, z * REGION)) {
        if (f)
            fclose(f);
        return 0;
    }
    const HwNode *last = NULL;
    for (; f && i < count && read_node(f, version, 1, x, z, &r, &data); i++) {
        HwNode *n = find(0, r.x, r.y, r.z);
        if (!data.total || (n && n->data.total && (n->childMask & HW_OWN || !only_guessed(&n->data)) && !(n->childMask & HW_AHEAD))) {
            // The game has drawn the ground, but perhaps never the water on it.
            HvNode merged;
            if (n && hk_gray_water(&n->data) && hk_only(&data, HV_MESH_FLUIDS) && hv_merge(&merged, &n->data, &data, HV_MESH_FLUIDS))
                store(n, merged, n->childMask);
            hv_free(&data);
            continue;
        }
        if (!n) {
            pthread_mutex_lock(&hw.lock);
            n = insert(0, r.x, r.y, r.z);
            pthread_mutex_unlock(&hw.lock);
        }
        if (!n) {
            hv_free(&data);
            continue;
        }
        for (int s = 0; s < data.total; s++)
            lit |= hv_lit(&data.surfels[s]);
        hv_bushes(&data);
        store(n, data, HW_OWN | HW_AHEAD);
        last = n;
    }
    if (f)
        fclose(f);
    if (!f || i < count)
        hw.log(PROBLEM "horizons: an area of land made ahead is damaged, %u of %u chunks read", (unsigned)i, (unsigned)count);
    if (last)
        ground_seen(last); // guesses beside it are made anew
    for (int k = 0; lit && k < REGION * REGION * HL_UP; k++)
        light_chunk(x * REGION + k % REGION, k / (REGION * REGION), z * REGION + k / REGION % REGION);
    Block *b = block_of(0, x * REGION, z * REGION); // it may have moved
    if (b && b->unsaved)
        save_block(b);
    return (!b || !b->unsaved) && !unlink(path);
}

// Asks for land around the player, and takes in one area of it. Returns whether there may be more.
static int bring_ahead(double now)
{
    enum { WALKED = 8 }; // chunks, until it is asked for around another place
    static AheadWish wish;
    static double looked;
    int areaX, areaZ;
    char folder[sizeof hw.ahead.folder];
    pthread_mutex_lock(&hw.lock);
    const int radius = hw.ahead.radius, begins = hw.ahead.begins, anew = hw.ahead.anew, x = (int)floorf(hw.x / HV_SIDE), z = (int)floorf(hw.z / HV_SIDE);
    snprintf(folder, sizeof folder, "%s", hw.ahead.folder);
    hw.ahead.begins = 0;
    if (radius)
        hw.ahead.anew = 0;
    pthread_mutex_unlock(&hw.lock);
    if (!radius && begins && ahead_asked(folder))
        ahead_ask(folder, &(AheadWish){0}); // no longer
    if (!radius || (!begins && now - looked < 1))
        return 0;
    if (begins)
        looked = 0; // no pause is left from before
    if (begins || abs(x - wish.x) > WALKED || abs(z - wish.z) > WALKED) {
        wish = (AheadWish){x, z, radius, anew};
        if (!ahead_ask(folder, &wish))
            hw.log(PROBLEM "horizons: cannot ask for land ahead: %s", strerror(errno));
    }
    const AheadState state = ahead_state(folder);
    pthread_mutex_lock(&hw.lock);
    hw.ahead.state = state;
    pthread_mutex_unlock(&hw.lock);
    if (ahead_next(folder, &areaX, &areaZ)) {
        const int taken = take_ahead(folder, areaX, areaZ);
        if (!taken)
            looked = now + SAVE_SECONDS; // on a full disk it would come again at once
        return taken;
    }
    looked = now;
    return 0;
}

static void clean_up(void);

static void *work(void *unused)
{
    (void)unused;
    stay_behind();
    find_outdated();
    hc_forget();
    hw.kinds = hw.looked = hw.looking = 0;
    hw.lookedAt = 0;
    double lastRebuild = seconds(), lastAhead = lastRebuild;
    int more = 0;
    for (;;) {
        HwJob batch[8];
        int count = 0;
        struct timespec used = {0};
        clock_gettime(CLOCK_THREAD_CPUTIME_ID, &used);
        pthread_mutex_lock(&hw.lock);
        hw.saved.worked = (double)used.tv_sec + (double)used.tv_nsec * 1e-9;
        hw.saved.meshes = hw.meshes;
        hw.saved.alike = hw.alike;
        if (!hw.quit && !hw.jobCount && !more) {
            hw.busy = 0;
            struct timespec until;
            clock_gettime(CLOCK_REALTIME, &until);
            until.tv_nsec += 250000000;
            until.tv_sec += until.tv_nsec / 1000000000;
            until.tv_nsec %= 1000000000;
            pthread_cond_timedwait(&hw.wake, &hw.lock, &until);
        }
        hw.busy = 1;
        int quit = hw.quit, focused = hw.focused;
        if (quit && hw.discard) {
            pthread_mutex_unlock(&hw.lock);
            break;
        }
        if (hw.nextAtlas.texels) {
            free(hw.atlas.texels);
            hw.atlas = hw.nextAtlas;
            hw.nextAtlas = (HvAtlas){0};
            hw.atlases++;
        }
        while (hw.atlas.texels && hw.jobAt < hw.jobCount && count < 8 && !quit)
            batch[count++] = hw.jobs[hw.jobAt++]; // the oldest first: a chunk may be there twice
        if (hw.jobAt == hw.jobCount)
            hw.jobAt = hw.jobCount = 0;
        int waiting = hw.jobCount - hw.jobAt, lamps = !quit && hw.lampsChanged ? hw.lampCount : -1;
        HzLamp lamp[HW_LAMPS];
        if (lamps >= 0) {
            memcpy(lamp, hw.lamp, sizeof lamp);
            hw.lampsChanged = 0;
        }
        pthread_mutex_unlock(&hw.lock);
        if (lamps >= 0)
            shine(lamp, lamps);
        for (int i = 0; i < count; i++)
            take(&batch[i]);
        hk_tell(hw.log);
        double now = seconds();
        more = quit ? 0 : focused && load_one();
        // Meshes come in bursts, several for one parent: wait for the end of the burst.
        // Leaves are a guess, and there may be much to do for them: the files and quitting never wait for it.
        int growing = !quit && !waiting && grow_some();
        more |= growing;
        if (focused && !quit && !more && !waiting && (hw.unlit || (hw.outdatedCount && !rebuilds()))) {
            if (!hw.unlit)
                renew_one();
            renew_more();
            more = 1;
        }
        else if (!quit && !more && !waiting && !rebuilds())
            more |= mend_one(now - 5) || (focused && bring_ahead(now));
        else if (!quit && focused && now - lastAhead > 1) { // land ahead waits for the game, but not forever
            bring_ahead(now);
            lastAhead = now;
        }
        if (quit) {
            while (seconds() - now < 1 && mend_one(now))
                ;
            rebuild_some(1 << 30);
        }
        else if ((!waiting && !growing && !hw.unlit) || now - lastRebuild > 2) {
            // More than the meshes ask for, or the coarse levels, the files and the memory never get their turn.
            more |= rebuild_some(waiting || growing || hw.unlit ? 64 : 8);
            if (!rebuilds())
                lastRebuild = now;
        }
        // The lists of nodes to rebuild point into the blocks. What was brought up to date gets its leaves first,
        // unless the player is too fast for that.
        if (focused && !rebuilds() && (!leaves_wait() || leaves_wait() > 4096))
            unload_far();
        for (int i = 0; i < hw.blockCount; i++)
            if (hw.blocks[i].unsaved && (quit || (!rebuilds() && now - hw.blocks[i].changed > SAVE_SECONDS)))
                save_block(&hw.blocks[i]);
        if (quit)
            break;
    }
    clean_up();
    __atomic_store_n(&hw.closed, 1, __ATOMIC_RELEASE);
    return NULL;
}

// ---- Interface

int hw_refused(HwJob *out)
{
    if (!hw_try_lock())
        return 0;
    int any = hw.refusedCount > 0;
    if (any)
        *out = hw.refused[--hw.refusedCount];
    hw_unlock();
    return any;
}

void hw_lock(void) { pthread_mutex_lock(&hw.lock); }
int hw_try_lock(void) { return pthread_mutex_trylock(&hw.lock) == 0; }
void hw_unlock(void) { pthread_mutex_unlock(&hw.lock); }
HwNode *hw_nodes(int level) { return hw.list[level]; }
HwNode *hw_bucket(int i) { return hw.bucket[i]; }
HwNode *hw_find(int level, int x, int y, int z) { return find(level, x, y, z); }

int hw_released(HwRange *out, int capacity)
{
    int n = hw.releasedCount < capacity ? hw.releasedCount : capacity;
    hw.releasedCount -= n;
    if (n)
        memcpy(out, hw.released + hw.releasedCount, (size_t)n * sizeof *out);
    return n;
}

static void clear_folder(void)
{
    int left = 0;
    DIR *d = opendir(hw.path);
    for (struct dirent *e; d && (e = readdir(d));) {
        char path[4600];
        const char *rest = after_name(e->d_name);
        if (!rest || (*rest && *rest != '.'))
            continue;
        snprintf(path, sizeof path, "%s/%s", hw.path, e->d_name);
        left += unlink(path) != 0;
    }
    if (d)
        closedir(d);
    if (left)
        hw.log(PROBLEM "horizons: cannot delete %d files of the terrain: %s", left, strerror(errno));
}

void hw_start(const char *directory, int fresh, char (*candidate)[4200], int candidates, void (*log)(const char *, ...))
{
    hw_stop(0);
    snprintf(hw.path, sizeof hw.path, "%s", directory);
    hw.log = log;
    const int made = !mkdir(hw.path, 0755);
    if (!made && errno != EEXIST)
        log(PROBLEM "horizons: no folder for the terrain, it cannot be kept: %s", strerror(errno));
    if (fresh)
        clear_folder();
    hw.quit = hw.focused = hw.discard = hw.compared = hw.refusedCount = 0;
    hw.lampCount = hw.lampsChanged = hw.shiningCount = 0;
    hw.ahead.radius = hw.ahead.begins = 0;
    hw.ahead.folder[0] = 0;
    hw.ahead.anew = made || fresh;
    hw.ahead.state = (AheadState){0};
    memset(hw.same, 0, sizeof hw.same);
    memset(hw.different, 0, sizeof hw.different);
    hw.match = -1;
    hw.candidates = candidates < HW_CANDIDATES ? candidates : HW_CANDIDATES;
    for (int i = 0; i < hw.candidates; i++)
        snprintf(hw.candidate[i], sizeof hw.candidate[i], "%s", candidate[i]);
    hw.busy = 1;
    hw.closed = 0;
    hw.running = pthread_create(&hw.thread, NULL, work, NULL) == 0;
    if (!hw.running)
        log(PROBLEM "horizons: cannot start the worker thread");
}

const char *hw_path(void) { return hw.path; }
int hw_match(void) { return __atomic_load_n(&hw.match, __ATOMIC_ACQUIRE); }

// The last thing the worker does.
static void clean_up(void)
{
    pthread_mutex_lock(&hw.lock);
    for (int i = hw.jobAt; i < hw.jobCount; i++)
        __atomic_fetch_sub(hw.jobs[i].pending, 1, __ATOMIC_ACQ_REL);
    for (int l = 0; l < HW_LEVELS; l++) {
        while (hw.list[l])
            drop(hw.list[l]);
        hw.rebuildCount[l] = 0;
    }
    hw.wood.count = hw.bare.count = hw.patchyCount = 0;
    hw.jobAt = hw.jobCount = hw.blockCount = hw.candidates = 0;
    pthread_mutex_unlock(&hw.lock);
    forget_guesses();
    if (hw.discard)
        clear_folder();
    rmdir(hw.path); // only if it is empty
}

int hw_close(int discard)
{
    if (!hw.running)
        return 1;
    pthread_mutex_lock(&hw.lock);
    if (!hw.quit)
        hw.discard = discard;
    hw.quit = 1;
    pthread_cond_signal(&hw.wake);
    pthread_mutex_unlock(&hw.lock);
    if (!__atomic_load_n(&hw.closed, __ATOMIC_ACQUIRE))
        return 0;
    pthread_join(hw.thread, NULL);
    hw.running = 0;
    return 1;
}

void hw_stop(int discard)
{
    if (hw_close(discard))
        return;
    pthread_join(hw.thread, NULL);
    hw.running = 0;
}

void hw_focus(float x, float z, int nativeRadius, int farRadius, int base)
{
    // The worker reads these without the lock; a torn update only picks another block.
    if (pthread_mutex_trylock(&hw.lock))
        return;
    hw.x = x;
    hw.z = z;
    hw.nativeRadius = nativeRadius;
    hw.farRadius = farRadius;
    hw.base = base;
    hw.focused = 1;
    pthread_mutex_unlock(&hw.lock);
}

int hw_submit(const HwJob *job)
{
    if (!hw_try_lock())
        return 0;
    if (hw.jobAt > 1024) {
        memmove(hw.jobs, hw.jobs + hw.jobAt, (size_t)(hw.jobCount -= hw.jobAt) * sizeof *hw.jobs);
        hw.jobAt = 0;
    }
    if (hw.running && grow(&hw.jobs, hw.jobCount, &hw.jobCapacity, sizeof *hw.jobs)) {
        hw.jobs[hw.jobCount++] = *job;
        pthread_cond_signal(&hw.wake);
    } else
        __atomic_fetch_sub(job->pending, 1, __ATOMIC_ACQ_REL);
    hw_unlock();
    return 1;
}

HwSaved hw_saved(void)
{
    static HwSaved last;
    if (hw_try_lock()) {
        last = hw.saved;
        hw.saved.longest = 0;
        hw_unlock();
    } else
        last.longest = 0;
    return last;
}

void hw_ahead(const char *folder, int radius)
{
    if (!*folder || !hw_try_lock()) // the next time, then
        return;
    if (radius != hw.ahead.radius || strcmp(folder, hw.ahead.folder)) {
        snprintf(hw.ahead.folder, sizeof hw.ahead.folder, "%s", folder);
        hw.ahead.radius = radius;
        hw.ahead.begins = 1;
        hw.ahead.state = (AheadState){0};
    }
    hw_unlock();
}

AheadState hw_ahead_state(void)
{
    static AheadState last;
    if (hw_try_lock()) {
        last = hw.ahead.state;
        hw_unlock();
    }
    return last;
}

void hw_atlas(HvAtlas atlas)
{
    pthread_mutex_lock(&hw.lock);
    free(hw.nextAtlas.texels);
    hw.nextAtlas = atlas;
    pthread_mutex_unlock(&hw.lock);
}

void hw_lamps(const HzLamp *lamps, int count)
{
    count = count < HW_LAMPS ? count : HW_LAMPS;
    if (!hw_try_lock()) // the next time, then
        return;
    if (count != hw.lampCount || (count && memcmp(hw.lamp, lamps, (size_t)count * sizeof *lamps))) {
        if (count)
            memcpy(hw.lamp, lamps, (size_t)count * sizeof *lamps);
        hw.lampCount = count;
        hw.lampsChanged = 1;
    }
    hw_unlock();
}

int hw_busy(void)
{
    pthread_mutex_lock(&hw.lock);
    int busy = hw.running && !__atomic_load_n(&hw.closed, __ATOMIC_ACQUIRE) && (hw.busy || hw.jobCount);
    pthread_mutex_unlock(&hw.lock);
    return busy;
}

int hw_flush(double limit)
{
    double end = seconds() + limit;
    while (hw_busy()) {
        if (seconds() > end)
            return 0;
        usleep(2000);
    }
    return 1;
}
