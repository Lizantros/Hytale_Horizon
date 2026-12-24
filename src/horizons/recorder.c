// See recorder.h.
#include <math.h>
#include <string.h>
#include "core/clock.h"
#include "core/log.h"
#include "horizons/atlas.h"
#include "horizons/native.h"
#include "horizons/recorder.h"

enum { BIG = 96 << 20, TRIES_BLANK = 4,                        // the largest mesh, in bytes; tries for one without textures
       STAGES = 6, STAGE_BYTES = 4 << 20, STAGE_MESHES = 80 }; // batches in flight; the size of one

// Meshes on their way from the game's buffers to the worker, one batch a frame.
typedef struct {
    GLuint buffer;
    char *mapped;
    int size, used, count, pending, submitted; // submitted: how many of them, once the GPU is done
    int copied, age; // age: they are handed over in the order they were filled
    GLsync fence;
    struct {
        int x, y, z, kind, vertices, indices, vertexAt, indexAt, last, part;
    } mesh[STAGE_MESHES];
} Stage;

// What was last recorded of each chunk mesh, to notice changes.
typedef struct {
    int x, y, z, kind, count, frame, used, blank, taken; // used: last drawn, 0 = free; blank: tries without textures
    int watched;                                         // pictures in a row with all of the chunk in view, see gone()
    float at;                                            // when it was recorded, by recorder.now
} Seen;

// The transparent meshes of a chunk: water, lava and crystals may each have their own. They are known by
// what all of them together were in the last picture, and recorded as one.
typedef struct {
    int x, y, z, used, frame; // frame: when they were recorded
    int count, parts;         // in this picture and the one before
    int blank, taken;         // as in Seen
    unsigned sum, whole, recorded; // of the sizes: so far in this picture, of the one before, when recorded
    float at;                      // as in Seen
} Liquids;

static struct {
    Stage stage[STAGES + 1]; // the last one for a single mesh too large for the others
    int filling, age;        // the stage of this frame, -1 none; how many so far
    int before;              // the frame before this one
    double start;
    float now;               // seconds since then, at the start of this frame
    Seen seen[1 << 15];
    Liquids liquids[1 << 13];
    int crowded;                 // the last frame without room for something new
    int recorded;                // since the start, without those looked at again
    int large, refused, largest; // so far in this world
} recorder = {.filling = -1};

static unsigned mix(unsigned h)
{
    h = (h ^ h >> 16) * 0x85ebca6bu;
    h = (h ^ h >> 13) * 0xc2b2ae35u;
    return h ^ h >> 16;
}

// Neighbouring chunks must not end up in neighbouring places, or some areas fill up.
static unsigned place_of(int x, int y, int z, int kind)
{
    return mix((unsigned)x * 73856093u ^ (unsigned)y * 19349663u ^ (unsigned)z * 83492791u ^ (unsigned)kind * 2654435761u);
}

enum { TRIES = 16 };

static Seen *seen(int x, int y, int z, int kind)
{
    enum { COUNT = sizeof recorder.seen / sizeof *recorder.seen };
    unsigned h = place_of(x, y, z, kind);
    Seen *oldest = NULL;
    for (unsigned i = 0; i < TRIES; i++) {
        Seen *s = &recorder.seen[(h + i) % COUNT];
        if (s->used && s->x == x && s->y == y && s->z == z && s->kind == kind) {
            s->used = hz.frame;
            return s;
        }
        if (!oldest || s->used < oldest->used)
            oldest = s;
    }
    // Crowded: forget what has not been drawn for longest. Two meshes of the same frame must not
    // push each other out, or both would be copied again in every frame.
    if (oldest->used == hz.frame)
        return NULL;
    *oldest = (Seen){.x = x, .y = y, .z = z, .kind = kind, .used = hz.frame};
    return oldest;
}

static Liquids *liquids(int x, int y, int z)
{
    enum { COUNT = sizeof recorder.liquids / sizeof *recorder.liquids };
    unsigned h = place_of(x, y, z, HV_MESH_FLUIDS);
    Liquids *oldest = NULL;
    for (unsigned i = 0; i < TRIES; i++) {
        Liquids *l = &recorder.liquids[(h + i) % COUNT];
        if (l->used && l->x == x && l->y == y && l->z == z)
            return l;
        if (!oldest || l->used < oldest->used)
            oldest = l;
    }
    if (oldest->used == hz.frame)
        return NULL;
    *oldest = (Liquids){.x = x, .y = y, .z = z};
    return oldest;
}

