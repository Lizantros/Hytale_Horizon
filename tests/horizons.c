// Headless integration test of Horizons on synthetic chunk meshes laid out like Hytale's: recording
// from vertex buffers, the worker, coarser levels, files, native chunks, drawing and GL state.
#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <sys/stat.h>
#include <unistd.h>
#include "context.h"
// With what these keep to themselves.
#include "../src/horizons/atlas.c"
#include "../src/horizons/compare.c"
#include "../src/horizons/native.h"
#include "../src/horizons/reach.h"
#include "../src/horizons/recorder.c"
#include "../src/horizons/shade.c"

enum { W = 161, H = 97, TILES = 40, MESHES = 5 };
static PFNGLGETERRORPROC error;
static PFNGLBINDTEXTUREPROC bindTexture;
static PFNGLTEXSUBIMAGE2DPROC texSubImage;
static PFNGLGETTEXIMAGEPROC getTexImage;
static PFNGLDELETEVERTEXARRAYSPROC deleteArrays;
static PFNGLGETQUERYOBJECTUIVPROC getQuery;
static PFNGLVERTEXATTRIBIPOINTERPROC attribute;
static GLuint blockTextures, depth, fixture, array[MESHES], vertices[MESHES], elements[MESHES];
static int indexCount[MESHES], frame = 1;
static float scene[208], pixels[H][W][4];

// These work with OpenGL 4.1 alone.
static void clear(GLuint texture, int w, int h, GLenum format, GLenum type, const void *value)
{
    static unsigned char all[640 * 360 * 4];
    GLint before;
    assert(w * h * 4 <= (int)sizeof all);
    for (int i = 0; i < w * h; i++)
        memcpy(all + i * 4, value, 4);
    gl.GetIntegerv(GL_TEXTURE_BINDING_2D, &before);
    bindTexture(GL_TEXTURE_2D, texture);
    texSubImage(GL_TEXTURE_2D, 0, 0, 0, w, h, format, type, all);
    bindTexture(GL_TEXTURE_2D, (GLuint)before);
}
static void readTexture(GLuint texture, GLenum type, void *to)
{
    GLint before;
    gl.GetIntegerv(GL_TEXTURE_BINDING_2D, &before);
    bindTexture(GL_TEXTURE_2D, texture);
    getTexImage(GL_TEXTURE_2D, 0, GL_RGBA, type, to);
    bindTexture(GL_TEXTURE_2D, (GLuint)before);
}

static int problems;
static void report(const char *format, ...)
{
    va_list args;
    problems += !strncmp(format, PROBLEM, sizeof PROBLEM - 1);
    va_start(args, format);
    vfprintf(stderr, format, args);
    fputc('\n', stderr);
    va_end(args);
}

static const char *missing = ""; // a file that is not there
static char *load(const char *name, size_t *size)
{
    (void)size;
    if (!strcmp(name, missing))
        return NULL;
    if (!strcmp(name, "fixture.vert"))
        return strdup("#version 410 core\nin ivec4 vertPositionAndDoubleSidedAndBlockId;in uvec4 vertTexCoords;"
                      "in uvec4 vertDataPacked;void main(){gl_Position=vec4(vertPositionAndDoubleSidedAndBlockId)"
                      "+vec4(vertTexCoords+vertDataPacked);}");
    FILE *f = fopen(name, "rb");
    assert(f);
    char *source = calloc(1, 1 << 16);
    assert(fread(source, 1, (1 << 16) - 1, f) > 0);
    fclose(f);
    return source;
}

static uint32_t groundEffect; // 18 and more: a fluid
static uint32_t groundLight;  // of lamps

// A chunk whose ground is `rows` rows of blocks deep, at height y.
static void ground(int mesh, int y, int rows)
{
    int count = rows * 32;
    HvVertex *v = calloc((size_t)count * 4, sizeof *v);
    uint32_t *index = calloc((size_t)count * 6, 4);
    for (int i = 0; i < count; i++) {
        static const int corner[4][2] = {{0, 0}, {0, 1}, {1, 1}, {1, 0}}, order[6] = {0, 1, 2, 0, 2, 3};
        for (int k = 0; k < 4; k++)
            v[i * 4 + k] = (HvVertex){.position = {(int16_t)((i % 32 + corner[k][0]) * 512), (int16_t)(y * 512),
                                                   (int16_t)((i / 32 % 32 + corner[k][1]) * 512)},
                                      .uv = {(uint16_t)(corner[k][0] * 32), (uint16_t)(corner[k][1] * 32)},
                                      .normal = 0x80ff80, .tint = 0x0000ff /* red */ | groundEffect << 24, .light = 0xff000000u | groundLight};
        for (int k = 0; k < 6; k++)
            index[i * 6 + k] = (uint32_t)(i * 4 + order[k]);
    }
    if (array[mesh]) {
        deleteArrays(1, &array[mesh]);
        gl.DeleteBuffers(1, &vertices[mesh]);
        gl.DeleteBuffers(1, &elements[mesh]);
    }
    gl.CreateVertexArrays(1, &array[mesh]);
    gl.CreateBuffers(1, &vertices[mesh]);
    gl.CreateBuffers(1, &elements[mesh]);
    gl.NamedBufferStorage(vertices[mesh], count * 4 * (int)sizeof *v, v, 0);
    gl.NamedBufferStorage(elements[mesh], count * 6 * 4, index, 0);
    gl.BindVertexArray(array[mesh]);
    gl.BindBuffer(GL_ARRAY_BUFFER, vertices[mesh]);
    gl.BindBuffer(GL_ELEMENT_ARRAY_BUFFER, elements[mesh]);
    static const char *names[3] = {"vertPositionAndDoubleSidedAndBlockId", "vertTexCoords", "vertDataPacked"};
    static const GLenum types[3] = {GL_SHORT, GL_UNSIGNED_SHORT, GL_UNSIGNED_INT};
    for (int i = 0; i < 3; i++) {
        GLint at = gl.GetAttribLocation(fixture, names[i]);
        gl.EnableVertexArrayAttrib(array[mesh], (GLuint)at);
        attribute((GLuint)at, 4, types[i], sizeof *v, (void *)(size_t)(i * 8));
    }
    indexCount[mesh] = count * 6;
    free(v);
    free(index);
}

// The game draws its terrain this far, in three neighbouring directions.
static void ends_at(float distance)
{
    for (int i = 0; i < 3; i++) {
        float way = ((float)i + 0.5f) / HZ_SECTORS * 6.28318531f;
        native_add((int[3]){0, 0, 0}, HV_MESH_BLOCKS, (float[3]){distance * cosf(way) - 16, 0, distance * sinf(way) - 16});
    }
}

