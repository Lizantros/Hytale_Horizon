// See reach.h.
#include <math.h>
#include <string.h>
#include "horizons/reach.h"
#include "horizons/view.h"

static struct {
    float eased[HZ_SECTORS], target[HZ_SECTORS];
} reach;

// Fog that ends near in one direction and very far in the next would show as a wall between the
// two: each may end twice as far as its neighbours at most.
void reach_soften(float end[HZ_SECTORS])
{
    for (int i = 0; i < 4 * HZ_SECTORS; i++) { // twice around, both ways
        int at = i < 2 * HZ_SECTORS ? i : 4 * HZ_SECTORS - 1 - i, before = i < 2 * HZ_SECTORS ? at + HZ_SECTORS - 1 : at + 1;
        end[at % HZ_SECTORS] = fminf(end[at % HZ_SECTORS], end[before % HZ_SECTORS] * 2);
    }
}

// How far the terrain is known without a wide gap, for each direction around the camera. Eased,
// so that new terrain does not pop out of the fog.
void reach_update(void)
{
    if (hz.rendered % 8 == 0) {
        static uint32_t known[WINDOW][WINDOW / 32];
        memset(known, 0, sizeof known);
        int x0 = view.x / 32, z0 = view.z / 32;
        for (HwNode *n = hw_nodes(HW_TOP); n; n = n->next)
            for (int z = 0; z < 32; z++)
                for (int x = 0; n->columns[z] && x < 32; x++) {
                    int cx = n->x * 32 + x - x0, cz = n->z * 32 + z - z0;
                    if (n->columns[z] >> x & 1 && cx >= 0 && cz >= 0 && cx < WINDOW && cz < WINDOW)
                        known[cz][cx >> 5] |= 1u << (cx & 31);
                }
        for (int i = 0; i < HZ_SECTORS; i++) {
            float angle = ((float)i + 0.5f) * 6.28318531f / HZ_SECTORS, ax = cosf(angle), az = sinf(angle);
            float start = fmaxf((float)view.nativeRadius - 32, 0), last = 0;
            for (float r = start; r < (float)view.farRadius && r - fmaxf(last, start) <= 48; r += 16) {
                int all = 1;
                for (int k = -1; k <= 1; k++) {
                    int cx = (int)floorf((view.eye[0] + ax * r - az * (float)k * r * 0.065f) / 32) - x0;
                    int cz = (int)floorf((view.eye[2] + az * r + ax * (float)k * r * 0.065f) / 32) - z0;
                    all &= cx >= 0 && cz >= 0 && cx < WINDOW && cz < WINDOW && known[cz][cx >> 5] >> (cx & 31) & 1;
                }
                if (all)
                    last = r;
            }
            // Full fog just before the ragged edge, but never closer than the game's own.
            reach.target[i] = fmaxf(last - 16, fmaxf((float)view.nativeRadius, 1));
        }
        reach_soften(reach.target);
    }
    float nearest = (float)view.nativeRadius;
    for (int i = 0; i < HZ_SECTORS; i++) {
        float target = reach.target[i], from = reach.eased[i] > nearest ? reach.eased[i] : nearest;
        reach.eased[i] = from + ((target > nearest ? target : nearest) - from) * 0.05f;
    }
}

void reach_reset(void) { memset(&reach, 0, sizeof reach); }

const float *hz_reach(void)
{
    static const float none[HZ_SECTORS];
    return hz.mode && hz.started && hz.available == 1 ? reach.eased : none;
}
