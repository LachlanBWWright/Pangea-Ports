#ifndef PANGEA_RENDER_CACHE_LOOKUP_H
#define PANGEA_RENDER_CACHE_LOOKUP_H

#include <stdint.h>

static inline unsigned RenderCacheLookupBucket(const void* vertices, const void* indices, unsigned bucketCount)
{
    uint32_t hash = (uint32_t)((uintptr_t)vertices >> 2);
    hash ^= (uint32_t)((uintptr_t)indices >> 2) * UINT32_C(0x9e3779b1);
    hash ^= hash >> 16;
    hash *= UINT32_C(0x85ebca6b);
    hash ^= hash >> 13;
    return hash % bucketCount;
}

#endif
