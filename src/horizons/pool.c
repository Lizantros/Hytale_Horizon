// See pool.h.
#include <stdlib.h>
#include <string.h>
#include "horizons/pool.h"

static struct {
    HwRange *free; // sorted
    int count, capacity;
    int uploaded, full; // for this picture
    int size, refused;  // refused: pictures without room for all, since the last report
} pool;

static void give_back(HwRange r)
{
    int at = 0;
    while (at < pool.count && pool.free[at].at < r.at)
        at++;
    if (at && pool.free[at - 1].at + pool.free[at - 1].size == r.at) {
        pool.free[at - 1].size += r.size;
        if (at < pool.count && pool.free[at - 1].at + pool.free[at - 1].size == pool.free[at].at) {
            pool.free[at - 1].size += pool.free[at].size;
            memmove(pool.free + at, pool.free + at + 1, (size_t)(--pool.count - at) * sizeof *pool.free);
        }
        return;
    }
    if (at < pool.count && r.at + r.size == pool.free[at].at) {
        pool.free[at].at = r.at;
        pool.free[at].size += r.size;
        return;
    }
    if (pool.count == pool.capacity) {
        int capacity = pool.capacity ? pool.capacity * 2 : 256;
        HwRange *grown = realloc(pool.free, (size_t)capacity * sizeof *grown);
        if (!grown)
            return; // lost until the slot changes
        pool.free = grown;
        pool.capacity = capacity;
    }
    memmove(pool.free + at + 1, pool.free + at, (size_t)(pool.count++ - at) * sizeof *pool.free);
    pool.free[at] = r;
}

static int reserve(int size)
{
    for (int i = 0; i < pool.count; i++) {
        if (pool.free[i].size < size)
            continue;
        int at = pool.free[i].at;
        pool.free[i].at += size;
        pool.free[i].size -= size;
        if (!pool.free[i].size)
            memmove(pool.free + i, pool.free + i + 1, (size_t)(--pool.count - i) * sizeof *pool.free);
        return at;
    }
    return -1;
}

void pool_setup(int size)
{
    pool.size = size;
    give_back((HwRange){0, size});
}

void pool_health(HzHealth *health)
{
    int left = 0;
    for (int i = 0; i < pool.count; i++)
        left += pool.free[i].size;
    health->room = (int)((long long)pool.size * 8 >> 20);
    health->used = (int)((long long)(pool.size - left) * 8 >> 20);
    health->crowded = pool.refused;
    pool.refused = 0;
}

int pool_busy(void) { return pool.uploaded || pool.full; }

void pool_begin(void) { pool.uploaded = pool.full = 0; }

void pool_reclaim(void)
{
    HwRange r[64];
    for (int n; (n = hw_released(r, 64));)
        for (int i = 0; i < n; i++)
            give_back(r[i]);
}

// A part of the nodes for each picture: going through all of them takes longer the more is known.
static void evict(int olderThan)
{
    enum { PARTS = 64 };
    static unsigned part;
    for (int i = (int)(part++ % PARTS); i < HW_BUCKETS; i += PARTS)
        for (HwNode *n = hw_bucket(i); n; n = n->hashNext)
            if (n->gpuSize && hz.rendered - n->gpuUsed > olderThan) {
                give_back((HwRange){n->gpuAt, n->gpuSize});
                n->gpuSize = 0;
            }
}

void pool_evict(void)
{
    pool.refused += pool.full;
    evict(pool.full ? 2 : 1200);
}

static void measure(HwNode *n)
{
    uint32_t used[3] = {0};
    for (int i = 0; i < n->data.total; i++) {
        const HvSurfel *s = &n->data.surfels[i];
        used[0] |= 1u << hv_x(s), used[1] |= 1u << hv_y(s), used[2] |= 1u << hv_z(s);
    }
    for (int i = 0; i < 3; i++) {
        n->gpuLow[i] = (uint8_t)__builtin_ctz(used[i]);
        n->gpuHigh[i] = (uint8_t)(31 - __builtin_clz(used[i]));
    }
}

int pool_resident(HwNode *n)
{
    enum { BUDGET = 3 << 20 };
    n->gpuUsed = hz.rendered;
    if (n->gpuSize && !n->gpuStale)
        return 1;
    if (!n->data.total)
        return 0;
    int size = (n->data.total + GRAIN - 1) / GRAIN * GRAIN;
    if (pool.uploaded && pool.uploaded + size * 8 > BUDGET)
        return n->gpuSize > 0;
    int at = reserve(size);
    if (at < 0) {
        pool.full = 1;
        return n->gpuSize > 0;
    }
    if (n->gpuSize)
        give_back((HwRange){n->gpuAt, n->gpuSize});
    n->gpuAt = at;
    n->gpuSize = size;
    n->gpuStale = 0;
    measure(n);
    memcpy(n->gpuCount, n->data.count, sizeof n->gpuCount);
    gl.NamedBufferSubData(hz.buffer[SURFELS], (GLintptr)at * 8, (GLsizeiptr)n->data.total * 8, n->data.surfels);
    pool.uploaded += size * 8;
    return 1;
}