// A chunk of steps along x and z, different for each `kind`.
static void hills(int kind)
{
    ground(3, 0, 32);
    HvVertex *v = calloc(1024 * 4, sizeof *v);
    gl.BindBuffer(GL_ARRAY_BUFFER, vertices[3]);
    ((PFNGLGETBUFFERSUBDATAPROC)proc("glGetBufferSubData"))(GL_ARRAY_BUFFER, 0, 1024 * 4 * (int)sizeof *v, v);
    for (int i = 0; i < 1024; i++)
        for (int k = 0; k < 4; k++)
            v[i * 4 + k].position[1] = (int16_t)((4 + (i % 32 * kind + i / 32 * (kind + 2)) % 23) * 512);
    GLuint fresh;
    gl.CreateBuffers(1, &fresh);
    gl.NamedBufferStorage(fresh, 1024 * 4 * (int)sizeof *v, v, 0);
    gl.BindVertexArray(array[3]);
    gl.BindBuffer(GL_ARRAY_BUFFER, fresh);
    static const GLenum types[3] = {GL_SHORT, GL_UNSIGNED_SHORT, GL_UNSIGNED_INT};
    static const char *names[3] = {"vertPositionAndDoubleSidedAndBlockId", "vertTexCoords", "vertDataPacked"};
    for (int i = 0; i < 3; i++)
        attribute((GLuint)gl.GetAttribLocation(fixture, names[i]), 4, types[i], sizeof *v, (void *)(size_t)(i * 8));
    gl.DeleteBuffers(1, &vertices[3]);
    vertices[3] = fresh;
    free(v);
}

// The draw of one chunk by the game, without the first `skip` indices.
static int chunkKind = HV_MESH_BLOCKS;

static void chunk(int mesh, int x, int y, int z, int skip)
{
    float model[16] = {[0] = 1, [5] = 1, [10] = 1, [15] = 1};
    model[12] = (float)x * 32 - scene[132];
    model[13] = (float)y * 32 - scene[133];
    model[14] = (float)z * 32 - scene[134];
    gl.UseProgram(fixture);
    gl.BindVertexArray(array[mesh]);
    hz_mesh(frame, chunkKind, scene, model, blockTextures, indexCount[mesh] - skip, (size_t)skip * 4);
}

static int sight = 4096;

// The heights with liquid in chunk (0, 1, 5), after a few pictures with these meshes of it, -1 none.
static uint32_t liquids_at(int first, int second, int pictures)
{
    for (int i = 0; i < pictures; i++) {
        chunk(0, 0, 1, 5, 0);
        chunkKind = HV_MESH_FLUIDS;
        if (first >= 0)
            chunk(first, 0, 1, 5, 0);
        if (second >= 0)
            chunk(second, 0, 1, 5, 0);
        chunkKind = HV_MESH_BLOCKS;
        gl.UseProgram(0);
        hz_render(frame++, scene, 2, 96, 4096);
        usleep(1000);
    }
    for (int i = 0; i < 5; i++)
        gl.UseProgram(0), hz_render(frame++, scene, 2, 96, 4096), usleep(5000);
    assert(hw_flush(60));
    uint32_t heights = 0;
    hw_lock();
    const HwNode *n = hw_find(0, 0, 1, 5);
    for (int i = 0; n && i < n->data.total; i++)
        if (hv_kind(&n->data.surfels[i]) == HV_WATER)
            heights |= 1u << hv_y(&n->data.surfels[i]);
    hw_unlock();
    return heights;
}

static GLuint render(void)
{
    gl.UseProgram(0);
    return hz_render(frame++, scene, 2, 96, sight);
}

// The same picture whether parts behind others are left out or not. Returns how many commands were.
static int hidden(void)
{
    static float with[H][W][4];
    static GLuint command[MAX_COMMANDS][5];
    int off = 0, others = 0;
    hz.hidden = 1;
    render();
    readTexture(hz.color, GL_FLOAT, with);
    if (!hz.plain)
        ((PFNGLGETNAMEDBUFFERSUBDATAPROC)proc("glGetNamedBufferSubData"))(hz.buffer[COMMANDS], 0, view.commands * (int)sizeof *command, command);
    for (int i = view.near; !hz.plain && i < view.commands; i++)
        off += !command[i][1];
    hz.hidden = -1;
    render();
    readTexture(hz.color, GL_FLOAT, pixels);
    hz.hidden = 0;
    for (int i = 0; i < H; i++)
        for (int j = 0; j < W; j++)
            others += memcmp(with[i][j], pixels[i][j], sizeof with[i][j]) != 0;
    printf("%d of %d distant parts left out, %d pixels differ, error %x\n", off, view.commands - view.near, others, error());
    assert(!others || hz.plain); // without the parts left out there is nothing to compare
    return off;
}

// Lets the worker read what the camera needs and the GPU receive it.
static void settle(void)
{
    for (int i = 0; i < 3; i++) {
        render();
        usleep(300000); // the worker looks at the camera four times a second
        assert(hw_flush(60));
    }
    for (int i = 0; i < 20; i++)
        assert(render());
    hidden();
}

// Without the pixels where the game has its own terrain, which this one only fades into.
#define OWN(pixel) ((pixel)[3] > 0 && !((unsigned)(pixel)[1] & 1u << 22))

static int melting(void) // nodes that share their pixels with another level of detail
{
    int count = 0;
    for (int i = 0; i < view.nodes; i++)
        count += view.node[i][3] >> 6 != 0;
    return count;
}

static int count_pixels(void)
{
    readTexture(hz.color, GL_FLOAT, pixels);
    int hits = 0;
    for (int i = 0; i < H; i++)
        for (int j = 0; j < W; j++)
            hits += OWN(pixels[i][j]);
    return hits;
}

