#ifndef PANGEA_GL_DEPTH_PROBE_H
#define PANGEA_GL_DEPTH_PROBE_H

typedef struct
{
    GLuint program;
    GLuint vao;
    GLuint vertex;
    GLuint query;
    GLint position;
    GLint sampleX, sampleY;
    GLboolean sampled;
    GLboolean pending;
    GLboolean blocked;
} GLDepthProbe;

static inline GLuint GLDepthProbeCompile(GLenum type, const char* source)
{
    GLuint shader = glCreateShader(type);
    glShaderSource(shader, 1, &source, NULL);
    glCompileShader(shader);
    return shader;
}

static inline GLboolean GLDepthProbeInit(GLDepthProbe* probe)
{
    GLuint vertex = GLDepthProbeCompile(GL_VERTEX_SHADER,
        "#version 300 es\n"
        "uniform vec3 uPosition;\n"
        "layout(location = 0) in float aOffset;\n"
        "void main() { gl_Position = vec4(uPosition.x + aOffset, uPosition.yz, 1.0); gl_PointSize = 1.0; }\n");
    GLuint fragment = GLDepthProbeCompile(GL_FRAGMENT_SHADER,
        "#version 300 es\n"
        "precision mediump float;\n"
        "out vec4 color;\n"
        "void main() { color = vec4(0.0); }\n");
    probe->program = glCreateProgram();
    glAttachShader(probe->program, vertex);
    glAttachShader(probe->program, fragment);
    glLinkProgram(probe->program);
    glDeleteShader(vertex);
    glDeleteShader(fragment);

    GLint linked;
    glGetProgramiv(probe->program, GL_LINK_STATUS, &linked);
    if (!linked)
    {
        glDeleteProgram(probe->program);
        probe->program = 0;
        return GL_FALSE;
    }

    probe->position = glGetUniformLocation(probe->program, "uPosition");
    GLint vao, buffer;
    glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &vao);
    glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &buffer);
    glGenVertexArrays(1, &probe->vao);
    glBindVertexArray(probe->vao);
    glGenBuffers(1, &probe->vertex);
    glBindBuffer(GL_ARRAY_BUFFER, probe->vertex);
    const GLfloat offset = 0.0f;
    glBufferData(GL_ARRAY_BUFFER, sizeof(offset), &offset, GL_STATIC_DRAW);
    glVertexAttribPointer(0, 1, GL_FLOAT, GL_FALSE, 0, NULL);
    glEnableVertexAttribArray(0);
    glBindVertexArray(vao);
    glBindBuffer(GL_ARRAY_BUFFER, buffer);
    glGenQueries(1, &probe->query);
    return GL_TRUE;
}

static inline void GLDepthProbeDispose(GLDepthProbe* probe)
{
    if (probe->program)
    {
        glDeleteQueries(1, &probe->query);
        glDeleteBuffers(1, &probe->vertex);
        glDeleteVertexArrays(1, &probe->vao);
        glDeleteProgram(probe->program);
    }
    *probe = (GLDepthProbe){0};
}

static inline GLboolean GLDepthProbeBlocked(GLDepthProbe* probe, const GLint viewport[4],
    GLint x, GLint y, GLfloat depth, GLboolean sample, GLboolean depthWrite)
{
    if (x < viewport[0] || y < viewport[1]
        || x >= viewport[0] + viewport[2] || y >= viewport[1] + viewport[3])
        return GL_FALSE;

    // Refresh sooner when the sun has moved noticeably since the last query.
    sample = sample || !probe->sampled ||
        x < probe->sampleX - 8 || x > probe->sampleX + 8 ||
        y < probe->sampleY - 8 || y > probe->sampleY + 8;
    if (!sample && !probe->pending)
        return probe->blocked;

    if (!probe->program && !GLDepthProbeInit(probe))
        return GL_FALSE;

    if (probe->pending)
    {
        GLuint ready;
        glGetQueryObjectuiv(probe->query, GL_QUERY_RESULT_AVAILABLE, &ready);
        if (!ready)
            return probe->blocked;
        GLuint visible;
        glGetQueryObjectuiv(probe->query, GL_QUERY_RESULT, &visible);
        probe->blocked = !visible;
        probe->pending = GL_FALSE;
    }

    if (!sample)
        return probe->blocked;

    GLint program, vao, depthFunc;
    GLboolean colorWrite[4];
    GLboolean depthTest = glIsEnabled(GL_DEPTH_TEST);
    glGetIntegerv(GL_CURRENT_PROGRAM, &program);
    glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &vao);
    glGetIntegerv(GL_DEPTH_FUNC, &depthFunc);
    glGetBooleanv(GL_COLOR_WRITEMASK, colorWrite);

    glUseProgram(probe->program);
    glBindVertexArray(probe->vao);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glDepthMask(GL_FALSE);
    glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
    glUniform3f(probe->position,
        2.0f * (x - viewport[0] + 0.5f) / viewport[2] - 1.0f,
        2.0f * (y - viewport[1] + 0.5f) / viewport[3] - 1.0f,
        2.0f * depth - 1.0f);
    glBeginQuery(GL_ANY_SAMPLES_PASSED, probe->query);
    glDrawArrays(GL_POINTS, 0, 1);
    glEndQuery(GL_ANY_SAMPLES_PASSED);
    probe->pending = GL_TRUE;
    probe->sampled = GL_TRUE;
    probe->sampleX = x;
    probe->sampleY = y;

    glColorMask(colorWrite[0], colorWrite[1], colorWrite[2], colorWrite[3]);
    glDepthMask(depthWrite);
    glDepthFunc(depthFunc);
    if (!depthTest)
        glDisable(GL_DEPTH_TEST);
    glBindVertexArray(vao);
    glUseProgram(program);
    return probe->blocked;
}

#endif
