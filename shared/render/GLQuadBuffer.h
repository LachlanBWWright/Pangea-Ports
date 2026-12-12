#ifndef PANGEA_GL_QUAD_BUFFER_H
#define PANGEA_GL_QUAD_BUFFER_H

#include <stdlib.h>

// WebGL 2 reserves index 0xffff for primitive restart.
enum { GL_QUAD_BUFFER_LIMIT = 16383 };

typedef struct
{
    GLuint buffer;
    int capacity;
} GLQuadBuffer;

static inline int GLQuadBuffer_Bind(GLQuadBuffer* quads, int count)
{
    if (count <= quads->capacity)
    {
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, quads->buffer);
        return 0;
    }

    int capacity = quads->capacity ? quads->capacity * 2 : 16;
    if (capacity < count) capacity = count;
    if (capacity > GL_QUAD_BUFFER_LIMIT) capacity = GL_QUAD_BUFFER_LIMIT;
    if (capacity < count) return -1;

    int bytes = capacity * 6 * (int)sizeof(GLushort);
    GLushort* indices = malloc(bytes);
    if (!indices) return -1;
    for (int quad = 0; quad < capacity; quad++)
    {
        int base = quad * 4;
        GLushort* triangle = indices + quad * 6;
        triangle[0] = base;
        triangle[1] = base + 1;
        triangle[2] = base + 2;
        triangle[3] = base;
        triangle[4] = base + 2;
        triangle[5] = base + 3;
    }
    if (!quads->buffer) glGenBuffers(1, &quads->buffer);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, quads->buffer);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, bytes, indices, GL_STATIC_DRAW);
    free(indices);
    quads->capacity = capacity;
    return bytes;
}

#endif
