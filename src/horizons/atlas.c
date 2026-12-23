// See atlas.h.
#include <stdlib.h>
#include <string.h>
#include "core/log.h"
#include "horizons/atlas.h"

static struct {
    GLuint texture, buffer;
    int width, height, pages;
    int page, row;    // being read; rows of it already compared
    int next, tries;  // frame of the next look, looks so far
    int ready, changed;
    GLsync fence;
    uint8_t *copy, *mapped; // copy: at a quarter of the size
} atlas;

static void request_page(void)
{
    GLint buffer, row, rows, images, skip[3], alignment;
    gl.GetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING, &buffer);
    gl.GetIntegerv(GL_PACK_ROW_LENGTH, &row);
    gl.GetIntegerv(GL_PACK_IMAGE_HEIGHT, &rows);
    gl.GetIntegerv(GL_PACK_SKIP_PIXELS, &skip[0]);
    gl.GetIntegerv(GL_PACK_SKIP_ROWS, &skip[1]);
    gl.GetIntegerv(GL_PACK_SKIP_IMAGES, &images);
    gl.GetIntegerv(GL_PACK_ALIGNMENT, &alignment);
    static const GLenum pack[] = {GL_PACK_ROW_LENGTH, GL_PACK_IMAGE_HEIGHT, GL_PACK_SKIP_PIXELS, GL_PACK_SKIP_ROWS, GL_PACK_SKIP_IMAGES};
    const GLint before[] = {row, rows, skip[0], skip[1], images};
    for (int i = 0; i < 5; i++)
        gl.PixelStorei(pack[i], 0);
    gl.PixelStorei(GL_PACK_ALIGNMENT, 4);
    gl.BindBuffer(GL_PIXEL_PACK_BUFFER, atlas.buffer);
    gl.GetTextureSubImage(atlas.texture, 0, 0, 0, atlas.page, atlas.width, atlas.height, 1, GL_RGBA, GL_UNSIGNED_BYTE,
                         atlas.width * atlas.height * 4, NULL);
    gl.BindBuffer(GL_PIXEL_PACK_BUFFER, buffer);
    for (int i = 0; i < 5; i++)
        gl.PixelStorei(pack[i], before[i]);
    gl.PixelStorei(GL_PACK_ALIGNMENT, alignment);
    atlas.fence = gl.FenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
}

// Hytale may still be filling them when a world opens, so they are read again later.
int atlas_read(GLuint texture)
{
    if (!texture) // the frame began with a mesh that says nothing about it
        return 0;
    if (texture == atlas.texture && !atlas.fence && hz.frame < atlas.next)
        return 0;
    GLint w = atlas.width, h = atlas.height, pages = atlas.pages;
    if (texture != atlas.texture || !atlas.fence) {
        // Behind a portal or on another server the game may make its texture anew, with another
        // size but the same name.
        gl.GetTextureLevelParameteriv(texture, 0, GL_TEXTURE_WIDTH, &w);
        gl.GetTextureLevelParameteriv(texture, 0, GL_TEXTURE_HEIGHT, &h);
        gl.GetTextureLevelParameteriv(texture, 0, GL_TEXTURE_DEPTH, &pages);
    }
    if (texture != atlas.texture || w != atlas.width || h != atlas.height || pages != atlas.pages) {
        if (w < 32 || h < 32 || w > 16384 || h > 16384 || pages < 1 || pages > 16)
            return 0;
        if (atlas.fence)
            gl.DeleteSync(atlas.fence);
        atlas.fence = NULL;
        gl.DeleteBuffers(1, &atlas.buffer);
        free(atlas.copy);
        atlas.texture = texture;
        atlas.width = w;
        atlas.height = h;
        atlas.pages = pages;
        atlas.page = atlas.tries = atlas.row = 0;
        atlas.next = hz.frame;
        atlas.ready = 0;
        atlas.mapped = gpu_read_buffer(&atlas.buffer, (GLsizeiptr)w * h * 4);
        atlas.copy = calloc((size_t)(w / 4) * (h / 4) * pages, 4);
        if (!atlas.mapped || !atlas.copy)
            hz.log(PROBLEM "horizons: no memory to read block textures of %dx%d, nothing is recorded", w, h);
    }
    if (!atlas.mapped || !atlas.copy || hz.frame < atlas.next)
        return 0;
    if (!atlas.fence) {
        request_page();
        return 0;
    }
    GLenum state = gl.ClientWaitSync(atlas.fence, 0, 0);
    if (state == GL_TIMEOUT_EXPIRED)
        return 0;
    if (!atlas.row)
        gl41_fetch(atlas.buffer, (GLsizeiptr)atlas.width * atlas.height * 4);
    // Later readings are done in small parts: a whole page would be felt as a hitch.
    int rows = atlas.ready ? (atlas.height / 32 + 3) / 4 * 4 : atlas.height / 4 * 4, left = atlas.height / 4 * 4 - atlas.row;
    HvAtlas part;
    if (rows > left)
        rows = left;
    if (state == GL_WAIT_FAILED ||
        !hv_atlas(&part, atlas.mapped + (size_t)atlas.row * atlas.width * 4, atlas.width, rows, 1)) {
        gl.DeleteSync(atlas.fence);
        atlas.fence = NULL;
        atlas.row = 0;
        return 0;
    }
    size_t line = (size_t)part.width * 4, bytes = line * (atlas.height / 4);
    uint8_t *to = atlas.copy + bytes * atlas.page + line * (atlas.row / 4);
    if (memcmp(to, part.texels, line * part.height)) {
        memcpy(to, part.texels, line * part.height);
        atlas.changed = 1;
    }
    free(part.texels);
    atlas.row += rows;
    if (rows < left)
        return 0;
    gl.DeleteSync(atlas.fence);
    atlas.fence = NULL;
    atlas.row = 0;
    if (++atlas.page < atlas.pages)
        return 0;
    atlas.page = 0;
    // Servers send textures of their own, that may come late: never stop looking.
    atlas.next = hz.frame + (300 << atlas.tries);
    if (atlas.tries < 5)
        atlas.tries++;
    if (!atlas.changed)
        return 0;
    HvAtlas all = {malloc(bytes * atlas.pages), atlas.width / 4, atlas.height / 4, atlas.pages};
    if (!all.texels)
        return 0;
    memcpy(all.texels, atlas.copy, bytes * atlas.pages);
    hw_atlas(all);
    atlas.changed = 0;
    atlas.ready = 1;
    hz.log("horizons: block textures read, %dx%d, %d pages", atlas.width, atlas.height, atlas.pages);
    return 1;
}

int atlas_ready(void) { return atlas.ready; }

void atlas_hurry(void)
{
    if (atlas.next > hz.frame + 60)
        atlas.next = hz.frame + 60, atlas.tries = 0;
}

void atlas_forget(void)
{
    atlas.ready = atlas.page = atlas.row = atlas.tries = 0;
    atlas.next = 0;
    atlas.changed = 1;
    if (atlas.fence)
        gl.DeleteSync(atlas.fence);
    atlas.fence = NULL;
}
