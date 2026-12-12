// GLES3Compat.c
// GLES3/WebGL2 compatibility layer – replaces legacy OpenGL 1.x calls.
// Compiled for Emscripten/WebAssembly and Android GLES builds.

#if defined(__EMSCRIPTEN__) || defined(__ANDROID__)

// Include the native GLES3 headers BEFORE gles3compat.h so that our
// GLES3_* wrapper functions can call the real GL entry points without
// being caught by the macros we define in gles3compat.h.
#include <GLES3/gl3.h>
#include "GLQuadBuffer.h"
#include "GLSmallVertexCache.h"
#include "GLWireframe.h"

static GLboolean gWireframe;

#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>

// Ensure M_PI is available (not guaranteed by all compilers/platforms)
#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif
#include <stddef.h>   // offsetof
#include <stdio.h>    // printf fallback
#include "../Headers/profiling.h"
#include "GLDepthProbe.h"
#include "RenderCacheLookup.h"

static GLDepthProbe gDepthProbe[2];
static bool gDepthWriteEnabled = true;

GLboolean GLES3_IsDepthBlocked(int eye, const GLint viewport[4], GLint x, GLint y, GLfloat depth, GLboolean sample)
{
    return GLDepthProbeBlocked(&gDepthProbe[eye], viewport, x, y, depth, sample, gDepthWriteEnabled);
}

void GLES3_DisposeDepthProbe(void)
{
    GLDepthProbeDispose(&gDepthProbe[0]);
    GLDepthProbeDispose(&gDepthProbe[1]);
}

// Pull in our own constant/type definitions without the macros
// (gles3compat.h is NOT included here; this file is the implementation
//  and needs direct access to native GL names).
#define GL_MODELVIEW              0x1700
#define GL_PROJECTION             0x1701
#define GL_QUADS                  0x0007
#define GL_QUAD_STRIP             0x0008
#define GL_POLYGON                0x0009
#define GL_LIGHTING               0x0B50
#define GL_LIGHT0                 0x4000
#define GL_LIGHT1                 0x4001
#define GL_LIGHT2                 0x4002
#define GL_LIGHT3                 0x4003
#define GL_FOG                    0x0B60
#define GL_NORMALIZE              0x0BA1
#define GL_COLOR_MATERIAL         0x0B57
#define GL_TEXTURE_GEN_S          0x0C60
#define GL_TEXTURE_GEN_T          0x0C61
#define GL_RESCALE_NORMAL         0x803A
#define GL_ALPHA_TEST             0x0BC0
#define GL_NEVER                  0x0200
#define GL_LESS                   0x0201
#define GL_EQUAL                  0x0202
#define GL_LEQUAL                 0x0203
#define GL_GREATER                0x0204
#define GL_NOTEQUAL               0x0205
#define GL_GEQUAL                 0x0206
#define GL_ALWAYS                 0x0207
#define GL_VERTEX_ARRAY           0x8074
#define GL_NORMAL_ARRAY           0x8075
#define GL_COLOR_ARRAY            0x8076
#define GL_TEXTURE_COORD_ARRAY    0x8078
#define GL_POSITION               0x1203
#define GL_AMBIENT                0x1200
#define GL_DIFFUSE                0x1201
#define GL_LIGHT_MODEL_AMBIENT    0x0B53
#define GL_FOG_MODE               0x0B65
#define GL_FOG_DENSITY            0x0B62
#define GL_FOG_START              0x0B63
#define GL_FOG_END                0x0B64
#define GL_FOG_COLOR              0x0B66
#define GL_LINEAR                 0x2601
#define GL_EXP                    0x0800
#define GL_EXP2                   0x0801
#define GL_FOG_HINT               0x0C54
#define GL_PROJECTION_MATRIX      0x0BA7
#define GL_MODELVIEW_MATRIX       0x0BA6
#define GL_CURRENT_COLOR          0x0B00
#define GL_BLEND_SRC_COMPAT       0x0BE1
#define GL_BLEND_DST_COMPAT       0x0BE0
#define GL_TEXTURE_2D_COMPAT      0x0DE1  // same value as GL_TEXTURE_2D; used as a legacy enable cap

//=============================================================
// GLSL ES 3.00 shaders
//=============================================================

static const char* kVertSrc =
"#version 300 es\n"
"uniform mat4 u_proj;\n"
"uniform mat4 u_mv;\n"
"uniform mat4 u_texMatrix;\n"
"uniform bool u_lighting;\n"
"uniform vec4 u_ambient;\n"
"uniform int  u_nLights;\n"
"uniform vec3 u_lightDir[4];\n"
"uniform vec4 u_lightDiff[4];\n"
"uniform bool u_fog;\n"
"uniform int  u_fogMode;\n"
"uniform float u_fogDensity;\n"
"uniform float u_fogStart;\n"
"uniform float u_fogEnd;\n"
"layout(location=0) in vec3 a_pos;\n"
"layout(location=1) in vec3 a_norm;\n"
"layout(location=2) in vec4 a_color;\n"
"layout(location=3) in vec2 a_uv;\n"
"out vec4 v_color;\n"
"out vec2 v_uv;\n"
"out float v_fog;\n"
"void main(){\n"
"  vec4 ep = u_mv * vec4(a_pos,1.0);\n"
"  gl_Position = u_proj * ep;\n"
"  vec4 base = a_color;\n"
"  if(u_lighting){\n"
"    vec3 n = normalize(mat3(u_mv) * a_norm);\n"
"    vec4 lit = u_ambient * base;\n"
"    for(int i=0;i<4;i++){\n"
"      if(i<u_nLights){\n"
"        float d=max(dot(n,normalize(u_lightDir[i])),0.0);\n"
"        lit+=vec4(d*u_lightDiff[i].rgb*base.rgb,0.0);\n"
"      }\n"
"    }\n"
"    v_color=vec4(clamp(lit.rgb,0.0,1.0),base.a);\n"
"  } else {\n"
"    v_color=base;\n"
"  }\n"
"  v_uv=(u_texMatrix*vec4(a_uv,0.0,1.0)).xy;\n"
"  if(u_fog){\n"
"    float dist=abs(ep.z);\n"
"    if(u_fogMode==1){\n"   // GL_LINEAR
"      v_fog=clamp((u_fogEnd-dist)/max(u_fogEnd-u_fogStart,0.0001),0.0,1.0);\n"
"    } else if(u_fogMode==2){\n"  // GL_EXP
"      v_fog=exp(-u_fogDensity*dist);\n"
"    } else {\n"            // GL_EXP2
"      float fd=u_fogDensity*dist;\n"
"      v_fog=exp(-fd*fd);\n"
"    }\n"
"  } else {\n"
"    v_fog=1.0;\n"
"  }\n"
"}\n";

static const char* kFragSrc =
"#version 300 es\n"
"precision mediump float;\n"
"uniform sampler2D u_tex;\n"
"uniform bool u_useTex;\n"
"uniform vec4 u_fogColor;\n"
"uniform bool u_alphaTest;\n"
"uniform int u_alphaFunc;\n"
"uniform float u_alphaRef;\n"
"in vec4 v_color;\n"
"in vec2 v_uv;\n"
"in float v_fog;\n"
"out vec4 fragColor;\n"
"void main(){\n"
"  vec4 c;\n"
"  if(u_useTex){\n"
"    c=v_color*texture(u_tex,v_uv);\n"
"  } else {\n"
"    c=v_color;\n"
"  }\n"
"  if(u_alphaTest){\n"
"    float a = c.a;\n"
"    if      (u_alphaFunc == 0) discard; // NEVER\n"
"    else if (u_alphaFunc == 1 && a >= u_alphaRef) discard; // LESS\n"
"    else if (u_alphaFunc == 2 && a != u_alphaRef) discard; // EQUAL\n"
"    else if (u_alphaFunc == 3 && a >  u_alphaRef) discard; // LEQUAL\n"
"    else if (u_alphaFunc == 4 && a <= u_alphaRef) discard; // GREATER\n"
"    else if (u_alphaFunc == 5 && a == u_alphaRef) discard; // NOTEQUAL\n"
"    else if (u_alphaFunc == 6 && a <  u_alphaRef) discard; // GEQUAL\n"
"    else if (u_alphaFunc == 7) {} // ALWAYS\n"
"  } else {\n"
"    if(c.a==0.0) discard;\n"
"  }\n"
"  c.rgb=mix(u_fogColor.rgb,c.rgb,v_fog);\n"
"  fragColor=c;\n"
"}\n";

