//
// vertex_array_compat.c
// Client-side vertex array compatibility implementation for WebGL
//
// Performance-critical path: the game issues ~200+ draw calls per frame.
// Each call must upload vertex data from CPU arrays to GPU buffers.
//
// Optimization strategy (non-interleaved direct upload):
//   Instead of copying client arrays into intermediate buffers and then
//   interleaving them into a single VBO (6 data passes per draw call),
//   we upload each attribute array directly to its own VBO (1 pass each).
//   For float arrays with stride==0, this is a single glBufferData with
//   the client pointer — zero CPU-side copying.  For GL_UNSIGNED_BYTE
//   colors, WebGL's normalized attribute support (GL_TRUE) lets the GPU
//   do the 0–255 → 0.0–1.0 conversion, also eliminating CPU work.
//

#if defined(__EMSCRIPTEN__) || defined(__ANDROID__)

#include "game.h"
#include <string.h>
#include <stdlib.h>
#include <stdint.h>
#include <GLES2/gl2.h>

// #undef the macros so we can call the real GL functions for drawing.
// Our CompatGL_* implementations set up VBOs and call the real functions
// directly, bypassing the recursive macro redirect.
#undef glDrawElements
#undef glDrawArrays

VertexArrayState gVertexArrayState;
static int gCurrentClientTexture = 0; // 0 or 1 for GL_TEXTURE0 or GL_TEXTURE1

// ── Draw cache for CompatGL_DrawElements ────────────────────────────────
#define DRAW_CACHE_WAYS 8
#define DRAW_CACHE_SETS 32
#define DRAW_CACHE_SIZE (2 * DRAW_CACHE_SETS * DRAW_CACHE_WAYS)

typedef struct {
    const void *pos_ptr;
    const void *norm_ptr;
    const void *color_ptr;
    const void *tc0_ptr;
    const void *tc1_ptr;
    const void *idx_ptr;
    GLenum      mode;
    GLint       first;
    int         vtx_count;
    int         idx_count;
    int         idx_type;
    uint8_t     attrib_mask;
    GLenum      color_type;
    uint64_t    signature;
    Boolean     dynamic;
    uint8_t     valid;
    uint8_t     dirty_skin_attributes;
    GLuint      vbo[5];
    GLuint      ibo;
    uint64_t    lru_tick;
} DrawCacheEntry;

static DrawCacheEntry sDC[DRAW_CACHE_SIZE];
static uint64_t sDCTick = 0;
static int sForceCacheMiss = -1;

static int DrawCacheSet(const void* positions, const void* indices, uint64_t signature)
{
    uint64_t key = (uint64_t)(uintptr_t)positions
        ^ ((uint64_t)(uintptr_t)indices << 17) ^ signature;
    key ^= key >> 30;
    key *= UINT64_C(0xbf58476d1ce4e5b9);
    key ^= key >> 27;
    key *= UINT64_C(0x94d049bb133111eb);
    key ^= key >> 31;
    int set = (int)(key % DRAW_CACHE_SETS);
    // Streaming array draws must not evict persistent indexed meshes.
    return (set + (indices ? 0 : DRAW_CACHE_SETS)) * DRAW_CACHE_WAYS;
}

// Bitmask tracking which vertex attribute arrays are currently enabled
// on the GL side.  We only toggle when the set changes between draws.
static uint8_t sEnabledAttribMask = 0x1F;  // all 5 enabled by ModernGL_Init

// Persistent scratch buffer for ushort→uint index conversion
static GLuint* sIdxConvertBuf = NULL;
static int sIdxConvertBufCap = 0;

static GLsizei sVertexCountHint = 0;
static Boolean sDynamicCacheHint = false;

static Boolean ForceCacheMisses(void)
{
    if (sForceCacheMiss < 0)
    {
        const char* value = getenv("PANGEA_FORCE_CACHE_MISS");
        sForceCacheMiss = value && value[0] && value[0] != '0';
    }
    return sForceCacheMiss != 0;
}

static uint64_t HashBytes(uint64_t hash, const void* data, size_t size)
{
    const uint8_t* bytes = (const uint8_t*)data;
    for (size_t i = 0; i < size; i++)
    {
        hash ^= bytes[i];
        hash *= 1099511628211ull;
    }
    return hash;
}