// How much fog lies over places 8 blocks apart in a direction, with the lines that the game's shaders get
// and the way the game works it out. That of the game itself ends after 144 blocks.
static const float *fog_along(float angle, float x, float z)
{
    static GLuint program, target, picture, array_;
    static float result[W][4];
    if (!program) {
        char *added = load("horizons/game.glsl", NULL);
        const char *source[] = {"#version 410 core\n#define USE_FOG 1\n#define HORIZON_FOG\n"
                                "const vec4 FogParams = vec4(-256.0, 144.0, 0.0, 0.0), FogMoodParamsA = vec4(0.0);\n"
                                "uniform vec4 place;\n#define CameraPosition vec3(place.x, 0.0, place.y)\n",
                                added,
                                "\nout vec4 result;\nvoid main() {\n"
                                "vec3 ray = vec3(place.z, 0.0, place.w) * floor(gl_FragCoord.x) * 8.0;\nvec4 fog = horizonFog(ray);\n"
                                "float f = clamp((fog.y - length(ray)) / (fog.y - fog.x), 0.0, 1.0);\n"
                                "result = vec4(clamp(1.02 * exp(-16.0 * f * f), 0.0, 1.0)); }\n"};
        PFNGLSHADERSOURCEPROC shaderSource = (void *)proc("glShaderSource"); // not of gl41.c, which is for the shaders of the mod
        PFNGLATTACHSHADERPROC attach = (void *)proc("glAttachShader");
        GLuint shader = gl.CreateShader(GL_FRAGMENT_SHADER), corners = gl.CreateShader(GL_VERTEX_SHADER);
        const char *whole = "#version 410 core\nvoid main() { gl_Position = vec4(gl_VertexID == 1 ? 3 : -1, gl_VertexID == 2 ? 3 : -1, 0, 1); }\n";
        shaderSource(shader, 3, source, NULL);
        shaderSource(corners, 1, &whole, NULL);
        gl.CompileShader(shader);
        gl.CompileShader(corners);
        program = gl.CreateProgram();
        attach(program, shader);
        attach(program, corners);
        ((PFNGLLINKPROGRAMPROC)proc("glLinkProgram"))(program);
        GLint ok = 0;
        gl.GetProgramiv(program, GL_LINK_STATUS, &ok);
        assert(ok);
        free(added);
        gl.CreateTextures(GL_TEXTURE_2D, 1, &picture);
        gl.TextureStorage2D(picture, 1, GL_RGBA32F, W, 1);
        gl.CreateFramebuffers(1, &target);
        gl.NamedFramebufferTexture(target, GL_COLOR_ATTACHMENT0, picture, 0);
        gl.CreateVertexArrays(1, &array_);
    }
    HzFog fog = hz_fog();
    State state;
    gpu_save(&state);
    GLint unit;
    gl.GetIntegerv(GL_ACTIVE_TEXTURE, &unit);
    void (*use)(GLenum) = (void *)proc("glActiveTexture");
    use(GL_TEXTURE0 + 41);
    bindTexture(GL_TEXTURE_BUFFER, fog.texture);
    use((GLenum)unit);
    ((PFNGLUSEPROGRAMPROC)proc("glUseProgram"))(program);
    ((PFNGLUNIFORM1IPROC)proc("glUniform1i"))(gl.GetUniformLocation(program, "uHookHorizonFog"), 41);
    ((PFNGLUNIFORM2FPROC)proc("glUniform2f"))(gl.GetUniformLocation(program, "uHookHorizonFogAt"), fog.end, (float)fog.side);
    ((PFNGLUNIFORM4FPROC)proc("glUniform4f"))(gl.GetUniformLocation(program, "place"), x, z, cosf(angle), sinf(angle));
    gl.BindFramebuffer(GL_DRAW_FRAMEBUFFER, target);
    gl.BindVertexArray(array_);
    gl.Disable(GL_CULL_FACE);
    gl.Disablei(GL_SCISSOR_TEST, 0);
    gl.Disablei(GL_BLEND, 0);
    gl.ColorMaski(0, 1, 1, 1, 1);
    ((PFNGLDRAWARRAYSPROC)proc("glDrawArrays"))(GL_TRIANGLES, 0, 3);
    gpu_restore(&state);
    readTexture(picture, GL_FLOAT, result);
    static float amount[W];
    for (int i = 0; i < W; i++)
        amount[i] = result[i][0];
    return amount;
}