//=============================================================
// GL objects
//=============================================================

static GLuint gProgram   = 0;
static GLuint gVAO       = 0;
static GLuint gImmVBO    = 0;   // VBO for immediate mode vertex data
static GLQuadBuffer gImmQuads;
static GLuint gArrayVBO  = 0;   // reserved (was streaming draw path, now unused)
static GLuint gArrayEBO  = 0;   // reserved (was streaming draw path, now unused)
static size_t gImmVBOSize   = 0;
static size_t gArrayVBOSize = 0;
static size_t gArrayEBOSize = 0;

// Uniform locations
static GLint uProj, uMV, uTexMatrix, uLighting, uAmbient, uNLights;
static GLint uLightDir[4], uLightDiff[4];
static GLint uFog, uFogMode, uFogDensity, uFogStart, uFogEnd, uFogColor;
static GLint uUseTex, uTex;
static GLint uAlphaTest, uAlphaFunc, uAlphaRef;

#define B2_UDIRTY_MATRIX    (1u << 0)
#define B2_UDIRTY_COLOR     (1u << 1)
#define B2_UDIRTY_LIGHTING  (1u << 2)
#define B2_UDIRTY_FOG       (1u << 3)
#define B2_UDIRTY_ALPHATEST (1u << 4)
#define B2_UDIRTY_TEXTURE   (1u << 5)
#define B2_UDIRTY_ALL       (0xFFu)

static unsigned int gUniformDirty = B2_UDIRTY_ALL;

//=============================================================
// Draw cache – LRU, keyed by client-array pointers
//=============================================================
// Static geometry (models, tiles) that never changes after loading can be
// cached on the GPU indefinitely.  Dynamic geometry (skeletons, terrain,
// water, fences, snake) marks changed client arrays dirty so only those
// ranges are refreshed before the next draw.

#if defined(__EMSCRIPTEN__)
#define B2_DRAW_CACHE_SIZE 1024
#else
#define B2_DRAW_CACHE_SIZE 256
#endif

typedef struct {
    const void *vert_ptr;   // gVertArrayPtr   (NULL if disabled)
    const void *norm_ptr;   // gNormArrayPtr   (NULL if disabled)
    const void *color_ptr;  // gColorArrayPtr  (NULL if disabled)
    const void *texc_ptr;   // gTexcArrayPtr   (NULL if disabled)
    const void *idx_ptr;    // indices pointer
    int         nVerts;
    int         nIdx;
    GLenum      idx_type;   // GL_UNSIGNED_SHORT or GL_UNSIGNED_INT
    uint8_t     attrib_mask;  // bit0=vert,bit1=norm,bit2=color,bit3=texc
    GLenum      color_type;   // GL_FLOAT or GL_UNSIGNED_BYTE; 0 = no color
    GLint       color_size;
    uint8_t     valid;
    uint8_t     dirtyBuffers;
    GLuint      vao;        // cached vertex array state for WebGL/GLES draws
    GLuint      vbo[4];     // position, normal, color, texcoord VBOs
    GLuint      ebo;        // index EBO
    uint64_t    lru_tick;
} B2DrawCacheEntry;

static B2DrawCacheEntry sB2DC[B2_DRAW_CACHE_SIZE];
static uint16_t sB2DrawHints[2 * B2_DRAW_CACHE_SIZE];
static uint64_t sB2DCTick = 0;
static int sForceCacheMiss = -1;

static int B2DrawCacheFind(
    const void *vertPtr,
    const void *normPtr,
    const void *colorPtr,
    const void *texcPtr,
    const void *indices,
    int nVerts,
    int count,
    GLenum type,
    uint8_t attribMask,
    GLenum colorType,
    GLint colorSize)
{
    unsigned bucket = RenderCacheLookupBucket(vertPtr, indices, 2 * B2_DRAW_CACHE_SIZE);
    int hint = sB2DrawHints[bucket];
    for (int offset = 0; offset < B2_DRAW_CACHE_SIZE; offset++) {
        int i = (hint + offset) % B2_DRAW_CACHE_SIZE;
        B2DrawCacheEntry *e = &sB2DC[i];
        if (e->valid &&
            e->vert_ptr   == vertPtr   && e->norm_ptr   == normPtr  &&
            e->color_ptr  == colorPtr  && e->texc_ptr   == texcPtr  &&
            e->idx_ptr    == indices   &&
            e->nVerts     == nVerts    && e->nIdx       == count &&
            e->idx_type   == type      &&
            e->attrib_mask == attribMask &&
            e->color_type == colorType && e->color_size == colorSize)
        {
            sB2DrawHints[bucket] = i;
            return i;
        }
    }
    return -1;
}

static int B2DrawCacheFindLRU(void)
{
    if (!sB2DC[0].valid) return 0;

    int best = 0;
    uint64_t best_tick = sB2DC[0].lru_tick;
    for (int i = 1; i < B2_DRAW_CACHE_SIZE; i++) {
        if (!sB2DC[i].valid) return i;
        if (sB2DC[i].lru_tick < best_tick) {
            best_tick = sB2DC[i].lru_tick;
            best = i;
        }
    }
    return best;
}

//=============================================================
// Matrix stack (software, column-major like OpenGL)
//=============================================================

#define MATRIX_STACK_DEPTH 32
typedef float Mat4[16];

static int   gMatMode        = GL_MODELVIEW;
static Mat4  gMVStack[MATRIX_STACK_DEPTH];
static int   gMVTop          = 0;
static Mat4  gProjStack[MATRIX_STACK_DEPTH];
static int   gProjTop        = 0;
static Mat4  gTexStack[MATRIX_STACK_DEPTH];
static int   gTexTop         = 0;

static inline Mat4* CurMat(void)
{
    if (gMatMode == GL_PROJECTION) return &gProjStack[gProjTop];
    if (gMatMode == GL_TEXTURE)    return &gTexStack[gTexTop];
    return &gMVStack[gMVTop];
}

static void MatIdentity(float* m)
{
    memset(m, 0, 16 * sizeof(float));
    m[0] = m[5] = m[10] = m[15] = 1.0f;
}

// C = A * B  (column-major 4x4)
static void MatMul(const float* A, const float* B, float* C)
{
    float tmp[16];
    for (int col = 0; col < 4; col++) {
        for (int row = 0; row < 4; row++) {
            float v = 0;
            for (int k = 0; k < 4; k++)
                v += A[k*4+row] * B[col*4+k];
            tmp[col*4+row] = v;
        }
    }
    memcpy(C, tmp, 16 * sizeof(float));
}

// Multiply current matrix by M in-place: cur = cur * M
static void MatMulCur(const float* M)
{
    float* c = *CurMat();
    float tmp[16];
    MatMul(c, M, tmp);
    memcpy(c, tmp, 16 * sizeof(float));
    gUniformDirty |= B2_UDIRTY_MATRIX;
}

//=============================================================
// Lighting state
//=============================================================

