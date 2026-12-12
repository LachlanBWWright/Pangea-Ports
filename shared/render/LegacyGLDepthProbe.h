#ifndef PANGEA_LEGACY_GL_DEPTH_PROBE_H
#define PANGEA_LEGACY_GL_DEPTH_PROBE_H

typedef struct
{
    PFNGLGENQUERIESPROC generate;
    PFNGLDELETEQUERIESPROC destroy;
    PFNGLBEGINQUERYPROC begin;
    PFNGLENDQUERYPROC end;
    PFNGLGETQUERYOBJECTUIVPROC result;
    GLuint query;
    GLint sampleX, sampleY;
    GLboolean initialized;
    GLboolean sampled;
    GLboolean pending;
    GLboolean blocked;
} LegacyGLDepthProbe;

static inline void LegacyGLDepthProbeDispose(LegacyGLDepthProbe* probe)
{
    if (probe->query)
        probe->destroy(1, &probe->query);
    *probe = (LegacyGLDepthProbe){0};
}

static inline GLboolean LegacyGLDepthProbeBlocked(
    LegacyGLDepthProbe* probe, const GLint viewport[4], GLint x, GLint y, GLfloat depth, GLboolean sample)
{
    if (x < viewport[0] || y < viewport[1]
        || x >= viewport[0] + viewport[2] || y >= viewport[1] + viewport[3])
        return GL_FALSE;

    sample = sample || !probe->sampled ||
        x < probe->sampleX - 8 || x > probe->sampleX + 8 ||
        y < probe->sampleY - 8 || y > probe->sampleY + 8;

    if (!probe->initialized)
    {
        probe->initialized = GL_TRUE;
        probe->generate = (PFNGLGENQUERIESPROC) SDL_GL_GetProcAddress("glGenQueries");
        probe->destroy = (PFNGLDELETEQUERIESPROC) SDL_GL_GetProcAddress("glDeleteQueries");
        probe->begin = (PFNGLBEGINQUERYPROC) SDL_GL_GetProcAddress("glBeginQuery");
        probe->end = (PFNGLENDQUERYPROC) SDL_GL_GetProcAddress("glEndQuery");
        probe->result = (PFNGLGETQUERYOBJECTUIVPROC) SDL_GL_GetProcAddress("glGetQueryObjectuiv");
        if (probe->generate && probe->destroy && probe->begin && probe->end && probe->result)
            probe->generate(1, &probe->query);
    }

    if (!probe->query)
        return GL_FALSE;

    if (probe->pending)
    {
        GLuint available;
        probe->result(probe->query, GL_QUERY_RESULT_AVAILABLE, &available);
        if (!available)
            return probe->blocked;
        GLuint visible;
        probe->result(probe->query, GL_QUERY_RESULT, &visible);
        probe->blocked = visible == 0;
        probe->pending = GL_FALSE;
    }

    if (!sample)
        return probe->blocked;

    glPushAttrib(GL_ENABLE_BIT | GL_DEPTH_BUFFER_BIT | GL_COLOR_BUFFER_BIT | GL_POINT_BIT | GL_TRANSFORM_BIT);
    glEnable(GL_DEPTH_TEST);
    glDisable(GL_ALPHA_TEST);
    glDisable(GL_POINT_SMOOTH);
    glDepthFunc(GL_LEQUAL);
    glDepthMask(GL_FALSE);
    glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
    glPointSize(1.0f);
    glMatrixMode(GL_PROJECTION);
    glPushMatrix();
    glLoadIdentity();
    glMatrixMode(GL_MODELVIEW);
    glPushMatrix();
    glLoadIdentity();

    probe->begin(GL_SAMPLES_PASSED, probe->query);
    glBegin(GL_POINTS);
    glVertex3f(
        2.0f * (x - viewport[0] + 0.5f) / viewport[2] - 1.0f,
        2.0f * (y - viewport[1] + 0.5f) / viewport[3] - 1.0f,
        2.0f * depth - 1.0f);
    glEnd();
    probe->end(GL_SAMPLES_PASSED);
    probe->pending = GL_TRUE;
    probe->sampled = GL_TRUE;
    probe->sampleX = x;
    probe->sampleY = y;

    glPopMatrix();
    glMatrixMode(GL_PROJECTION);
    glPopMatrix();
    glPopAttrib();
    return probe->blocked;
}

#endif
