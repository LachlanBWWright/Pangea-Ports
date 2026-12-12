// gl_compat.c – OpenGL fixed-function compatibility layer for Emscripten/WebGL.
//
// Provides a GLES2 / WebGL implementation of the OpenGL 1.x fixed-function
// pipeline used by Nanosaur 2, without using Emscripten's LEGACY_GL_EMULATION.
//
// Architecture:
//   • One GLSL ES 1.00 program implements vertex transforms, per-vertex
//     lighting (up to MAX_FILL_LIGHTS directional lights), fog, multi-texture
//     (2 units), texture-env combine modes, and alpha-test discard.
//   • Software matrix stacks (modelview, projection) mirror the OpenGL state.
//   • glVertexPointer / glNormalPointer / glColorPointer / glTexCoordPointer
//     record client-side array state; on glDrawElements or glDrawArrays the
//     data is uploaded to a temporary VBO and drawn with proper attrib bindings.
//   • glBegin / glEnd buffers vertices in a small CPU array and flushes via
//     glDrawArrays when glEnd is called; GL_QUADS is split into triangles.
//   • glGetFloatv for GL_MODELVIEW_MATRIX / GL_PROJECTION_MATRIX returns our
//     software stack top.

#if defined(__EMSCRIPTEN__) || defined(__ANDROID__)

#include <SDL3/SDL.h>
#include <GLES3/gl3.h>
#ifdef __EMSCRIPTEN__
#include <emscripten/html5_webgl.h>
#endif
#include "gl_compat.h"
#include "renderer.h"
#include "GLVertexStreams.h"
#include "GLQuadBuffer.h"
#include "GLSmallVertexCache.h"
#include "ReflectionMap.h"
#include "RenderBuffer.h"
#include "RenderCacheLookup.h"

#undef glActiveTexture
#undef glBindTexture
#undef glDeleteTextures

#include <string.h>
#include <math.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdio.h>

extern RenderStats gRenderStats;

// ── Constants ─────────────────────────────────────────────────────────────────
#define MAX_FILL_LIGHTS   4
#define MATRIX_STACK_DEPTH 32
#define IMMED_MAX_VERTS   16384
#define DRAW_CACHE_SIZE   128

// ── Forward declarations for Emscripten's real GL functions ───────────────────
// These are provided by Emscripten's WebGL library and bypass our wrappers.
#ifdef __EMSCRIPTEN__
// On Emscripten, use the emscripten_gl* functions which bypass our macro wrappers
// and call the underlying WebGL functions directly.
extern void emscripten_glEnable(GLenum cap);
extern void emscripten_glDisable(GLenum cap);
extern void emscripten_glGetFloatv(GLenum pname, GLfloat *data);
extern void emscripten_glDrawElements(GLenum mode, GLsizei count, GLenum type, const void *indices);
extern void emscripten_glDrawArrays(GLenum mode, GLint first, GLsizei count);
extern void emscripten_glHint(GLenum target, GLenum mode);
extern GLboolean emscripten_glIsEnabled(GLenum cap);
#define REAL_glEnable           emscripten_glEnable
#define REAL_glDisable          emscripten_glDisable
#define REAL_glGetFloatv        emscripten_glGetFloatv
#define REAL_glDrawElements     emscripten_glDrawElements
#define REAL_glDrawArrays       emscripten_glDrawArrays
#define REAL_glHint             emscripten_glHint
#define REAL_glIsEnabled        emscripten_glIsEnabled
#else // __ANDROID__
// On Android, we define our own gl wrappers with the same names as GLES2 functions.
// To call the REAL GLES2 implementation from within those wrappers (without recursion),
// we use dlsym(RTLD_NEXT, ...) to obtain function pointers from the next DSO in the
// search order (i.e., libGLESv2.so).  The pointers are populated in COMPAT_GL_Init.
#include <dlfcn.h>
static void      (*real_glEnable)      (GLenum)                              = NULL;
static void      (*real_glDisable)     (GLenum)                              = NULL;
static void      (*real_glGetFloatv)   (GLenum, GLfloat*)                    = NULL;
static void      (*real_glDrawElements)(GLenum, GLsizei, GLenum, const void*)= NULL;
static void      (*real_glDrawArrays)  (GLenum, GLint, GLsizei)              = NULL;
static void      (*real_glHint)        (GLenum, GLenum)                      = NULL;
static GLboolean (*real_glIsEnabled)   (GLenum)                              = NULL;
#define REAL_glEnable           real_glEnable
#define REAL_glDisable          real_glDisable
#define REAL_glGetFloatv        real_glGetFloatv
#define REAL_glDrawElements     real_glDrawElements
#define REAL_glDrawArrays       real_glDrawArrays
#define REAL_glHint             real_glHint
#define REAL_glIsEnabled        real_glIsEnabled
#endif // __EMSCRIPTEN__ || __ANDROID__

// ── 4×4 float matrix ─────────────────────────────────────────────────────────
typedef struct { float m[16]; } Mat4;
static Mat4 s_uploaded_modelview, s_uploaded_projection;
static bool s_matrices_uploaded;
static GLuint s_bound_textures[2];
static int s_active_texture;

static void mat4_identity(Mat4 *out) {
    memset(out, 0, sizeof(*out));
    out->m[0] = out->m[5] = out->m[10] = out->m[15] = 1.0f;
}
static void mat4_mul(Mat4 *out, const Mat4 *a, const Mat4 *b) {
    Mat4 tmp;
    for (int c = 0; c < 4; c++)
        for (int r = 0; r < 4; r++) {
            float s = 0;
            for (int k = 0; k < 4; k++) s += a->m[k*4+r] * b->m[c*4+k];
            tmp.m[c*4+r] = s;
        }
    *out = tmp;
}
static void mat3_from_mat4(float out[9], const Mat4 *m) {
    // upper-left 3×3
    out[0]=m->m[0]; out[1]=m->m[1]; out[2]=m->m[2];
    out[3]=m->m[4]; out[4]=m->m[5]; out[5]=m->m[6];
    out[6]=m->m[8]; out[7]=m->m[9]; out[8]=m->m[10];
}

// ── Matrix stacks ─────────────────────────────────────────────────────────────
static Mat4 s_modelview_stack[MATRIX_STACK_DEPTH];
static int  s_modelview_top = 0;
static Mat4 s_projection_stack[MATRIX_STACK_DEPTH];
static int  s_projection_top = 0;
static int  s_matrix_mode = GL_MODELVIEW;

static Mat4 *current_matrix(void) {
    return s_matrix_mode == GL_PROJECTION
        ? &s_projection_stack[s_projection_top]
        : &s_modelview_stack[s_modelview_top];
}

// ── Lighting state ────────────────────────────────────────────────────────────
typedef struct {
    int   enabled;
    float position[4];   // in eye space (set via glLightfv GL_POSITION)
    float diffuse[4];
    float ambient[4];
} LightState;

static float       s_ambient_light[4] = {0.2f, 0.2f, 0.2f, 1.0f};
static LightState  s_lights[MAX_FILL_LIGHTS];
static int         s_lighting_enabled = 0;

// ── Fog state ─────────────────────────────────────────────────────────────────
static int   s_fog_enabled = 0;
static int   s_fog_mode    = GL_LINEAR;   // GL_LINEAR / GL_EXP / GL_EXP2
static float s_fog_start   = 0.0f;
static float s_fog_end     = 1.0f;
static float s_fog_density = 1.0f;
static float s_fog_color[4] = {0,0,0,1};

// ── Alpha-test state ──────────────────────────────────────────────────────────
static int   s_alpha_test_enabled = 0;
static int   s_alpha_func  = GL_ALWAYS;  // GL_ALWAYS … GL_NEVER
static float s_alpha_ref   = 0.0f;

// ── Texture-env state ─────────────────────────────────────────────────────────
// 0=MODULATE 1=ADD 2=REPLACE 3=COMBINE_ADD
static int s_texenv_mode[2] = {0, 0};
static int s_texgen_s = 0, s_texgen_t = 0;  // sphere mapping enabled

// ── Current vertex color ──────────────────────────────────────────────────────
static float s_current_color[4] = {1,1,1,1};

// ── Client-state vertex arrays ────────────────────────────────────────────────
typedef struct {
    int         enabled;
    GLint       size;
    GLenum      type;
    GLsizei     stride;
    const void *ptr;
} ClientArray;

static ClientArray s_ca_vertex   = {0,3,GL_FLOAT,0,NULL};
static ClientArray s_ca_normal   = {0,3,GL_FLOAT,0,NULL};
static ClientArray s_ca_color    = {0,4,GL_FLOAT,0,NULL};
static ClientArray s_ca_texcoord[2] = {{0,2,GL_FLOAT,0,NULL},{0,2,GL_FLOAT,0,NULL}};
static int s_active_texcoord_unit = 0;  // for glClientActiveTexture

// ── Immediate-mode buffer ─────────────────────────────────────────────────────
typedef struct {
    float x,y,z;
    float nx,ny,nz;
    float r,g,b,a;
    float s0,t0;
} ImmVert;
static ImmVert s_imm_verts[IMMED_MAX_VERTS];
static GLQuadBuffer s_imm_quads;
static int     s_imm_count = 0;
static GLenum  s_imm_prim  = GL_TRIANGLES;
static int     s_in_begin  = 0;
static float   s_imm_cur_nx = 0, s_imm_cur_ny = 0, s_imm_cur_nz = 1;
static float   s_imm_cur_s0 = 0, s_imm_cur_t0 = 0;