static bool  gLightingEnabled    = false;
static bool  gLightEnabled[4]    = {false,false,false,false};
static float gLightDir[4][3];    // eye-space direction
static float gLightDiff[4][4];
static float gAmbientColor[4]    = {0.2f,0.2f,0.2f,1.0f};
// Number of active lights is computed dynamically in UploadUniforms()

//=============================================================
// Fog state
//=============================================================

static bool  gFogEnabled   = false;
static int   gFogMode      = GL_LINEAR;
static float gFogDensity   = 1.0f;
static float gFogStart     = 0.0f;
static float gFogEnd       = 1.0f;
static float gFogColorVal[4] = {0,0,0,0};

//=============================================================
// Miscellaneous state
//=============================================================

static bool  gNormalizeEnabled      = false;
static bool  gColorMaterialEnabled  = false;
static bool  gTexture2DEnabled      = false;
static bool  gTexGenSEnabled        = false;
static bool  gTexGenTEnabled        = false;
static bool  gBlendEnabled          = false;
static bool  gCullFaceEnabled       = false;
static bool  gDepthTestEnabled      = false;
static bool  gAlphaTestEnabled      = false;
static int   gAlphaFuncVal          = GL_ALWAYS;
static float gAlphaRefVal           = 0.0f;
static GLenum gBlendSrcFactor       = GL_ONE;
static GLenum gBlendDstFactor       = GL_ZERO;
static float gCurrentColor[4]       = {1,1,1,1};
static float gCurrentNormal[3]      = {0,0,1};
static float gCurrentTexCoord[2]    = {0,0};

//=============================================================
// Client array state
//=============================================================

static bool         gVertArrayEnabled   = false;
static bool         gNormArrayEnabled   = false;
static bool         gColorArrayEnabled  = false;
static bool         gTexcArrayEnabled   = false;
static const void*  gVertArrayPtr       = NULL;
static const void*  gNormArrayPtr       = NULL;
static const void*  gColorArrayPtr      = NULL;
static GLenum       gColorArrayType     = GL_FLOAT;
static GLint        gColorArraySize     = 4;
static const void*  gTexcArrayPtr       = NULL;
static int          gClientActiveUnit   = 0;  // texture unit for ClientActiveTexture
// Vertex count hint set by callers via GLES3_SetVertexCount() to avoid O(count)
// index scan in GLES3_DrawElements.
static GLsizei      gVertexCountHint    = 0;

static bool ForceCacheMisses(void)
{
    if (sForceCacheMiss < 0)
    {
        const char* value = getenv("PANGEA_FORCE_CACHE_MISS");
        sForceCacheMiss = value && value[0] && value[0] != '0';
    }
    return sForceCacheMiss != 0;
}

static void SetNativeCapability(GLenum cap, bool enabled, bool* current)
{
    if (*current == enabled)
    {
        return;
    }

    *current = enabled;

    if (enabled)
    {
        glEnable(cap);
    }
    else
    {
        glDisable(cap);
    }
}

static void SetUniformFlagCapability(bool enabled, bool* current, unsigned int dirtyFlag)
{
    if (*current == enabled)
    {
        return;
    }

    *current = enabled;
    gUniformDirty |= dirtyFlag;
}

//=============================================================
// Immediate mode
//=============================================================

#define IM_MAX_VERTS 8192

typedef struct {
    float x,  y,  z;
    float nx, ny, nz;
    float r,  g,  b,  a;
    float u,  v;
} IMVert;

static IMVert  gIMBuf[IM_MAX_VERTS];
static int     gIMCount  = 0;
static GLenum  gIMMode   = 0;

//=============================================================
// Helper: upload uniforms and set up vertex attribs before draw
//=============================================================

static void UploadUniforms(void)
{
    if (gUniformDirty & B2_UDIRTY_MATRIX) {
        glUniformMatrix4fv(uMV,        1, GL_FALSE, gMVStack[gMVTop]);
        glUniformMatrix4fv(uProj,      1, GL_FALSE, gProjStack[gProjTop]);
        glUniformMatrix4fv(uTexMatrix, 1, GL_FALSE, gTexStack[gTexTop]);
        gUniformDirty &= ~B2_UDIRTY_MATRIX;
    }

    if (gUniformDirty & B2_UDIRTY_LIGHTING) {
        glUniform1i(uLighting, gLightingEnabled ? 1 : 0);
        glUniform4fv(uAmbient, 1, gAmbientColor);

        int n = 0;
        for (int i = 0; i < 4; i++) {
            if (gLightEnabled[i]) {
                glUniform3fv(uLightDir[n],  1, gLightDir[i]);
                glUniform4fv(uLightDiff[n], 1, gLightDiff[i]);
                n++;
            }
        }
        glUniform1i(uNLights, n);
        gUniformDirty &= ~B2_UDIRTY_LIGHTING;
    }

    if (gUniformDirty & B2_UDIRTY_FOG) {
        glUniform1i(uFog, gFogEnabled ? 1 : 0);
        if (gFogEnabled) {
            int mappedMode = 1; // GL_LINEAR
            if (gFogMode == GL_EXP)  mappedMode = 2;
            if (gFogMode == GL_EXP2) mappedMode = 3;
            glUniform1i(uFogMode, mappedMode);
            glUniform1f(uFogDensity, gFogDensity);
            glUniform1f(uFogStart,   gFogStart);
            glUniform1f(uFogEnd,     gFogEnd);
            glUniform4fv(uFogColor, 1, gFogColorVal);
        }
        gUniformDirty &= ~B2_UDIRTY_FOG;
    }

    if (gUniformDirty & B2_UDIRTY_TEXTURE) {
        glUniform1i(uUseTex, gTexture2DEnabled ? 1 : 0);
        glUniform1i(uTex, 0);
        gUniformDirty &= ~B2_UDIRTY_TEXTURE;
    }

    if (gUniformDirty & B2_UDIRTY_ALPHATEST) {
        glUniform1i(uAlphaTest, gAlphaTestEnabled ? 1 : 0);
        if (gAlphaTestEnabled) {
            int af = 7; // ALWAYS
            if      (gAlphaFuncVal == GL_NEVER)    af = 0;
            else if (gAlphaFuncVal == GL_LESS)     af = 1;
            else if (gAlphaFuncVal == GL_EQUAL)    af = 2;
            else if (gAlphaFuncVal == GL_LEQUAL)   af = 3;
            else if (gAlphaFuncVal == GL_GREATER)  af = 4;
            else if (gAlphaFuncVal == GL_NOTEQUAL) af = 5;
            else if (gAlphaFuncVal == GL_GEQUAL)   af = 6;
            glUniform1i(uAlphaFunc, af);
            glUniform1f(uAlphaRef,  gAlphaRefVal);
        }
        gUniformDirty &= ~B2_UDIRTY_ALPHATEST;
    }
}

//=============================================================
// Shader compilation helper
//=============================================================

static GLuint CompileShader(GLenum type, const char* src)
{
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &src, NULL);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[512];
        glGetShaderInfoLog(s, sizeof(log), NULL, log);
        // Can't call DoFatalAlert (circular dependency); emit to console via abort
        fprintf(stderr, "GLES3Compat shader error: %s\n", log);
        abort();
    }
    return s;
}

//=============================================================
// GLES3Compat_Init
//=============================================================

// Allow callers to provide the vertex count hint, avoiding the O(count)
// index scan in GLES3_DrawElements.  Call before glDrawElements.
void GLES3_SetVertexCount(GLsizei n)
{
    gVertexCountHint = n;
}

