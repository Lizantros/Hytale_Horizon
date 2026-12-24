// See overlay.h.
#include "core/files.h"
#include "hook/gl.h"
#include "hook/overlay.h"

void overlay_show(int which, const MenuPicture *picture, int width, int height)
{
    static GLuint program, array, textures[OVERLAYS];
    static int widths[OVERLAYS], heights[OVERLAYS], failed;
    static GLint place, look;
    if (failed || !picture->pixels) return;
    if (!program) {
        const char *source[2] = {
            "#version 410 core\nuniform vec4 place;\nout vec2 at;\n"
            "void main() {\n    at = vec2(gl_VertexID & 1, gl_VertexID >> 1);\n"
            "    gl_Position = vec4(place.xy + at * place.zw, 0.0, 1.0);\n}\n",
            "#version 410 core\nin vec2 at;\nuniform sampler2D picture;\nuniform float alpha;\nout vec4 color;\n"
            "void main() { color = texture(picture, at) * alpha; }\n"};
        program = r_glCreateProgram();
        for (int i = 0; i < 2; i++) {
            GLuint shader = r_glCreateShader(i ? GL_FRAGMENT_SHADER : GL_VERTEX_SHADER);
            r_glShaderSource(shader, 1, &source[i], NULL);
            r_glCompileShader(shader);
            r_glAttachShader(program, shader);
            r_glDeleteShader(shader);
        }
        r_glLinkProgram(program);
        GLint ok = 0;
        r_glGetProgramiv(program, GL_LINK_STATUS, &ok);
        place = r_glGetUniformLocation(program, "place");
        look = r_glGetUniformLocation(program, "alpha");
        r_glGenVertexArrays(1, &array);
        r_glGenTextures(OVERLAYS, &textures[0]);
        if (!ok) { failed = 1; log_line(PROBLEM "the menu cannot be drawn"); return; }
    }
    static const GLenum switches[] = {GL_DEPTH_TEST, GL_SCISSOR_TEST, GL_CULL_FACE, GL_STENCIL_TEST, GL_FRAMEBUFFER_SRGB,
                                      GL_RASTERIZER_DISCARD};
    enum { SWITCHES = sizeof switches / sizeof *switches };
    static const GLenum unpack[] = {GL_UNPACK_ROW_LENGTH, GL_UNPACK_ALIGNMENT, GL_UNPACK_SKIP_ROWS, GL_UNPACK_SKIP_PIXELS};
    GLint used, vertexArray, target, unit, bound, sampler, viewport[4], factor[4], equation[2], packed[4], unpackBuffer;
    GLboolean on[SWITCHES], mask[4], blends;
    r_glGetIntegerv(GL_CURRENT_PROGRAM, &used);
    r_glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &vertexArray);
    r_glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &target);
    r_glGetIntegerv(GL_ACTIVE_TEXTURE, &unit);
    r_glActiveTexture(GL_TEXTURE0);
    r_glGetIntegerv(GL_TEXTURE_BINDING_2D, &bound);
    r_glGetIntegerv(GL_SAMPLER_BINDING, &sampler);
    r_glGetIntegerv(GL_VIEWPORT, viewport);
    r_glGetIntegerv(GL_BLEND_SRC_RGB, &factor[0]);
    r_glGetIntegerv(GL_BLEND_DST_RGB, &factor[1]);
    r_glGetIntegerv(GL_BLEND_SRC_ALPHA, &factor[2]);
    r_glGetIntegerv(GL_BLEND_DST_ALPHA, &factor[3]);
    r_glGetIntegerv(GL_BLEND_EQUATION_RGB, &equation[0]);
    r_glGetIntegerv(GL_BLEND_EQUATION_ALPHA, &equation[1]);
    r_glGetBooleanv(GL_COLOR_WRITEMASK, mask);
    for (int i = 0; i < SWITCHES; i++) {
        on[i] = r_glIsEnabled(switches[i]);
        r_glDisable(switches[i]);
    }
    // Only for the first target: the game blends into several, each in its own way, and does not
    // expect to find them all alike.
    blends = r_glIsEnabledi(GL_BLEND, 0);
    r_glEnablei(GL_BLEND, 0);
    r_glBindTexture(GL_TEXTURE_2D, textures[which]);
    if (picture->changed || widths[which] != picture->width || heights[which] != picture->height) {
        for (int i = 0; i < 4; i++) {
            r_glGetIntegerv(unpack[i], &packed[i]);
            r_glPixelStorei(unpack[i], i == 0 ? picture->stride / 4 : i == 1 ? 4 : 0);
        }
        r_glGetIntegerv(GL_PIXEL_UNPACK_BUFFER_BINDING, &unpackBuffer);
        r_glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
        widths[which] = picture->width;
        heights[which] = picture->height;
        r_glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, widths[which], heights[which], 0, GL_BGRA, GL_UNSIGNED_INT_8_8_8_8_REV, picture->pixels);
        r_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        r_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        r_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        r_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        r_glBindBuffer(GL_PIXEL_UNPACK_BUFFER, (GLuint)unpackBuffer);
        for (int i = 0; i < 4; i++) r_glPixelStorei(unpack[i], packed[i]);
    }
    r_glBindSampler(0, 0);
    r_glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
    r_glViewport(0, 0, width, height);
    r_glColorMaski(0, 1, 1, 1, 0);
    r_glBlendEquationSeparatei(0, GL_FUNC_ADD, GL_FUNC_ADD);
    r_glBlendFuncSeparatei(0, GL_ONE, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    r_glUseProgram(program);
    static PFNGLPROGRAMUNIFORM4FPROC uniform4f;
    if (!uniform4f) uniform4f = (PFNGLPROGRAMUNIFORM4FPROC)gl_function("glProgramUniform4f");
    float sx = 2.0f / (float)width, sy = 2.0f / (float)height;
    uniform4f(program, place, ((float)picture->x + picture->shift) * sx - 1, 1 - (float)picture->y * sy, (float)widths[which] * sx,
              -(float)heights[which] * sy);
    r_glProgramUniform1f(program, look, picture->alpha);
    r_glBindVertexArray(array);
    r_glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    r_glBindVertexArray((GLuint)vertexArray);
    r_glUseProgram((GLuint)used);
    r_glBindFramebuffer(GL_DRAW_FRAMEBUFFER, (GLuint)target);
    r_glViewport(viewport[0], viewport[1], viewport[2], viewport[3]);
    r_glColorMaski(0, mask[0], mask[1], mask[2], mask[3]);
    r_glBlendEquationSeparatei(0, (GLenum)equation[0], (GLenum)equation[1]);
    r_glBlendFuncSeparatei(0, (GLenum)factor[0], (GLenum)factor[1], (GLenum)factor[2], (GLenum)factor[3]);
    r_glBindTexture(GL_TEXTURE_2D, (GLuint)bound);
    r_glBindSampler(0, (GLuint)sampler);
    r_glActiveTexture((GLenum)unit);
    if (!blends) r_glDisablei(GL_BLEND, 0);
    for (int i = 0; i < SWITCHES; i++) (on[i] ? r_glEnable : r_glDisable)(switches[i]);
}