// ── GL objects ────────────────────────────────────────────────────────────────
static GLuint  s_prog = 0;
static GLuint  s_vbo  = 0;

static float *s_interleave_buf = NULL;
static int    s_interleave_buf_capacity = 0;

static GLushort *s_index_conv_buf = NULL;
static int       s_index_conv_buf_capacity = 0;

typedef struct {
    const void *v_ptr;
    const void *n_ptr;
    const void *c_ptr;
    const void *t0_ptr;
    const void *t1_ptr;
    const void *idx_ptr;
    int         v_count;
    int         idx_count;
    int         idx_type;
    GLenum      idx_source_type;
    uint8_t     valid;
    unsigned    dirtyStreams;
    int         vertexLayout[6];
    GLuint      vbo;
    GLuint      ibo;
    GLuint      vao;
    uint64_t    lru_tick;
} DrawCacheEntry;

static DrawCacheEntry s_draw_cache[DRAW_CACHE_SIZE];
static bool s_use_draw_vaos;
static uint16_t s_draw_cache_hints[2 * DRAW_CACHE_SIZE];
static GLVertexStreamScratch s_vertexStreamScratch;
static uint64_t s_cache_lru_tick = 0;
static int s_force_cache_miss = -1;

// Attribute locations (bound at compile time to fixed slots)
#define ATTRIB_POSITION  0
#define ATTRIB_NORMAL    1
#define ATTRIB_COLOR     2
#define ATTRIB_TEXCOORD0 3
#define ATTRIB_TEXCOORD1 4

// Uniform locations
static GLint u_mv, u_proj, u_normal_mat;
static GLint u_reflection_enabled, u_reflection_object, u_reflection_normal, u_reflection_camera;
static bool s_reflection_enabled;
static GLint u_current_color, u_use_color_array;
static GLint u_lighting, u_ambient;
static GLint u_num_lights;
static GLint u_light_pos[MAX_FILL_LIGHTS];
static GLint u_light_diff[MAX_FILL_LIGHTS];
static GLint u_light_amb[MAX_FILL_LIGHTS];
static GLint u_fog, u_fog_mode_u, u_fog_start_u, u_fog_end_u, u_fog_density_u, u_fog_color_u;
static GLint u_alpha_test_u, u_alpha_func_u, u_alpha_ref_u;
static GLint u_texture0, u_texture1;
static GLint u_sampler0, u_sampler1;
static GLint u_texenv0, u_texenv1;
static GLint u_texgen;

// ── GLSL source strings ───────────────────────────────────────────────────────
static const char *VERT_SRC =
    "precision mediump float;\nprecision mediump int;\n"
    "attribute vec3 a_position;\n"
    "attribute vec3 a_normal;\n"
    "attribute vec4 a_color;\n"
    "attribute vec2 a_texcoord0;\n"
    "attribute vec2 a_texcoord1;\n"
    "uniform mat4 u_mv;\n"
    "uniform mat4 u_proj;\n"
    "uniform mat3 u_normal_mat;\n"
    "uniform vec4 u_current_color;\n"
    // Use int instead of bool: bool uniforms can be unreliable in GLSL ES 1.0
    "uniform int  u_use_color_array;\n"
    "uniform int  u_lighting;\n"
    "uniform vec4 u_ambient;\n"
    "uniform int  u_num_lights;\n"
    "uniform vec4 u_light_pos[4];\n"
    "uniform vec4 u_light_diff[4];\n"
    "uniform vec4 u_light_amb[4];\n"
    "uniform int  u_fog;\n"
    "uniform int  u_texgen;\n"
    "varying vec4 v_color;\n"
    "varying vec2 v_tc0;\n"
    "varying vec2 v_tc1;\n"
    "varying float v_fog_depth;\n"
    REFLECTION_MAP_SHADER_SOURCE
    // Helper: compute contribution from one light
    "vec3 light_contrib(int li, vec3 n, vec4 ep) {\n"
    "  vec3 ld = (u_light_pos[li].w == 0.0)\n"
    "           ? normalize(vec3(u_light_pos[li]))\n"
    "           : normalize(vec3(u_light_pos[li]) - vec3(ep));\n"
    "  float d = max(dot(n, ld), 0.0);\n"
    "  return u_light_amb[li].rgb + d * u_light_diff[li].rgb;\n"
    "}\n"
    "void main() {\n"
    "  vec4 eye_pos = u_mv * vec4(a_position, 1.0);\n"
    "  gl_Position  = u_proj * eye_pos;\n"
    "  vec4 vc = (u_use_color_array != 0) ? a_color : u_current_color;\n"
    "  if (u_lighting != 0) {\n"
    "    vec3 n = normalize(u_normal_mat * a_normal);\n"
    "    vec4 color = u_ambient;\n"
    // Unrolled 4-light loop — avoids break+non-constant-bound (invalid GLSL ES 1.0)
    "    if (u_num_lights > 0) color.rgb += light_contrib(0, n, eye_pos);\n"
    "    if (u_num_lights > 1) color.rgb += light_contrib(1, n, eye_pos);\n"
    "    if (u_num_lights > 2) color.rgb += light_contrib(2, n, eye_pos);\n"
    "    if (u_num_lights > 3) color.rgb += light_contrib(3, n, eye_pos);\n"
    "    v_color = clamp(color, 0.0, 1.0) * vc;\n"
    "  } else {\n"
    "    v_color = vc;\n"
    "  }\n"
    // Sphere-map texcoords from eye-space normal
    "  if (u_texgen != 0) {\n"
    "    vec3 r = reflect(normalize(vec3(eye_pos)), normalize(u_normal_mat * a_normal));\n"
    "    float m = 2.0 * sqrt(r.x*r.x + r.y*r.y + (r.z+1.0)*(r.z+1.0));\n"
    "    v_tc1 = vec2(r.x/m + 0.5, r.y/m + 0.5);\n"
    "  } else {\n"
    "    v_tc1 = a_texcoord1;\n"
    "  }\n"
    "  v_tc0 = u_ReflectionEnabled != 0 ? reflectionUV(a_position, a_normal) : a_texcoord0;\n"
    "  v_fog_depth = (u_fog != 0) ? abs(eye_pos.z) : 0.0;\n"
    "}\n";

static const char *FRAG_SRC =
    "precision mediump float;\nprecision mediump int;\n"
    "varying vec4  v_color;\n"
    "varying vec2  v_tc0;\n"
    "varying vec2  v_tc1;\n"
    "varying float v_fog_depth;\n"
    // Use int instead of bool for the same GLSL ES 1.0 compatibility reason
    "uniform int       u_texture0;\n"
    "uniform int       u_texture1;\n"
    "uniform sampler2D u_sampler0;\n"
    "uniform sampler2D u_sampler1;\n"
    "uniform int       u_texenv0;\n"   // 0=MODULATE 1=ADD 2=REPLACE 3=COMBINE_ADD
    "uniform int       u_texenv1;\n"
    "uniform int       u_fog;\n"
    "uniform int       u_fog_mode;\n"  // 0=LINEAR 1=EXP 2=EXP2
    "uniform float     u_fog_start;\n"
    "uniform float     u_fog_end;\n"
    "uniform float     u_fog_density;\n"
    "uniform vec4      u_fog_color;\n"
    "uniform int       u_alpha_test;\n"
    "uniform int       u_alpha_func;\n" // 0=NEVER 1=LESS 2=EQUAL 3=LEQUAL 4=GREATER 5=NOTEQUAL 6=GEQUAL 7=ALWAYS
    "uniform float     u_alpha_ref;\n"
    "void main() {\n"
    "  vec4 color = v_color;\n"
    "  if (u_texture0 != 0) {\n"
    "    vec4 tex = texture2D(u_sampler0, v_tc0);\n"
    "    if      (u_texenv0 == 0) color *= tex;\n"          // MODULATE
    "    else if (u_texenv0 == 1) { color.rgb = min(color.rgb+tex.rgb,1.0); color.a *= tex.a; }\n"  // ADD
    "    else if (u_texenv0 == 2) color = tex;\n"           // REPLACE
    "    else if (u_texenv0 == 3) { color.rgb = min(color.rgb+tex.rgb,1.0); }\n"  // COMBINE_ADD
    "  }\n"
    "  if (u_texture1 != 0) {\n"
    "    vec4 tex = texture2D(u_sampler1, v_tc1);\n"
    "    if      (u_texenv1 == 0) color *= tex;\n"
    "    else if (u_texenv1 == 1) { color.rgb = min(color.rgb+tex.rgb,1.0); color.a *= tex.a; }\n"
    "    else if (u_texenv1 == 2) color = tex;\n"
    "    else if (u_texenv1 == 3) { color.rgb = min(color.rgb+tex.rgb,1.0); }\n"
    "  }\n"
    "  if (u_alpha_test != 0) {\n"
    "    float a = color.a;\n"
    "    if      (u_alpha_func == 0) discard;\n"            // NEVER
    "    else if (u_alpha_func == 1 && a >= u_alpha_ref) discard;\n"  // LESS
    "    else if (u_alpha_func == 2 && a != u_alpha_ref) discard;\n"  // EQUAL
    "    else if (u_alpha_func == 3 && a >  u_alpha_ref) discard;\n"  // LEQUAL
    "    else if (u_alpha_func == 4 && a <= u_alpha_ref) discard;\n"  // GREATER
    "    else if (u_alpha_func == 5 && a == u_alpha_ref) discard;\n"  // NOTEQUAL
    "    else if (u_alpha_func == 6 && a <  u_alpha_ref) discard;\n"  // GEQUAL
    "  }\n"
    "  if (u_fog != 0) {\n"
    "    float ff;\n"
    "    if      (u_fog_mode == 0) ff = (u_fog_end - v_fog_depth) / (u_fog_end - u_fog_start);\n"
    "    else if (u_fog_mode == 1) ff = exp(-u_fog_density * v_fog_depth);\n"
    "    else { float d = u_fog_density * v_fog_depth; ff = exp(-d*d); }\n"
    "    ff = clamp(ff, 0.0, 1.0);\n"
    "    color.rgb = mix(u_fog_color.rgb, color.rgb, ff);\n"
    "  }\n"
    "  gl_FragColor = color;\n"
    "}\n";

