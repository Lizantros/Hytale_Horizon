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
    int copied;
    GLsync fence;
    struct {
        int x, y, z, kind, vertices, indices, vertexAt, indexAt, last;
    } mesh[STAGE_MESHES];
} Stage;

// What was last recorded of each chunk mesh, to notice changes.
typedef struct {
    int x, y, z, kind, count, frame, used, blank, taken; // used: last drawn, 0 = free; blank: tries without textures
} Seen;

static struct {
    Stage stage[STAGES + 1]; // the last one for a single mesh too large for the others
    int filling;             // the stage of this frame, -1 none
    Seen seen[1 << 15];
    int recorded;                // since the start, without those looked at again
    int large, refused, largest; // so far in this world
} recorder = {.filling = -1};

static Seen *seen(int x, int y, int z, int kind)
{
    enum { COUNT = sizeof recorder.seen / sizeof *recorder.seen, TRIES = 16 };
    unsigned h = (unsigned)x * 73856093u ^ (unsigned)y * 19349663u ^ (unsigned)z * 83492791u ^ (unsigned)kind * 2654435761u;
    // Neighbouring chunks must not end up in neighbouring places, or some areas fill up.
    h = (h ^ h >> 16) * 0x85ebca6bu;
    h = (h ^ h >> 13) * 0xc2b2ae35u;
    h ^= h >> 16;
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

// Hands the batches the GPU has copied to the worker, and frees those it is done with.
static void poll_stages(void)
{
    for (int i = 0; i <= STAGES; i++) {
        Stage *s = &recorder.stage[i];
        if (s->fence) {
            GLenum state = gl.ClientWaitSync(s->fence, 0, 0);
            if (state == GL_TIMEOUT_EXPIRED)
                continue;
            gl.DeleteSync(s->fence);
            s->fence = NULL;
            gl41_fetch(s->buffer, s->used);
            if (state == GL_WAIT_FAILED)
                s->count = 0;
            __atomic_store_n(&s->pending, s->count, __ATOMIC_RELEASE);
            s->copied = 1;
        }
        // The rest in the next frame, when the worker holds the nodes: the game must not wait for it.
        for (; s->copied && s->submitted < s->count; s->submitted++) {
            int k = s->submitted;
            HwJob job = {.x = s->mesh[k].x, .y = s->mesh[k].y, .z = s->mesh[k].z, .kind = s->mesh[k].kind, .last = s->mesh[k].last,
                         .pending = &s->pending};
            job.mesh = (HvMesh){(const HvVertex *)(s->mapped + s->mesh[k].vertexAt),
                                (const uint32_t *)(s->mapped + s->mesh[k].indexAt), s->mesh[k].vertices, s->mesh[k].indices};
            if (!hw_submit(&job))
                break;
        }
        if (s->copied && !__atomic_load_n(&s->pending, __ATOMIC_ACQUIRE))
            s->copied = s->submitted = s->count = s->used = 0;
    }
}

static void close_stage(void)
{
    if (recorder.filling < 0)
        return;
    Stage *s = &recorder.stage[recorder.filling];
    if (s->count)
        s->fence = gl.FenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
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
static int record(int x, int y, int z, int kind, int count, int last)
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
    s->count++;
    if (s == &recorder.stage[STAGES])
        s->fence = gl.FenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
    return 1;
}

void recorder_idle(int frame)
{
    double from = seconds();
    close_stage();
    hz.frame = frame;
    native_begin();
    poll_stages();
    hz.spent += seconds() - from;
}

static void begin(int frame, GLuint atlas)
{
    recorder_idle(frame);
    if (atlas_read(atlas))
        memset(recorder.seen, 0, sizeof recorder.seen);
    // Meshes whose textures had not come: again a little later, the last time as they are.
    for (HwJob job; hw_refused(&job);) {
        Seen *s = seen(job.x, job.y, job.z, job.kind == HV_MESH_FLUIDS ? job.kind + job.mesh.indexCount * 4 : job.kind);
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
    for (int i = 0; i <= STAGES; i++) {
        Stage *s = &recorder.stage[i];
        if (s->fence)
            gl.DeleteSync(s->fence);
        s->fence = NULL;
        s->count = s->used = s->submitted = s->copied = s->pending = 0;
    }
    recorder.filling = -1;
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
    // A chunk can have several transparent meshes. They are told apart by their size.
    Seen *s = seen(chunk[0], chunk[1], chunk[2], kind == HV_MESH_FLUIDS ? kind + count * 4 : kind);
    // Edits nearly always change the number of indices, but light does not, and it often comes after the mesh.
    // So a new one is looked at again soon, and any of them now and then. Without a change that costs little.
    static const int again[] = {120, 600, 1800};
    enum { AGAIN = sizeof again / sizeof *again };
    int rest = s ? again[s->taken < AGAIN ? s->taken : AGAIN - 1] : 0;
    if (rest)
        rest += native_bit(chunk[0], chunk[1], chunk[2]) % (rest / 3); // not all at once
    if (!s || (s->count == count && frame - s->frame < rest) || (s->count < 0 && frame < s->frame))
        return;
    double from = seconds();
    if (record(chunk[0], chunk[1], chunk[2], kind, count, s->blank >= TRIES_BLANK)) {
        s->taken = s->count == count ? s->taken + 1 : 0;
        recorder.recorded += !s->taken;
        s->count = count;
        s->frame = frame;
    }
    hz.spent += seconds() - from;
}
