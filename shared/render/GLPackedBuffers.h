#ifndef PANGEA_GL_PACKED_BUFFERS_H
#define PANGEA_GL_PACKED_BUFFERS_H

#include <stdbool.h>

enum { GL_PACKED_ATTRIBUTE_COUNT = 5 };

typedef struct
{
    const void* sources[GL_PACKED_ATTRIBUTE_COUNT];
    unsigned dirty;
} GLPackedBufferState;

static inline void GLPackedBuffers_Invalidate(GLPackedBufferState* state, const void* pointer)
{
    for (unsigned i = 0; i < GL_PACKED_ATTRIBUTE_COUNT; i++)
        if (state->sources[i] == pointer)
            state->dirty |= 1u << i;
}

static inline void GLPackedBuffers_Bind(
    GLPackedBufferState* state, const GLuint* buffers, const void* const* sources,
    int count, GLenum colorType, GLenum usage, bool refresh,
    int* uploadCalls, int* uploadBytes)
{
    static const int widths[] = {3, 3, 4, 2, 2};
    static const GLuint locations[] = {
        ATTRIB_LOCATION_POSITION, ATTRIB_LOCATION_NORMAL, ATTRIB_LOCATION_COLOR,
        ATTRIB_LOCATION_TEXCOORD0, ATTRIB_LOCATION_TEXCOORD1,
    };
    for (unsigned i = 0; i < GL_PACKED_ATTRIBUTE_COUNT; i++)
    {
        const void* source = sources[i];
        if (!source)
            continue;
        bool byteColor = i == 2 && colorType != GL_FLOAT;
        int bytes = count * widths[i] * (int)(byteColor ? sizeof(GLubyte) : sizeof(GLfloat));
        glBindBuffer(GL_ARRAY_BUFFER, buffers[i]);
        if (refresh || (state->dirty & (1u << i)) || state->sources[i] != source)
        {
            glBufferData(GL_ARRAY_BUFFER, bytes, source, usage);
            (*uploadCalls)++;
            *uploadBytes += bytes;
        }
        glVertexAttribPointer(locations[i], widths[i], byteColor ? GL_UNSIGNED_BYTE : GL_FLOAT, byteColor, 0, 0);
    }
    for (unsigned i = 0; i < GL_PACKED_ATTRIBUTE_COUNT; i++)
        state->sources[i] = sources[i];
    state->dirty = 0;
}

static inline void GLPackedBuffers_BindIndices(
    GLuint buffer, const void* indices, int count, GLenum type, GLenum usage, bool refresh,
    int* uploadCalls, int* uploadBytes)
{
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, buffer);
    if (!refresh)
        return;
    int bytes = count * (int)(type == GL_UNSIGNED_SHORT ? sizeof(GLushort) : sizeof(GLuint));
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, bytes, indices, usage);
    (*uploadCalls)++;
    *uploadBytes += bytes;
}

#endif