// ── Helpers ───────────────────────────────────────────────────────────────────
static GLuint compile_shader(GLenum type, const char *src) {
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &src, NULL);
    glCompileShader(s);
    GLint ok; glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char buf[512]; glGetShaderInfoLog(s, 512, NULL, buf);
        SDL_Log("gl_compat: shader compile error: %s", buf);
    }
    return s;
}

// Upload matrices and lighting uniforms before a draw call
static unsigned s_uniform_epoch;

#define CACHED_UNIFORM(type, value, upload) do { \
    static type previous; \
    static unsigned epoch; \
    type current = (value); \
    if (epoch != s_uniform_epoch || memcmp(&previous, &current, sizeof(current))) { \
        previous = current; \
        epoch = s_uniform_epoch; \
        upload; \
    } \
} while (0)
#define UNIFORM_INT(location, value) CACHED_UNIFORM(GLint, value, glUniform1i(location, current))
#define UNIFORM_FLOAT(location, value) CACHED_UNIFORM(GLfloat, value, glUniform1f(location, current))
#define UNIFORM_VEC4(location, value) do { \
    static GLfloat previous[4]; \
    static unsigned epoch; \
    bool changed = RenderBuffer_Update(previous, value, sizeof(previous)); \
    if (epoch != s_uniform_epoch || changed) { \
        epoch = s_uniform_epoch; \
        glUniform4fv(location, 1, previous); \
    } \
} while (0)

static void upload_uniforms(void) {
    glUseProgram(s_prog);

    // Matrices
    bool modelviewChanged = RenderBuffer_Update(&s_uploaded_modelview, &s_modelview_stack[s_modelview_top], sizeof(Mat4));
    bool projectionChanged = RenderBuffer_Update(&s_uploaded_projection, &s_projection_stack[s_projection_top], sizeof(Mat4));
    if (modelviewChanged || !s_matrices_uploaded)
    {
        glUniformMatrix4fv(u_mv, 1, GL_FALSE, s_uploaded_modelview.m);
        float nm[9];
        mat3_from_mat4(nm, &s_uploaded_modelview);
        glUniformMatrix3fv(u_normal_mat, 1, GL_FALSE, nm);
    }
    if (projectionChanged || !s_matrices_uploaded)
        glUniformMatrix4fv(u_proj, 1, GL_FALSE, s_uploaded_projection.m);
    s_matrices_uploaded = true;

    // Current color
    UNIFORM_VEC4(u_current_color, s_current_color);
    UNIFORM_INT(u_use_color_array, s_ca_color.enabled ? 1 : 0);

    // Lighting
    UNIFORM_INT(u_lighting, s_lighting_enabled ? 1 : 0);
    UNIFORM_VEC4(u_ambient, s_ambient_light);
    static GLfloat lightValues[MAX_FILL_LIGHTS][3][4];
    static unsigned lightEpoch[MAX_FILL_LIGHTS];
    int nl = 0;
    for (int i = 0; i < MAX_FILL_LIGHTS; i++) {
        if (s_lights[i].enabled) {
            const GLfloat* values[] = {s_lights[i].position, s_lights[i].diffuse, s_lights[i].ambient};
            const GLint locations[] = {u_light_pos[nl], u_light_diff[nl], u_light_amb[nl]};
            for (int field = 0; field < 3; field++) {
                GLfloat* previous = lightValues[nl][field];
                if (RenderBuffer_Update(previous, values[field], sizeof(lightValues[0][0]))
                    || lightEpoch[nl] != s_uniform_epoch)
                    glUniform4fv(locations[field], 1, previous);
            }
            lightEpoch[nl] = s_uniform_epoch;
            nl++;
        }
    }
    UNIFORM_INT(u_num_lights, nl);

    // Fog
    UNIFORM_INT(u_fog, s_fog_enabled ? 1 : 0);
    if (s_fog_enabled) {
        int fm = (s_fog_mode == GL_EXP) ? 1 : (s_fog_mode == GL_EXP2) ? 2 : 0;
        UNIFORM_INT(u_fog_mode_u, fm);
        UNIFORM_FLOAT(u_fog_start_u, s_fog_start);
        UNIFORM_FLOAT(u_fog_end_u, s_fog_end);
        UNIFORM_FLOAT(u_fog_density_u, s_fog_density);
        UNIFORM_VEC4(u_fog_color_u, s_fog_color);
    }

    // Alpha test
    UNIFORM_INT(u_alpha_test_u, s_alpha_test_enabled ? 1 : 0);
    if (s_alpha_test_enabled) {
        int af = 7; // ALWAYS
        if      (s_alpha_func == GL_NEVER)   af = 0;
        else if (s_alpha_func == GL_LESS)    af = 1;
        else if (s_alpha_func == GL_EQUAL)   af = 2;
        else if (s_alpha_func == GL_LEQUAL)  af = 3;
        else if (s_alpha_func == GL_GREATER) af = 4;
        else if (s_alpha_func == GL_NOTEQUAL)af = 5;
        else if (s_alpha_func == GL_GEQUAL)  af = 6;
        UNIFORM_INT(u_alpha_func_u, af);
        UNIFORM_FLOAT(u_alpha_ref_u, s_alpha_ref);
    }

    if (s_active_texture != 0)
        COMPAT_GL_ActiveTexture(GL_TEXTURE0);

    int has_tex0 = s_bound_textures[0] && (s_ca_texcoord[0].enabled || s_reflection_enabled);
    int has_tex1 = s_bound_textures[1] && (s_ca_texcoord[1].enabled || s_texgen_s);

    UNIFORM_INT(u_texture0, has_tex0);
    UNIFORM_INT(u_texture1, has_tex1);
    UNIFORM_INT(u_texenv0, s_texenv_mode[0]);
    UNIFORM_INT(u_texenv1, s_texenv_mode[1]);
    UNIFORM_INT(u_texgen, s_texgen_s || s_texgen_t);
}

static int dc_find(const void *v_ptr, int v_count, const void *n_ptr,
                   const void *c_ptr, const void *t0_ptr, const void *t1_ptr,
                   const void *idx_ptr, int idx_count, int idx_type, GLenum idx_source_type,
                   const int vertexLayout[6])
{
    unsigned bucket = RenderCacheLookupBucket(v_ptr, idx_ptr, 2 * DRAW_CACHE_SIZE);
    int hint = s_draw_cache_hints[bucket];
    for (int offset = 0; offset < DRAW_CACHE_SIZE; offset++)
    {
        int i = (hint + offset) % DRAW_CACHE_SIZE;
        DrawCacheEntry *e = &s_draw_cache[i];
        if (!e->valid) continue;
        if (e->v_ptr == v_ptr && e->v_count == v_count &&
            e->n_ptr == n_ptr && e->c_ptr == c_ptr &&
            e->t0_ptr == t0_ptr && e->t1_ptr == t1_ptr &&
            e->idx_ptr == idx_ptr && e->idx_count == idx_count &&
            e->idx_type == idx_type && e->idx_source_type == idx_source_type &&
            memcmp(e->vertexLayout, vertexLayout, sizeof(e->vertexLayout)) == 0)
        {
            s_draw_cache_hints[bucket] = i;
            return i;
        }
    }
    return -1;
}

static int dc_find_lru(void)
{
    for (int i = 0; i < DRAW_CACHE_SIZE; i++)
    {
        if (!s_draw_cache[i].valid && !s_draw_cache[i].idx_ptr) return i;
    }

    int best = 0;
    uint64_t best_tick = s_draw_cache[0].lru_tick;
    for (int i = 1; i < DRAW_CACHE_SIZE; i++)
    {
        if (s_draw_cache[i].lru_tick < best_tick)
        {
            best_tick = s_draw_cache[i].lru_tick;
            best = i;
        }
    }
    return best;
}

static bool force_cache_misses(void)
{
    if (s_force_cache_miss < 0)
    {
        const char* value = getenv("PANGEA_FORCE_CACHE_MISS");
        s_force_cache_miss = value && value[0] && value[0] != '0';
    }
    return s_force_cache_miss != 0;
}