void GLES3Compat_Init(void)
{
    // Compile shaders
    GLuint vs = CompileShader(GL_VERTEX_SHADER,   kVertSrc);
    GLuint fs = CompileShader(GL_FRAGMENT_SHADER, kFragSrc);

    gProgram = glCreateProgram();
    glAttachShader(gProgram, vs);
    glAttachShader(gProgram, fs);
    glLinkProgram(gProgram);

    GLint ok = 0;
    glGetProgramiv(gProgram, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[512];
        glGetProgramInfoLog(gProgram, sizeof(log), NULL, log);
        fprintf(stderr, "GLES3Compat link error: %s\n", log);
        abort();
    }
    glDeleteShader(vs);
    glDeleteShader(fs);

    // Fetch uniform locations
    uProj        = glGetUniformLocation(gProgram, "u_proj");
    uMV          = glGetUniformLocation(gProgram, "u_mv");
    uTexMatrix   = glGetUniformLocation(gProgram, "u_texMatrix");
    uLighting    = glGetUniformLocation(gProgram, "u_lighting");
    uAmbient     = glGetUniformLocation(gProgram, "u_ambient");
    uNLights     = glGetUniformLocation(gProgram, "u_nLights");
    uLightDir[0] = glGetUniformLocation(gProgram, "u_lightDir[0]");
    uLightDir[1] = glGetUniformLocation(gProgram, "u_lightDir[1]");
    uLightDir[2] = glGetUniformLocation(gProgram, "u_lightDir[2]");
    uLightDir[3] = glGetUniformLocation(gProgram, "u_lightDir[3]");
    uLightDiff[0]= glGetUniformLocation(gProgram, "u_lightDiff[0]");
    uLightDiff[1]= glGetUniformLocation(gProgram, "u_lightDiff[1]");
    uLightDiff[2]= glGetUniformLocation(gProgram, "u_lightDiff[2]");
    uLightDiff[3]= glGetUniformLocation(gProgram, "u_lightDiff[3]");
    uFog         = glGetUniformLocation(gProgram, "u_fog");
    uFogMode     = glGetUniformLocation(gProgram, "u_fogMode");
    uFogDensity  = glGetUniformLocation(gProgram, "u_fogDensity");
    uFogStart    = glGetUniformLocation(gProgram, "u_fogStart");
    uFogEnd      = glGetUniformLocation(gProgram, "u_fogEnd");
    uFogColor    = glGetUniformLocation(gProgram, "u_fogColor");
    uUseTex      = glGetUniformLocation(gProgram, "u_useTex");
    uTex         = glGetUniformLocation(gProgram, "u_tex");
    uAlphaTest   = glGetUniformLocation(gProgram, "u_alphaTest");
    uAlphaFunc   = glGetUniformLocation(gProgram, "u_alphaFunc");
    uAlphaRef    = glGetUniformLocation(gProgram, "u_alphaRef");

    // Create VAO and immediate-mode VBO
    glGenVertexArrays(1, &gVAO);
    glGenBuffers(1, &gImmVBO);
    glGenBuffers(1, &gArrayVBO);
    glGenBuffers(1, &gArrayEBO);

    // Initialise matrix stacks to identity
    MatIdentity(gMVStack[0]);
    MatIdentity(gProjStack[0]);
    MatIdentity(gTexStack[0]);

    glUseProgram(gProgram);
    glBindVertexArray(gVAO);
}

//=============================================================
// glEnable / glDisable / glIsEnabled overrides
//=============================================================

void GLES3_Enable(GLenum cap)
{
    switch (cap)
    {
        case GL_BLEND:          SetNativeCapability(cap, true, &gBlendEnabled); return;
        case GL_CULL_FACE:      SetNativeCapability(cap, true, &gCullFaceEnabled); return;
        case GL_DEPTH_TEST:     SetNativeCapability(cap, true, &gDepthTestEnabled); return;
        case GL_LIGHTING:       SetUniformFlagCapability(true, &gLightingEnabled, B2_UDIRTY_LIGHTING); return;
        case GL_LIGHT0:         SetUniformFlagCapability(true, &gLightEnabled[0], B2_UDIRTY_LIGHTING); return;
        case GL_LIGHT1:         SetUniformFlagCapability(true, &gLightEnabled[1], B2_UDIRTY_LIGHTING); return;
        case GL_LIGHT2:         SetUniformFlagCapability(true, &gLightEnabled[2], B2_UDIRTY_LIGHTING); return;
        case GL_LIGHT3:         SetUniformFlagCapability(true, &gLightEnabled[3], B2_UDIRTY_LIGHTING); return;
        case GL_FOG:            SetUniformFlagCapability(true, &gFogEnabled, B2_UDIRTY_FOG); return;
        case GL_NORMALIZE:      gNormalizeEnabled = true; return;
        case GL_COLOR_MATERIAL: gColorMaterialEnabled = true; return;
        case GL_TEXTURE_GEN_S:  gTexGenSEnabled = true; return;
        case GL_TEXTURE_GEN_T:  gTexGenTEnabled = true; return;
        case GL_RESCALE_NORMAL: return;  // no-op
        case GL_ALPHA_TEST:     SetUniformFlagCapability(true, &gAlphaTestEnabled, B2_UDIRTY_ALPHATEST); return;
        case GL_TEXTURE_2D_COMPAT: SetUniformFlagCapability(true, &gTexture2DEnabled, B2_UDIRTY_TEXTURE); return;
        default: glEnable(cap); break;
    }
}

void GLES3_Disable(GLenum cap)
{
    switch (cap)
    {
        case GL_BLEND:          SetNativeCapability(cap, false, &gBlendEnabled); return;
        case GL_CULL_FACE:      SetNativeCapability(cap, false, &gCullFaceEnabled); return;
        case GL_DEPTH_TEST:     SetNativeCapability(cap, false, &gDepthTestEnabled); return;
        case GL_LIGHTING:       SetUniformFlagCapability(false, &gLightingEnabled, B2_UDIRTY_LIGHTING); return;
        case GL_LIGHT0:         SetUniformFlagCapability(false, &gLightEnabled[0], B2_UDIRTY_LIGHTING); return;
        case GL_LIGHT1:         SetUniformFlagCapability(false, &gLightEnabled[1], B2_UDIRTY_LIGHTING); return;
        case GL_LIGHT2:         SetUniformFlagCapability(false, &gLightEnabled[2], B2_UDIRTY_LIGHTING); return;
        case GL_LIGHT3:         SetUniformFlagCapability(false, &gLightEnabled[3], B2_UDIRTY_LIGHTING); return;
        case GL_FOG:            SetUniformFlagCapability(false, &gFogEnabled, B2_UDIRTY_FOG); return;
        case GL_NORMALIZE:      gNormalizeEnabled = false; return;
        case GL_COLOR_MATERIAL: gColorMaterialEnabled = false; return;
        case GL_TEXTURE_GEN_S:  gTexGenSEnabled = false; return;
        case GL_TEXTURE_GEN_T:  gTexGenTEnabled = false; return;
        case GL_RESCALE_NORMAL: return;
        case GL_ALPHA_TEST:     SetUniformFlagCapability(false, &gAlphaTestEnabled, B2_UDIRTY_ALPHATEST); return;
        case GL_TEXTURE_2D_COMPAT: SetUniformFlagCapability(false, &gTexture2DEnabled, B2_UDIRTY_TEXTURE); return;
        default: glDisable(cap); break;
    }
}

GLboolean GLES3_IsEnabled(GLenum cap)
{
    switch (cap)
    {
        case GL_BLEND:          return gBlendEnabled      ? GL_TRUE : GL_FALSE;
        case GL_CULL_FACE:      return gCullFaceEnabled   ? GL_TRUE : GL_FALSE;
        case GL_DEPTH_TEST:     return gDepthTestEnabled  ? GL_TRUE : GL_FALSE;
        case GL_LIGHTING:       return gLightingEnabled   ? GL_TRUE : GL_FALSE;
        case GL_FOG:            return gFogEnabled        ? GL_TRUE : GL_FALSE;
        case GL_NORMALIZE:      return gNormalizeEnabled  ? GL_TRUE : GL_FALSE;
        case GL_ALPHA_TEST:     return gAlphaTestEnabled  ? GL_TRUE : GL_FALSE;
        case GL_TEXTURE_2D_COMPAT: return gTexture2DEnabled ? GL_TRUE : GL_FALSE;
        default: return glIsEnabled(cap);
    }
}

