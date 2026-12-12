#ifndef PANGEA_GL_VERTEX_STREAMS_H
#define PANGEA_GL_VERTEX_STREAMS_H

#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

enum
{
    GL_STREAM_POSITION,
    GL_STREAM_NORMAL,
    GL_STREAM_COLOR,
    GL_STREAM_UV0,
    GL_STREAM_UV1,
    GL_STREAM_COUNT,
    GL_STREAM_ALL = (1 << GL_STREAM_COUNT) - 1,
};

typedef struct
{
    const void* data;
    int stride;
    int components;
    float fallback[4];
} GLVertexStream;

typedef struct
{
    float* values;
    size_t capacity;
} GLVertexStreamScratch;

static const int kGLStreamWidths[] = {3, 3, 4, 2, 2};

static inline void GLVertexStreams_Bind(const GLuint attributes[GL_STREAM_COUNT], int count)
{
    size_t offset = 0;
    for (int stream = 0; stream < GL_STREAM_COUNT; stream++)
    {
        int width = kGLStreamWidths[stream];
        glEnableVertexAttribArray(attributes[stream]);
        glVertexAttribPointer(attributes[stream], width, GL_FLOAT, GL_FALSE, 0, (const void*)offset);
        offset += (size_t)count * width * sizeof(float);
    }
}

static inline int GLVertexStreams_Upload(
    GLVertexStreamScratch* scratch, const GLVertexStream streams[GL_STREAM_COUNT],
    int count, unsigned dirty, bool replaceStorage, int* uploadCalls)
{
    size_t floats = (size_t)count * 14;
    if (floats > scratch->capacity)
    {
        float* grown = realloc(scratch->values, floats * sizeof(float));
        if (!grown)
            return -1;
        scratch->values = grown;
        scratch->capacity = floats;
    }

    size_t offset = 0;
    int bytesUploaded = 0;
    for (int stream = 0; stream < GL_STREAM_COUNT; stream++)
    {
        int width = kGLStreamWidths[stream];
        size_t size = (size_t)count * width;
        if (replaceStorage || (dirty & (1u << stream)))
        {
            const GLVertexStream* input = &streams[stream];
            float* output = scratch->values + offset;
            int stride = input->stride ? input->stride : input->components * (int)sizeof(float);
            const void* uploadData = output;
            if (input->data && input->components == width && stride == width * (int)sizeof(float))
            {
                if (replaceStorage)
                    memcpy(output, input->data, size * sizeof(float));
                else
                    uploadData = input->data;
            }
            else
            {
                const unsigned char* source = input->data;
                for (int vertex = 0; vertex < count; vertex++)
                {
                    memcpy(output, input->fallback, width * sizeof(float));
                    if (source)
                        memcpy(output, source + (size_t)vertex * stride, input->components * sizeof(float));
                    output += width;
                }
            }
            if (!replaceStorage)
            {
                glBufferSubData(GL_ARRAY_BUFFER, offset * sizeof(float), size * sizeof(float), uploadData);
                bytesUploaded += (int)(size * sizeof(float));
                (*uploadCalls)++;
            }
        }
        offset += size;
    }

    if (replaceStorage)
    {
        glBufferData(GL_ARRAY_BUFFER, floats * sizeof(float), scratch->values, GL_DYNAMIC_DRAW);
        bytesUploaded = (int)(floats * sizeof(float));
        (*uploadCalls)++;
    }
    return bytesUploaded;
}

#endif