static Stage *next_stage(int age)
{
    Stage *next = NULL;
    for (int i = 0; i <= STAGES; i++) {
        Stage *s = &recorder.stage[i];
        if ((s->fence || s->copied) && s->age > age && (!next || s->age < next->age))
            next = s;
    }
    return next;
}

// Hands the batches the GPU has copied to the worker, and frees those it is done with. A chunk that changes
// all the time is in several of them: the oldest goes first, and the others wait for it.
static void poll_stages(void)
{
    int blocked = 0;
    for (Stage *s = next_stage(0); s; s = next_stage(s->age)) {
        if (s->fence) {
            GLenum state = gl.ClientWaitSync(s->fence, 0, 0);
            if (state == GL_TIMEOUT_EXPIRED)
                break;
            gl.DeleteSync(s->fence);
            s->fence = NULL;
            gl41_fetch(s->buffer, s->used);
            if (state == GL_WAIT_FAILED)
                s->count = 0;
            __atomic_store_n(&s->pending, s->count, __ATOMIC_RELEASE);
            s->copied = 1;
        }
        // The rest in the next frame, when the worker holds the nodes: the game must not wait for it.
        for (; !blocked && s->submitted < s->count; s->submitted++) {
            int k = s->submitted;
            HwJob job = {.x = s->mesh[k].x, .y = s->mesh[k].y, .z = s->mesh[k].z, .kind = s->mesh[k].kind, .last = s->mesh[k].last,
                         .part = s->mesh[k].part, .pending = &s->pending};
            job.mesh = (HvMesh){(const HvVertex *)(s->mapped + s->mesh[k].vertexAt),
                                (const uint32_t *)(s->mapped + s->mesh[k].indexAt), s->mesh[k].vertices, s->mesh[k].indices};
            if (!hw_submit(&job))
                break;
        }
        blocked |= s->submitted < s->count;
        if (!__atomic_load_n(&s->pending, __ATOMIC_ACQUIRE))
            s->copied = s->submitted = s->count = s->used = 0;
    }
}

static void close_stage(void)
{
    if (recorder.filling < 0)
        return;
    Stage *s = &recorder.stage[recorder.filling];
    if (s->count) {
        s->fence = gl.FenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
        s->age = ++recorder.age;
    }
    recorder.filling = -1;
}

static int fits(Stage *s, int bytes)
{
    if (s->size >= bytes)
        return 1;
    int size = STAGE_BYTES;
    while (size < bytes)
        size += size / 2;
    gl.DeleteBuffers(1, &s->buffer);
    s->mapped = gpu_read_buffer(&s->buffer, size);
    s->size = s->mapped ? size : 0;
    if (!s->mapped)
        hz.log(PROBLEM "horizons: no memory for a mesh of %d MB", bytes >> 20);
    return s->mapped != NULL;
}