static uint64_t HashDrawArrayData(
    GLint first,
    GLsizei count,
    Boolean hasPos,
    Boolean hasNorm,
    Boolean hasColor,
    Boolean hasTC0,
    Boolean hasTC1)
{
    uint64_t hash = 1469598103934665603ull;
    if (hasPos)
    {
        const GLfloat* src = (const GLfloat*)gVertexArrayState.vertexPointer + first * 3;
        hash = HashBytes(hash, src, count * 3 * sizeof(GLfloat));
    }
    if (hasNorm)
    {
        const GLfloat* src = (const GLfloat*)gVertexArrayState.normalPointer + first * 3;
        hash = HashBytes(hash, src, count * 3 * sizeof(GLfloat));
    }
    if (hasColor)
    {
        if (gVertexArrayState.colorType == GL_FLOAT)
        {
            const GLfloat* src = (const GLfloat*)gVertexArrayState.colorPointer + first * 4;
            hash = HashBytes(hash, src, count * 4 * sizeof(GLfloat));
        }
        else if (gVertexArrayState.colorType == GL_UNSIGNED_BYTE)
        {
            const GLubyte* src = (const GLubyte*)gVertexArrayState.colorPointer + first * 4;
            hash = HashBytes(hash, src, count * 4 * sizeof(GLubyte));
        }
    }
    if (hasTC0)
    {
        const GLfloat* src = (const GLfloat*)gVertexArrayState.texCoordPointers[0] + first * 2;
        hash = HashBytes(hash, src, count * 2 * sizeof(GLfloat));
    }
    if (hasTC1)
    {
        const GLfloat* src = (const GLfloat*)gVertexArrayState.texCoordPointers[1] + first * 2;
        hash = HashBytes(hash, src, count * 2 * sizeof(GLfloat));
    }
    return hash;
}

void CompatGL_SetVertexCount(GLsizei n)
{
    sVertexCountHint = n;
}

void CompatGL_SetDynamicCacheHint(Boolean dynamic)
{
    sDynamicCacheHint = dynamic;
}

// ── Attribute enable/disable helpers ────────────────────────────────────

// Ensure exactly the attributes in 'needed' (bitmask) are enabled.
// Disabled attributes get a per-vertex constant via glVertexAttrib*.
static void SyncAttribEnables(uint8_t needed)
{
    uint8_t diff = sEnabledAttribMask ^ needed;
    if (!diff) return;  // fast-path: nothing changed

    for (int i = 0; i < 5; i++)
    {
        if (!(diff & (1u << i))) continue;

        if (needed & (1u << i))
        {
            glEnableVertexAttribArray(i);
        }
        else
        {
            glDisableVertexAttribArray(i);
            // Set per-vertex constant for the disabled attribute
            switch (i)
            {
                case ATTRIB_LOCATION_NORMAL:   glVertexAttrib3f(i, 0.0f, 1.0f, 0.0f); break;
                case ATTRIB_LOCATION_COLOR:    glVertexAttrib4f(i, 1.0f, 1.0f, 1.0f, 1.0f); break;
                case ATTRIB_LOCATION_TEXCOORD0:
                case ATTRIB_LOCATION_TEXCOORD1: glVertexAttrib2f(i, 0.0f, 0.0f); break;
                default: break;
            }
        }
    }
    sEnabledAttribMask = needed;
}

// Restore all 5 attributes to enabled state.  Called after non-interleaved
// draws so that the interleaved path (ModernGL_DrawGeometry, used for
// immediate-mode emulation) still works without its own enable tracking.
static void RestoreAllAttribs(void)
{
    SyncAttribEnables(0x1F);
}

void CompatGL_EnableClientState(GLenum array)
{
    switch (array)
    {
        case GL_VERTEX_ARRAY:
            gVertexArrayState.vertexArrayEnabled = true;
            break;
        case GL_NORMAL_ARRAY:
            gVertexArrayState.normalArrayEnabled = true;
            break;
        case GL_COLOR_ARRAY:
            gVertexArrayState.colorArrayEnabled = true;
            break;
        case GL_TEXTURE_COORD_ARRAY:
            if (gCurrentClientTexture >= 0 && gCurrentClientTexture < 2)
                gVertexArrayState.texCoordArrayEnabled[gCurrentClientTexture] = true;
            break;
    }
    gVertexArrayState.isDirty = true;
}

void CompatGL_DisableClientState(GLenum array)
{
    switch (array)
    {
        case GL_VERTEX_ARRAY:
            gVertexArrayState.vertexArrayEnabled = false;
            break;
        case GL_NORMAL_ARRAY:
            gVertexArrayState.normalArrayEnabled = false;
            break;
        case GL_COLOR_ARRAY:
            gVertexArrayState.colorArrayEnabled = false;
            break;
        case GL_TEXTURE_COORD_ARRAY:
            if (gCurrentClientTexture >= 0 && gCurrentClientTexture < 2)
                gVertexArrayState.texCoordArrayEnabled[gCurrentClientTexture] = false;
            break;
    }
    gVertexArrayState.isDirty = true;
}

