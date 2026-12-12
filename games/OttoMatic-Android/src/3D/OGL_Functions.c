#include <SDL3/SDL.h>
#include <SDL3/SDL_opengl.h>

#include "game.h"

PFNGLACTIVETEXTUREARBPROC			procptr_glActiveTextureARB			= NULL;
PFNGLCLIENTACTIVETEXTUREARBPROC		procptr_glClientActiveTextureARB	= NULL;

#if defined(__EMSCRIPTEN__) || defined(__ANDROID__)
// WebGL doesn't support glClientActiveTexture because it's part of the legacy
// fixed-function pipeline. However, we need to route it to the vertex array
// compat layer so it tracks which texture unit is active for tex coord pointers.
static void glClientActiveTexture_compat(GLenum texture)
{
	extern void CompatGL_ClientActiveTexture(GLenum texture);
	CompatGL_ClientActiveTexture(texture);
}
#endif

void OGL_InitFunctions(void)
{
#if defined(__EMSCRIPTEN__) || defined(__ANDROID__)
	procptr_glActiveTextureARB = (PFNGLACTIVETEXTUREARBPROC) SDL_GL_GetProcAddress("glActiveTexture");
	procptr_glClientActiveTextureARB = (PFNGLCLIENTACTIVETEXTUREARBPROC) glClientActiveTexture_compat;
	GAME_ASSERT(procptr_glActiveTextureARB);
	ModernGL_Init();
#else
	procptr_glActiveTextureARB = (PFNGLACTIVETEXTUREARBPROC) SDL_GL_GetProcAddress("glActiveTextureARB");
	if (!procptr_glActiveTextureARB)
		procptr_glActiveTextureARB = (PFNGLACTIVETEXTUREARBPROC) SDL_GL_GetProcAddress("glActiveTexture");

	GAME_ASSERT(procptr_glActiveTextureARB);
	procptr_glClientActiveTextureARB = (PFNGLCLIENTACTIVETEXTUREARBPROC) SDL_GL_GetProcAddress("glClientActiveTextureARB");
	if (!procptr_glClientActiveTextureARB)
		procptr_glClientActiveTextureARB = (PFNGLCLIENTACTIVETEXTUREARBPROC) SDL_GL_GetProcAddress("glClientActiveTexture");

	GAME_ASSERT(procptr_glClientActiveTextureARB);
#endif
}
