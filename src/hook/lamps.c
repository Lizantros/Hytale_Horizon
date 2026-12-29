// See lamps.h.
#include <math.h>
#include <string.h>
#include "hook/lamps.h"

#define STILL 20.0 // seconds in one place before it counts
#define GONE 10.0  // seconds in plain view without its light before it does not
#define FAR 512.0f // blocks away, where the game neither lists it nor sends the land around it

typedef struct {
    HzLamp lamp;
    double first, last;   // seen; last 0: free
    double absent;        // for how long it should have been seen
    float eye[3], way[3]; // when it was new
    int moved;            // the camera has, since then
} Lamp;
static Lamp lamps[LAMPS];
static double before;

static float apart(const float a[3], const float b[3])
{
    float x = a[0] - b[0], y = a[1] - b[1], z = a[2] - b[2];
    return sqrtf(x * x + y * y + z * z);
}
static float dot(const float a[3], const float b[3]) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
static int is_steady(const Lamp *l) { return l->last && l->moved && l->last - l->first >= STILL; }

// The place of the farthest one that stands still, if it is far away. The land there keeps its light.
static Lamp *farthest(const float eye[3], double now)
{
    Lamp *found = NULL;
    float most = FAR;
    for (int i = 0; i < LAMPS; i++) {
        float far = apart(lamps[i].lamp.at, eye);
        if (far > most && now - lamps[i].last > 2) {
            most = far;
            found = &lamps[i];
        }
    }
    return found;
}

static void see_one(const HzLamp *seen, const float eye[3], const float way[3], double now)
{
    if (apart(seen->at, eye) < 3) return; // in the player's own hand
    Lamp *room = NULL;
    for (int i = 0; i < LAMPS; i++) {
        Lamp *l = &lamps[i];
        if (l->last && apart(l->lamp.at, seen->at) < 0.5f) {
            // They flicker: the brightest counts. Small steps are not worth another look at the land.
            for (int c = 0; c < 3; c++)
                if (seen->light[c] > l->lamp.light[c] + 0.05f) l->lamp.light[c] = seen->light[c];
            l->last = now;
            // Leftovers in the game's list and lights in hands seem to stand still as long as the camera does.
            l->moved |= apart(eye, l->eye) > 2 || dot(way, l->way) < 0.98f;
            return;
        }
        // The place of one that is long out of sight, unless it is known to stand still.
        if (!l->last || (!is_steady(l) && now - l->last > 2 && (!room || (room->last && l->last < room->last)))) room = l;
    }
    if (!room && !(room = farthest(eye, now))) return;
    *room = (Lamp){.lamp = *seen, .first = now, .last = now};
    memcpy(room->eye, eye, sizeof room->eye);
    memcpy(room->way, way, sizeof room->way);
}

void lamps_see(const HzLamp *seen, int count, const float eye[3], const float way[3], double now)
{
    for (int i = 0; i < count; i++) see_one(&seen[i], eye, way, now);
    double passed = fmin(now - before, 1);
    before = now;
    for (int i = 0; i < LAMPS; i++) {
        Lamp *l = &lamps[i];
        if (!l->last) continue;
        if (l->last == now) { l->absent = 0; continue; }
        float to[3], far = apart(l->lamp.at, eye);
        for (int c = 0; c < 3; c++) to[c] = (l->lamp.at[c] - eye[c]) / fmaxf(far, 1);
        // One that comes back somewhere else each time never adds up to standing still.
        if (!is_steady(l)) l->first += passed;
        else if (far > 4 && far < 48 && dot(to, way) > 0.8f && (l->absent += passed) > GONE) l->last = 0;
    }
}

int lamps_steady(HzLamp out[LAMPS])
{
    int count = 0;
    for (int i = 0; i < LAMPS; i++)
        if (is_steady(&lamps[i])) out[count++] = lamps[i].lamp;
    return count;
}

void lamps_forget(void) { memset(lamps, 0, sizeof lamps); }
