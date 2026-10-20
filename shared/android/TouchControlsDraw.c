#include "TouchControlsDraw.h"
#include "TouchControls.h"
#ifdef __ANDROID__
#include <GLES3/gl3.h>
#include "TouchControlsGeometry.h"

void TouchControls_DrawGL(SDL_Window* window)
{
    const TouchLayout* l=geometry(); if(!l) return;
    /* Resources belong to the current GL context; recreate after context replacement. */
    static SDL_GLContext context;
    static GLuint program,vao,vbo;
    SDL_GLContext current=SDL_GL_GetCurrentContext();
    if(!current) return;
    if(context!=current){context=current;program=vao=vbo=0;}
    GLint prevProgram,prevVAO,prevBuffer,viewport[4],srcRGB,dstRGB,srcA,dstA,eqRGB,eqA;
    GLboolean blend=glIsEnabled(GL_BLEND),depth=glIsEnabled(GL_DEPTH_TEST),cull=glIsEnabled(GL_CULL_FACE),scissor=glIsEnabled(GL_SCISSOR_TEST),stencil=glIsEnabled(GL_STENCIL_TEST),mask[4];
    glGetIntegerv(GL_CURRENT_PROGRAM,&prevProgram);glGetIntegerv(GL_VERTEX_ARRAY_BINDING,&prevVAO);glGetIntegerv(GL_ARRAY_BUFFER_BINDING,&prevBuffer);glGetIntegerv(GL_VIEWPORT,viewport);
    glGetIntegerv(GL_BLEND_SRC_RGB,&srcRGB);glGetIntegerv(GL_BLEND_DST_RGB,&dstRGB);glGetIntegerv(GL_BLEND_SRC_ALPHA,&srcA);glGetIntegerv(GL_BLEND_DST_ALPHA,&dstA);
    glGetIntegerv(GL_BLEND_EQUATION_RGB,&eqRGB);glGetIntegerv(GL_BLEND_EQUATION_ALPHA,&eqA);glGetBooleanv(GL_COLOR_WRITEMASK,mask);
    if(!program)
    {
        const char* vs="#version 300 es\nlayout(location=0) in vec2 pos;layout(location=1) in vec4 col;uniform vec2 size;out vec4 color;void main(){gl_Position=vec4(pos.x/size.x*2.-1.,1.-pos.y/size.y*2.,0.,1.);color=col;}";
        const char* fs="#version 300 es\nprecision mediump float;in vec4 color;out vec4 outColor;void main(){outColor=color;}";
        GLuint v=glCreateShader(GL_VERTEX_SHADER),f=glCreateShader(GL_FRAGMENT_SHADER);
        glShaderSource(v,1,&vs,NULL);glCompileShader(v);glShaderSource(f,1,&fs,NULL);glCompileShader(f);
        program=glCreateProgram();glAttachShader(program,v);glAttachShader(program,f);glLinkProgram(program);glDeleteShader(v);glDeleteShader(f);
        GLint linked=GL_FALSE;
        glGetProgramiv(program,GL_LINK_STATUS,&linked);
        if(!linked)
        {
            char log[512];glGetProgramInfoLog(program,sizeof log,NULL,log);
            SDL_Log("Touch overlay shader failed: %s",log);
            glDeleteProgram(program);program=0;
            return;
        }
        glGenVertexArrays(1,&vao);glGenBuffers(1,&vbo);
    }
    int width,height;SDL_GetWindowSizeInPixels(window,&width,&height);glViewport(0,0,width,height);
    glDisable(GL_DEPTH_TEST);glDisable(GL_CULL_FACE);glDisable(GL_SCISSOR_TEST);glDisable(GL_STENCIL_TEST);glEnable(GL_BLEND);glColorMask(GL_TRUE,GL_TRUE,GL_TRUE,GL_TRUE);
    glBlendEquation(GL_FUNC_ADD);glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);glUseProgram(program);glUniform2f(glGetUniformLocation(program,"size"),l->width,l->height);
    glBindVertexArray(vao);glBindBuffer(GL_ARRAY_BUFFER,vbo);glBufferData(GL_ARRAY_BUFFER,count*sizeof(Vertex),vertices,GL_STREAM_DRAW);
    glEnableVertexAttribArray(0);glVertexAttribPointer(0,2,GL_FLOAT,GL_FALSE,sizeof(Vertex),(void*)0);
    glEnableVertexAttribArray(1);glVertexAttribPointer(1,4,GL_FLOAT,GL_FALSE,sizeof(Vertex),(void*)(2*sizeof(float)));glDrawArrays(GL_TRIANGLES,0,count);
    glBindVertexArray(prevVAO);glBindBuffer(GL_ARRAY_BUFFER,prevBuffer);glUseProgram(prevProgram);glViewport(viewport[0],viewport[1],viewport[2],viewport[3]);
    glBlendFuncSeparate(srcRGB,dstRGB,srcA,dstA);glBlendEquationSeparate(eqRGB,eqA);glColorMask(mask[0],mask[1],mask[2],mask[3]);
    if(!blend)glDisable(GL_BLEND);
    if(depth)glEnable(GL_DEPTH_TEST);
    if(cull)glEnable(GL_CULL_FACE);
    if(scissor)glEnable(GL_SCISSOR_TEST);
    if(stencil)glEnable(GL_STENCIL_TEST);
}

void TouchControls_DrawSDL(SDL_Renderer* renderer)
{
    const TouchLayout* l=geometry();if(!l)return;
    int logicalW,logicalH;SDL_RendererLogicalPresentation mode;
    SDL_GetRenderLogicalPresentation(renderer,&logicalW,&logicalH,&mode);
    SDL_Rect viewport,clip;float scaleX,scaleY;bool clipped=SDL_RenderClipEnabled(renderer);SDL_BlendMode blend;
    SDL_GetRenderViewport(renderer,&viewport);SDL_GetRenderClipRect(renderer,&clip);SDL_GetRenderScale(renderer,&scaleX,&scaleY);SDL_GetRenderDrawBlendMode(renderer,&blend);
    SDL_SetRenderLogicalPresentation(renderer,0,0,SDL_LOGICAL_PRESENTATION_DISABLED);SDL_SetRenderViewport(renderer,NULL);SDL_SetRenderClipRect(renderer,NULL);SDL_SetRenderScale(renderer,1,1);SDL_SetRenderDrawBlendMode(renderer,SDL_BLENDMODE_BLEND);
    int w,h;SDL_GetRenderOutputSize(renderer,&w,&h);
    static SDL_Vertex converted[24000];
    for(int i=0;i<count;i++)converted[i]=(SDL_Vertex){{vertices[i].x*w/l->width,vertices[i].y*h/l->height},{vertices[i].r,vertices[i].g,vertices[i].b,vertices[i].a},{0,0}};
    SDL_RenderGeometry(renderer,NULL,converted,count,NULL,0);
    SDL_SetRenderLogicalPresentation(renderer,logicalW,logicalH,mode);SDL_SetRenderViewport(renderer,&viewport);SDL_SetRenderClipRect(renderer,clipped?&clip:NULL);SDL_SetRenderScale(renderer,scaleX,scaleY);SDL_SetRenderDrawBlendMode(renderer,blend);
}
#endif
