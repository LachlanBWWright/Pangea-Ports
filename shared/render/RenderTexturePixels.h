#ifndef PANGEA_RENDER_TEXTURE_PIXELS_H
#define PANGEA_RENDER_TEXTURE_PIXELS_H

#include <stddef.h>
#include <stdint.h>

static inline void RenderTexture_Opaque1555To5551(uint16_t* destination, const uint16_t* source, size_t count)
{
    for (size_t i = 0; i < count; i++)
        destination[i] = (uint16_t)((source[i] << 1) | 1u);
}

#endif