void GLES3_BlendFunc(GLenum sfactor, GLenum dfactor)
{
    if (gBlendSrcFactor == sfactor && gBlendDstFactor == dfactor)
    {
        return;
    }

    gBlendSrcFactor = sfactor;
    gBlendDstFactor = dfactor;
    glBlendFunc(sfactor, dfactor);
}

void GLES3_DepthMask(GLboolean flag)
{
    bool enabled = flag ? true : false;
    if (gDepthWriteEnabled == enabled)
    {
        return;
    }

    gDepthWriteEnabled = enabled;
    glDepthMask(flag);
}

//=============================================================
// glHint override (ignore unsupported targets like GL_FOG_HINT)
//=============================================================

void GLES3_Hint(GLenum target, GLenum mode)
{
    if (target == GL_FOG_HINT)
        return;  // no-op – fog hints not meaningful in GLES3
    glHint(target, mode);
}

//=============================================================
// glGetFloatv / glGetIntegerv overrides
//=============================================================

void GLES3_GetFloatv(GLenum pname, GLfloat* p)
{
    switch (pname)
    {
        case GL_PROJECTION_MATRIX:
            memcpy(p, gProjStack[gProjTop], 16 * sizeof(float));
            return;
        case GL_MODELVIEW_MATRIX:
            memcpy(p, gMVStack[gMVTop], 16 * sizeof(float));
            return;
        case GL_CURRENT_COLOR:
            memcpy(p, gCurrentColor, 4 * sizeof(float));
            return;
        default:
            glGetFloatv(pname, p);
            break;
    }
}

void GLES3_GetIntegerv(GLenum pname, GLint* p)
{
    switch (pname)
    {
        case GL_BLEND_SRC_COMPAT:  // 0x0BE1
            *p = (GLint) gBlendSrcFactor;
            return;
        case GL_BLEND_DST_COMPAT:  // 0x0BE0
            *p = (GLint) gBlendDstFactor;
            return;
        default:
            glGetIntegerv(pname, p);
    }
}

void GLES3_GetBooleanv(GLenum pname, GLboolean* p)
{
    switch (pname)
    {
        case GL_DEPTH_WRITEMASK:
            *p = gDepthWriteEnabled ? GL_TRUE : GL_FALSE;
            return;
        default:
            glGetBooleanv(pname, p);
            break;
    }
}

//=============================================================
// Client array functions
//=============================================================

void glEnableClientState(GLenum array)
{
    switch (array) {
        case GL_VERTEX_ARRAY:        gVertArrayEnabled = true;  break;
        case GL_NORMAL_ARRAY:        gNormArrayEnabled = true;  break;
        case GL_COLOR_ARRAY:         gColorArrayEnabled = true; break;
        case GL_TEXTURE_COORD_ARRAY: gTexcArrayEnabled = true;  break;
        default: break;
    }
}

void glDisableClientState(GLenum array)
{
    switch (array) {
        case GL_VERTEX_ARRAY:        gVertArrayEnabled = false;  break;
        case GL_NORMAL_ARRAY:        gNormArrayEnabled = false;  break;
        case GL_COLOR_ARRAY:         gColorArrayEnabled = false; break;
        case GL_TEXTURE_COORD_ARRAY: gTexcArrayEnabled = false;  break;
        default: break;
    }
}

void glVertexPointer(GLint size, GLenum type, GLsizei stride, const void* ptr)
{
    (void)size; (void)type; (void)stride;
    gVertArrayPtr = ptr;
}

void glNormalPointer(GLenum type, GLsizei stride, const void* ptr)
{
    (void)type; (void)stride;
    gNormArrayPtr = ptr;
}

void glColorPointer(GLint size, GLenum type, GLsizei stride, const void* ptr)
{
    (void)stride;
    gColorArrayPtr  = ptr;
    gColorArrayType = type;
    gColorArraySize = size;
}

void glTexCoordPointer(GLint size, GLenum type, GLsizei stride, const void* ptr)
{
    (void)size; (void)type; (void)stride;
    // Only track unit 0
    if (gClientActiveUnit == 0)
        gTexcArrayPtr = ptr;
}

void glClientActiveTexture(GLenum texture)
{
    gClientActiveUnit = (texture == 0x84C0) ? 0 : 1;  // GL_TEXTURE0 = 0x84C0
}

// Evict all draw-cache entries whose key contains 'ptr'.
// Call after writing new data to any CPU-side vertex/index buffer.
void GLES3_InvalidateCachePtr(const void *ptr)
{
    for (int i = 0; i < B2_DRAW_CACHE_SIZE; i++)
    {
        B2DrawCacheEntry* entry = &sB2DC[i];
        if (!entry->valid || !ptr)
            continue;

        uint8_t dirty =
            ((entry->vert_ptr == ptr) << 0) |
            ((entry->norm_ptr == ptr) << 1) |
            ((entry->color_ptr == ptr) << 2) |
            ((entry->texc_ptr == ptr) << 3) |
            ((entry->idx_ptr == ptr) << 4);
        if (dirty)
        {
            gCacheInvalidationsThisFrame++;
            entry->dirtyBuffers |= dirty;
        }
    }
}

static void B2DrawCacheConfigureVAO(
    B2DrawCacheEntry *entry,
    uint8_t attribMask)
{
    // Position (Attrib 0)
    if (attribMask & (1u << 0)) {
        glBindBuffer(GL_ARRAY_BUFFER, entry->vbo[0]);
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 0, 0);
    } else {
        glDisableVertexAttribArray(0);
    }

    // Normal (Attrib 1)
    if (attribMask & (1u << 1)) {
        glBindBuffer(GL_ARRAY_BUFFER, entry->vbo[1]);
        glEnableVertexAttribArray(1);
        glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 0, 0);
    } else {
        glDisableVertexAttribArray(1);
    }

    // Color (Attrib 2)
    if (attribMask & (1u << 2)) {
        glBindBuffer(GL_ARRAY_BUFFER, entry->vbo[2]);
        glEnableVertexAttribArray(2);
        glVertexAttribPointer(2, entry->color_size, entry->color_type, entry->color_type == GL_UNSIGNED_BYTE ? GL_TRUE : GL_FALSE, 0, 0);
    } else {
        glDisableVertexAttribArray(2);
    }

    // TexCoord (Attrib 3)
    if (attribMask & (1u << 3)) {
        glBindBuffer(GL_ARRAY_BUFFER, entry->vbo[3]);
        glEnableVertexAttribArray(3);
        glVertexAttribPointer(3, 2, GL_FLOAT, GL_FALSE, 0, 0);
    } else {
        glDisableVertexAttribArray(3);
    }
}

static void B2DrawCacheSetFallbackAttribs(uint8_t attribMask)
{
    if (!(attribMask & (1u<<0)))
        glVertexAttrib3f(0, 0, 0, 0);
    if (!(attribMask & (1u<<1)))
        glVertexAttrib3f(1, gCurrentNormal[0], gCurrentNormal[1], gCurrentNormal[2]);
    if (!(attribMask & (1u<<2)))
        glVertexAttrib4f(2, gCurrentColor[0], gCurrentColor[1], gCurrentColor[2], gCurrentColor[3]);
    if (!(attribMask & (1u<<3)))
        glVertexAttrib2f(3, gCurrentTexCoord[0], gCurrentTexCoord[1]);
}