int main(int argc, char **argv)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    assert(argc == 2);
    if (!context())
        return 77;
    error = (void *)proc("glGetError");
    bindTexture = (void *)proc("glBindTexture");
    texSubImage = (void *)proc("glTexSubImage2D");
    getTexImage = (void *)proc("glGetTexImage");
    deleteArrays = (void *)proc("glDeleteVertexArrays");
    getQuery = (void *)proc("glGetQueryObjectuiv");
    attribute = (void *)proc("glVertexAttribIPointer");
    hz_setup(proc, load, report, argv[1]);
    assert(hz.available == 1);
    hz.eager = 1;
    HpPlace here = {.known = 1, .ready = 1, .visit = 1, .name = "solo-one"};
    hz_place(&here);
    hz_select(2);

    fixture = gl.CreateProgram();
    GLuint vertex = gpu_shader(GL_VERTEX_SHADER, "fixture.vert");
    assert(vertex);
    gl.AttachShader(fixture, vertex);
    gl.LinkProgram(fixture);
    static unsigned char white[32 * 32 * 4];
    memset(white, 255, sizeof white);
    gl.CreateTextures(GL_TEXTURE_2D_ARRAY, 1, &blockTextures);
    bindTexture(GL_TEXTURE_2D_ARRAY, blockTextures);
    ((PFNGLTEXIMAGE3DPROC)proc("glTexImage3D"))(GL_TEXTURE_2D_ARRAY, 0, GL_RGBA8, 32, 32, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, white);
    ((PFNGLTEXPARAMETERIPROC)proc("glTexParameteri"))(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAX_LEVEL, 0);
    ground(0, 8, 32);
    ground(1, 4, 16); // the same chunk after an edit
    ground(2, 8, 31);

    // High above the ground, looking down at 45 degrees along -z.
    const float c = 0.70710678f;
    scene[132] = 16;
    scene[133] = 40 + 260;
    scene[134] = 16;
    scene[64] = 1;
    scene[69] = c;
    scene[73] = -c; // up = (0, c, -c), forward = (0, -c, -c)
    scene[70] = c * 0.9999f;
    scene[74] = c * 0.9999f;
    scene[71] = -c;
    scene[75] = -c;
    scene[78] = -0.2f;
    scene[137] = -c;
    scene[138] = -c;
    gl.CreateTextures(GL_TEXTURE_2D, 1, &depth);
    gl.TextureStorage2D(depth, 1, GL_R32F, W, H);
    gl.BindTextureUnit(2, depth);
    float one = 1, zero = 0;
    clear(depth, W, H, GL_RED, GL_FLOAT, &one);
    gl.Viewport(0, 0, W, H);

    // Many chunks in one frame: each mesh is recorded once, also when it comes without its start.
    for (int i = 0; i < 1500; i++) {
        for (int z = -TILES / 2; z < TILES / 2; z++)
            for (int x = -TILES / 2; x < TILES / 2; x++)
                chunk(0, x, 1, z, x & 1 && i > 200 ? 600 : 0);
        render();
        if (recorder.recorded >= TILES * TILES)
            i = i < 1480 ? 1480 : i;
        usleep(4000); // the worker needs its time on a busy computer, and after 1,800 pictures all come again
    }
    printf("%d meshes recorded for %d chunks, error %x\n", recorder.recorded, TILES * TILES, error());
    assert(recorder.recorded == TILES * TILES && !error());
    assert(hw_flush(60));

    // Everything shown by the game is left to it, what it leaves out in a frame is drawn.
    settle();
    int all = count_pixels();
    printf("%d of %d pixels drawn, error %x\n", all, W * H, error());
    assert(all > W * H / 4);
    for (int i = 0; i < H; i++)
        for (int j = 0; j < W; j++)
            if (pixels[i][j][3] > 0) {
                unsigned color = (unsigned)pixels[i][j][0], info = (unsigned)pixels[i][j][1];
                assert(color == 255 && (info >> 17 & 15) == 15 && !(info & 0x210000)); // red, open sky, a plain face
            }
    // What the game covers hides the parts behind it.
    int open = hidden();
    float covered = 0.5f;
    if (!hz.plain) // OpenGL 4.1 has no such function, and leaves nothing out
        ((PFNGLCLEARTEXSUBIMAGEPROC)proc("glClearTexSubImage"))(depth, 0, 0, H / 4, 0, W, H - H / 4, 1, GL_RED, GL_FLOAT, &covered);
    int behind = hidden();
    assert(hz.plain || (behind > open && behind < view.commands - view.near));
    clear(depth, W, H, GL_RED, GL_FLOAT, &one);
    for (int z = -TILES / 2; z < TILES / 2; z++)
        for (int x = -TILES / 2; x < TILES / 2; x++)
            chunk(0, x, 1, z, 0);
    render();
    int shown = count_pixels();
    printf("%d pixels alone, %d with every chunk drawn by the game\n", all, shown);
    assert(shown == 0);
    // Many pictures a second share a choice of nodes, but what the game stops drawing is there at once.
    hz.eager = 0;
    render();
    int chosen = hz.health.chosen, quick = 0;
    assert(count_pixels() == all);
    for (double from = seconds(); seconds() - from < 0.5; quick++)
        render();
    chosen = hz.health.chosen - chosen;
    printf("nodes chosen %d times for %d pictures\n", chosen, quick);
    assert(chosen >= 2 && chosen <= 18 && count_pixels() == all);
    for (int i = 0; i < 4; i++) {
        for (int z = -TILES / 2; z < TILES / 2; z++)
            for (int x = -TILES / 2; x < TILES / 2; x++)
                chunk(0, x, 1, z, 0);
        render();
        assert(count_pixels() == 0);
        render();
        assert(count_pixels() == all);
    }
    hz.eager = 1;
    // Seen from high up the game draws a small disc. Every pixel outside of it is still covered.
    int inside = 0;
    for (int z = -TILES / 2; z < TILES / 2; z++)
        for (int x = -TILES / 2; x < TILES / 2; x++)
            if (abs(x) < 6 && z < -4 && z > -14)
                chunk(0, x, 1, z, 0), inside++;
    render();
    static float full[H][W][4];
    count_pixels();
    memcpy(full, pixels, sizeof full);
    render();
    assert(count_pixels() == all);
    int gaps = 0, native = 0;
    for (int i = 0; i < H; i++)
        for (int j = 0; j < W; j++) {
            if (!(pixels[i][j][3] > 0))
                continue;
            float d = pixels[i][j][3], nx = ((float)j + 0.5f) / W * 2 - 1, ny = ((float)i + 0.5f) / H * 2 - 1;
            float x = (scene[132] + d * nx) / 32, z = (scene[134] + d * (-c - ny * c)) / 32;
            int border = fabsf(x - roundf(x)) < 0.1f || fabsf(z - roundf(z)) < 0.1f;
            int game = fabsf(floorf(x)) < 6 && floorf(z) < -4 && floorf(z) > -14;
            native += !border && game && !OWN(full[i][j]);
            gaps += !border && !game && !OWN(full[i][j]);
        }
    printf("from above: %d chunks by the game cover %d pixels, %d gaps around them\n", inside, native, gaps);
    assert(native > 100 && gaps == 0);

    // Levels of detail melt into each other: for a while both are drawn, and between them they leave no
    // hole. Without it one takes the place of the other at once.
    for (int smooth = 0; smooth < 2; smooth++) {
        hz_looks(&(HzLooks){.detail = 50, .smooth = smooth});
        for (int i = 0; i < 40; i++)
            render(), usleep(20000);
        assert(count_pixels() == all && !melting());
        int coarse = view.nodes, mixed = 0;
        hz_looks(&(HzLooks){.detail = 200, .smooth = smooth});
        for (int i = 0; i < 40; i++) {
            render(), usleep(20000);
            mixed += melting() > 0;
            assert(count_pixels() == all);
        }
        printf("%d nodes become %d, %d pictures with parts of both\n", coarse, view.nodes, mixed);
        assert(view.nodes > coarse && !melting() && (mixed > 1) == smooth);
    }
    hz_looks(&(HzLooks){.detail = 100});
    render();

    // What it costs the graphics card is known, without waiting for it.
    for (int i = 0; i < 500 && hz_cost() < 0; i++)
        render(), usleep(1000);
    printf("%.2f ms of the graphics card for each picture\n", hz_cost());
    GLint bits = 0;
    gl.GetQueryiv(GL_TIMESTAMP, GL_QUERY_COUNTER_BITS, &bits);
    assert(!bits == (hz_cost() < 0) && !error());

    // The game's state survives.
    gl.Enable(GL_CULL_FACE);
    gl.Enablei(GL_SCISSOR_TEST, 0);
    gl.Enablei(GL_BLEND, 0);
    gl.DepthMask(GL_FALSE);
    gl.ColorMaski(0, 1, 0, 1, 0);
    assert(render() && !error());
    GLboolean mask[4], writes;
    gl.GetBooleani_v(GL_COLOR_WRITEMASK, 0, mask);
    gl.GetBooleanv(GL_DEPTH_WRITEMASK, &writes);
    assert(mask[0] && !mask[1] && mask[2] && !mask[3] && !writes && !gl.IsEnabled(GL_DEPTH_TEST));
    assert(gl.IsEnabled(GL_CULL_FACE) && gl.IsEnabledi(GL_SCISSOR_TEST, 0) && gl.IsEnabledi(GL_BLEND, 0));

    // Nothing in front of the scene, and the graphics card does not even look at the terrain. A single
    // open pixel is enough to have it back.
    clear(depth, W, H, GL_RED, GL_FLOAT, &zero);
    GLuint drawn, primitives = 1;
    gl.GenQueries(1, &drawn);
    gl.BeginQuery(GL_PRIMITIVES_GENERATED, drawn);
    assert(render());
    gl.EndQuery(GL_PRIMITIVES_GENERATED);
    getQuery(drawn, GL_QUERY_RESULT, &primitives);
    printf("%u triangles behind a wall, error %x\n", primitives, error());
    assert(count_pixels() == 0);
#ifndef __APPLE__ // whose software renderer goes through them all the same, for the same picture
    assert(primitives <= 1); // that of the cover