// Copies the mesh of the current vertex array. Returns 0 to try again in a later frame.
static int record(int x, int y, int z, int kind, int count, int last, int part)
{
    if (recorder.filling < 0)
        for (int i = 0; i < STAGES && recorder.filling < 0; i++)
            if (!recorder.stage[i].fence && !recorder.stage[i].copied)
                recorder.filling = i;
    if (recorder.filling < 0)
        return 0;
    Stage *s = &recorder.stage[recorder.filling];
    // The game draws its ground first, then models with the leaves of trees, and its water last. On a fast
    // journey the ground alone would fill every batch: some room is kept for each of the others.
    static const struct { int meshes, bytes; } room[HV_MESHES] = {
        [HV_MESH_BLOCKS] = {STAGE_MESHES - 32, STAGE_BYTES / 4},
        [HV_MESH_MODELS] = {STAGE_MESHES - 16, STAGE_BYTES * 3 / 8},
        [HV_MESH_FLUIDS] = {STAGE_MESHES, STAGE_BYTES / 2}};
    if (s->count >= room[kind].meshes || s->used > room[kind].bytes)
        return 0;
    static const char *names[3] = {"vertPositionAndDoubleSidedAndBlockId", "vertTexCoords", "vertDataPacked"};
    GLint current = 0, elements = 0, buffer[3], bytes = 0, indexBytes = 0;
    gl.GetIntegerv(GL_CURRENT_PROGRAM, &current);
    gl.GetIntegerv(GL_ELEMENT_ARRAY_BUFFER_BINDING, &elements);
    for (int i = 0; i < 3; i++) {
        GLint at = gl.GetAttribLocation(current, names[i]), stride = 0;
        void *pointer = NULL;
        if (at < 0)
            return 1;
        gl.GetVertexAttribiv(at, GL_VERTEX_ATTRIB_ARRAY_BUFFER_BINDING, &buffer[i]);
        gl.GetVertexAttribiv(at, GL_VERTEX_ATTRIB_ARRAY_STRIDE, &stride);
        gl.GetVertexAttribPointerv(at, GL_VERTEX_ATTRIB_ARRAY_POINTER, &pointer);
        if (!buffer[i] || buffer[i] != buffer[0] || stride != sizeof(HvVertex) || (size_t)pointer != (size_t)i * 8) {
            static int told;
            if (!told++)
                hz.log(PROBLEM "horizons: unknown terrain vertex layout, nothing is recorded");
            return 1;
        }
    }
    gl.GetNamedBufferParameteriv(buffer[0], GL_BUFFER_SIZE, &bytes);
    gl.GetNamedBufferParameteriv(elements, GL_BUFFER_SIZE, &indexBytes);
    int wanted = count * 4;
    if (!elements || bytes <= 0 || wanted > indexBytes || bytes > BIG - wanted - 32)
        return 1;
    if (bytes + wanted + 32 > STAGE_BYTES) {
        // What players build on servers can take many times more than the land of the game.
        s = &recorder.stage[STAGES];
        if (s->fence || s->copied || !fits(s, bytes + wanted + 32))
            return 0;
        recorder.large++;
        if (recorder.largest < bytes + wanted)
            recorder.largest = bytes + wanted;
    }
    if (bytes + wanted + 32 > s->size - s->used)
        return 0;
    int vertexAt = s->used, indexAt = vertexAt + ((bytes + 15) & ~15);
    gl.CopyNamedBufferSubData(buffer[0], s->buffer, 0, vertexAt, bytes);
    gl.CopyNamedBufferSubData(elements, s->buffer, 0, indexAt, wanted);
    s->used = indexAt + ((wanted + 15) & ~15);
    s->mesh[s->count].x = x;
    s->mesh[s->count].y = y;
    s->mesh[s->count].z = z;
    s->mesh[s->count].kind = kind;
    s->mesh[s->count].vertices = bytes / (int)sizeof(HvVertex);
    s->mesh[s->count].indices = count;
    s->mesh[s->count].vertexAt = vertexAt;
    s->mesh[s->count].indexAt = indexAt;
    s->mesh[s->count].last = last;
    s->mesh[s->count].part = part;
    s->count++;
    if (s == &recorder.stage[STAGES]) {
        s->fence = gl.FenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
        s->age = ++recorder.age;
    }
    return 1;
}

void recorder_idle(int frame)
{
    double from = seconds();
    if (!recorder.start)
        recorder.start = from;
    recorder.now = (float)(from - recorder.start);
    close_stage();
    recorder.before = hz.frame;
    hz.frame = frame;
    native_begin();
    poll_stages();
    hz.spent += seconds() - from;
}

static void begin(int frame, GLuint atlas)
{
    recorder_idle(frame);
    if (atlas_read(atlas)) {
        memset(recorder.seen, 0, sizeof recorder.seen);
        memset(recorder.liquids, 0, sizeof recorder.liquids);
    }
    // Meshes whose textures had not come: again a little later, the last time as they are.
    for (HwJob job; hw_refused(&job);) {
        if (job.kind == HV_MESH_FLUIDS) {
            Liquids *l = liquids(job.x, job.y, job.z);
            if (l && l->recorded) {
                l->recorded = 0;
                l->frame = frame + 100 * ++l->blank;
                recorder.refused++;
                atlas_hurry();
            }
            continue;
        }
        Seen *s = seen(job.x, job.y, job.z, job.kind);
        if (!s)
            continue;
        recorder.refused++;
        s->blank++;
        s->count = -1;
        s->frame = frame + 100 * s->blank;
        atlas_hurry();
    }
}