void COMPAT_GL_InvalidateCachePtr(const void *ptr)
{
    if (!ptr) return;
    for (int i = 0; i < DRAW_CACHE_SIZE; i++)
    {
        DrawCacheEntry* entry = &s_draw_cache[i];
        entry->dirtyStreams |= ((entry->v_ptr == ptr) << GL_STREAM_POSITION)
            | ((entry->n_ptr == ptr) << GL_STREAM_NORMAL)
            | ((entry->c_ptr == ptr) << GL_STREAM_COLOR)
            | ((entry->t0_ptr == ptr) << GL_STREAM_UV0)
            | ((entry->t1_ptr == ptr) << GL_STREAM_UV1);
        if (s_draw_cache[i].v_ptr == ptr ||
            s_draw_cache[i].n_ptr == ptr ||
            s_draw_cache[i].c_ptr == ptr ||
            s_draw_cache[i].t0_ptr == ptr ||
            s_draw_cache[i].t1_ptr == ptr ||
            s_draw_cache[i].idx_ptr == ptr)
        {
            if (s_draw_cache[i].valid)
                gRenderStats.cacheInvalidations++;
            s_draw_cache[i].valid = 0;
            if (s_draw_cache[i].idx_ptr == ptr)
                s_draw_cache[i].idx_ptr = NULL;
        }
    }
}

static void bind_vertex_attribs(void)
{
    const int STRIDE = (3+3+4+2+2) * sizeof(float);

    glEnableVertexAttribArray(ATTRIB_POSITION);
    glVertexAttribPointer(ATTRIB_POSITION,  3, GL_FLOAT, GL_FALSE, STRIDE, (void*)(0*sizeof(float)));

    glEnableVertexAttribArray(ATTRIB_NORMAL);
    glVertexAttribPointer(ATTRIB_NORMAL,    3, GL_FLOAT, GL_FALSE, STRIDE, (void*)(3*sizeof(float)));

    glEnableVertexAttribArray(ATTRIB_COLOR);
    glVertexAttribPointer(ATTRIB_COLOR,     4, GL_FLOAT, GL_FALSE, STRIDE, (void*)(6*sizeof(float)));

    glEnableVertexAttribArray(ATTRIB_TEXCOORD0);
    glVertexAttribPointer(ATTRIB_TEXCOORD0, 2, GL_FLOAT, GL_FALSE, STRIDE, (void*)(10*sizeof(float)));

    glEnableVertexAttribArray(ATTRIB_TEXCOORD1);
    glVertexAttribPointer(ATTRIB_TEXCOORD1, 2, GL_FLOAT, GL_FALSE, STRIDE, (void*)(12*sizeof(float)));
}

static int build_interleave_buffer(int vertex_count) {
    // Build an interleaved buffer: pos(3f) normal(3f) color(4f) tc0(2f) tc1(2f)
    const int STRIDE = (3+3+4+2+2) * sizeof(float);  // 56 bytes
    int buf_size = vertex_count * STRIDE;
    if (buf_size > s_interleave_buf_capacity) {
        s_interleave_buf = (float *)realloc(s_interleave_buf, buf_size);
        s_interleave_buf_capacity = buf_size;
    }
    float *buf = s_interleave_buf;
    if (!buf) return -1;

    for (int i = 0; i < vertex_count; i++) {
        float *dst = buf + i * (3+3+4+2+2);

        // Position
        if (s_ca_vertex.ptr) {
            // Default stride = size * sizeof(float); NOT hardcoded 3*sizeof(float)
            // because 2D quads (size=2) pack tightly at 8 bytes/vertex.
            int vStride = s_ca_vertex.stride ? s_ca_vertex.stride
                                              : s_ca_vertex.size * (int)sizeof(float);
            const float *src = (const float *)((const char *)s_ca_vertex.ptr + i * vStride);
            dst[0] = src[0]; dst[1] = src[1]; dst[2] = (s_ca_vertex.size >= 3) ? src[2] : 0.0f;
        } else { dst[0]=dst[1]=dst[2]=0; }

        // Normal
        if (s_ca_normal.enabled && s_ca_normal.ptr) {
            const float *src = (const float *)((const char *)s_ca_normal.ptr
                               + i * (s_ca_normal.stride ? s_ca_normal.stride : 3*sizeof(float)));
            dst[3] = src[0]; dst[4] = src[1]; dst[5] = src[2];
        } else { dst[3]=0; dst[4]=0; dst[5]=1; }

        // Color
        if (s_ca_color.enabled && s_ca_color.ptr) {
            const float *src = (const float *)((const char *)s_ca_color.ptr
                               + i * (s_ca_color.stride ? s_ca_color.stride : 4*sizeof(float)));
            dst[6] = src[0]; dst[7] = src[1]; dst[8] = src[2]; dst[9] = src[3];
        } else {
            dst[6]=s_current_color[0]; dst[7]=s_current_color[1];
            dst[8]=s_current_color[2]; dst[9]=s_current_color[3];
        }

        // Texcoord0
        if (s_ca_texcoord[0].enabled && s_ca_texcoord[0].ptr) {
            const float *src = (const float *)((const char *)s_ca_texcoord[0].ptr
                               + i * (s_ca_texcoord[0].stride ? s_ca_texcoord[0].stride : 2*sizeof(float)));
            dst[10] = src[0]; dst[11] = src[1];
        } else { dst[10]=0; dst[11]=0; }

        // Texcoord1
        if (s_ca_texcoord[1].enabled && s_ca_texcoord[1].ptr) {
            const float *src = (const float *)((const char *)s_ca_texcoord[1].ptr
                               + i * (s_ca_texcoord[1].stride ? s_ca_texcoord[1].stride : 2*sizeof(float)));
            dst[12] = src[0]; dst[13] = src[1];
        } else { dst[12]=0; dst[13]=0; }
    }

    return buf_size;
}

// Set up vertex attributes from client-side arrays, upload to VBO, return
// vertex count (or -1 on error).  stride_out = per-vertex byte size.
static int setup_vertex_attribs_from_arrays(int vertex_count) {
    int buf_size = build_interleave_buffer(vertex_count);
    if (buf_size < 0) return -1;

    glBindBuffer(GL_ARRAY_BUFFER, s_vbo);
    glBufferData(GL_ARRAY_BUFFER, buf_size, s_interleave_buf, GL_STREAM_DRAW);
    gRenderStats.bufferUploadCalls++;
    gRenderStats.bufferUploadBytes += buf_size;
    gRenderStats.verticesUploaded += vertex_count;
    bind_vertex_attribs();

    return vertex_count;
}

static void disable_vertex_attribs(void) {
    glDisableVertexAttribArray(ATTRIB_POSITION);
    glDisableVertexAttribArray(ATTRIB_NORMAL);
    glDisableVertexAttribArray(ATTRIB_COLOR);
    glDisableVertexAttribArray(ATTRIB_TEXCOORD0);
    glDisableVertexAttribArray(ATTRIB_TEXCOORD1);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
}