void CompatGL_VertexPointer(GLint size, GLenum type, GLsizei stride, const void* pointer)
{
    gVertexArrayState.vertexPointer = pointer;
    gVertexArrayState.vertexSize = size;
    gVertexArrayState.vertexType = type;
    gVertexArrayState.vertexStride = stride;
    gVertexArrayState.isDirty = true;
}

void CompatGL_NormalPointer(GLenum type, GLsizei stride, const void* pointer)
{
    gVertexArrayState.normalPointer = pointer;
    gVertexArrayState.isDirty = true;
}

void CompatGL_ColorPointer(GLint size, GLenum type, GLsizei stride, const void* pointer)
{
    gVertexArrayState.colorPointer = pointer;
    gVertexArrayState.colorSize = size;
    gVertexArrayState.colorType = type;
    gVertexArrayState.colorStride = stride;
    gVertexArrayState.isDirty = true;
}

void CompatGL_TexCoordPointer(GLint size, GLenum type, GLsizei stride, const void* pointer)
{
    if (gCurrentClientTexture >= 0 && gCurrentClientTexture < 2)
    {
        gVertexArrayState.texCoordPointers[gCurrentClientTexture] = pointer;
        gVertexArrayState.texCoordSize[gCurrentClientTexture] = size;
        gVertexArrayState.texCoordStride[gCurrentClientTexture] = stride;
        gVertexArrayState.isDirty = true;
    }
}

void CompatGL_ClientActiveTexture(GLenum texture)
{
    // Convert GL_TEXTURE0_ARB/GL_TEXTURE1_ARB to index
    if (texture == GL_TEXTURE0_ARB || texture == GL_TEXTURE0)
        gCurrentClientTexture = 0;
    else if (texture == GL_TEXTURE1_ARB || texture == GL_TEXTURE1)
        gCurrentClientTexture = 1;
}

void CompatGL_InvalidateCachePtr(const void *ptr)
{
    for (int i = 0; i < DRAW_CACHE_SIZE; i++)
    {
        if (sDC[i].valid && (
                sDC[i].pos_ptr   == ptr ||
                sDC[i].norm_ptr  == ptr ||
                sDC[i].color_ptr == ptr ||
                sDC[i].tc0_ptr   == ptr ||
                sDC[i].tc1_ptr   == ptr ||
                sDC[i].idx_ptr   == ptr))
        {
            gCacheInvalidationsThisFrame++;
            sDC[i].valid = 0;
        }
    }
}

void CompatGL_MarkSkinnedMeshDirty(const void *positions, const void *normals)
{
    for (int i = 0; i < DRAW_CACHE_SIZE; i++)
    {
        DrawCacheEntry *entry = &sDC[i];
        if (!entry->valid || !entry->idx_ptr) continue;
        if (positions && entry->pos_ptr == positions)
            entry->dirty_skin_attributes |= 1u << ATTRIB_LOCATION_POSITION;
        if (normals && entry->norm_ptr == normals)
            entry->dirty_skin_attributes |= 1u << ATTRIB_LOCATION_NORMAL;
    }
}