int recorder_setup(void)
{
    for (int i = 0; i < STAGES; i++) {
        recorder.stage[i].mapped = gpu_read_buffer(&recorder.stage[i].buffer, STAGE_BYTES);
        recorder.stage[i].size = STAGE_BYTES;
        if (!recorder.stage[i].mapped)
            return 0;
    }
    return 1;
}

void recorder_reset(void)
{
    if (recorder.large || recorder.refused)
        hz.log("horizons: %d large meshes recorded, up to %d MB, %d came before their textures", recorder.large, recorder.largest >> 20,
               recorder.refused);
    recorder.large = recorder.refused = recorder.largest = 0;
    memset(recorder.seen, 0, sizeof recorder.seen);
    memset(recorder.liquids, 0, sizeof recorder.liquids);
    for (int i = 0; i <= STAGES; i++) {
        Stage *s = &recorder.stage[i];
        if (s->fence)
            gl.DeleteSync(s->fence);
        s->fence = NULL;
        s->count = s->used = s->submitted = s->copied = s->pending = 0;
    }
    recorder.filling = -1;
}

// Edits nearly always change the number of indices, but light does not, and it often comes after the mesh.
// So a new one is looked at again soon, as well as those around an edit, and any of them now and then. By time and
// not by frame: a fast game would have all of its meshes copied every few seconds. But never within a few frames: in a
// slow game that would leave little room for what is new.
static int rested(float at, int frame, int taken, const int chunk[3])
{
    static const float again[] = {1, 5, 30, 120}; // seconds
    enum { AGAIN = sizeof again / sizeof *again, SPREAD = 64, FRAMES = 30 };
    float wait = again[taken < AGAIN ? taken : AGAIN - 1];
    unsigned part = place_of(chunk[0], chunk[1], chunk[2], 0) % SPREAD; // not all at once
    if (hz.frame - recorder.crowded <= 1) // what is new goes first
        return 0;
    if (hz.eager)
        return recorder.now - at >= 0.2f;
    return hz.frame - frame >= FRAMES && recorder.now - at >= wait + wait * (float)part / (3 * SPREAD);
}

// The light of what was built or taken away also reaches the chunks around it, whose own meshes stay the same.
static void edited(const int chunk[3])
{
    enum { COUNT = sizeof recorder.seen / sizeof *recorder.seen };
    for (int k = 0; k < 27 * HV_MESH_FLUIDS; k++) {
        int x = chunk[0] + k % 3 - 1, y = chunk[1] + k / 3 % 3 - 1, z = chunk[2] + k / 9 % 3 - 1, kind = k / 27;
        unsigned h = place_of(x, y, z, kind);
        for (unsigned i = 0; i < TRIES; i++) {
            Seen *s = &recorder.seen[(h + i) % COUNT];
            if (!s->used || s->x != x || s->y != y || s->z != z || s->kind != kind)
                continue;
            s->taken = 0;
            s->at = recorder.now;
            break;
        }
    }
}

// One of the transparent meshes of a chunk.
static void liquid(const int at[3], int frame, int count)
{
    Liquids *l = liquids(at[0], at[1], at[2]);
    if (!l)
        return;
    if (l->used != frame) {
        l->whole = l->used == recorder.before ? l->sum : 0; // else it was out of view: wait for the next picture
        l->parts = l->count;
        l->count = 0;
        l->sum = 0;
        l->used = frame;
    }
    int part = l->count++;
    l->sum += mix((unsigned)count);
    if (!l->whole || (l->blank && frame < l->frame) ||
        (l->whole == l->recorded && !rested(l->at, l->frame, l->taken, at)))
        return;
    if (!record(at[0], at[1], at[2], HV_MESH_FLUIDS, count, l->blank >= TRIES_BLANK, part)) {
        recorder.crowded = l->whole != l->recorded ? frame : recorder.crowded;
        l->whole = 0; // no room: all of them again in the next picture
        return;
    }
    recorder.recorded += l->whole != l->recorded;
    if (l->count == l->parts && l->sum == l->whole) {
        l->taken = l->whole == l->recorded ? l->taken + 1 : 0;
        l->recorded = l->whole;
        l->frame = frame;
        l->at = recorder.now;
    }
}

