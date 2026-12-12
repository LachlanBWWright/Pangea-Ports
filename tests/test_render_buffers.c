#include <assert.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

typedef unsigned GLuint;
typedef unsigned GLenum;
typedef int GLint;
typedef int GLsizei;
typedef uint16_t GLushort;
typedef uint8_t GLubyte;
typedef float GLfloat;
enum
{
    GL_FALSE = 0, GL_LINES = 1, GL_TRIANGLES = 4, GL_TRIANGLE_STRIP = 5, GL_TRIANGLE_FAN = 6,
    GL_UNSIGNED_BYTE = 0x1401, GL_UNSIGNED_SHORT = 0x1403, GL_UNSIGNED_INT = 0x1405,
    GL_FLOAT = 0x1406,
    GL_ARRAY_BUFFER = 0x8892, GL_ELEMENT_ARRAY_BUFFER = 0x8893,
    GL_ELEMENT_ARRAY_BUFFER_BINDING = 0x8895, GL_STATIC_DRAW = 0x88e4, GL_DYNAMIC_DRAW = 0x88e8,
    ATTRIB_LOCATION_POSITION = 0, ATTRIB_LOCATION_NORMAL, ATTRIB_LOCATION_COLOR,
    ATTRIB_LOCATION_TEXCOORD0, ATTRIB_LOCATION_TEXCOORD1
};

static GLuint nextBuffer = 1;
static GLuint boundElements;
static size_t uploads;
static size_t lastUploadBytes;
static size_t lastUploadOffset;
static GLushort lastIndices[16383 * 6];

static void glGenBuffers(GLsizei count, GLuint* names)
{
    for (int i = 0; i < count; i++)
        names[i] = nextBuffer++;
}

static void glBindBuffer(GLenum target, GLuint buffer)
{
    if (target == GL_ELEMENT_ARRAY_BUFFER)
        boundElements = buffer;
}

static void glBufferData(GLenum target, size_t bytes, const void* data, GLenum usage)
{
    assert(usage == GL_STATIC_DRAW || usage == GL_DYNAMIC_DRAW);
    uploads++;
    lastUploadBytes = bytes;
    if (target == GL_ELEMENT_ARRAY_BUFFER)
    {
        assert(bytes <= sizeof(lastIndices));
        memcpy(lastIndices, data, bytes);
    }
}

static void glVertexAttribPointer(GLuint location, GLint width, GLenum type,
    int normalized, GLsizei stride, const void* offset)
{
    assert(location <= ATTRIB_LOCATION_TEXCOORD1);
    assert(width >= 2 && width <= 4 && stride == 0 && offset == NULL);
    assert(normalized == (type == GL_UNSIGNED_BYTE));
}

static void glEnableVertexAttribArray(GLuint location)
{
    assert(location <= ATTRIB_LOCATION_TEXCOORD1);
}

static void glBufferSubData(GLenum target, size_t offset, size_t bytes, const void* data)
{
    assert(target == GL_ARRAY_BUFFER && data);
    lastUploadOffset = offset;
    lastUploadBytes = bytes;
    uploads++;
}

#include "GLPackedBuffers.h"
#include "GLQuadBuffer.h"
#include "GLSmallVertexCache.h"
#include "GLVertexStreams.h"
#include "GLWireframe.h"
#include "RenderBuffer.h"
#include "RenderTexturePixels.h"
#include "RenderPolicy.h"

static void test_quad_index_limit(void)
{
    GLQuadBuffer quads = {0};
    assert(GLQuadBuffer_Bind(&quads, GL_QUAD_BUFFER_LIMIT) > 0);
    const GLushort first[] = {0, 1, 2, 0, 2, 3};
    assert(memcmp(lastIndices, first, sizeof(first)) == 0);
    assert(lastIndices[GL_QUAD_BUFFER_LIMIT * 6 - 1] == GL_QUAD_BUFFER_LIMIT * 4 - 1);
    size_t calls = uploads;
    assert(GLQuadBuffer_Bind(&quads, 1) == 0);
    assert(GLQuadBuffer_Bind(&quads, GL_QUAD_BUFFER_LIMIT + 1) < 0);
    assert(uploads == calls);
}

static void test_small_vertex_reuse(void)
{
    unsigned char quad[192] = {0};
    size_t bytes = sizeof(quad);
    size_t calls = uploads;
    assert(!GLSmallVertexCache_Bind(quad, bytes, &bytes));
    assert(GLSmallVertexCache_Bind(quad, bytes, &bytes));
    assert(bytes == sizeof(quad) && lastUploadBytes == sizeof(quad));
    assert(GLSmallVertexCache_Bind(quad, bytes, &bytes));
    assert(bytes == 0 && uploads == calls + 1);
    quad[sizeof(quad) - 1] = 1;
    assert(!GLSmallVertexCache_Bind(quad, sizeof(quad), &bytes));
    assert(uploads == calls + 1);
}

static void test_only_dirty_stream_uploads(void)
{
    GLfloat positions[9] = {0}, normals[9] = {0};
    GLubyte colors[12] = {0};
    const void* sources[] = {positions, normals, colors, NULL, NULL};
    const GLuint buffers[] = {1, 2, 3, 4, 5};
    GLPackedBufferState state = {0};
    int calls = 0, bytes = 0;
    GLPackedBuffers_Bind(&state, buffers, sources, 3, GL_UNSIGNED_BYTE, GL_STATIC_DRAW, true, &calls, &bytes);
    assert(calls == 3 && bytes == sizeof(positions) + sizeof(normals) + sizeof(colors));
    calls = bytes = 0;
    GLPackedBuffers_Invalidate(&state, normals);
    GLPackedBuffers_Bind(&state, buffers, sources, 3, GL_UNSIGNED_BYTE, GL_STATIC_DRAW, false, &calls, &bytes);
    assert(calls == 1 && bytes == sizeof(normals));
    calls = bytes = 0;
    GLPackedBuffers_Bind(&state, buffers, sources, 3, GL_UNSIGNED_BYTE, GL_STATIC_DRAW, false, &calls, &bytes);
    assert(calls == 0 && bytes == 0);
}

