#ifndef PANGEA_GL_WIREFRAME_H
#define PANGEA_GL_WIREFRAME_H

#include <limits.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

enum { GL_WIREFRAME_QUADS = 7, GL_WIREFRAME_QUAD_STRIP = 8, GL_WIREFRAME_POLYGON = 9 };

typedef struct
{
    GLuint buffer;
    unsigned char* indices;
    size_t indicesSize;
    GLenum mode, sourceType;
    GLsizei count;
    GLint first;
} GLWireframeEntry;

typedef struct
{
    GLuint previousBuffer;
    GLsizei count;
    GLenum type;
} GLWireframeDraw;

static inline GLuint GLWireframeIndex(const void* indices, GLenum type, GLuint i)
{
    if (!indices)
        return i;
    if (type == GL_UNSIGNED_INT)
        return ((const GLuint*) indices)[i];
    if (type == GL_UNSIGNED_SHORT)
        return ((const GLushort*) indices)[i];
    return ((const GLubyte*) indices)[i];
}

static inline void GLWireframeEdge(void* output, GLenum type, int offset, GLuint a, GLuint b)
{
    if (type == GL_UNSIGNED_INT)
    {
        ((GLuint*) output)[offset] = a;
        ((GLuint*) output)[offset + 1] = b;
    }
    else
    {
        ((GLushort*) output)[offset] = a;
        ((GLushort*) output)[offset + 1] = b;
    }
}

static inline GLWireframeDraw GLWireframeBind(
    GLenum mode, GLsizei count, GLenum sourceType, const void* indices, GLint first, GLuint previousBuffer)
{
    static GLWireframeEntry cache[32];
    static void* scratch;
    static size_t scratchSize;
    GLWireframeDraw draw = {0};
    if (count < 3 || count > INT_MAX / 6)
        return draw;

    int faces, edges;
    switch (mode)
    {
        case GL_TRIANGLES: faces = count / 3; edges = 3; break;
        case GL_TRIANGLE_STRIP:
        case GL_TRIANGLE_FAN: faces = count - 2; edges = 3; break;
        case GL_WIREFRAME_QUADS: faces = count / 4; edges = 4; break;
        case GL_WIREFRAME_QUAD_STRIP: faces = count / 2 - 1; edges = 4; break;
        case GL_WIREFRAME_POLYGON: faces = 1; edges = count; break;
        default: return draw;
    }
    if (!faces)
        return draw;

    GLenum type = (indices ? sourceType == GL_UNSIGNED_INT : (uint64_t)first + count > 65535)
        ? GL_UNSIGNED_INT : GL_UNSIGNED_SHORT;
    int lineCount = faces * edges * 2;
    size_t size = (size_t) lineCount * (type == GL_UNSIGNED_INT ? sizeof(GLuint) : sizeof(GLushort));
    size_t indexSize = indices ? (size_t) count * (sourceType == GL_UNSIGNED_INT ? sizeof(GLuint)
        : sourceType == GL_UNSIGNED_SHORT ? sizeof(GLushort) : sizeof(GLubyte)) : 0;
    uintptr_t key = ((uintptr_t) indices >> 2) ^ ((unsigned)count * 2654435761u)
        ^ ((unsigned)first * 2246822519u) ^ mode ^ sourceType;
    GLWireframeEntry* entry = &cache[(key ^ (key >> 13)) % 32];
    bool hit = entry->buffer && entry->mode == mode && entry->sourceType == sourceType
        && entry->count == count && entry->first == first && entry->indicesSize == indexSize
        && (!indexSize || memcmp(entry->indices, indices, indexSize) == 0);
    if (hit)
        goto bind;

    if (size > scratchSize)
    {
        void* grown = realloc(scratch, size);
        if (!grown)
            return draw;
        scratch = grown;
        scratchSize = size;
    }

    for (int face = 0; face < faces; face++)
    {
        GLuint start = mode == GL_TRIANGLES || mode == GL_WIREFRAME_QUADS ? face * edges
            : mode == GL_WIREFRAME_QUAD_STRIP ? face * 2 : face;
        GLuint previous = 0;
        GLuint firstVertex = 0;
        for (int corner = 0; corner < edges; corner++)
        {
            GLuint offset = start + corner;
            if (mode == GL_TRIANGLE_FAN)
                offset = corner == 0 ? 0 : face + corner;
            if (mode == GL_WIREFRAME_QUAD_STRIP && corner >= 2)
                offset = start + 5 - corner;
            GLuint vertex = GLWireframeIndex(indices, sourceType, offset) + first;
            if (corner)
                GLWireframeEdge(scratch, type, (face * edges + corner - 1) * 2, previous, vertex);
            else
                firstVertex = vertex;
            previous = vertex;
        }
        GLWireframeEdge(scratch, type, (face * edges + edges - 1) * 2, previous, firstVertex);
    }

bind:
    draw.previousBuffer = previousBuffer;
    if (!entry->buffer)
        glGenBuffers(1, &entry->buffer);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, entry->buffer);
    if (!hit)
    {
        glBufferData(GL_ELEMENT_ARRAY_BUFFER, size, scratch, GL_STATIC_DRAW);
        entry->count = 0;
        if (indexSize != entry->indicesSize)
        {
            free(entry->indices);
            entry->indices = indexSize ? malloc(indexSize) : NULL;
            entry->indicesSize = entry->indices ? indexSize : 0;
        }
        if (indexSize == entry->indicesSize)
        {
            if (indexSize)
                memcpy(entry->indices, indices, indexSize);
            entry->mode = mode;
            entry->sourceType = sourceType;
            entry->count = count;
            entry->first = first;
        }
    }
    draw.count = lineCount;
    draw.type = type;
    return draw;
}

static inline void GLWireframeRestore(GLWireframeDraw draw)
{
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, draw.previousBuffer);
}

static inline int GLWireframeTryDrawWithBinding(
    GLenum mode, GLsizei count, GLenum type, const void* indices, GLint first, GLuint previousBuffer,
    void (*drawElements)(GLenum, GLsizei, GLenum, const void*))
{
    GLWireframeDraw draw = GLWireframeBind(mode, count, type, indices, first, previousBuffer);
    if (!draw.count)
        return 0;
    drawElements(GL_LINES, draw.count, draw.type, NULL);
    GLWireframeRestore(draw);
    return 1;
}

#endif
