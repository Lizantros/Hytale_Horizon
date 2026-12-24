// See liquids.h.
#include <string.h>
#include "horizons/liquids.h"

static int times(const int *list, int count, int size)
{
    int n = 0;
    for (int i = 0; i < count; i++)
        n += list[i] == size;
    return n;
}

// How many of these sizes the other list lacks. A size may be there more than once.
static int lacks(const int *list, int count, const int *other, int others)
{
    int n = 0;
    for (int i = 0; i < count; i++)
        n += times(list, i + 1, list[i]) > times(other, others, list[i]);
    return n;
}

// Whether something is to be recorded in this picture, after what the one before had.
static int decide(Liquids *l, int whole, int rested, float now)
{
    const float PATIENCE = 1; // seconds: a mesh at the edge of the view is drawn in some pictures and not in others
    if (!whole || l->frame > l->used)
        return 0;
    const int gone = lacks(l->have, l->got, l->last, l->before), fresh = lacks(l->last, l->before, l->have, l->got);
    if (!gone || fresh)
        l->less = 0;
    else if (l->less == 0)
        l->less = now;
    if ((gone && fresh) || (gone && now - l->less > PATIENCE)) {
        l->got = l->again = 0;
        l->less = 0;
        return 1;
    }
    if (fresh) {
        l->again &= l->got < l->before; // still on its way through them
        return 1;
    }
    if (gone || !rested)
        return 0;
    l->got = 0;
    l->again = 1;
    return 1;
}

int lq_mesh(Liquids *l, int frame, int whole, int rested, float now, int size)
{
    if (l->used != frame) {
        memcpy(l->last, l->now, sizeof l->last);
        l->before = l->count;
        l->count = 0;
        l->used = frame;
        l->takes = decide(l, whole, rested, now);
    }
    if (l->count == LQ_PARTS)
        return LQ_NOTHING;
    l->now[l->count++] = size;
    if (!l->takes || l->got == LQ_PARTS || times(l->now, l->count, size) <= times(l->have, l->got, size))
        return LQ_NOTHING;
    return l->got ? LQ_MORE : LQ_FIRST;
}

void lq_took(Liquids *l, int frame, float now, int size)
{
    l->have[l->got++] = size;
    if (l->got < l->before)
        return;
    l->taken = l->again ? l->taken + 1 : 0;
    l->frame = frame;
    l->at = now;
}

void lq_forget(Liquids *l, int frame)
{
    l->got = l->again = 0;
    l->frame = frame;
}