static void test_wireframe_reuses_indices(void)
{
    boundElements = 412;
    size_t calls = uploads;
    GLushort triangle[] = {4, 8, 6};
    const GLushort edges[] = {4, 8, 8, 6, 6, 4};
    GLWireframeDraw draw = GLWireframeBind(GL_TRIANGLES, 3, GL_UNSIGNED_SHORT, triangle, 0, boundElements);
    assert(draw.count == 6 && draw.type == GL_UNSIGNED_SHORT);
    assert(memcmp(lastIndices, edges, sizeof(edges)) == 0);
    GLWireframeRestore(draw);
    assert(boundElements == 412);
    draw = GLWireframeBind(GL_TRIANGLES, 3, GL_UNSIGNED_SHORT, triangle, 0, boundElements);
    assert(draw.count == 6 && uploads == calls + 1);
    GLWireframeRestore(draw);
    assert(boundElements == 412);
    triangle[0] = 7;
    draw = GLWireframeBind(GL_TRIANGLES, 3, GL_UNSIGNED_SHORT, triangle, 0, boundElements);
    assert(draw.count == 6 && uploads == calls + 2);
    assert(lastIndices[0] == 7);
    GLWireframeRestore(draw);
}

static void test_vertex_stream_updates_keep_offsets(void)
{
    GLfloat positions[9] = {0}, normals[9] = {0};
    const GLVertexStream streams[GL_STREAM_COUNT] = {
        {positions, 0, 3, {0}}, {normals, 0, 3, {0}},
        {NULL, 0, 4, {1, 1, 1, 1}}, {NULL, 0, 2, {0}}, {NULL, 0, 2, {0}},
    };
    GLVertexStreamScratch scratch = {0};
    int calls = 0;
    assert(GLVertexStreams_Upload(&scratch, streams, 3, GL_STREAM_ALL, true, &calls) == 168);
    assert(calls == 1);
    calls = 0;
    assert(GLVertexStreams_Upload(&scratch, streams, 3, 1u << GL_STREAM_NORMAL, false, &calls) == 36);
    assert(calls == 1 && lastUploadOffset == sizeof(positions) && lastUploadBytes == sizeof(normals));
    calls = 0;
    assert(GLVertexStreams_Upload(&scratch, streams, 3, 0, false, &calls) == 0);
    assert(calls == 0);
    free(scratch.values);
}

static void test_framebuffer_damage(void)
{
    enum { WIDTH = 832, HEIGHT = 480 };
    static uint32_t frame[WIDTH * HEIGHT], previous[WIDTH * HEIGHT];
    RenderDamageRect damage[RENDER_DAMAGE_BANDS];
    assert(RenderBuffer_GetDamage(frame, NULL, WIDTH, HEIGHT, sizeof(*frame), damage) == 1);
    assert(RenderBuffer_GetDamage(frame, previous, WIDTH, HEIGHT, sizeof(*frame), damage) == 0);
    frame[3 * WIDTH + 9] = 1;
    frame[465 * WIDTH + 813] = 2;
    int count = RenderBuffer_GetDamage(frame, previous, WIDTH, HEIGHT, sizeof(*frame), damage);
    assert(count == 2);
    for (int i = 0; i < count; i++)
    {
        RenderDamageRect r = damage[i];
        assert(r.w == 1 && r.h == 1);
        previous[r.y * WIDTH + r.x] = frame[r.y * WIDTH + r.x];
    }
    assert(memcmp(previous, frame, sizeof(frame)) == 0);
    memset(frame, 255, sizeof(frame));
    assert(RenderBuffer_GetDamage(frame, previous, WIDTH, HEIGHT, sizeof(*frame), damage) == 1);
    assert(damage[0].w == WIDTH && damage[0].h == HEIGHT);
}

static void test_terrain_pixel_channels(void)
{
    const uint16_t rgb1555[] = {0, 0x7c00, 0x03e0, 0x001f, 0xffff};
    const uint16_t expected[] = {1, 0xf801, 0x07c1, 0x003f, 0xffff};
    uint16_t pixels[5];
    RenderTexture_Opaque1555To5551(pixels, rgb1555, 5);
    assert(memcmp(pixels, expected, sizeof(expected)) == 0);
}

static void test_material_alpha_policy(void)
{
    assert(!RenderPolicy_ShouldBlend(RenderPolicy_ResolveAlphaMode(false, 1.0f, 0, 1, 2)));
    assert(!RenderPolicy_ShouldBlend(RenderPolicy_ResolveAlphaMode(true, 1.0f, 1, 1, 2)));
    assert(RenderPolicy_ShouldBlend(RenderPolicy_ResolveAlphaMode(true, 1.0f, 0, 1, 2)));
    assert(RenderPolicy_ShouldBlend(RenderPolicy_ResolveAlphaMode(false, 0.5f, 0, 1, 2)));
    assert(RenderPolicy_ShouldBlend(RenderPolicy_ResolveAlphaMode(false, 1.0f, 2, 1, 2)));
}

int main(void)
{
    test_quad_index_limit();
    test_small_vertex_reuse();
    test_only_dirty_stream_uploads();
    test_wireframe_reuses_indices();
    test_vertex_stream_updates_keep_offsets();
    test_framebuffer_damage();
    test_terrain_pixel_channels();
    test_material_alpha_policy();
}
