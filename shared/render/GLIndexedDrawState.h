#ifndef PANGEA_GL_INDEXED_DRAW_STATE_H
#define PANGEA_GL_INDEXED_DRAW_STATE_H

static inline void GLIndexedDrawState_Bind(GLuint* vao, unsigned* enabled, unsigned needed)
{
    if (!*vao)
        glGenVertexArrays(1, vao);
    glBindVertexArray(*vao);
    unsigned changed = *enabled ^ needed;
    for (unsigned i = 0; i < 5; i++)
    {
        unsigned bit = 1u << i;
        if (!(changed & bit))
            continue;
        if (needed & bit)
            glEnableVertexAttribArray(i);
        else
            glDisableVertexAttribArray(i);
    }
    *enabled = needed;
}

static inline void GLIndexedDrawState_Defaults(unsigned enabled)
{
    if (!(enabled & (1u << ATTRIB_LOCATION_NORMAL)))
        glVertexAttrib3f(ATTRIB_LOCATION_NORMAL, 0, 1, 0);
    if (!(enabled & (1u << ATTRIB_LOCATION_COLOR)))
        glVertexAttrib4f(ATTRIB_LOCATION_COLOR, 1, 1, 1, 1);
    if (!(enabled & (1u << ATTRIB_LOCATION_TEXCOORD0)))
        glVertexAttrib2f(ATTRIB_LOCATION_TEXCOORD0, 0, 0);
    if (!(enabled & (1u << ATTRIB_LOCATION_TEXCOORD1)))
        glVertexAttrib2f(ATTRIB_LOCATION_TEXCOORD1, 0, 0);
}

#endif