// ── Public: init ──────────────────────────────────────────────────────────────
void COMPAT_GL_Init(void) {
#ifdef __ANDROID__
    // Load real GLES2 function pointers via dlsym(RTLD_NEXT, ...) to avoid infinite
    // recursion when our wrappers (same symbol names as GLES2 functions) call the
    // underlying GLES2 implementation.
    real_glEnable       = (void(*)(GLenum))       dlsym(RTLD_NEXT, "glEnable");
    real_glDisable      = (void(*)(GLenum))       dlsym(RTLD_NEXT, "glDisable");
    real_glGetFloatv    = (void(*)(GLenum,GLfloat*)) dlsym(RTLD_NEXT, "glGetFloatv");
    real_glDrawElements = (void(*)(GLenum,GLsizei,GLenum,const void*)) dlsym(RTLD_NEXT, "glDrawElements");
    real_glDrawArrays   = (void(*)(GLenum,GLint,GLsizei)) dlsym(RTLD_NEXT, "glDrawArrays");
    real_glHint         = (void(*)(GLenum,GLenum)) dlsym(RTLD_NEXT, "glHint");
    real_glIsEnabled    = (GLboolean(*)(GLenum))  dlsym(RTLD_NEXT, "glIsEnabled");
#endif // __ANDROID__
    // Init matrix stacks
    s_matrices_uploaded = false;
    s_uniform_epoch++;
#ifdef __EMSCRIPTEN__
    s_use_draw_vaos = emscripten_webgl_enable_OES_vertex_array_object(emscripten_webgl_get_current_context());
#else
    s_use_draw_vaos = true;
#endif
    memset(s_bound_textures, 0, sizeof(s_bound_textures));
    s_active_texture = 0;
    for (int i = 0; i < MATRIX_STACK_DEPTH; i++) {
        mat4_identity(&s_modelview_stack[i]);
        mat4_identity(&s_projection_stack[i]);
    }
    memset(s_lights, 0, sizeof(s_lights));

    // Compile shader
    GLuint vs = compile_shader(GL_VERTEX_SHADER,   VERT_SRC);
    GLuint fs = compile_shader(GL_FRAGMENT_SHADER, FRAG_SRC);
    s_prog = glCreateProgram();
    glAttachShader(s_prog, vs);
    glAttachShader(s_prog, fs);
    // Bind attribute locations BEFORE linking
    glBindAttribLocation(s_prog, ATTRIB_POSITION,  "a_position");
    glBindAttribLocation(s_prog, ATTRIB_NORMAL,    "a_normal");
    glBindAttribLocation(s_prog, ATTRIB_COLOR,     "a_color");
    glBindAttribLocation(s_prog, ATTRIB_TEXCOORD0, "a_texcoord0");
    glBindAttribLocation(s_prog, ATTRIB_TEXCOORD1, "a_texcoord1");
    glLinkProgram(s_prog);
    GLint ok; glGetProgramiv(s_prog, GL_LINK_STATUS, &ok);
    if (!ok) {
        char buf[512]; glGetProgramInfoLog(s_prog, 512, NULL, buf);
        SDL_Log("gl_compat: link error: %s", buf);
    }
    glDeleteShader(vs); glDeleteShader(fs);

    // Cache uniform locations
    u_mv         = glGetUniformLocation(s_prog, "u_mv");
    u_proj       = glGetUniformLocation(s_prog, "u_proj");
    u_normal_mat = glGetUniformLocation(s_prog, "u_normal_mat");
    u_reflection_enabled = glGetUniformLocation(s_prog, "u_ReflectionEnabled");
    u_reflection_object = glGetUniformLocation(s_prog, "u_ReflectionObject");
    u_reflection_normal = glGetUniformLocation(s_prog, "u_ReflectionNormal");
    u_reflection_camera = glGetUniformLocation(s_prog, "u_ReflectionCamera");
    s_reflection_enabled = false;
    u_current_color   = glGetUniformLocation(s_prog, "u_current_color");
    u_use_color_array = glGetUniformLocation(s_prog, "u_use_color_array");
    u_lighting   = glGetUniformLocation(s_prog, "u_lighting");
    u_ambient    = glGetUniformLocation(s_prog, "u_ambient");
    u_num_lights = glGetUniformLocation(s_prog, "u_num_lights");
    for (int i = 0; i < MAX_FILL_LIGHTS; i++) {
        char name[32];
        snprintf(name, sizeof(name), "u_light_pos[%d]", i);  u_light_pos[i]  = glGetUniformLocation(s_prog, name);
        snprintf(name, sizeof(name), "u_light_diff[%d]", i); u_light_diff[i] = glGetUniformLocation(s_prog, name);
        snprintf(name, sizeof(name), "u_light_amb[%d]", i);  u_light_amb[i]  = glGetUniformLocation(s_prog, name);
    }
    u_fog         = glGetUniformLocation(s_prog, "u_fog");
    u_fog_mode_u  = glGetUniformLocation(s_prog, "u_fog_mode");
    u_fog_start_u = glGetUniformLocation(s_prog, "u_fog_start");
    u_fog_end_u   = glGetUniformLocation(s_prog, "u_fog_end");
    u_fog_density_u = glGetUniformLocation(s_prog, "u_fog_density");
    u_fog_color_u = glGetUniformLocation(s_prog, "u_fog_color");
    u_alpha_test_u= glGetUniformLocation(s_prog, "u_alpha_test");
    u_alpha_func_u= glGetUniformLocation(s_prog, "u_alpha_func");
    u_alpha_ref_u = glGetUniformLocation(s_prog, "u_alpha_ref");
    u_texture0    = glGetUniformLocation(s_prog, "u_texture0");
    u_texture1    = glGetUniformLocation(s_prog, "u_texture1");
    u_sampler0    = glGetUniformLocation(s_prog, "u_sampler0");
    u_sampler1    = glGetUniformLocation(s_prog, "u_sampler1");
    u_texenv0     = glGetUniformLocation(s_prog, "u_texenv0");
    u_texenv1     = glGetUniformLocation(s_prog, "u_texenv1");
    u_texgen      = glGetUniformLocation(s_prog, "u_texgen");
    glUseProgram(s_prog);
    glUniform1i(u_sampler0, 0);
    glUniform1i(u_sampler1, 1);

    // VBO for interleaved vertex data
    glGenBuffers(1, &s_vbo);
    memset(s_draw_cache, 0, sizeof(s_draw_cache));
    s_cache_lru_tick = 0;

    SDL_Log("gl_compat: initialized (prog=%u)", s_prog);
}

// ── Matrix operations ─────────────────────────────────────────────────────────
void glMatrixMode(GLenum mode) { s_matrix_mode = mode; }

void glLoadIdentity(void) { mat4_identity(current_matrix()); }

void glLoadMatrixf(const GLfloat *m) { memcpy(current_matrix()->m, m, 64); }

void glMultMatrixf(const GLfloat *m) {
    Mat4 a = *current_matrix();
    Mat4 b; memcpy(b.m, m, 64);
    mat4_mul(current_matrix(), &a, &b);
}

void glPushMatrix(void) {
    if (s_matrix_mode == GL_PROJECTION) {
        if (s_projection_top < MATRIX_STACK_DEPTH-1) {
            s_projection_stack[s_projection_top+1] = s_projection_stack[s_projection_top];
            s_projection_top++;
        }
    } else {
        if (s_modelview_top < MATRIX_STACK_DEPTH-1) {
            s_modelview_stack[s_modelview_top+1] = s_modelview_stack[s_modelview_top];
            s_modelview_top++;
        }
    }
}

void glPopMatrix(void) {
    if (s_matrix_mode == GL_PROJECTION) {
        if (s_projection_top > 0) s_projection_top--;
    } else {
        if (s_modelview_top > 0) s_modelview_top--;
    }
}

void glTranslatef(GLfloat x, GLfloat y, GLfloat z) {
    Mat4 t; mat4_identity(&t);
    t.m[12]=x; t.m[13]=y; t.m[14]=z;
    Mat4 a = *current_matrix(); mat4_mul(current_matrix(), &a, &t);
}

void glScalef(GLfloat x, GLfloat y, GLfloat z) {
    Mat4 s; mat4_identity(&s);
    s.m[0]=x; s.m[5]=y; s.m[10]=z;
    Mat4 a = *current_matrix(); mat4_mul(current_matrix(), &a, &s);
}

void glRotatef(GLfloat angle, GLfloat ax, GLfloat ay, GLfloat az) {
    float r = angle * (3.14159265358979f / 180.0f);
    float c = cosf(r), s = sinf(r);
    float l = sqrtf(ax*ax+ay*ay+az*az);
    if (l < 1e-7f) return;
    ax/=l; ay/=l; az/=l;
    Mat4 rot; mat4_identity(&rot);
    rot.m[0] = c+ax*ax*(1-c);     rot.m[1] = ay*ax*(1-c)+az*s;  rot.m[2] = az*ax*(1-c)-ay*s;
    rot.m[4] = ax*ay*(1-c)-az*s;  rot.m[5] = c+ay*ay*(1-c);     rot.m[6] = az*ay*(1-c)+ax*s;
    rot.m[8] = ax*az*(1-c)+ay*s;  rot.m[9] = ay*az*(1-c)-ax*s;  rot.m[10]= c+az*az*(1-c);
    Mat4 a = *current_matrix(); mat4_mul(current_matrix(), &a, &rot);
}

void glOrtho(GLdouble l, GLdouble r, GLdouble b, GLdouble t, GLdouble n, GLdouble f) {
    Mat4 m; mat4_identity(&m);
    m.m[0]  =  2.0f/(float)(r-l);
    m.m[5]  =  2.0f/(float)(t-b);
    m.m[10] = -2.0f/(float)(f-n);
    m.m[12] = -(float)(r+l)/(float)(r-l);
    m.m[13] = -(float)(t+b)/(float)(t-b);
    m.m[14] = -(float)(f+n)/(float)(f-n);
    *current_matrix() = m;
}

void glFrustum(GLdouble l, GLdouble r, GLdouble b, GLdouble t, GLdouble n, GLdouble f) {
    Mat4 m; memset(m.m, 0, sizeof(m.m));
    m.m[0]  =  2.0f*(float)n/(float)(r-l);
    m.m[5]  =  2.0f*(float)n/(float)(t-b);
    m.m[8]  =  (float)(r+l)/(float)(r-l);
    m.m[9]  =  (float)(t+b)/(float)(t-b);
    m.m[10] = -(float)(f+n)/(float)(f-n);
    m.m[11] = -1.0f;
    m.m[14] = -2.0f*(float)(f*n)/(float)(f-n);
    *current_matrix() = m;
}

// ── glGetFloatv / glGetDoublev intercepts ─────────────────────────────────────
void glGetFloatv(GLenum pname, GLfloat *data) {
    if (pname == GL_MODELVIEW_MATRIX) {
        memcpy(data, s_modelview_stack[s_modelview_top].m, 64); return;
    }
    if (pname == GL_PROJECTION_MATRIX) {
        memcpy(data, s_projection_stack[s_projection_top].m, 64); return;
    }
    // Pass through all other queries to GLES2
    // Use the real GLES2 glGetFloatv via a direct call (avoid macro recursion)
    REAL_glGetFloatv(pname, data);
}

void glGetDoublev(GLenum pname, GLdouble *data) {
    // Read float then convert — GLES2 has no glGetDoublev
    float tmp[16];
    glGetFloatv(pname, tmp);
    for (int i = 0; i < 16; i++) data[i] = (double)tmp[i];
}

// ── Enable / Disable intercepts ───────────────────────────────────────────────
void glEnable(GLenum cap) {
    switch (cap) {
        case GL_LIGHTING:    s_lighting_enabled = 1; break;
        case GL_LIGHT0: case GL_LIGHT1: case GL_LIGHT2: case GL_LIGHT3:
            s_lights[cap - GL_LIGHT0].enabled = 1; break;
        case GL_FOG:         s_fog_enabled = 1; break;
        case GL_ALPHA_TEST:  s_alpha_test_enabled = 1; break;
        case GL_TEXTURE_GEN_S: s_texgen_s = 1; break;
        case GL_TEXTURE_GEN_T: s_texgen_t = 1; break;
        case GL_NORMALIZE:   break;  // handled by per-vertex normalize in shader
        case GL_RESCALE_NORMAL: break;  // not supported in WebGL; normalize handled in shader
        case GL_COLOR_MATERIAL: break;  // silently ignore
        case GL_TEXTURE_2D:  break;  // not valid in GLES2; texture state is inferred from bindings
        default:
            // Pass through to GLES2
            {
                REAL_glEnable(cap);
            }
    }
}

