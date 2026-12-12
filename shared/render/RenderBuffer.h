#ifndef PANGEA_RENDER_BUFFER_H
#define PANGEA_RENDER_BUFFER_H

#include <stdbool.h>
#include <stddef.h>
#include <string.h>

static inline bool RenderBuffer_Update(void* destination, const void* source, size_t bytes)
{
    if (memcmp(destination, source, bytes) == 0)
        return false;
    memcpy(destination, source, bytes);
    return true;
}

static inline void RenderBuffer_TrimUnchangedRange(
    const void* currentData, const void* previousData, size_t stride, size_t rowBytes, int* first, int* end)
{
    const unsigned char* current = currentData;
    const unsigned char* previous = previousData;
    while (*first < *end && memcmp(current + *first * stride, previous + *first * stride, rowBytes) == 0)
        (*first)++;
    while (*end > *first && memcmp(current + (*end - 1) * stride, previous + (*end - 1) * stride, rowBytes) == 0)
        (*end)--;
}

static inline void RenderBuffer_TrimUnchangedRows(
    const void* currentData, const void* previousData, size_t rowBytes, int* first, int* end)
{
    RenderBuffer_TrimUnchangedRange(currentData, previousData, rowBytes, rowBytes, first, end);
}

// Rows outside [first, end) have already been compared.
static inline void RenderBuffer_TrimUnchangedColumns(
    const void* currentData, const void* previousData, int width, size_t pixelBytes,
    int first, int end, int* left, int* right)
{
    const unsigned char* current = currentData;
    const unsigned char* previous = previousData;
    *left = width;
    *right = 0;
    for (int row = first; row < end && (*left > 0 || *right < width); row++)
    {
        size_t offset = (size_t)row * width * pixelBytes;
        int x = 0;
        while (x + 16 <= *left && memcmp(current + offset + x * pixelBytes,
            previous + offset + x * pixelBytes, 16 * pixelBytes) == 0)
            x += 16;
        while (x < *left && memcmp(current + offset + x * pixelBytes,
            previous + offset + x * pixelBytes, pixelBytes) == 0)
            x++;
        *left = x;

        x = width;
        while (x - 16 >= *right && memcmp(current + offset + (x - 16) * pixelBytes,
            previous + offset + (x - 16) * pixelBytes, 16 * pixelBytes) == 0)
            x -= 16;
        while (x > *right && memcmp(current + offset + (x - 1) * pixelBytes,
            previous + offset + (x - 1) * pixelBytes, pixelBytes) == 0)
            x--;
        *right = x;
    }
}

enum { RENDER_DAMAGE_BANDS = 8 };

typedef struct
{
    int x, y, w, h;
} RenderDamageRect;

static inline int RenderBuffer_GetDamage(
    const void* current, const void* previous, int width, int height, size_t pixelBytes,
    RenderDamageRect damage[RENDER_DAMAGE_BANDS])
{
    damage[0] = (RenderDamageRect){0, 0, width, height};
    if (!previous)
        return 1;

    int count = 0;
    int left = width, right = 0;
    size_t changedBytes = 0;
    for (int i = 0; i < RENDER_DAMAGE_BANDS; i++)
    {
        int first = i * height / RENDER_DAMAGE_BANDS;
        int end = (i + 1) * height / RENDER_DAMAGE_BANDS;
        RenderBuffer_TrimUnchangedRows(current, previous, width * pixelBytes, &first, &end);
        if (first == end)
            continue;

        int startX, endX;
        RenderBuffer_TrimUnchangedColumns(current, previous, width, pixelBytes, first, end, &startX, &endX);
        if (startX < left) left = startX;
        if (endX > right) right = endX;
        changedBytes += (endX - startX) * (end - first) * pixelBytes;

        RenderDamageRect* prior = count ? &damage[count - 1] : NULL;
        if (prior && prior->y + prior->h == first && prior->x == startX && prior->w == endX - startX)
            prior->h += end - first;
        else
            damage[count++] = (RenderDamageRect){startX, first, endX - startX, end - first};
    }

    if (count > 1)
    {
        int top = damage[0].y;
        int bottom = damage[count - 1].y + damage[count - 1].h;
        size_t combinedBytes = (right - left) * (bottom - top) * pixelBytes;
        // Keep a single submission when the extra calls would save little bandwidth.
        if (combinedBytes - changedBytes < (size_t)(count - 1) * 16384)
        {
            damage[0] = (RenderDamageRect){left, top, right - left, bottom - top};
            return 1;
        }
    }

    return count;
}

#endif