//=============================================================
// glDrawElements override – bind attribs then draw
//=============================================================

void GLES3_DrawElements(GLenum mode, GLsizei count, GLenum type, const void* indices)
{
    glUseProgram(gProgram);

    // Determine vertex count from hint or by scanning the index buffer.
    int nVerts = 0;
    if (gVertexCountHint > 0) {
        nVerts = (int)gVertexCountHint;
        gVertexCountHint = 0;
    } else {
        gIndexScansThisFrame++;
        gIndicesScannedThisFrame += count;
        if (type == GL_UNSIGNED_INT) {
            const GLuint* idx = (const GLuint*)indices;
            for (GLsizei i = 0; i < count; i++)
                if ((int)idx[i] + 1 > nVerts) nVerts = (int)idx[i] + 1;
        } else if (type == GL_UNSIGNED_SHORT) {
            const GLushort* idx = (const GLushort*)indices;
            for (GLsizei i = 0; i < count; i++)
                if ((int)idx[i] + 1 > nVerts) nVerts = (int)idx[i] + 1;
        }
    }
    if (nVerts == 0) return;

    // Build cache key fields
    uint8_t attribMask = 0;
    if (gVertArrayEnabled && gVertArrayPtr)   attribMask |= (1u << 0);
    if (gNormArrayEnabled && gNormArrayPtr)   attribMask |= (1u << 1);
    if (gColorArrayEnabled && gColorArrayPtr) attribMask |= (1u << 2);
    if (gTexcArrayEnabled  && gTexcArrayPtr)  attribMask |= (1u << 3);

    const void *vertPtr  = (attribMask & (1u<<0)) ? gVertArrayPtr  : NULL;
    const void *normPtr  = (attribMask & (1u<<1)) ? gNormArrayPtr  : NULL;
    const void *colorPtr = (attribMask & (1u<<2)) ? gColorArrayPtr : NULL;
    const void *texcPtr  = (attribMask & (1u<<3)) ? gTexcArrayPtr  : NULL;
    GLenum colorType = (attribMask & (1u<<2)) ? gColorArrayType : 0;
    GLint  colorSize = (attribMask & (1u<<2)) ? gColorArraySize : 0;

    // ── Draw-cache lookup ─────────────────────────────────────────────
    BeginRenderSubphase(PROFILE_RENDER_SUB_GLES_CACHE);
    bool forceCacheMiss = ForceCacheMisses();
    gCacheLookupsThisFrame++;
    int cacheIdx = -1;
    if (!forceCacheMiss)
    {
        cacheIdx = B2DrawCacheFind(
            vertPtr,
            normPtr,
            colorPtr,
            texcPtr,
            indices,
            nVerts,
            (int)count,
            type,
            attribMask,
            colorType,
            colorSize);
    }
    EndRenderSubphase(PROFILE_RENDER_SUB_GLES_CACHE);

    if (cacheIdx >= 0 && !sB2DC[cacheIdx].dirtyBuffers)
    {
        // ── Cache HIT: rebind cached VBO/EBO, skip all uploads ────────
        B2DrawCacheEntry *e = &sB2DC[cacheIdx];
        e->lru_tick = ++sB2DCTick;
        gCacheHitsThisFrame++;

        glBindVertexArray(e->vao);
    }
    else
    {
        gCacheMissesThisFrame++;
        int slot = cacheIdx >= 0 ? cacheIdx : B2DrawCacheFindLRU();
        B2DrawCacheEntry *e = &sB2DC[slot];
        if (cacheIdx < 0 && e->valid)
            gCacheEvictionsThisFrame++;

        uint8_t dirty = cacheIdx >= 0 ? e->dirtyBuffers : 0x1f;
        if (!e->vao) glGenVertexArrays(1, &e->vao);
        if (!e->vbo[0]) glGenBuffers(4, e->vbo);
        if (!e->ebo) glGenBuffers(1, &e->ebo);
        glBindVertexArray(e->vao);

        BeginRenderSubphase(PROFILE_RENDER_SUB_GLES_UPLOAD);
        int vbo_bytes = 0;
        if (vertPtr && (dirty & (1u << 0)))
        {
            int bytes = nVerts * 3 * (int)sizeof(GLfloat);
            glBindBuffer(GL_ARRAY_BUFFER, e->vbo[0]);
            glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)bytes, vertPtr, GL_STATIC_DRAW);
            vbo_bytes += bytes;
            gVerticesUploadedThisFrame += nVerts;
        }
        if (normPtr && (dirty & (1u << 1)))
        {
            int bytes = nVerts * 3 * (int)sizeof(GLfloat);
            glBindBuffer(GL_ARRAY_BUFFER, e->vbo[1]);
            glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)bytes, normPtr, GL_STATIC_DRAW);
            vbo_bytes += bytes;
        }
        if (colorPtr && (dirty & (1u << 2)))
        {
            int colorTypeSize = colorType == GL_UNSIGNED_BYTE ? (int)sizeof(GLubyte) : (int)sizeof(GLfloat);
            int bytes = nVerts * colorSize * colorTypeSize;
            glBindBuffer(GL_ARRAY_BUFFER, e->vbo[2]);
            glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)bytes, colorPtr, GL_STATIC_DRAW);
            vbo_bytes += bytes;
        }
        if (texcPtr && (dirty & (1u << 3)))
        {
            int bytes = nVerts * 2 * (int)sizeof(GLfloat);
            glBindBuffer(GL_ARRAY_BUFFER, e->vbo[3]);
            glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)bytes, texcPtr, GL_STATIC_DRAW);
            vbo_bytes += bytes;
        }
        gBytesUploadedThisFrame += vbo_bytes;
        if (dirty & (1u << 4))
        {
            size_t indexSize = (size_t)count * (type == GL_UNSIGNED_INT ? sizeof(GLuint) : sizeof(GLushort));
            glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, e->ebo);
            glBufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)indexSize, indices, GL_STATIC_DRAW);
            gBytesUploadedThisFrame += (int)indexSize;
        }
        EndRenderSubphase(PROFILE_RENDER_SUB_GLES_UPLOAD);

        // Store cache entry
        e->vert_ptr    = vertPtr;
        e->norm_ptr    = normPtr;
        e->color_ptr   = colorPtr;
        e->texc_ptr    = texcPtr;
        e->idx_ptr     = indices;
        e->nVerts      = nVerts;
        e->nIdx        = (int)count;
        e->idx_type    = type;
        e->attrib_mask = attribMask;
        e->color_type  = colorType;
        e->color_size  = colorSize;
        e->valid       = 1;
        e->dirtyBuffers = 0;
        e->lru_tick    = ++sB2DCTick;
        sB2DrawHints[RenderCacheLookupBucket(vertPtr, indices, 2 * B2_DRAW_CACHE_SIZE)] = slot;

        if (cacheIdx < 0)
            B2DrawCacheConfigureVAO(e, attribMask);
        cacheIdx = slot;
    }

    B2DrawCacheSetFallbackAttribs(attribMask);

    BeginRenderSubphase(PROFILE_RENDER_SUB_GLES_UNIFORMS);
    UploadUniforms();
    EndRenderSubphase(PROFILE_RENDER_SUB_GLES_UNIFORMS);

    BeginRenderSubphase(PROFILE_RENDER_SUB_GLES_DRAW);
    if (!gWireframe || !GLWireframeTryDrawWithBinding(mode, count, type, indices, 0, sB2DC[cacheIdx].ebo, glDrawElements))
        glDrawElements(mode, count, type, 0);
    EndRenderSubphase(PROFILE_RENDER_SUB_GLES_DRAW);
    gDrawCallsThisFrame++;

    // Reset the client active texture unit to 0 after every draw.
    // Multi-texture (sphere-map) objects activate unit 1 at the end of their
    // setup loop and never restore unit 0 before returning.  If the next draw
    // call is a single-texture object it calls glTexCoordPointer without
    // first calling glClientActiveTexture(unit 0), so our override silently
    // ignores the UV pointer update – leaving gTexcArrayPtr pointing at the
    // previous object's UV array and causing garbled terrain / fence UVs.
    // Resetting here ensures every object's UV setup starts with unit 0 active.
    gClientActiveUnit = 0;
}