static int all_in_view(const float *scene, const int chunk[3])
{
    for (int k = 0; k < 8; k++) {
        float p[3], clip[4];
        for (int i = 0; i < 3; i++)
            p[i] = (float)(chunk[i] + (k >> i & 1)) * 32 - scene[132 + i];
        for (int i = 0; i < 4; i++)
            clip[i] = scene[64 + i] * p[0] + scene[68 + i] * p[1] + scene[72 + i] * p[2] + scene[76 + i];
        if (clip[3] <= 0 || fabsf(clip[0]) > clip[3] || fabsf(clip[1]) > clip[3])
            return 0;
    }
    return 1;
}

// The game says nothing of a mesh that is gone, such as water that was removed, or the only torch of a chunk.
// It is gone when the ground of the chunk is drawn for a while, close by and all of it in view, and it is not.
static void gone(Seen *ground, const float *scene, const float *corner, int frame)
{
    enum { WHILE = 60 };
    const int at[3] = {ground->x, ground->y, ground->z};
    if (hypotf(corner[0] + 16, corner[2] + 16) > 80 || fabsf(corner[1] + 16) > 80 || !all_in_view(scene, at)) {
        ground->watched = 0;
        return;
    }
    if (++ground->watched % WHILE)
        return;
    for (int kind = HV_MESH_MODELS; kind <= HV_MESH_FLUIDS; kind++) {
        int drawn = 0;
        Seen *s = NULL;
        Liquids *l = NULL;
        unsigned h = place_of(at[0], at[1], at[2], kind);
        for (unsigned i = 0; i < TRIES; i++) {
            Seen *a = &recorder.seen[(h + i) % (sizeof recorder.seen / sizeof *recorder.seen)];
            Liquids *b = &recorder.liquids[(h + i) % (sizeof recorder.liquids / sizeof *recorder.liquids)];
            if (kind == HV_MESH_MODELS && a->used && a->x == at[0] && a->y == at[1] && a->z == at[2] && a->kind == kind)
                s = a, drawn = a->used;
            if (kind == HV_MESH_FLUIDS && b->used && b->x == at[0] && b->y == at[1] && b->z == at[2])
                l = b, drawn = b->used;
        }
        // Once without having seen it at all: it may be from an earlier visit.
        int late = drawn ? frame - drawn > WHILE && (s ? s->count : l->recorded != 0) : ground->watched == WHILE;
        static int pending; // nobody waits for it
        HwJob job = {.x = at[0], .y = at[1], .z = at[2], .kind = kind, .last = 1, .gone = 1, .pending = &pending};
        if (!late || !hw_submit(&job))
            continue;
        if (s)
            s->count = 0;
        if (l)
            l->recorded = 0;
    }
}

void hz_mesh(int frame, int kind, const float *scene, const float *model, unsigned atlas, int count, size_t offset)
{
    if (hz.available != 1 || !hz.mode || hz.away || hz.closing || count < 6)
        return;
    if (frame != hz.frame)
        begin(frame, atlas);
    int chunk[3];
    for (int i = 0; i < 3; i++) {
        // The camera may be the one of the frame before, some blocks away.
        float at = (model[12 + i] + scene[132 + i]) / 32;
        chunk[i] = (int)roundf(at);
        if (!(fabsf(at - (float)chunk[i]) < 0.4f) || model[i * 5] != 1)
            return;
    }
    native_add(chunk, kind, &model[12]);
    if (!atlas_ready())
        return;
    // Hytale leaves out the first indices of a mesh when it is far (plants): take them all.
    if (offset > (size_t)BIG)
        return;
    count += (int)(offset / 4);
    double from = seconds();
    if (kind == HV_MESH_FLUIDS) {
        liquid(chunk, frame, count);
        hz.spent += seconds() - from;
        return;
    }
    Seen *s = seen(chunk[0], chunk[1], chunk[2], kind);
    if (s && kind == HV_MESH_BLOCKS && s->frame && s->count > 0)
        gone(s, scene, &model[12], frame);
    if (!s || (s->count == count && !rested(s->at, s->frame, s->taken, chunk)) || (s->count < 0 && frame < s->frame))
        return;
    if (record(chunk[0], chunk[1], chunk[2], kind, count, s->blank >= TRIES_BLANK, 0)) {
        if (s->count > 0 && s->count != count)
            edited(chunk);
        s->taken = s->count == count ? s->taken + 1 : 0;
        recorder.recorded += !s->taken;
        s->count = count;
        s->frame = frame;
        s->at = recorder.now;
    } else if (s->count != count)
        recorder.crowded = frame;
    hz.spent += seconds() - from;
}
