#ifndef PANGEA_GL_SMALL_VERTEX_CACHE_H
#define PANGEA_GL_SMALL_VERTEX_CACHE_H

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

enum { GL_SMALL_VERTEX_BYTES = 256, GL_SMALL_VERTEX_SLOTS = 64 };

// On a miss the caller's stream buffer remains bound.
static inline bool GLSmallVertexCache_Bind(const void* vertices, size_t bytes, size_t* uploaded)
{
    static struct
    {
        GLuint buffer;
        uint32_t candidate;
        size_t size;
        unsigned char data[GL_SMALL_VERTEX_BYTES];
    } entries[GL_SMALL_VERTEX_SLOTS];

    if (!bytes || bytes > GL_SMALL_VERTEX_BYTES)
        return false;

    const unsigned char* data = vertices;
    uint32_t hash = 2166136261u;
    size_t i = 0;
    for (; i + sizeof(uint32_t) <= bytes; i += sizeof(uint32_t))
    {
        uint32_t word;
        memcpy(&word, data + i, sizeof(word));
        hash = (hash ^ word) * 16777619u;
    }
    for (; i < bytes; i++)
        hash = (hash ^ data[i]) * 16777619u;
    unsigned slot = (hash ^ (hash >> 16)) % GL_SMALL_VERTEX_SLOTS;
    if (entries[slot].size == bytes && memcmp(entries[slot].data, data, bytes) == 0)
    {
        glBindBuffer(GL_ARRAY_BUFFER, entries[slot].buffer);
        *uploaded = 0;
        return true;
    }

    if (entries[slot].candidate != hash)
    {
        entries[slot].candidate = hash;
        return false;
    }

    if (!entries[slot].buffer)
        glGenBuffers(1, &entries[slot].buffer);
    if (!entries[slot].buffer)
        return false;
    glBindBuffer(GL_ARRAY_BUFFER, entries[slot].buffer);
    glBufferData(GL_ARRAY_BUFFER, bytes, data, GL_STATIC_DRAW);
    memcpy(entries[slot].data, data, bytes);
    entries[slot].size = bytes;
    *uploaded = bytes;
    return true;
}

#endif