void CompatGL_DrawElements(GLenum mode, GLsizei count, GLenum type, const void* indices)
{
    // Sync vertex color state to shader (only mark dirty on change)
    extern ModernGLState gModernGLState;
    if (gModernGLState.useVertexColor != gVertexArrayState.colorArrayEnabled)
    {
        gModernGLState.useVertexColor = gVertexArrayState.colorArrayEnabled;
        gModernGLState.dirtyFlags |= MODERNGL_DIRTY_MATERIAL;
    }

    // Update shader state before drawing
    extern void CompatGL_UpdateShaderState(void);
    CompatGL_UpdateShaderState();

    if (type != GL_UNSIGNED_INT && type != GL_UNSIGNED_SHORT)
        return; // Unsupported index type

    int vertexCount;
    if (sVertexCountHint > 0)
    {
        vertexCount = (int)sVertexCountHint;
        sVertexCountHint = 0;
    }
    else
    {
        GLuint maxIdx = 0;
        gIndexScansThisFrame++;
        gIndicesScannedThisFrame += count;
        if (type == GL_UNSIGNED_INT)
        {
            const GLuint* idx = (const GLuint*)indices;
            for (GLsizei i = 0; i < count; i++)
                if (idx[i] > maxIdx) maxIdx = idx[i];
        }
        else
        {
            const GLushort* idx = (const GLushort*)indices;
            for (GLsizei i = 0; i < count; i++)
                if ((GLuint)idx[i] > maxIdx) maxIdx = idx[i];
        }
        vertexCount = (int)maxIdx + 1;
    }

    // ── Determine which attributes are provided ──────────────────────
    Boolean hasPos   = gVertexArrayState.vertexArrayEnabled && gVertexArrayState.vertexPointer;
    Boolean hasNorm  = gVertexArrayState.normalArrayEnabled && gVertexArrayState.normalPointer;
    Boolean hasColor = gVertexArrayState.colorArrayEnabled  && gVertexArrayState.colorPointer;
    Boolean hasTC0   = gVertexArrayState.texCoordArrayEnabled[0] && gVertexArrayState.texCoordPointers[0];
    Boolean hasTC1   = gVertexArrayState.texCoordArrayEnabled[1] && gVertexArrayState.texCoordPointers[1];

    uint8_t attribMask = (1u << ATTRIB_LOCATION_POSITION);  // always need position
    if (hasNorm)  attribMask |= (1u << ATTRIB_LOCATION_NORMAL);
    if (hasColor) attribMask |= (1u << ATTRIB_LOCATION_COLOR);
    if (hasTC0)   attribMask |= (1u << ATTRIB_LOCATION_TEXCOORD0);
    if (hasTC1)   attribMask |= (1u << ATTRIB_LOCATION_TEXCOORD1);

    SyncAttribEnables(attribMask);

    int uploadBytes = 0;
    int uploads = 0;

    const void *posPtr   = gVertexArrayState.vertexPointer;
    const void *normPtr  = hasNorm  ? gVertexArrayState.normalPointer       : NULL;
    const void *colorPtr = hasColor ? gVertexArrayState.colorPointer        : NULL;
    const void *tc0Ptr   = hasTC0   ? gVertexArrayState.texCoordPointers[0] : NULL;
    const void *tc1Ptr   = hasTC1   ? gVertexArrayState.texCoordPointers[1] : NULL;
    GLenum colorTypeKey = hasColor ? gVertexArrayState.colorType : 0;

    Boolean forceCacheMiss = ForceCacheMisses();
    const int firstSlot = DrawCacheSet(posPtr, indices, 0);
    int cacheIdx = -1;
    gCacheLookupsThisFrame++;
    if (!forceCacheMiss)
    {
        for (int ci = firstSlot; ci < firstSlot + DRAW_CACHE_WAYS; ci++)
        {
            DrawCacheEntry *e = &sDC[ci];
            if (e->valid &&
                e->pos_ptr == posPtr && e->norm_ptr == normPtr &&
                e->color_ptr == colorPtr && e->tc0_ptr == tc0Ptr &&
                e->tc1_ptr == tc1Ptr && e->idx_ptr == indices &&
                e->mode == mode && e->first == 0 &&
                e->vtx_count == vertexCount && e->idx_count == (int)count &&
                e->idx_type == (int)type &&
                e->attrib_mask == attribMask && e->color_type == colorTypeKey &&
                e->dynamic == sDynamicCacheHint)
            {
                cacheIdx = ci;
                break;
            }
        }
    }

    if (cacheIdx >= 0)
    {
        DrawCacheEntry *e = &sDC[cacheIdx];
        e->lru_tick = ++sDCTick;
        gCacheHitsThisFrame++;

        if (hasPos)
        {
            glBindBuffer(GL_ARRAY_BUFFER, e->vbo[0]);
            if (e->dirty_skin_attributes & (1u << ATTRIB_LOCATION_POSITION))
            {
                const GLsizeiptr bytes = vertexCount * 3 * (GLsizeiptr)sizeof(GLfloat);
                glBufferData(GL_ARRAY_BUFFER, bytes, posPtr, GL_DYNAMIC_DRAW);
                uploads++;
                uploadBytes += bytes;
            }
            glVertexAttribPointer(ATTRIB_LOCATION_POSITION, 3, GL_FLOAT, GL_FALSE, 0, 0);
        }
        if (hasNorm)
        {
            glBindBuffer(GL_ARRAY_BUFFER, e->vbo[1]);
            if (e->dirty_skin_attributes & (1u << ATTRIB_LOCATION_NORMAL))
            {
                const GLsizeiptr bytes = vertexCount * 3 * (GLsizeiptr)sizeof(GLfloat);
                glBufferData(GL_ARRAY_BUFFER, bytes, normPtr, GL_DYNAMIC_DRAW);
                uploads++;
                uploadBytes += bytes;
            }
            glVertexAttribPointer(ATTRIB_LOCATION_NORMAL, 3, GL_FLOAT, GL_FALSE, 0, 0);
        }
        if (hasColor)
        {
            glBindBuffer(GL_ARRAY_BUFFER, e->vbo[2]);
            if (colorTypeKey == GL_FLOAT)
                glVertexAttribPointer(ATTRIB_LOCATION_COLOR, 4, GL_FLOAT, GL_FALSE, 0, 0);
            else
                glVertexAttribPointer(ATTRIB_LOCATION_COLOR, 4, GL_UNSIGNED_BYTE, GL_TRUE, 0, 0);
        }
        if (hasTC0)
        {
            glBindBuffer(GL_ARRAY_BUFFER, e->vbo[3]);
            glVertexAttribPointer(ATTRIB_LOCATION_TEXCOORD0, 2, GL_FLOAT, GL_FALSE, 0, 0);
        }
        if (hasTC1)
        {
            glBindBuffer(GL_ARRAY_BUFFER, e->vbo[4]);
            glVertexAttribPointer(ATTRIB_LOCATION_TEXCOORD1, 2, GL_FLOAT, GL_FALSE, 0, 0);
        }

        e->dirty_skin_attributes = 0;
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, e->ibo);
    }
    else
    {
        gCacheMissesThisFrame++;
        int evict = firstSlot;
        uint64_t oldest = UINT64_MAX;
        for (int ci = firstSlot; ci < firstSlot + DRAW_CACHE_WAYS; ci++)
        {
            if (!sDC[ci].valid) { evict = ci; break; }
            if (sDC[ci].lru_tick < oldest) { oldest = sDC[ci].lru_tick; evict = ci; }
        }
        DrawCacheEntry *e = &sDC[evict];
        if (e->valid)
            gCacheEvictionsThisFrame++;

        if (!e->vbo[0]) glGenBuffers(5, e->vbo);
        if (!e->ibo) glGenBuffers(1, &e->ibo);

        if (hasPos)
        {
            glBindBuffer(GL_ARRAY_BUFFER, e->vbo[0]);
            glBufferData(GL_ARRAY_BUFFER, vertexCount * 3 * (GLsizeiptr)sizeof(GLfloat),
                         posPtr, sDynamicCacheHint ? GL_DYNAMIC_DRAW : GL_STATIC_DRAW);
            glVertexAttribPointer(ATTRIB_LOCATION_POSITION, 3, GL_FLOAT, GL_FALSE, 0, 0);
            uploads++;
            uploadBytes += vertexCount * 3 * (int)sizeof(GLfloat);
        }

        if (hasNorm)
        {
            glBindBuffer(GL_ARRAY_BUFFER, e->vbo[1]);
            glBufferData(GL_ARRAY_BUFFER, vertexCount * 3 * (GLsizeiptr)sizeof(GLfloat),
                         normPtr, sDynamicCacheHint ? GL_DYNAMIC_DRAW : GL_STATIC_DRAW);
            glVertexAttribPointer(ATTRIB_LOCATION_NORMAL, 3, GL_FLOAT, GL_FALSE, 0, 0);
            uploads++;
            uploadBytes += vertexCount * 3 * (int)sizeof(GLfloat);
        }

        if (hasColor)
        {
            glBindBuffer(GL_ARRAY_BUFFER, e->vbo[2]);
            if (colorTypeKey == GL_FLOAT)
            {
                glBufferData(GL_ARRAY_BUFFER, vertexCount * 4 * (GLsizeiptr)sizeof(GLfloat),
                             colorPtr, sDynamicCacheHint ? GL_DYNAMIC_DRAW : GL_STATIC_DRAW);
                glVertexAttribPointer(ATTRIB_LOCATION_COLOR, 4, GL_FLOAT, GL_FALSE, 0, 0);
                uploadBytes += vertexCount * 4 * (int)sizeof(GLfloat);
            }
            else
            {
                glBufferData(GL_ARRAY_BUFFER, vertexCount * 4 * (GLsizeiptr)sizeof(GLubyte),
                             colorPtr, sDynamicCacheHint ? GL_DYNAMIC_DRAW : GL_STATIC_DRAW);
                glVertexAttribPointer(ATTRIB_LOCATION_COLOR, 4, GL_UNSIGNED_BYTE, GL_TRUE, 0, 0);
                uploadBytes += vertexCount * 4 * (int)sizeof(GLubyte);
            }
            uploads++;
        }

        if (hasTC0)
        {
            glBindBuffer(GL_ARRAY_BUFFER, e->vbo[3]);
            glBufferData(GL_ARRAY_BUFFER, vertexCount * 2 * (GLsizeiptr)sizeof(GLfloat),
                         tc0Ptr, sDynamicCacheHint ? GL_DYNAMIC_DRAW : GL_STATIC_DRAW);
            glVertexAttribPointer(ATTRIB_LOCATION_TEXCOORD0, 2, GL_FLOAT, GL_FALSE, 0, 0);
            uploads++;
            uploadBytes += vertexCount * 2 * (int)sizeof(GLfloat);
        }

        if (hasTC1)
        {
            glBindBuffer(GL_ARRAY_BUFFER, e->vbo[4]);
            glBufferData(GL_ARRAY_BUFFER, vertexCount * 2 * (GLsizeiptr)sizeof(GLfloat),
                         tc1Ptr, sDynamicCacheHint ? GL_DYNAMIC_DRAW : GL_STATIC_DRAW);
            glVertexAttribPointer(ATTRIB_LOCATION_TEXCOORD1, 2, GL_FLOAT, GL_FALSE, 0, 0);
            uploads++;
            uploadBytes += vertexCount * 2 * (int)sizeof(GLfloat);
        }

        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, e->ibo);
        if (type == GL_UNSIGNED_INT)
        {
            glBufferData(GL_ELEMENT_ARRAY_BUFFER, count * (GLsizeiptr)sizeof(GLuint),
                         indices, sDynamicCacheHint ? GL_DYNAMIC_DRAW : GL_STATIC_DRAW);
            uploadBytes += count * (int)sizeof(GLuint);
        }
        else
        {
            if (count > sIdxConvertBufCap)
            {
                int newCap = count > sIdxConvertBufCap * 2 ? count : sIdxConvertBufCap * 2;
                if (newCap < 256) newCap = 256;
                free(sIdxConvertBuf);
                sIdxConvertBuf = (GLuint*)malloc(newCap * sizeof(GLuint));
                sIdxConvertBufCap = newCap;
            }
            const GLushort* src = (const GLushort*)indices;
            for (GLsizei i = 0; i < count; i++)
                sIdxConvertBuf[i] = (GLuint)src[i];

            glBufferData(GL_ELEMENT_ARRAY_BUFFER, count * (GLsizeiptr)sizeof(GLuint),
                         sIdxConvertBuf, sDynamicCacheHint ? GL_DYNAMIC_DRAW : GL_STATIC_DRAW);
            uploadBytes += count * (int)sizeof(GLuint);
        }
        uploads++;

        e->pos_ptr = posPtr;
        e->norm_ptr = normPtr;
        e->color_ptr = colorPtr;
        e->tc0_ptr = tc0Ptr;
        e->tc1_ptr = tc1Ptr;
        e->idx_ptr = indices;
        e->mode = mode;
        e->first = 0;
        e->vtx_count = vertexCount;
        e->idx_count = (int)count;
        e->idx_type = (int)type;
        e->attrib_mask = attribMask;
        e->color_type = colorTypeKey;
        e->signature = 0;
        e->dirty_skin_attributes = 0;
        e->dynamic = sDynamicCacheHint;
        e->lru_tick = ++sDCTick;
        e->valid = 1;
    }

    // ── DRAW ─────────────────────────────────────────────────────────
    glDrawElements(mode, count, GL_UNSIGNED_INT, 0);

    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);

    // Restore all attribs for the interleaved path (immediate mode)
    RestoreAllAttribs();

    // ── Profiling counters ───────────────────────────────────────────
    gDrawCallsThisFrame++;
    gVerticesThisFrame += vertexCount;
    gBufferUploadsThisFrame += uploads;
    gBufferUploadBytesThisFrame += uploadBytes;
}

