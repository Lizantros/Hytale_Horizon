// See pace.h.
#include <math.h>
#include "hook/pace.h"

static const float LEAST = 25, LOWER = 0.8f, HIGHER = 1.15f;
static const float SMALL = 0.1f, DEARER = 1.3f; // small: the part of a frame that is not worth less detail; dearer: the cost after HIGHER
static const double WINDOW = 1, SETTLE = 0.7, PAUSE = 0.25; // seconds; settle: until a change has its effect; pause: the game was loading
static const double WAIT = 4, WAIT_MOST = 120;              // before more detail is tried

static struct {
    int target, most;
    float detail;
    double last, from;       // the frame before, and the start of what is measured
    int frames;              // since then
    double raiseAfter, wait; // when more detail may be tried, and how long after each change
    int tried;               // the last change was for more detail
} pace;

static void measure_from(double when)
{
    pace.from = when;
    pace.frames = 0;
}

static void change(float by, double now)
{
    pace.detail = fmaxf(LEAST, fminf((float)pace.most, pace.detail * by));
    measure_from(now + SETTLE);
}

int pace_detail(int target, int most, float cost, double now)
{
    double took = now - pace.last;
    pace.last = now;
    if (!target || target != pace.target || most != pace.most) { // as the player says, then see
        pace.target = target;
        pace.most = most;
        pace.detail = (float)most;
        pace.wait = WAIT;
        pace.raiseAfter = now;
        pace.tried = 0;
        measure_from(now + SETTLE);
        return most;
    }
    if (took > PAUSE) measure_from(now);
    else if (now > pace.from) pace.frames++;
    double passed = now - pace.from;
    if (passed < WINDOW || pace.frames < 10) return (int)(pace.detail + 0.5f);
    double rate = pace.frames / passed;
    // Where distant terrain takes next to nothing of a frame, less of it would not make the game faster.
    float small = SMALL * 1000 / (float)rate;
    int matters = cost < 0 || cost > small, spare = cost >= 0 && cost * DEARER < small;
    if (rate < target * 0.95 && matters && pace.detail > LEAST) {
        // Too much was tried: longer until the next time, or it would go up and down forever.
        if (pace.tried) pace.wait = fmin(pace.wait * 2, WAIT_MOST);
        pace.raiseAfter = now + pace.wait;
        pace.tried = 0;
        change(LOWER, now);
    } else if (rate > target * 0.98 && now >= pace.raiseAfter && pace.detail < (float)most) {
        // With a limit on the frame rate, trying is the only way to know.
        if (pace.tried) pace.wait = fmax(pace.wait / 2, WAIT); // the last try was right
        pace.raiseAfter = now + (rate > target * 1.1 ? SETTLE : pace.wait);
        pace.tried = 1;
        change(HIGHER, now);
    } else if (rate < target * 0.95 && spare && pace.detail < (float)most) { // what is slow is something else: give it back
        pace.tried = 0;
        change(HIGHER, now);
    } else measure_from(now);
    return (int)(pace.detail + 0.5f);
}