void glDisable(GLenum cap) {
    switch (cap) {
        case GL_LIGHTING:    s_lighting_enabled = 0; break;
        case GL_LIGHT0: case GL_LIGHT1: case GL_LIGHT2: case GL_LIGHT3:
            s_lights[cap - GL_LIGHT0].enabled = 0; break;
        case GL_FOG:         s_fog_enabled = 0; break;
        case GL_ALPHA_TEST:  s_alpha_test_enabled = 0; break;
        case GL_TEXTURE_GEN_S: s_texgen_s = 0; break;
        case GL_TEXTURE_GEN_T: s_texgen_t = 0; break;
        case GL_NORMALIZE:   break;
        case GL_RESCALE_NORMAL: break;  // not supported in WebGL
        case GL_COLOR_MATERIAL: break;
        case GL_TEXTURE_2D:  break;  // not valid in GLES2
        default:
            {
                REAL_glDisable(cap);
            }
    }
}

// ── Lighting ──────────────────────────────────────────────────────────────────
void glLightfv(GLenum light, GLenum pname, const GLfloat *p) {
    int i = (int)(light - GL_LIGHT0);
    if (i < 0 || i >= MAX_FILL_LIGHTS) return;
    if (pname == GL_POSITION) {
        // Transform position to eye space using the current modelview matrix
        // For directional lights (w=0), we transform just the direction
        const float *mv = s_modelview_stack[s_modelview_top].m;
        float ep[4];
        for (int r = 0; r < 4; r++) {
            ep[r] = mv[0*4+r]*p[0] + mv[1*4+r]*p[1] + mv[2*4+r]*p[2] + mv[3*4+r]*p[3];
        }
        memcpy(s_lights[i].position, ep, sizeof(ep));
    } else if (pname == GL_DIFFUSE) {
        memcpy(s_lights[i].diffuse, p, 4*sizeof(float));
    } else if (pname == GL_AMBIENT) {
        memcpy(s_lights[i].ambient, p, 4*sizeof(float));
    }
}

void glLightModelfv(GLenum pname, const GLfloat *p) {
    if (pname == GL_LIGHT_MODEL_AMBIENT) memcpy(s_ambient_light, p, 4*sizeof(float));
}

void glLightModeli(GLenum pname, GLint param) {
    (void)pname; (void)param;  // GL_LIGHT_MODEL_TWO_SIDE – ignore for now
}

void glMaterialfv(GLenum face, GLenum pname, const GLfloat *p) {
    (void)face;
    if (pname == GL_DIFFUSE || pname == GL_AMBIENT_AND_DIFFUSE)
        memcpy(s_current_color, p, 4*sizeof(float));
}

void glColorMaterial(GLenum face, GLenum mode) { (void)face; (void)mode; }

// ── Fog ───────────────────────────────────────────────────────────────────────
void glFogi(GLenum pname, GLint param) {
    if (pname == GL_FOG_MODE)    s_fog_mode = param;
}
void glFogf(GLenum pname, GLfloat param) {
    if (pname == GL_FOG_START)   s_fog_start   = param;
    else if (pname == GL_FOG_END)     s_fog_end     = param;
    else if (pname == GL_FOG_DENSITY) s_fog_density = param;
}
void glFogfv(GLenum pname, const GLfloat *p) {
    if (pname == GL_FOG_COLOR) memcpy(s_fog_color, p, 4*sizeof(float));
    else glFogf(pname, p[0]);
}

// ── Alpha test ────────────────────────────────────────────────────────────────
void glAlphaFunc(GLenum func, GLclampf ref) {
    s_alpha_func = func;
    s_alpha_ref  = ref;
}

// ── Texture env ───────────────────────────────────────────────────────────────
void COMPAT_GL_ActiveTexture(GLenum unit)
{
    glActiveTexture(unit);
    s_active_texture = (int)(unit - GL_TEXTURE0);
}

void COMPAT_GL_BindTexture(GLenum target, GLuint texture)
{
    glBindTexture(target, texture);
    if (target == GL_TEXTURE_2D && s_active_texture >= 0 && s_active_texture < 2)
        s_bound_textures[s_active_texture] = texture;
}

void COMPAT_GL_DeleteTextures(GLsizei count, const GLuint* textures)
{
    for (GLsizei i = 0; i < count; i++)
    {
        for (int unit = 0; unit < 2; unit++)
            if (s_bound_textures[unit] == textures[i])
                s_bound_textures[unit] = 0;
    }
    glDeleteTextures(count, textures);
}

GLuint COMPAT_GL_CurrentTexture2D(void)
{
    return s_active_texture >= 0 && s_active_texture < 2 ? s_bound_textures[s_active_texture] : 0;
}

void glTexEnvi(GLenum target, GLenum pname, GLint param) {
    if (target != GL_TEXTURE_ENV) return;
    // Determine which texture unit
    int tu = s_active_texture;
    if (tu < 0 || tu > 1) tu = 0;

    if (pname == GL_TEXTURE_ENV_MODE) {
        if (param == GL_MODULATE)      s_texenv_mode[tu] = 0;
        else if (param == GL_ADD)      s_texenv_mode[tu] = 1;
        else if (param == GL_REPLACE)  s_texenv_mode[tu] = 2;
        else if (param == GL_COMBINE)  s_texenv_mode[tu] = 3;  // COMBINE_ADD default
    } else if (pname == GL_COMBINE_RGB && param == GL_ADD) {
        s_texenv_mode[tu] = 3;  // COMBINE_ADD
    }
}

void glTexGeni(GLenum coord, GLenum pname, GLint param) {
    if (pname == GL_TEXTURE_GEN_MODE && param == GL_SPHERE_MAP) {
        if (coord == GL_S) s_texgen_s = 1;
        if (coord == GL_T) s_texgen_t = 1;
    }
}

// ── Colors ────────────────────────────────────────────────────────────────────
void glColor4f(GLfloat r, GLfloat g, GLfloat b, GLfloat a) {
    s_current_color[0]=r; s_current_color[1]=g;
    s_current_color[2]=b; s_current_color[3]=a;
}
void glColor4fv(const GLfloat *v) { memcpy(s_current_color, v, 4*sizeof(float)); }
void glNormal3f(GLfloat nx, GLfloat ny, GLfloat nz) {
    s_imm_cur_nx=nx; s_imm_cur_ny=ny; s_imm_cur_nz=nz;
}

// ── Client-state vertex arrays ────────────────────────────────────────────────
void glEnableClientState(GLenum array) {
    switch (array) {
        case GL_VERTEX_ARRAY:        s_ca_vertex.enabled   = 1; break;
        case GL_NORMAL_ARRAY:        s_ca_normal.enabled   = 1; break;
        case GL_COLOR_ARRAY:         s_ca_color.enabled    = 1; break;
        case GL_TEXTURE_COORD_ARRAY: s_ca_texcoord[s_active_texcoord_unit].enabled = 1; break;
    }
}
void glDisableClientState(GLenum array) {
    switch (array) {
        case GL_VERTEX_ARRAY:        s_ca_vertex.enabled   = 0; break;
        case GL_NORMAL_ARRAY:        s_ca_normal.enabled   = 0; break;
        case GL_COLOR_ARRAY:         s_ca_color.enabled    = 0; break;
        case GL_TEXTURE_COORD_ARRAY: s_ca_texcoord[s_active_texcoord_unit].enabled = 0; break;
    }
}
void glClientActiveTexture(GLenum texture) {
    s_active_texcoord_unit = (int)(texture - GL_TEXTURE0);
    if (s_active_texcoord_unit < 0 || s_active_texcoord_unit > 1) s_active_texcoord_unit = 0;
}
void glVertexPointer(GLint size, GLenum type, GLsizei stride, const void *ptr) {
    s_ca_vertex.size=size; s_ca_vertex.type=type; s_ca_vertex.stride=stride; s_ca_vertex.ptr=ptr;
}
void glNormalPointer(GLenum type, GLsizei stride, const void *ptr) {
    s_ca_normal.size=3; s_ca_normal.type=type; s_ca_normal.stride=stride; s_ca_normal.ptr=ptr;
}
void glColorPointer(GLint size, GLenum type, GLsizei stride, const void *ptr) {
    s_ca_color.size=size; s_ca_color.type=type; s_ca_color.stride=stride; s_ca_color.ptr=ptr;
}
void glTexCoordPointer(GLint size, GLenum type, GLsizei stride, const void *ptr) {
    s_ca_texcoord[s_active_texcoord_unit].size=size;
    s_ca_texcoord[s_active_texcoord_unit].type=type;
    s_ca_texcoord[s_active_texcoord_unit].stride=stride;
    s_ca_texcoord[s_active_texcoord_unit].ptr=ptr;
}

// ── Draw calls ────────────────────────────────────────────────────────────────