//=============================================================
// Matrix stack
//=============================================================

void glMatrixMode(GLenum mode)    { gMatMode = (int)mode; }
void glLoadIdentity(void)         { MatIdentity(*CurMat()); gUniformDirty |= B2_UDIRTY_MATRIX; }
void glLoadMatrixf(const GLfloat* m) { memcpy(*CurMat(), m, 16*sizeof(float)); gUniformDirty |= B2_UDIRTY_MATRIX; }
void glMultMatrixf(const GLfloat* m) { MatMulCur(m); gUniformDirty |= B2_UDIRTY_MATRIX; }

void glPushMatrix(void)
{
    if (gMatMode == GL_PROJECTION) {
        if (gProjTop + 1 >= MATRIX_STACK_DEPTH) return;
        memcpy(gProjStack[gProjTop+1], gProjStack[gProjTop], 16*sizeof(float));
        gProjTop++;
    } else if (gMatMode == GL_TEXTURE) {
        if (gTexTop + 1 >= MATRIX_STACK_DEPTH) return;
        memcpy(gTexStack[gTexTop+1], gTexStack[gTexTop], 16*sizeof(float));
        gTexTop++;
    } else {
        if (gMVTop + 1 >= MATRIX_STACK_DEPTH) return;
        memcpy(gMVStack[gMVTop+1], gMVStack[gMVTop], 16*sizeof(float));
        gMVTop++;
    }
    gUniformDirty |= B2_UDIRTY_MATRIX;
}

void glPopMatrix(void)
{
    if (gMatMode == GL_PROJECTION) {
        if (gProjTop > 0) gProjTop--;
    } else if (gMatMode == GL_TEXTURE) {
        if (gTexTop > 0) gTexTop--;
    } else {
        if (gMVTop > 0) gMVTop--;
    }
    gUniformDirty |= B2_UDIRTY_MATRIX;
}

void glFrustum(double l, double r, double b, double t, double n, double f)
{
    float m[16];
    memset(m, 0, sizeof(m));
    float l_f=(float)l, r_f=(float)r, b_f=(float)b, t_f=(float)t;
    float n_f=(float)n, f_f=(float)f;
    m[0]  = 2.0f*n_f/(r_f-l_f);
    m[5]  = 2.0f*n_f/(t_f-b_f);
    m[8]  = (r_f+l_f)/(r_f-l_f);
    m[9]  = (t_f+b_f)/(t_f-b_f);
    m[10] = -(f_f+n_f)/(f_f-n_f);
    m[11] = -1.0f;
    m[14] = -2.0f*f_f*n_f/(f_f-n_f);
    MatMulCur(m);
}

void glOrtho(double l, double r, double b, double t, double n, double f)
{
    float m[16];
    memset(m, 0, sizeof(m));
    float l_f=(float)l, r_f=(float)r, b_f=(float)b, t_f=(float)t;
    float n_f=(float)n, f_f=(float)f;
    m[0]  =  2.0f/(r_f-l_f);
    m[5]  =  2.0f/(t_f-b_f);
    m[10] = -2.0f/(f_f-n_f);
    m[12] = -(r_f+l_f)/(r_f-l_f);
    m[13] = -(t_f+b_f)/(t_f-b_f);
    m[14] = -(f_f+n_f)/(f_f-n_f);
    m[15] =  1.0f;
    MatMulCur(m);
}

void glTranslatef(GLfloat x, GLfloat y, GLfloat z)
{
    float m[16];
    MatIdentity(m);
    m[12] = x; m[13] = y; m[14] = z;
    MatMulCur(m);
}

void glScalef(GLfloat x, GLfloat y, GLfloat z)
{
    float m[16];
    MatIdentity(m);
    m[0] = x; m[5] = y; m[10] = z;
    MatMulCur(m);
}

void glRotatef(GLfloat angleDeg, GLfloat ax, GLfloat ay, GLfloat az)
{
    float rad = angleDeg * ((float)M_PI / 180.0f);
    float c   = cosf(rad);
    float s   = sinf(rad);

    // Normalize axis
    float len = sqrtf(ax*ax + ay*ay + az*az);
    if (len < 1e-6f) return;
    ax /= len; ay /= len; az /= len;

    float m[16];
    m[0]  = c + ax*ax*(1-c);    m[4]  = ax*ay*(1-c) - az*s; m[8]  = ax*az*(1-c) + ay*s; m[12] = 0;
    m[1]  = ay*ax*(1-c) + az*s; m[5]  = c + ay*ay*(1-c);    m[9]  = ay*az*(1-c) - ax*s; m[13] = 0;
    m[2]  = az*ax*(1-c) - ay*s; m[6]  = az*ay*(1-c) + ax*s; m[10] = c + az*az*(1-c);    m[14] = 0;
    m[3]  = 0;                  m[7]  = 0;                  m[11] = 0;                  m[15] = 1;
    MatMulCur(m);
}

//=============================================================
// Lighting
//=============================================================

// Transform a direction vector by the upper-left 3x3 of the modelview
static void TransformDir3(const float* mv, const float* dir, float* out)
{
    out[0] = mv[0]*dir[0] + mv[4]*dir[1] + mv[8]*dir[2];
    out[1] = mv[1]*dir[0] + mv[5]*dir[1] + mv[9]*dir[2];
    out[2] = mv[2]*dir[0] + mv[6]*dir[1] + mv[10]*dir[2];
}

void glLightfv(GLenum light, GLenum pname, const GLfloat* params)
{
    int idx = (int)(light - GL_LIGHT0);
    if (idx < 0 || idx >= 4) return;

    if (pname == GL_POSITION) {
        // Transform direction into eye space using current modelview
        float dir[3] = { params[0], params[1], params[2] };
        TransformDir3(gMVStack[gMVTop], dir, gLightDir[idx]);
        // Normalise
        float len = sqrtf(gLightDir[idx][0]*gLightDir[idx][0]
                        + gLightDir[idx][1]*gLightDir[idx][1]
                        + gLightDir[idx][2]*gLightDir[idx][2]);
        if (len > 1e-6f) {
            gLightDir[idx][0] /= len;
            gLightDir[idx][1] /= len;
            gLightDir[idx][2] /= len;
        }
    } else if (pname == GL_DIFFUSE) {
        gLightDiff[idx][0] = params[0];
        gLightDiff[idx][1] = params[1];
        gLightDiff[idx][2] = params[2];
        gLightDiff[idx][3] = params[3];
    }
    gUniformDirty |= B2_UDIRTY_LIGHTING;
}

void glLightModelfv(GLenum pname, const GLfloat* params)
{
    if (pname == GL_LIGHT_MODEL_AMBIENT) {
        gAmbientColor[0] = params[0];
        gAmbientColor[1] = params[1];
        gAmbientColor[2] = params[2];
        gAmbientColor[3] = params[3];
        gUniformDirty |= B2_UDIRTY_LIGHTING;
    }
}

void glColorMaterial(GLenum face, GLenum mode)
{
    (void)face; (void)mode;
    gColorMaterialEnabled = true;
}

void glMaterialfv(GLenum face, GLenum pname, const GLfloat* params)
{
    (void)face; (void)pname; (void)params;
    // No-op: the game uses glColorMaterial so vertex colors drive diffuse.
}