void CompatGL_DrawArrays(GLenum mode, GLint first, GLsizei count)
{
    // Sync vertex color state to shader (only mark dirty on change)
    extern ModernGLState gModernGLState;
    if (gModernGLState.useVertexColor != gVertexArrayState.colorArrayEnabled)
    {
        gModernGLState.useVertexColor = gVertexArrayState.colorArrayEnabled;
        gModernGLState.dirtyFlags |= MODERNGL_DIRTY_MATERIAL;
    }

    // Update shader state before drawing
    extern void CompatGL_UpdateShaderState(void);
    CompatGL_UpdateShaderState();

    // ── Determine which attributes are provided ──────────────────────
    Boolean hasPos   = gVertexArrayState.vertexArrayEnabled && gVertexArrayState.vertexPointer;
    Boolean hasNorm  = gVertexArrayState.normalArrayEnabled && gVertexArrayState.normalPointer;
    Boolean hasColor = gVertexArrayState.colorArrayEnabled  && gVertexArrayState.colorPointer;
    Boolean hasTC0   = gVertexArrayState.texCoordArrayEnabled[0] && gVertexArrayState.texCoordPointers[0];
    Boolean hasTC1   = gVertexArrayState.texCoordArrayEnabled[1] && gVertexArrayState.texCoordPointers[1];

    uint8_t attribMask = (1u << ATTRIB_LOCATION_POSITION);
    if (hasNorm)  attribMask |= (1u << ATTRIB_LOCATION_NORMAL);
    if (hasColor) attribMask |= (1u << ATTRIB_LOCATION_COLOR);
    if (hasTC0)   attribMask |= (1u << ATTRIB_LOCATION_TEXCOORD0);
    if (hasTC1)   attribMask |= (1u << ATTRIB_LOCATION_TEXCOORD1);

    const void *posPtr   = gVertexArrayState.vertexPointer;
    const void *normPtr  = hasNorm  ? gVertexArrayState.normalPointer       : NULL;
    const void *colorPtr = hasColor ? gVertexArrayState.colorPointer        : NULL;
    const void *tc0Ptr   = hasTC0   ? gVertexArrayState.texCoordPointers[0] : NULL;
    const void *tc1Ptr   = hasTC1   ? gVertexArrayState.texCoordPointers[1] : NULL;
    GLenum colorTypeKey = hasColor ? gVertexArrayState.colorType : 0;
    uint64_t signature = HashDrawArrayData(first, count, hasPos, hasNorm, hasColor, hasTC0, hasTC1);

    SyncAttribEnables(attribMask);

    int uploads = 0;
    int uploadBytes = 0;
    int cacheIdx = -1;
    Boolean forceCacheMiss = ForceCacheMisses();
    const int firstSlot = DrawCacheSet(posPtr, NULL, signature);
    gCacheLookupsThisFrame++;
    if (!forceCacheMiss)
    {
        for (int ci = firstSlot; ci < firstSlot + DRAW_CACHE_WAYS; ci++)
        {
            DrawCacheEntry *e = &sDC[ci];
            if (e->valid &&
                e->idx_ptr == NULL &&
                e->pos_ptr == posPtr && e->norm_ptr == normPtr &&
                e->color_ptr == colorPtr && e->tc0_ptr == tc0Ptr &&
                e->tc1_ptr == tc1Ptr &&
                e->mode == mode && e->first == first &&
                e->vtx_count == (int)count && e->idx_count == 0 &&
                e->idx_type == 0 &&
                e->attrib_mask == attribMask && e->color_type == colorTypeKey &&
                e->signature == signature && e->dynamic == sDynamicCacheHint)
            {
                cacheIdx = ci;
                break;
            }
        }
    }

    if (cacheIdx >= 0)
    {
        DrawCacheEntry *e = &sDC[cacheIdx];
        e->lru_tick = ++sDCTick;
        gCacheHitsThisFrame++;

        if (hasPos)
        {
            glBindBuffer(GL_ARRAY_BUFFER, e->vbo[0]);
            glVertexAttribPointer(ATTRIB_LOCATION_POSITION, 3, GL_FLOAT, GL_FALSE, 0, 0);
        }
        if (hasNorm)
        {
            glBindBuffer(GL_ARRAY_BUFFER, e->vbo[1]);
            glVertexAttribPointer(ATTRIB_LOCATION_NORMAL, 3, GL_FLOAT, GL_FALSE, 0, 0);
        }
        if (hasColor)
        {
            glBindBuffer(GL_ARRAY_BUFFER, e->vbo[2]);
            if (colorTypeKey == GL_FLOAT)
                glVertexAttribPointer(ATTRIB_LOCATION_COLOR, 4, GL_FLOAT, GL_FALSE, 0, 0);
            else
                glVertexAttribPointer(ATTRIB_LOCATION_COLOR, 4, GL_UNSIGNED_BYTE, GL_TRUE, 0, 0);
        }
        if (hasTC0)
        {
            glBindBuffer(GL_ARRAY_BUFFER, e->vbo[3]);
            glVertexAttribPointer(ATTRIB_LOCATION_TEXCOORD0, 2, GL_FLOAT, GL_FALSE, 0, 0);
        }
        if (hasTC1)
        {
            glBindBuffer(GL_ARRAY_BUFFER, e->vbo[4]);
            glVertexAttribPointer(ATTRIB_LOCATION_TEXCOORD1, 2, GL_FLOAT, GL_FALSE, 0, 0);
        }
    }
    else
    {
        gCacheMissesThisFrame++;
        int evict = firstSlot;
        uint64_t oldest = UINT64_MAX;
        for (int ci = firstSlot; ci < firstSlot + DRAW_CACHE_WAYS; ci++)
        {
            if (!sDC[ci].valid) { evict = ci; break; }
            if (sDC[ci].lru_tick < oldest) { oldest = sDC[ci].lru_tick; evict = ci; }
        }

        DrawCacheEntry *e = &sDC[evict];
        if (e->valid)
            gCacheEvictionsThisFrame++;

        if (!e->vbo[0]) glGenBuffers(5, e->vbo);

        if (hasPos)
        {
            const GLfloat* src = (const GLfloat*)gVertexArrayState.vertexPointer + first * 3;
            glBindBuffer(GL_ARRAY_BUFFER, e->vbo[0]);
            glBufferData(GL_ARRAY_BUFFER, count * 3 * (GLsizeiptr)sizeof(GLfloat),
                         src, GL_STATIC_DRAW);
            glVertexAttribPointer(ATTRIB_LOCATION_POSITION, 3, GL_FLOAT, GL_FALSE, 0, 0);
            uploads++;
            uploadBytes += count * 3 * (int)sizeof(GLfloat);
        }

        if (hasNorm)
        {
            const GLfloat* src = (const GLfloat*)gVertexArrayState.normalPointer + first * 3;
            glBindBuffer(GL_ARRAY_BUFFER, e->vbo[1]);
            glBufferData(GL_ARRAY_BUFFER, count * 3 * (GLsizeiptr)sizeof(GLfloat),
                         src, GL_DYNAMIC_DRAW);
            glVertexAttribPointer(ATTRIB_LOCATION_NORMAL, 3, GL_FLOAT, GL_FALSE, 0, 0);
            uploads++;
            uploadBytes += count * 3 * (int)sizeof(GLfloat);
        }

        if (hasColor)
        {
            glBindBuffer(GL_ARRAY_BUFFER, e->vbo[2]);
            if (gVertexArrayState.colorType == GL_FLOAT)
            {
                const GLfloat* src = (const GLfloat*)gVertexArrayState.colorPointer + first * 4;
                glBufferData(GL_ARRAY_BUFFER, count * 4 * (GLsizeiptr)sizeof(GLfloat),
                             src, GL_STATIC_DRAW);
                glVertexAttribPointer(ATTRIB_LOCATION_COLOR, 4, GL_FLOAT, GL_FALSE, 0, 0);
                uploadBytes += count * 4 * (int)sizeof(GLfloat);
            }
            else if (gVertexArrayState.colorType == GL_UNSIGNED_BYTE)
            {
                const GLubyte* src = (const GLubyte*)gVertexArrayState.colorPointer + first * 4;
                glBufferData(GL_ARRAY_BUFFER, count * 4 * (GLsizeiptr)sizeof(GLubyte),
                             src, GL_STATIC_DRAW);
                glVertexAttribPointer(ATTRIB_LOCATION_COLOR, 4, GL_UNSIGNED_BYTE, GL_TRUE, 0, 0);
                uploadBytes += count * 4 * (int)sizeof(GLubyte);
            }
            uploads++;
        }

        if (hasTC0)
        {
            const GLfloat* src = (const GLfloat*)gVertexArrayState.texCoordPointers[0] + first * 2;
            glBindBuffer(GL_ARRAY_BUFFER, e->vbo[3]);
            glBufferData(GL_ARRAY_BUFFER, count * 2 * (GLsizeiptr)sizeof(GLfloat),
                         src, GL_DYNAMIC_DRAW);
            glVertexAttribPointer(ATTRIB_LOCATION_TEXCOORD0, 2, GL_FLOAT, GL_FALSE, 0, 0);
            uploads++;
            uploadBytes += count * 2 * (int)sizeof(GLfloat);
        }

        if (hasTC1)
        {
            const GLfloat* src = (const GLfloat*)gVertexArrayState.texCoordPointers[1] + first * 2;
            glBindBuffer(GL_ARRAY_BUFFER, e->vbo[4]);
            glBufferData(GL_ARRAY_BUFFER, count * 2 * (GLsizeiptr)sizeof(GLfloat),
                         src, GL_DYNAMIC_DRAW);
            glVertexAttribPointer(ATTRIB_LOCATION_TEXCOORD1, 2, GL_FLOAT, GL_FALSE, 0, 0);
            uploads++;
            uploadBytes += count * 2 * (int)sizeof(GLfloat);
        }

        e->pos_ptr = posPtr;
        e->norm_ptr = normPtr;
        e->color_ptr = colorPtr;
        e->tc0_ptr = tc0Ptr;
        e->tc1_ptr = tc1Ptr;
        e->idx_ptr = NULL;
        e->mode = mode;
        e->first = first;
        e->vtx_count = (int)count;
        e->idx_count = 0;
        e->idx_type = 0;
        e->attrib_mask = attribMask;
        e->color_type = colorTypeKey;
        e->signature = signature;
        e->dynamic = sDynamicCacheHint;
        e->lru_tick = ++sDCTick;
        e->valid = 1;
    }

    // ── DRAW (no index buffer) ───────────────────────────────────────
    glDrawArrays(mode, 0, count);

    glBindBuffer(GL_ARRAY_BUFFER, 0);

    // Restore all attribs for the interleaved path (immediate mode)
    RestoreAllAttribs();

    // ── Profiling counters ───────────────────────────────────────────
    gDrawCallsThisFrame++;
    gVerticesThisFrame += count;
    gBufferUploadsThisFrame += uploads;
    gBufferUploadBytesThisFrame += uploadBytes;
}

#endif // __EMSCRIPTEN__ || __ANDROID__