// Count the highest index value in an index buffer to know how many vertices
// to upload.
static int max_index(GLenum type, const void *indices, GLsizei count) {
    int mx = 0;
    if (type == GL_UNSIGNED_INT) {
        const GLuint *p = (const GLuint *)indices;
        for (int i = 0; i < count; i++) if ((int)p[i] > mx) mx = (int)p[i];
    } else if (type == GL_UNSIGNED_SHORT) {
        const GLushort *p = (const GLushort *)indices;
        for (int i = 0; i < count; i++) if ((int)p[i] > mx) mx = (int)p[i];
    } else {
        const GLubyte *p = (const GLubyte *)indices;
        for (int i = 0; i < count; i++) if ((int)p[i] > mx) mx = (int)p[i];
    }
    return mx;
}

void glDrawElements(GLenum mode, GLsizei count, GLenum type, const void *indices) {
    if (!s_ca_vertex.ptr || count <= 0) return;

    gRenderStats.indexScans++;
    gRenderStats.indicesScanned += count;
    int vertex_count = max_index(type, indices, count) + 1;
    glDrawElements_WithVertexCount(mode, count, type, indices, vertex_count);
}

void COMPAT_GL_SetReflectionMap(const float* object, const float* normal, const float* camera)
{
    bool enabled = object && normal && camera;
    if (enabled || s_reflection_enabled)
        glUseProgram(s_prog);
    if (s_reflection_enabled != enabled)
    {
        s_reflection_enabled = enabled;
        glUniform1i(u_reflection_enabled, enabled);
    }
    if (enabled)
    {
        glUniformMatrix3fv(u_reflection_object, 1, GL_FALSE, object);
        glUniformMatrix3fv(u_reflection_normal, 1, GL_FALSE, normal);
        glUniform3fv(u_reflection_camera, 1, camera);
    }
}

void glDrawElements_WithVertexCount(GLenum mode, GLsizei count, GLenum type, const void *indices, int vertex_count) {
    if (!s_ca_vertex.ptr || count <= 0 || vertex_count <= 0) return;
    const GLuint attributes[] = {ATTRIB_POSITION, ATTRIB_NORMAL, ATTRIB_COLOR, ATTRIB_TEXCOORD0, ATTRIB_TEXCOORD1};

    upload_uniforms();

    const void *n_ptr = (s_ca_normal.enabled && s_ca_normal.ptr) ? s_ca_normal.ptr : NULL;
    const void *c_ptr = (s_ca_color.enabled && s_ca_color.ptr) ? s_ca_color.ptr : NULL;
    const void *t0_ptr = (s_ca_texcoord[0].enabled && s_ca_texcoord[0].ptr) ? s_ca_texcoord[0].ptr : NULL;
    const void *t1_ptr = (s_ca_texcoord[1].enabled && s_ca_texcoord[1].ptr) ? s_ca_texcoord[1].ptr : NULL;

    const int vertexLayout[] = {s_ca_vertex.size, s_ca_vertex.stride, s_ca_normal.stride,
        s_ca_color.stride, s_ca_texcoord[0].stride, s_ca_texcoord[1].stride};
    int effective_type = type;
    if (type == GL_UNSIGNED_INT && vertex_count <= 65535) {
        effective_type = GL_UNSIGNED_SHORT;
    }

    gRenderStats.cacheLookups++;
    int cache_idx = -1;
    if (!force_cache_misses() && (c_ptr || !s_ca_color.enabled))
    {
        cache_idx = dc_find(s_ca_vertex.ptr, vertex_count, n_ptr, c_ptr, t0_ptr, t1_ptr,
                            indices, count, effective_type, type, vertexLayout);
    }
    if (cache_idx >= 0) {
        DrawCacheEntry *e = &s_draw_cache[cache_idx];
        e->lru_tick = ++s_cache_lru_tick;
        gRenderStats.cacheHits++;

        if (e->vao)
            glBindVertexArray(e->vao);
        else {
            glBindBuffer(GL_ARRAY_BUFFER, e->vbo);
            GLVertexStreams_Bind(attributes, vertex_count);
            glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, e->ibo);
        }
        REAL_glDrawElements(mode, count, (GLenum)effective_type, 0);
        gRenderStats.drawCalls++;
        if (e->vao)
            glBindVertexArray(0);
        else
            disable_vertex_attribs();
        return;
    }

    gRenderStats.cacheMisses++;
    int slot = dc_find_lru();
    bool reuseIndices = false;
    bool reuseVertices = false;
    if (!force_cache_misses()) {
        int bestScore = 0;
        for (int i = 0; i < DRAW_CACHE_SIZE; i++) {
            DrawCacheEntry *entry = &s_draw_cache[i];
            bool sameVertices = entry->vbo && entry->v_ptr == s_ca_vertex.ptr && entry->v_count == vertex_count;
            bool sameIndices = entry->ibo && entry->idx_ptr == indices && entry->idx_count == count &&
                entry->idx_type == effective_type && entry->idx_source_type == type;
            int score = 2 * sameVertices + sameIndices;
            if (score <= bestScore)
                continue;
            bestScore = score;
            slot = i;
            reuseVertices = sameVertices;
            reuseIndices = sameIndices;
            if (score == 3)
                break;
        }
    }

    int ibo_bytes = 0;
    const void *ibo_src = indices;
    if (!reuseIndices && type == GL_UNSIGNED_INT) {
        if (vertex_count <= 65535) {
            int needed_size = count * (int)sizeof(GLushort);
            if (needed_size > s_index_conv_buf_capacity) {
                GLushort* grown = realloc(s_index_conv_buf, needed_size);
                if (!grown) return;
                s_index_conv_buf = grown;
                s_index_conv_buf_capacity = needed_size;
            }
            const GLuint *uint_idx = (const GLuint *)indices;
            for (int i = 0; i < count; i++) s_index_conv_buf[i] = (GLushort)uint_idx[i];
            ibo_bytes = needed_size;
            ibo_src = s_index_conv_buf;
        } else {
            ibo_bytes = count * (int)sizeof(GLuint);
            effective_type = GL_UNSIGNED_INT;
        }
    } else if (!reuseIndices) {
        GLsizei sz = (type == GL_UNSIGNED_SHORT) ? sizeof(GLushort) : sizeof(GLubyte);
        ibo_bytes = count * (int)sz;
    }

    DrawCacheEntry *e = &s_draw_cache[slot];
    if (e->valid)
        gRenderStats.cacheEvictions++;

    if (!e->vbo) glGenBuffers(1, &e->vbo);
    if (!e->ibo) glGenBuffers(1, &e->ibo);

    glBindBuffer(GL_ARRAY_BUFFER, e->vbo);
    const GLVertexStream streams[] = {
        {s_ca_vertex.ptr, s_ca_vertex.stride ? s_ca_vertex.stride : s_ca_vertex.size * (int)sizeof(float),
            s_ca_vertex.size >= 3 ? 3 : 2, {0}},
        {n_ptr, s_ca_normal.stride, 3, {0, 0, 1, 0}},
        {c_ptr, s_ca_color.stride, 4, {s_current_color[0], s_current_color[1], s_current_color[2], s_current_color[3]}},
        {t0_ptr, s_ca_texcoord[0].stride, 2, {0}},
        {t1_ptr, s_ca_texcoord[1].stride, 2, {0}},
    };
    unsigned dirty = e->dirtyStreams
        | ((e->n_ptr != n_ptr) << GL_STREAM_NORMAL)
        | ((e->c_ptr != c_ptr) << GL_STREAM_COLOR)
        | ((e->t0_ptr != t0_ptr) << GL_STREAM_UV0)
        | ((e->t1_ptr != t1_ptr) << GL_STREAM_UV1);
    if (!c_ptr && s_ca_color.enabled) dirty |= 1u << GL_STREAM_COLOR;
    if (memcmp(e->vertexLayout, vertexLayout, sizeof(vertexLayout)) != 0) dirty = GL_STREAM_ALL;
    int uploadCalls = 0;
    int vbo_bytes = GLVertexStreams_Upload(&s_vertexStreamScratch, streams, vertex_count, dirty, !reuseVertices, &uploadCalls);
    if (vbo_bytes < 0) return;
    gRenderStats.bufferUploadCalls += uploadCalls;
    gRenderStats.bufferUploadBytes += vbo_bytes;
    if (vbo_bytes) gRenderStats.verticesUploaded += vertex_count;
    bool configureVAO = !e->vao || e->v_count != vertex_count;
    if (s_use_draw_vaos && !e->vao)
        glGenVertexArrays(1, &e->vao);
    if (e->vao)
        glBindVertexArray(e->vao);
    if (!e->vao || configureVAO)
        GLVertexStreams_Bind(attributes, vertex_count);

    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, e->ibo);
    if (!reuseIndices) {
        glBufferData(GL_ELEMENT_ARRAY_BUFFER, ibo_bytes, ibo_src, GL_DYNAMIC_DRAW);
        gRenderStats.bufferUploadCalls++;
        gRenderStats.bufferUploadBytes += ibo_bytes;
    }

    e->v_ptr = s_ca_vertex.ptr;
    e->n_ptr = n_ptr;
    e->c_ptr = c_ptr;
    e->t0_ptr = t0_ptr;
    e->t1_ptr = t1_ptr;
    e->idx_ptr = indices;
    e->v_count = vertex_count;
    e->idx_count = count;
    e->idx_type = effective_type;
    e->idx_source_type = type;
    e->valid = 1;
    s_draw_cache_hints[RenderCacheLookupBucket(e->v_ptr, indices, 2 * DRAW_CACHE_SIZE)] = slot;
    e->dirtyStreams = 0;
    memcpy(e->vertexLayout, vertexLayout, sizeof(vertexLayout));
    e->lru_tick = ++s_cache_lru_tick;

    REAL_glDrawElements(mode, count, (GLenum)effective_type, 0);
    gRenderStats.drawCalls++;
    if (e->vao)
        glBindVertexArray(0);
    else
        disable_vertex_attribs();
}