//=============================================================
// Fog
//=============================================================

void glFogi(GLenum pname, GLint param)
{
    if (pname == GL_FOG_MODE) { gFogMode = param; gUniformDirty |= B2_UDIRTY_FOG; }
}

void glFogf(GLenum pname, GLfloat param)
{
    switch (pname) {
        case GL_FOG_DENSITY: gFogDensity = param; gUniformDirty |= B2_UDIRTY_FOG; break;
        case GL_FOG_START:   gFogStart   = param; gUniformDirty |= B2_UDIRTY_FOG; break;
        case GL_FOG_END:     gFogEnd     = param; gUniformDirty |= B2_UDIRTY_FOG; break;
        default: break;
    }
}

void glFogfv(GLenum pname, const GLfloat* params)
{
    if (pname == GL_FOG_COLOR) {
        gFogColorVal[0] = params[0];
        gFogColorVal[1] = params[1];
        gFogColorVal[2] = params[2];
        gFogColorVal[3] = params[3];
        gUniformDirty |= B2_UDIRTY_FOG;
    }
}

//=============================================================
// Texture env / gen (stubs – enough to keep state valid)
//=============================================================

void glTexEnvi(GLenum target, GLenum pname, GLint param)
{
    (void)target; (void)pname; (void)param;
    // Shader always modulates; multi-texture combine modes are ignored.
}

void glTexGeni(GLenum coord, GLenum pname, GLint param)
{
    (void)coord; (void)pname; (void)param;
    // Sphere-map tex-gen is not implemented; silently ignored.
}

//=============================================================
// Alpha func
//=============================================================

void glAlphaFunc(GLenum func, GLclampf ref)
{
    gAlphaFuncVal = (int)func;
    gAlphaRefVal  = (float)ref;
    gUniformDirty |= B2_UDIRTY_ALPHATEST;
}

//=============================================================
// Polygon mode
//=============================================================

void glPolygonMode(GLenum face, GLenum mode)
{
    (void)face;
    gWireframe = mode == 0x1B01;
}

//=============================================================
// Current color / normal / texcoord setters
//=============================================================

void glColor3f(GLfloat r, GLfloat g, GLfloat b)
{
    gCurrentColor[0]=r; gCurrentColor[1]=g; gCurrentColor[2]=b; gCurrentColor[3]=1.0f;
}

void glColor4f(GLfloat r, GLfloat g, GLfloat b, GLfloat a)
{
    gCurrentColor[0]=r; gCurrentColor[1]=g; gCurrentColor[2]=b; gCurrentColor[3]=a;
}

void glColor4fv(const GLfloat* v)
{
    gCurrentColor[0]=v[0]; gCurrentColor[1]=v[1]; gCurrentColor[2]=v[2]; gCurrentColor[3]=v[3];
}

void glNormal3f(GLfloat nx, GLfloat ny, GLfloat nz)
{
    gCurrentNormal[0]=nx; gCurrentNormal[1]=ny; gCurrentNormal[2]=nz;
}

void glNormal3fv(const GLfloat* v)
{
    gCurrentNormal[0]=v[0]; gCurrentNormal[1]=v[1]; gCurrentNormal[2]=v[2];
}

void glTexCoord2f(GLfloat s, GLfloat t)
{
    gCurrentTexCoord[0]=s; gCurrentTexCoord[1]=t;
}

void glTexCoord2fv(const GLfloat* v)
{
    gCurrentTexCoord[0]=v[0]; gCurrentTexCoord[1]=v[1];
}

//=============================================================
// Immediate mode
//=============================================================

void glBegin(GLenum mode)
{
    gIMMode  = mode;
    gIMCount = 0;
}

static void IMAddVert(float x, float y, float z)
{
    if (gIMCount >= IM_MAX_VERTS) return;
    IMVert* v    = &gIMBuf[gIMCount++];
    v->x  = x;  v->y  = y;  v->z  = z;
    v->nx = gCurrentNormal[0];
    v->ny = gCurrentNormal[1];
    v->nz = gCurrentNormal[2];
    v->r  = gCurrentColor[0];
    v->g  = gCurrentColor[1];
    v->b  = gCurrentColor[2];
    v->a  = gCurrentColor[3];
    v->u  = gCurrentTexCoord[0];
    v->v  = gCurrentTexCoord[1];
}

void glVertex2f(GLfloat x, GLfloat y)  { IMAddVert(x, y, 0); }
void glVertex3f(GLfloat x, GLfloat y, GLfloat z) { IMAddVert(x, y, z); }
void glVertex3fv(const GLfloat* v) { IMAddVert(v[0], v[1], v[2]); }

void glEnd(void)
{
    if (gIMCount == 0 || gProgram == 0) return;

    glUseProgram(gProgram);
    glBindVertexArray(gVAO);
    glBindBuffer(GL_ARRAY_BUFFER, gImmVBO);

    int outCount = gIMCount;
    int quadCount = 0;
    int indexBytes = 0;
    GLenum drawMode = gIMMode;

    if (gIMMode == GL_QUADS || gIMMode == 0x0009 /* GL_POLYGON */) {
        quadCount = gIMCount / 4;
        if (!quadCount) return;
        outCount = quadCount * 4;
        drawMode = GL_TRIANGLES;
        indexBytes = GLQuadBuffer_Bind(&gImmQuads, quadCount);
        if (indexBytes < 0) return;
    } else if (gIMMode == GL_QUAD_STRIP) {
        outCount &= ~1;
        if (outCount < 4) return;
        drawMode = GL_TRIANGLE_STRIP;
    }

    size_t immBytes = (size_t)outCount * sizeof(IMVert);
    size_t uploaded = immBytes;
    if (!GLSmallVertexCache_Bind(gIMBuf, immBytes, &uploaded)) {
        if (immBytes > gImmVBOSize) {
            glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)immBytes, gIMBuf, GL_DYNAMIC_DRAW);
            gImmVBOSize = immBytes;
        } else {
            glBufferSubData(GL_ARRAY_BUFFER, 0, (GLsizeiptr)immBytes, gIMBuf);
        }
    }

    // Set up attrib pointers into the interleaved VBO
    #define STRIDE ((GLsizei)sizeof(IMVert))
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, STRIDE, (void*)offsetof(IMVert, x));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, STRIDE, (void*)offsetof(IMVert, nx));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 4, GL_FLOAT, GL_FALSE, STRIDE, (void*)offsetof(IMVert, r));
    glEnableVertexAttribArray(3);
    glVertexAttribPointer(3, 2, GL_FLOAT, GL_FALSE, STRIDE, (void*)offsetof(IMVert, u));
    #undef STRIDE

    UploadUniforms();
    if (!gWireframe || !GLWireframeTryDrawWithBinding(gIMMode, outCount, 0, NULL, 0,
        quadCount ? gImmQuads.buffer : 0, glDrawElements)) {
        if (quadCount)
            glDrawElements(drawMode, quadCount * 6, GL_UNSIGNED_SHORT, 0);
        else
            glDrawArrays(drawMode, 0, outCount);
    }
    if (quadCount)
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
    gDrawCallsThisFrame++;
    gImmediateDrawsThisFrame++;
    gImmediateBytesUploadedThisFrame += (int)uploaded + indexBytes;
    gBytesUploadedThisFrame += (int)uploaded + indexBytes;
    if (uploaded)
        gVerticesUploadedThisFrame += outCount;
    ProfileImmediateSource source = ConsumeImmediateDrawSource();
    gImmediateSourceDrawsThisFrame[source]++;
    gImmediateSourceBytesThisFrame[source] += (int)uploaded + indexBytes;

    gIMCount = 0;
}

#endif  // __EMSCRIPTEN__