#endif
    static float hole[H][W];
    hole[H / 4][W / 2] = 1;
    bindTexture(GL_TEXTURE_2D, depth);
    texSubImage(GL_TEXTURE_2D, 0, 0, 0, W, H, GL_RED, GL_FLOAT, hole);
    bindTexture(GL_TEXTURE_2D, 0);
    assert(render() && count_pixels() == 1 && !error());
    clear(depth, W, H, GL_RED, GL_FLOAT, &one);

    // It is found whichever pictures choose the nodes: here every fourth, from four different ones on.
    frame += 4 - frame % 4;
    for (int first = 0; first < 4; first++) {
        frame += 4 + 1;
        reach_reset();
        for (int i = 0; i < 4; i++, frame += 3)
            render();
        assert(reach_known() == TILES * TILES);
    }
    // Known land lies open up to its end, about 640 blocks away, and what is beyond stays in the fog.
    for (double from = seconds(); seconds() - from < 2.5;)
        render();
    assert(reach_known() == TILES * TILES);
    for (int rate = 30; rate <= 240; rate += 30) { // as fast with many frames as with few
        double eased = 0, now = 0;
        for (int open = 0; open < 255; open += reach_step(&eased, now)) now += 1.0 / rate;
        assert(now > 1.45 && now < 1.55);
    }
    double eased = 0;
    assert(reach_step(&eased, 9) == 42 && eased == 9 && reach_step(&eased, 9) == 0); // after a pause no jump, not even later
    for (int way = 0; way < 64; way++) {
        const float *fog = fog_along((float)way / 64 * 6.28318531f, 16, 16);
        for (int x = 0; x < W; x++) {
            float ax = fabsf(cosf((float)way / 64 * 6.28318531f)) * (float)x * 8, az = fabsf(sinf((float)way / 64 * 6.28318531f)) * (float)x * 8;
            assert(fmaxf(ax, az) > 550 || fog[x] < 0.2f);
            assert(fmaxf(ax, az) < 680 || fog[x] > 0.98f);
        }
    }
    // Close to the end of the land, the fog begins there and hides nothing beside it.
    int clear_ = 0;
    for (int way = 0; way < 64; way++) {
        float angle = (float)way / 64 * 6.28318531f;
        const float *fog = fog_along(angle, 500, 16);
        for (int x = 0; x < W; x++) {
            float at = 500 + cosf(angle) * (float)x * 8, down = 16 + sinf(angle) * (float)x * 8;
            int inside = at > -550 && at < 550 && fabsf(down) < 550;
            assert(!inside || fog[x] < 0.2f);
            clear_ += inside && x * 8 > 200;
        }
    }
    printf("fog: %d places of known land beyond the game's are clear\n", clear_);
    assert(clear_ > 2000 && !error());

    // Files: another slot is empty, this one comes back, also after a long journey.
    here.ready = 0;
    hz_place(&here);
    chunk(0, 0, 1, 0, 0);
    assert(!render()); // between two worlds
    here = (HpPlace){.known = 1, .ready = 1, .visit = 2, .name = "solo-two"};
    hz_place(&here);
    settle();
    assert(count_pixels() == 0);
    here = (HpPlace){.known = 1, .ready = 1, .visit = 3, .name = "solo-one"};
    hz_place(&here);
    settle();
    int back = count_pixels();
    printf("%d pixels after loading\n", back);
    assert(back == all);
    scene[132] += 40000;
    settle();
    assert(count_pixels() == 0);
    scene[132] -= 40000;
    settle();
    assert(count_pixels() == all);

    // From a mountain 5,000 blocks away, with the longest distance alone.
    scene[133] += 2300;
    scene[134] += 5000;
    settle();
    assert(count_pixels() == 0);
    sight = 8192;
    settle();
    printf("%d pixels from 5,000 blocks away\n", count_pixels());
    assert(count_pixels() > 10);
    sight = 4096;
    scene[133] -= 2300;
    scene[134] -= 5000;
    settle();
    assert(count_pixels() == all);

    // Water comes last in a frame. However much new ground there is, it gets its turn.
    here = (HpPlace){.known = 1, .ready = 1, .visit = 4, .name = "solo-river"};
    hz_place(&here);
    groundEffect = 18;
    ground(3, 12, 32);
    groundEffect = 0;
    for (int i = 0; i < 300 && !atlas.ready; i++)
        chunk(0, 0, 1, 0, 0), render(), usleep(1000);
    for (int i = 0; i < 100; i++)
        render(), usleep(1000);
    for (int x = 0; x < 100; x++)
        chunk(0, x, 1, 5, 0);
    int ashore = recorder.recorded;
    // It is recorded once a whole picture has told which meshes of it there are.
    chunkKind = HV_MESH_FLUIDS;
    chunk(3, 0, 1, 5, 0);
    assert(recorder.recorded == ashore);
    render();
    chunkKind = HV_MESH_BLOCKS;
    for (int x = 100; x < 200; x++)
        chunk(0, x, 1, 5, 0);
    ashore = recorder.recorded;
    chunkKind = HV_MESH_FLUIDS;
    chunk(3, 0, 1, 5, 0);
    chunkKind = HV_MESH_BLOCKS;
    assert(recorder.recorded == ashore + 1);
    // So do models, with the leaves of trees, which come between the two.
    for (int i = 0; i < 20; i++)
        render(), usleep(1000);
    for (int x = 0; x < 100; x++)
        chunk(0, x, 2, 5, 0);
    ashore = recorder.recorded;
    chunkKind = HV_MESH_MODELS;
    chunk(0, 0, 2, 5, 0);
    chunkKind = HV_MESH_BLOCKS;
    assert(recorder.recorded == ashore + 1);
    render();
    assert(hw_flush(60));
    // Water and lava of the same chunk are meshes of their own, and none pushes the other out.
    groundEffect = 21;
    ground(4, 20, 31);
    groundEffect = 0;
    uint32_t water = liquids_at(3, -1, 4), both = liquids_at(3, 4, 4), swapped = liquids_at(4, 3, 4);
    liquids_at(4, -1, 4); // one that is not drawn may be at the edge of the view: it goes after a second
    usleep(1100000);
    uint32_t lava = liquids_at(4, -1, 4);
    printf("liquids: water %x, with lava %x, the other way around %x, lava alone %x\n", water, both, swapped, lava);
    assert(water && lava && !(water & lava) && both == (water | lava) && swapped == both);
    // The last one goes: nothing is drawn any more, which shows close by alone.
    assert(liquids_at(-1, -1, 80) == lava);
    float camera[2] = {scene[133], scene[134]};
    scene[133] = 48 + 70, scene[134] = 176 + 70;
    uint32_t none = liquids_at(-1, -1, 80);
    printf("liquids: %x once removed\n", none);
    assert(!none);
    scene[133] = camera[0], scene[134] = camera[1];
    here = (HpPlace){.known = 1, .ready = 1, .visit = 5, .name = "solo-one"};
    hz_place(&here);
    settle();

    // An edit replaces the ground: half of the chunk is gone, the rest lies lower.
    // The textures are read again for every world, before anything is recorded there: the game
    // uses the same texture for all.
    assert(!atlas.ready);
    int before = recorder.recorded;
    for (int i = 0; i < 300 && !atlas.ready; i++) {
        chunk(0, 0, 1, 0, 0);
        assert(recorder.recorded == before || atlas.ready);
        render();
        usleep(1000);
    }
    assert(atlas.ready);
    render();
    before = recorder.recorded;

    // Behind a portal: a texture of another size may have the same name.
    PFNGLDELETETEXTURESPROC deleteTextures = (void *)proc("glDeleteTextures");
    GLuint old = blockTextures;
    deleteTextures(1, &blockTextures);
    gl.CreateTextures(GL_TEXTURE_2D_ARRAY, 1, &blockTextures);
    static unsigned char taller[32 * 64 * 2 * 4];
    memset(taller, 255, sizeof taller);
    bindTexture(GL_TEXTURE_2D_ARRAY, blockTextures);
    ((PFNGLTEXIMAGE3DPROC)proc("glTexImage3D"))(GL_TEXTURE_2D_ARRAY, 0, GL_RGBA8, 32, 64, 2, 0, GL_RGBA, GL_UNSIGNED_BYTE, taller);
    ((PFNGLTEXPARAMETERIPROC)proc("glTexParameteri"))(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAX_LEVEL, 0);
    printf("texture %u made anew as %u\n", old, blockTextures);
    atlas.texture = blockTextures; // as if it always got the same name
    atlas.next = 0;
    for (int i = 0; i < 300 && (atlas.height != 64 || !atlas.ready); i++) {
        chunk(0, 0, 1, 0, 0);
        render();
        usleep(1000);
    }
    assert(atlas.height == 64 && atlas.pages == 2 && atlas.ready && !error());
    // A frame can begin with a mesh that does not name the texture: what is known of it stays.
    assert(!atlas_read(0) && atlas.texture == blockTextures && atlas.ready && !error());
    // Where the game's terrain ends is followed as fast with few frames as with many.
    float ends[2], expected[2];
    for (int few = 0; few < 2; few++) {
        native_reset();
        ends_at(300);
        native_update_edge(200);
        const double begun = seconds();
        while (seconds() - begun < 1) {
            usleep(few ? 100000 : 5000);
            ends_at(120);
            native_update_edge(200);
        }
        ends[few] = native_edge()[1];
        expected[few] = 120 + 180 * expf(-0.6f * (float)(seconds() - begun)); // a slow machine sleeps longer than told
    }
    printf("the end of the terrain from 300 to 120 blocks: at %.0f after a second, at %.0f with few frames\n", ends[0], ends[1]);
    assert(fabsf(ends[0] - expected[0]) < 10 && fabsf(ends[1] - expected[1]) < 10);
    native_reset();
    render();
    before = recorder.recorded;

    // What players build can take far more than the land of the game.
    ground(3, 8, 1300);
    for (int i = 0; i < 100 && recorder.recorded == before; i++) {
        chunk(3, 5, 9, 5, 0);
        render();
        usleep(1000);
    }
    assert(recorder.recorded == before + 1 && recorder.large == 1 && !error());
    for (int i = 0; i < 100 && (recorder.stage[STAGES].fence || recorder.stage[STAGES].copied); i++)
        render(), usleep(2000);
    assert(hw_flush(60));
    hw_lock();
    int huge = 0;
    for (HwNode *n = hw_nodes(0); n; n = n->next)
        if (n->x == 5 && n->y == 9 && n->z == 5)
            huge = n->data.total;
    hw_unlock();
    printf("mesh of %d MB: %d surfels\n", recorder.largest >> 20, huge);
    assert(huge >= 1024);
    before = recorder.recorded;

    for (int i = 0; i < 3; i++) {
        chunk(1, 0, 1, -9, 0);
        render();
    }
    assert(recorder.recorded == before + 1);
    settle();

    // The light of a lamp comes into a mesh that has been seen already, and changes nothing else of it.
    groundLight = 0x0080ff;
    ground(1, 4, 16);
    groundLight = 0;
    int bright = 0, waited = 0;
    for (; waited < 400 && !bright; waited++) {
        chunk(1, 0, 1, -9, 0);
        render();
        usleep(2000);
        hw_lock();
        const HwNode *seen = hw_find(0, 0, 1, -9);
        for (int i = 0; i < seen->data.total; i++)
            bright += hv_lit(&seen->data.surfels[i]);
        hw_unlock();
    }
    printf("a new light is seen after %d pictures\n", waited);
    assert(bright == 512 && waited < 200 && recorder.recorded == before + 1);
    ground(1, 4, 16);
    hw_lock();
    HwNode *edited = NULL;
    for (HwNode *n = hw_nodes(0); n; n = n->next)
        if (n->x == 0 && n->y == 1 && n->z == -9)
            edited = n;
    int real = 0, elsewhere = 0; // the other half may be filled with a guess by now
    for (int i = 0; edited && i < edited->data.total; i++)
        if (!hv_guessed(&edited->data.surfels[i])) {
            real++;
            elsewhere += hv_y(&edited->data.surfels[i]) != 3;
        }
    printf("edited chunk: %d surfels, %d not at height 3\n", real, elsewhere);
    assert(real == 16 * 32 && !elsewhere);
    hw_unlock();

    // The Ctrl+F9 view: the frame on the left, the cache alone on the right although nearer
    // terrain hides it in the scene, the map below, and the game's state as it was.
    enum { CW = 640, CH = 360 };
    static unsigned char view_[CH][CW][4];
    GLuint window, windowTexture;
    GLint bound = 0, after = 0, port[4];
    gl.CreateFramebuffers(1, &window);
    gl.CreateTextures(GL_TEXTURE_2D, 1, &windowTexture);
    gl.TextureStorage2D(windowTexture, 1, GL_RGBA8, CW, CH);
    gl.NamedFramebufferTexture(window, GL_COLOR_ATTACHMENT0, windowTexture, 0);
    const unsigned blue = 0xffff0000;
    clear(windowTexture, CW, CH, GL_RGBA, GL_UNSIGNED_BYTE, &blue);
    gl.GetIntegeri_v(GL_TEXTURE_BINDING_2D, 1, &bound);
    clear(depth, W, H, GL_RED, GL_FLOAT, &zero);
    // Without its shader only this view is missing, and not all distant terrain.
    missing = "horizons/compare.frag";
    assert(!problems && !hz_compare(window, frame - 1, scene, CW, CH, 96, 4096) && !hz_compare(window, frame - 1, scene, CW, CH, 96, 4096));
    assert(problems == 1 && hz.available == 1 && render());
    missing = "";
    compare.failed = 0;
    for (int i = 0; i < 3 || (i < 500 && !map.done); i++) { // the map takes several frames
        render();
        clear(windowTexture, CW, CH, GL_RGBA, GL_UNSIGNED_BYTE, &blue);
        const GLboolean deep = i % 2 == 0;
        (deep ? gl.Enable : gl.Disable)(GL_DEPTH_TEST);
        assert(hz_compare(window, frame - 1, scene, CW, CH, 96, 4096) && !error() && gl.IsEnabled(GL_DEPTH_TEST) == deep);
    }
    gl.Disable(GL_DEPTH_TEST);
    gl.GetIntegeri_v(GL_TEXTURE_BINDING_2D, 1, &after);
    gl.GetIntegerv(GL_VIEWPORT, port);
    assert(after == bound && port[2] == W && port[3] == H);
    assert(gl.IsEnabled(GL_CULL_FACE) && gl.IsEnabledi(GL_SCISSOR_TEST, 0) && gl.IsEnabledi(GL_BLEND, 0));
    readTexture(windowTexture, GL_UNSIGNED_BYTE, view_);
    int game = 0, cache = 0, mapped = 0;
    for (int i = 0; i < CH; i++)
        for (int j = 0; j < CW; j++) {
            unsigned char *p = view_[i][j];
            int red = p[0] > 60 && p[1] < 30 && p[2] < 30;
            game += i > CH / 2 && j < CW / 2 && p[2] == 255 && !p[0];
            cache += i > CH / 2 && j > CW / 2 && red;
            mapped += i < CH / 2 && red;
        }
    if (getenv("HZ_VIEW")) {
        FILE *f = fopen(getenv("HZ_VIEW"), "wb");
        fprintf(f, "P6 %d %d 255\n", CW, CH);
        for (int i = CH - 1; i >= 0; i--)
            for (int j = 0; j < CW; j++)
                fwrite(view_[i][j], 1, 3, f);
        fclose(f);
    }
    printf("compare view: %d game, %d cache, %d map pixels\n", game, cache, mapped);
    assert(game > 30000 && cache > 5000 && mapped > 1000);
    assert(fabsf((float)(map.shownX + MAP * 2) - scene[132]) <= 64 && fabsf((float)(map.shownZ + MAP * 2) - scene[134]) <= 64);

    // The session slot starts empty every time.
    clear(depth, W, H, GL_RED, GL_FLOAT, &one);
    hz_select(1);
    for (int i = 0; i < 400; i++) { // nothing is recorded before the last world is saved
        chunk(0, 0, 1, -9, 0);
        render();
        usleep(2000);
    }
    settle();
    assert(count_pixels() > 0);
    hz_select(0);
    assert(!hz_render(frame++, scene, 2, 96, 4096));
    hz_select(1);
    settle();
    assert(count_pixels() == 0 && !error());
    // Dimensions without a name: a known one is recognised by its terrain, another is not.
    hz_select(2);
    static const struct { int hills, folder; } visits[] = {{3, 1}, {4, 2}, {3, 1}, {4, 2}, {5, 3}};
    for (int v = 0; v < 5; v++) {
        here = (HpPlace){.known = 1, .ready = 1, .vague = 1, .visit = 10 + (unsigned)v, .name = "server-test"};
        hills(visits[v].hills);
        hz_place(&here);
        for (int i = 0; i < 400; i++) {
            for (int x = 0; x < 8; x++)
                chunk(3, x, 1, -9, 0);
            render();
            usleep(2000);
        }
        settle();
        assert(count_pixels() > 0);
        char path[4300];
        int folders = 0;
        for (int i = 1; i < 9; i++) {
            snprintf(path, sizeof path, "%s/../horizons/server-test.%d", argv[1], i);
            folders += !access(path, F_OK);
        }
        const char *used = strrchr(hw_path(), '.');
        printf("visit %d of dimension %d: folder %s of %d\n", v + 1, visits[v].folder, used + 1, folders);
        assert(atoi(used + 1) == visits[v].folder && folders == (v < 1 ? 1 : v < 4 ? 2 : 3));
    }

    // Clearing one of them deletes its files alone, also while it is being recorded, and the others are still recognised.
    char folder[4300], gone[4300];
    long long taken = 0, others = 0;
    HzDisk room;
    snprintf(gone, sizeof gone, "%s/../horizons/server-test.2", argv[1]);
    for (int v = 0; v < 3; v++) {
        static const struct { int hills, folder; } again[] = {{4, 2}, {5, 3}, {3, 1}};
        here = (HpPlace){.known = 1, .ready = 1, .vague = 1, .visit = 30 + (unsigned)v, .name = "server-test"};
        hills(again[v].hills);
        hz_place(&here);
        for (int i = 0; i < 400; i++) {
            for (int x = 0; x < 8; x++)
                chunk(3, x, 1, -9, 0);
            render();
            usleep(2000);
        }
        printf("after clearing %d: folder %s\n", v, strrchr(hw_path(), '.') + 1);
        assert(atoi(strrchr(hw_path(), '.') + 1) == again[v].folder);
        if (v)
            continue;
        settle();
        while ((room = hz_disk()).here < 0) usleep(1000);
        taken = room.here;
        others = room.all - room.here;
        assert(taken > 0 && others > 0 && !access(gone, F_OK));
        for (int x = 0; x < 8; x++)
            chunk(3, x, 1, -9, 0);
        unsigned visit = hz_visit();
        assert(visit && hz_clear());
        while (!hz_visit()) {
            hz_place(&here);
            usleep(1000);
        }
        assert(hz_visit() == visit && !strcmp(strrchr(hw_path(), '/'), strrchr(gone, '/')));
        while ((room = hz_disk()).here < 0) usleep(1000);
        printf("%lld bytes cleared, %lld of the other worlds left\n", taken, room.all);
        assert(room.here == 0 && room.all == others);
        // It is left before anything is recorded, and its folder goes.
        here.ready = 0;
        hz_place(&here);
        while (hz.closing) {
            hz_place(&here);
            usleep(1000);
        }
        assert(access(gone, F_OK) && !hz_visit() && !hz_clear() && hz_disk().here < 0);
        snprintf(folder, sizeof folder, "%s/../horizons/server-test.3", argv[1]);
        assert(!access(folder, F_OK));
    }

    // A long wall between the sun and the plain: behind it, it is dark up to a height that falls with
    // the distance, and in front of it is no shadow. The same with everything turned by a quarter.
    ground(0, 8, 32);
    for (int turned = 0; turned < 2; turned++) {
        here = (HpPlace){.known = 1, .ready = 1, .visit = 60 + (unsigned)turned, .name = "solo-wall-z"};
        here.name[10] = turned ? 'x' : 'z';
        hz_place(&here);
        const float low[3] = {0.05f, 0.3f, -0.95f};
        scene[168] = low[turned ? 2 : 0], scene[169] = low[1], scene[170] = low[turned ? 0 : 2];
        hz_looks(&(HzLooks){.detail = 100, .shadows = 1});
        for (int i = 0; i < 600; i++) {
            for (int along = -16; along < 16; along++)
                for (int across = -16; across < 16; across++) {
                    int x = turned ? along : across, z = turned ? across : along, wall = along == -5 || along == -6;
                    chunk(0, x, wall ? 5 : 1, z, 0);
                }
            render();
            usleep(1000);
        }
        settle();
        for (int i = 0; i < 600; i++) // the next ones, near and far, have seen it all
            render();
        HzShade cast = hz_shade();
        assert(cast.texture == shade.texture && cast.strength == 1 && !error());
        static float dark[CELLS][CELLS];
        gl.BindBuffer(GL_ARRAY_BUFFER, shade.buffer);
        for (int map = 0; map < HZ_MAPS; map++) { // the finer one is as exact as its cells are small
            int cell = 1 << LEVEL[map];
            assert(cast.map[map].turned == turned && cast.map[map].place >> 1 == map);
            ((PFNGLGETBUFFERSUBDATAPROC)proc("glGetBufferSubData"))(GL_ARRAY_BUFFER, cast.map[map].place * (GLintptr)sizeof dark, sizeof dark, dark);
            int column = (int)(0 - (turned ? cast.map[map].z : cast.map[map].x)) / cell;
            float origin = turned ? cast.map[map].x : cast.map[map].z, wall = 5 * 32 + 9, plain = 32 + 9;
            float close = dark[(int)(-64 - origin) / cell][column], far = dark[(int)(128 - origin) / cell][column];
            float beyond = dark[(int)(400 - origin) / cell][column], front = dark[(int)(-300 - origin) / cell][column];
            printf("behind a wall up to %.0f it is dark up to %.0f, then %.0f, %.0f and in front %.0f\n", wall, close, far, beyond, front);
            assert(close < wall && close > wall - 40 && close - far > 50 && close - far < 70 && far > plain + 14 && beyond < plain && front < plain);
        }
    }
    // The crown of a tree casts one too, but no bush, no trunk and no thin leaves.
    shade.ground = (Ground){.level = 1};
    clean(0, CELLS);
    HvSurfel tree[4];
    for (int i = 0; i < 4; i++)
        tree[i] = (HvSurfel){(uint32_t)(i | 7 << 5 | HV_LEAF << 15) | (i == 1 ? HV_LOW : i == 2 ? HV_POST : 528u) << 22, (i == 3 ? 40u : 255u) << 24};
    HwNode forest = {.level = 1, .x = 1, .data = {.surfels = tree, .count = {[HV_LEAF] = 4}, .total = 4}};
    gather_node(&forest);
    assert(shade.height[32] == 16 && shade.height[33] == NOTHING && shade.height[34] == NOTHING && shade.height[35] == NOTHING);
    clean(0, CELLS);
    scene[169] = -0.3f; // night
    render();
    assert(hz_shade().strength == 0);
    hz_looks(&(HzLooks){.detail = 100});

    // A lake: where the game draws its own water, this one still hides the sky behind it.
    here = (HpPlace){.known = 1, .ready = 1, .visit = 50, .name = "solo-lake"};
    hz_place(&here);
    ground(0, 2, 32);
    groundEffect = 18;
    ground(3, 12, 32);
    groundEffect = 0;
    int wet = 0, dry = 0;
    for (int i = 0; i < 500 || (i < 5000 && !view.commands); i++) { // a busy computer takes longer to show any
        for (int z = -20; z < 0; z++)
            for (int x = -6; x < 6; x++) {
                chunkKind = HV_MESH_BLOCKS;
                chunk(0, x, 1, z, 0);
                chunkKind = HV_MESH_FLUIDS;
                chunk(3, x, 1, z, 0);
            }
        render();
        usleep(2000);
    }
    chunkKind = HV_MESH_BLOCKS;
    readTexture(hz.color, GL_FLOAT, pixels);
    for (int i = 0; i < H; i++)
        for (int j = 0; j < W; j++)
            if (pixels[i][j][3] > 0)
                *((unsigned)pixels[i][j][1] >> 16 & 1 ? &wet : &dry) += 1;
    printf("lake drawn by the game: %d pixels of water behind it, %d of ground, error %x\n", wet, dry, error());
    assert(wet > 1000);
    // Where the game has no water yet, toward the end of its terrain, this one is there as a whole.
    int whole[2] = {0};
    for (int late = 0; late < 2; late++) {
        for (int i = 0; i < 3; i++) {
            for (int z = -20; z < 0; z++)
                for (int x = -6; x < 6; x++) {
                    chunk(0, x, 1, z, 0);
                    chunkKind = HV_MESH_FLUIDS;
                    if (!late)
                        chunk(3, x, 1, z, 0);
                    chunkKind = HV_MESH_BLOCKS;
                }
            render();
        }
        readTexture(hz.color, GL_FLOAT, pixels);
        for (int i = 0; i < H; i++)
            for (int j = 0; j < W; j++)
                whole[late] += pixels[i][j][3] > 0 && (unsigned)pixels[i][j][1] >> 16 & 1 && pixels[i][j][2] == 1;
    }
    printf("water as a whole: %d pixels behind that of the game, %d where it has none\n", whole[0], whole[1]);
    assert(whole[1] > whole[0] + 500);
    scene[133] = 36; // below its surface, nothing is in the way of the sky
    render(), render();
    readTexture(hz.color, GL_FLOAT, pixels);
    for (int i = 0; i < H; i++)
        for (int j = 0; j < W; j++)
            assert(!(pixels[i][j][3] > 0) || !((unsigned)pixels[i][j][1] >> 16 & 1));

    // The folder that an earlier version gave a world goes on under the new name; what was there stays beside it.
    for (int i = 0; i < 2; i++) {
        here = (HpPlace){.known = 1, .ready = 1, .visit = 51 + (unsigned)i, .name = "solo-sea"};
        strcpy(here.before, i ? "solo-lake" : "");
        hz_place(&here);
        while (hz.closing)
            hz_place(&here), usleep(1000);
        assert(hz_visit());
        if (!i) { // an empty one would go
            char mark[4300];
            snprintf(mark, sizeof mark, "%s/mark", hw_path());
            FILE *f = fopen(mark, "w");
            assert(f && !fclose(f));
        }
    }
    char path[4200];
    struct stat info;
    snprintf(path, sizeof path, "%s/../horizons/solo-lake", argv[1]);
    assert(stat(path, &info));
    snprintf(path, sizeof path, "%s/../horizons/solo-sea.first", argv[1]);
    assert(!stat(path, &info));
    snprintf(path, sizeof path, "%s/../horizons/solo-sea", argv[1]);
    assert(!strcmp(strrchr(hw_path(), '/'), "/solo-sea") && !stat(path, &info));

    hz_select(0);
    assert(problems == 1); // the one above
    puts("PASS: recording, native chunks, view from above, GL state, occlusion, reach, files, edits, compare view, worlds");
}