void glDrawArrays(GLenum mode, GLint first, GLsizei count) {
    if (!s_ca_vertex.ptr || count <= 0) return;

    // Temporarily adjust pointer for 'first'
    // (Not fully correct for all types, but handles the common float case)
    const void *orig = s_ca_vertex.ptr;
    if (first != 0) {
        int vstride = s_ca_vertex.stride ? s_ca_vertex.stride : 3*sizeof(float);
        s_ca_vertex.ptr = (const char *)orig + first * vstride;
    }

    if (setup_vertex_attribs_from_arrays(count) < 0) { s_ca_vertex.ptr = orig; return; }
    upload_uniforms();

    s_ca_vertex.ptr = orig;

    typedef void (*real_draw_t)(GLenum,GLint,GLsizei);
    REAL_glDrawArrays(mode, 0, count);
    gRenderStats.drawCalls++;

    disable_vertex_attribs();
}

// ── Immediate mode ────────────────────────────────────────────────────────────

void glBegin(GLenum mode) {
    s_imm_prim  = mode;
    s_imm_count = 0;
    s_in_begin  = 1;
}

void glTexCoord2f(GLfloat s, GLfloat t) { s_imm_cur_s0=s; s_imm_cur_t0=t; }
void glTexCoord2fv(const GLfloat *v)    { s_imm_cur_s0=v[0]; s_imm_cur_t0=v[1]; }

static void imm_emit(float x, float y, float z) {
    if (s_imm_count >= IMMED_MAX_VERTS) return;
    ImmVert *v = &s_imm_verts[s_imm_count++];
    v->x = x; v->y = y; v->z = z;
    v->nx = s_imm_cur_nx; v->ny = s_imm_cur_ny; v->nz = s_imm_cur_nz;
    v->r  = s_current_color[0]; v->g  = s_current_color[1];
    v->b  = s_current_color[2]; v->a  = s_current_color[3];
    v->s0 = s_imm_cur_s0; v->t0 = s_imm_cur_t0;
}

void glVertex2f(GLfloat x, GLfloat y) { imm_emit(x, y, 0); }
void glVertex3f(GLfloat x, GLfloat y, GLfloat z) { imm_emit(x, y, z); }
void glVertex3fv(const GLfloat *v) { imm_emit(v[0], v[1], v[2]); }

void glEnd(void) {
    if (!s_in_begin || s_imm_count == 0) { s_in_begin = 0; return; }
    s_in_begin = 0;

    bool quads = s_imm_prim == GL_QUADS;
    int quadCount = quads ? s_imm_count / 4 : 0;
    int draw_cnt = quads ? quadCount * 4 : s_imm_count;
    if (!draw_cnt) return;
    GLenum draw_prim = s_imm_prim == GL_POLYGON ? GL_TRIANGLE_FAN : s_imm_prim;
    if (quads) {
        int indexBytes = GLQuadBuffer_Bind(&s_imm_quads, quadCount);
        if (indexBytes < 0) return;
        gRenderStats.bufferUploadCalls += indexBytes != 0;
        gRenderStats.bufferUploadBytes += indexBytes;
    }

    const int STRIDE = sizeof(ImmVert);
    glBindBuffer(GL_ARRAY_BUFFER, s_vbo);
    size_t uploaded = draw_cnt * STRIDE;
    if (!GLSmallVertexCache_Bind(s_imm_verts, uploaded, &uploaded))
        glBufferData(GL_ARRAY_BUFFER, uploaded, s_imm_verts, GL_STREAM_DRAW);
    gRenderStats.bufferUploadCalls += uploaded != 0;
    gRenderStats.bufferUploadBytes += uploaded;
    if (uploaded)
        gRenderStats.verticesUploaded += draw_cnt;

    glEnableVertexAttribArray(ATTRIB_POSITION);
    glVertexAttribPointer(ATTRIB_POSITION,  3, GL_FLOAT, GL_FALSE, STRIDE, (void*)(0*sizeof(float)));
    glEnableVertexAttribArray(ATTRIB_NORMAL);
    glVertexAttribPointer(ATTRIB_NORMAL,    3, GL_FLOAT, GL_FALSE, STRIDE, (void*)(3*sizeof(float)));
    glEnableVertexAttribArray(ATTRIB_COLOR);
    glVertexAttribPointer(ATTRIB_COLOR,     4, GL_FLOAT, GL_FALSE, STRIDE, (void*)(6*sizeof(float)));
    glEnableVertexAttribArray(ATTRIB_TEXCOORD0);
    glVertexAttribPointer(ATTRIB_TEXCOORD0, 2, GL_FLOAT, GL_FALSE, STRIDE, (void*)(10*sizeof(float)));
    glDisableVertexAttribArray(ATTRIB_TEXCOORD1);
    glVertexAttrib2f(ATTRIB_TEXCOORD1, 0, 0);

    // Force use_color_array = true for immediate mode (we baked per-vertex color).
    // Also force texcoord[0] array enabled so the shader uses the texture when one
    // is bound — even though GL_TEXTURE_COORD_ARRAY isn't explicitly enabled for
    // immediate-mode drawing (which uses glTexCoord2f, not a client array).
    int saved_use_color   = s_ca_color.enabled;
    int saved_tex0_enabled = s_ca_texcoord[0].enabled;
    s_ca_color.enabled = 1;
    s_ca_texcoord[0].enabled = 1;
    upload_uniforms();
    s_ca_color.enabled = saved_use_color;
    s_ca_texcoord[0].enabled = saved_tex0_enabled;

    if (quads) {
        REAL_glDrawElements(GL_TRIANGLES, quadCount * 6, GL_UNSIGNED_SHORT, 0);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
    } else {
        REAL_glDrawArrays(draw_prim, 0, draw_cnt);
    }
    gRenderStats.drawCalls++;

    disable_vertex_attribs();
    s_imm_count = 0;
}

// ── Stubs ─────────────────────────────────────────────────────────────────────
void glPolygonMode(GLenum face, GLenum mode) { (void)face; (void)mode; }
void glPushAttrib(GLbitfield mask) { (void)mask; }
void glPopAttrib(void) {}
void glDrawBuffer(GLenum buf) { (void)buf; }

// glHint — WebGL only supports GL_GENERATE_MIPMAP_HINT; silently ignore
// unsupported hints like GL_FOG_HINT to prevent GL_INVALID_ENUM errors.
void glHint(GLenum target, GLenum mode) {
    if (target == GL_GENERATE_MIPMAP_HINT) {
        REAL_glHint(target, mode);
    }
    // All other hints (GL_FOG_HINT, etc.) are no-ops in WebGL
}

// glIsEnabled — return tracked state for emulated caps; pass through for real ones.
// Without this, OGL_PushState() gets wrong values for GL_FOG and GL_NORMALIZE.
GLboolean glIsEnabled(GLenum cap) {
    switch (cap) {
        case GL_LIGHTING:       return s_lighting_enabled ? GL_TRUE : GL_FALSE;
        case GL_FOG:            return s_fog_enabled      ? GL_TRUE : GL_FALSE;
        case GL_ALPHA_TEST:     return s_alpha_test_enabled ? GL_TRUE : GL_FALSE;
        case GL_NORMALIZE:      return GL_FALSE;  // normalize is always handled in shader
        case GL_RESCALE_NORMAL: return GL_FALSE;
        case GL_COLOR_MATERIAL: return GL_FALSE;
        case GL_TEXTURE_2D:     return GL_FALSE;  // not tracked per-unit; state inferred from bindings
        case GL_TEXTURE_GEN_S:  return s_texgen_s ? GL_TRUE : GL_FALSE;
        case GL_TEXTURE_GEN_T:  return s_texgen_t ? GL_TRUE : GL_FALSE;
        default:
            return REAL_glIsEnabled(cap);
    }
}

// Apple extension stubs
void glGenFencesAPPLE(GLsizei n, GLuint *f)          { for(int i=0;i<n;i++) f[i]=0; }
void glDeleteFencesAPPLE(GLsizei n, const GLuint *f) { (void)n; (void)f; }
void glSetFenceAPPLE(GLuint f)                       { (void)f; }
void glFinishFenceAPPLE(GLuint f)                    { (void)f; }
GLboolean glTestFenceAPPLE(GLuint f)                 { (void)f; return GL_TRUE; }
GLboolean glIsFenceNV(GLuint f)                      { (void)f; return GL_FALSE; }
void glGenVertexArraysAPPLE(GLsizei n, GLuint *a)    { for(int i=0;i<n;i++) a[i]=0; }
void glBindVertexArrayAPPLE(GLuint a)                { (void)a; }
void glFlushVertexArrayRangeAPPLE(GLsizei l, void *p){ (void)l; (void)p; }
void glVertexArrayRangeAPPLE(GLsizei l, void *p)     { (void)l; (void)p; }
void glVertexArrayParameteriAPPLE(GLenum pname, GLint param) { (void)pname; (void)param; }

#endif // __EMSCRIPTEN__ || __ANDROID__
