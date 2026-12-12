// OPENGL RENDERING DRIVER
// (C) 2022 Iliyas Jorio
// This file is part of Mighty Mike. https://github.com/jorio/mightymike
//
// On PowerPC Macs, SDL 2.0.3's 2D renderer doesn't produce very fast results,
// especially if Altivec isn't available (G3 CPUs).
// So, on PPC, we bypass their renderer and use our own.
//
// Newer platforms may also benefit from this renderer
// as it is typically more performant than SDL's default renderer
// (e.g. up to 3x the framerate as SDL's metal renderer on M1 MBA, SDL 2.26)
//
// Additionally, people have reported issues with SDL's renderer with decent
// hardware on Windows (https://github.com/jorio/MightyMike/issues/13).
// The custom GL renderer has solved their issue.

#if GLRENDER

#include <SDL3/SDL.h>
#include "myglobals.h"
#include "externs.h"
#include "misc.h"
#include "renderdrivers.h"
#include "framebufferfilter.h"
#include "RenderBuffer.h"

#include <SDL3/SDL_opengl.h>

// RGB 5-6-5 appears to be the fastest format for streaming textures
// on graphics cards that ship with ancient PPC hardware
#define kFramePixelType GL_UNSIGNED_SHORT_5_6_5

#define kFrameTextureWidth 1024
#define kFrameTextureHeight 512

#if (kFramePixelType == GL_UNSIGNED_SHORT_5_6_5)
	#define kFrameInternalFormat	GL_RGB
	#define kFramePixelFormat		GL_RGB
	#define kFramePixelType			GL_UNSIGNED_SHORT_5_6_5
	#define kFrameBytesPerPixel		2
#elif (kFramePixelType == GL_UNSIGNED_SHORT_5_5_5_1)
	#define kFrameInternalFormat	GL_RGBA
	#define kFramePixelFormat		GL_RGBA
	#define kFramePixelType			GL_UNSIGNED_SHORT_5_5_5_1
	#define kFrameBytesPerPixel		2
#else
	#define kFrameInternalFormat	GL_RGBA
	#define kFramePixelFormat		GL_RGBA
	#define kFramePixelType			GL_UNSIGNED_BYTE
	#define kFrameBytesPerPixel		4
#endif

static SDL_GLContext gGLContext = NULL;
static GLuint gFrameTexture = 0;
static color_t* gFramePixels[2];
static int gCurrentFrameBuffer;
static bool gHasUploadedFrame;
static GLenum gFrameMagFilter;
static int gFrameWidth;
static int gFrameHeight;
static int gFramePixelZoom;
static GLint gMaxTextureSize = 0;
static SDL_Rect gFrameViewport;
static int gFramesToClear;

const char* gRendererName = "NULL";
Boolean gCanDoHQStretch = true;
float gFramebufferConvertMs = 0;
float gFramebufferUpdateTextureMs = 0;
float gFramebufferRenderTextureMs = 0;
float gFramebufferPresentMs = 0;
int gFramebufferUploadBytes = 0;

static float GLRender_ElapsedMs(uint64_t start, uint64_t end)
{
	return (float)((double)(end - start) * 1000.0 / (double)SDL_GetPerformanceFrequency());
}

#if _DEBUG
#define CHECK_GL_ERROR()												\
	do {					 											\
		GLenum err = glGetError();										\
		if (err != GL_NO_ERROR)											\
			DoFatalGLError(err, __func__, __LINE__);					\
	} while(0)

static void DoFatalGLError(GLenum error, const char* file, int line)
{
	static char alertbuf[1024];
	SDL_snprintf(alertbuf, sizeof(alertbuf), "OpenGL error 0x%x\nin %s:%d", error, file, line);
	DoFatalAlert(alertbuf);
}
#else
#define CHECK_GL_ERROR() do {} while(0)
#endif

SDL_Point FitRectKeepAR(
		int logicalWidth,
		int logicalHeight,
		int displayWidth,
		int displayHeight)
{
	float displayAR = (float)displayWidth / (float)displayHeight;
	float logicalAR = (float)logicalWidth / (float)logicalHeight;

	if (displayAR >= logicalAR)
	{
		return (SDL_Point) { displayHeight * logicalAR, displayHeight };
	}
	else
	{
		return (SDL_Point) { displayWidth, displayWidth / logicalAR };
	}
}

static void GLRender_InitMatrices(void)
{
	glMatrixMode(GL_PROJECTION);
	glLoadIdentity();
	glOrtho(0, VISIBLE_WIDTH, VISIBLE_HEIGHT, 0, 0, 1000);

	glMatrixMode(GL_MODELVIEW);
	glLoadIdentity();
}

static void InitTexture(int pixelZoom)
{
	gHasUploadedFrame = false;
	gCurrentFrameBuffer = 0;
	gFrameWidth = VISIBLE_WIDTH;
	gFrameHeight = VISIBLE_HEIGHT;
	gFramePixelZoom = pixelZoom;
	int frameBytes = gFrameWidth * gFrameHeight * pixelZoom * pixelZoom * (int)sizeof(color_t);
	gFramePixels[0] = (color_t*)NewPtrClear(frameBytes);
	gFramePixels[1] = (color_t*)NewPtrClear(frameBytes);
	GAME_ASSERT(gFramePixels[0] && gFramePixels[1]);
	glGenTextures(1, &gFrameTexture);
	CHECK_GL_ERROR();

	glBindTexture(GL_TEXTURE_2D, gFrameTexture);
	CHECK_GL_ERROR();

	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
	gFrameMagFilter = GL_NEAREST;

	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

	glTexImage2D(
			GL_TEXTURE_2D,
			0,
			kFrameInternalFormat,
			kFrameTextureWidth * pixelZoom,
			kFrameTextureHeight * pixelZoom,
			0,
			kFramePixelFormat,
			kFramePixelType,
			NULL // need initial call with NULL so glTexSubImage2D works later on
	);
	CHECK_GL_ERROR();
}

static void DeleteFrameTexture(void)
{
	for (int i = 0; i < 2; i++)
	{
		if (gFramePixels[i])
			DisposePtr((Ptr)gFramePixels[i]);
		gFramePixels[i] = NULL;
	}
	if (gFrameTexture != 0)
	{
		glDeleteTextures(1, &gFrameTexture);
		gFrameTexture = 0;
	}
}

void GLRender_Init(void)
{
	SDL_Log("Using special PPC renderer!");

#if FRAMEBUFFER_COLOR_DEPTH == 32
	gRendererName = "fastgl32";
#elif FRAMEBUFFER_COLOR_DEPTH == 16
	gRendererName = "fastgl16";
#else
	gRendererName = "gl??";
#endif

	gGLContext = SDL_GL_CreateContext(gSDLWindow);
	GAME_ASSERT(gGLContext);

	bool didMakeCurrent = SDL_GL_MakeCurrent(gSDLWindow, gGLContext);
	GAME_ASSERT_MESSAGE(didMakeCurrent, SDL_GetError());

	glGetIntegerv(GL_MAX_TEXTURE_SIZE, &gMaxTextureSize);
	SDL_Log("Max texture size: %d", (int) gMaxTextureSize);

	if (gMaxTextureSize < kFrameTextureWidth)
	{
		char message[128];
		SDL_snprintf(message, sizeof(message), "Your graphics card's max texture size (%d)\nis below the game's requirements (%d).", (int) gMaxTextureSize, kFrameTextureWidth);
		DoAlert(message);
	}

#if OSXPPC
	gCanDoHQStretch = false;
#else
	gCanDoHQStretch = gMaxTextureSize >= 2*kFrameTextureWidth;
#endif

#if !(NOVSYNC)
	SDL_GL_SetSwapInterval(1);
#else
	SDL_GL_SetSwapInterval(0);
#endif

	GLRender_InitMatrices();
	gFrameViewport = (SDL_Rect){0};
	gFramesToClear = 60;

	glDisable(GL_FOG);
	glEnable(GL_TEXTURE_2D);
	glEnable(GL_CULL_FACE);
	glDisable(GL_ALPHA_TEST);
	glDisable(GL_DEPTH_TEST);
	glDisable(GL_BLEND);
	glDisable(GL_LIGHTING);
//	glEnable(GL_COLOR_MATERIAL);
	glDepthMask(false);

	glColor4f(1,1,1,1);

	//glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
	glClearColor(0, 0, 0, 1);
	glClear(GL_COLOR_BUFFER_BIT);
	CHECK_GL_ERROR();

	InitTexture(1);
}

void GLRender_Shutdown(void)
{
	ShutdownRenderThreads();

	DeleteFrameTexture();

	if (gGLContext)
	{
        SDL_GL_DestroyContext(gGLContext);
		gGLContext = NULL;
	}
}

static SDL_Rect GetViewportSize(void)
{
	const int vw = VISIBLE_WIDTH;
	const int vh = VISIBLE_HEIGHT;

	int dw = 0;
	int dh = 0;
//	SDL_GL_GetDrawableSize(gSDLWindow, &dw, &dh);	// DON'T use SDL_GetWindowSize as it returns fake scaled pixels in HiDPI displays
	SDL_GetWindowSizeInPixels(gSDLWindow, &dw, &dh);

	SDL_Point size;
	if (gEffectiveScalingType == kScaling_PixelPerfect)
	{
		int zoom = GetMaxIntegerZoom(dw, dh);
		size = (SDL_Point) { zoom*vw, zoom*vh };
	}
	else
	{
		size = FitRectKeepAR(vw, vh, dw, dh);
	}

	return (SDL_Rect)
	{
		.x = (dw-size.x) / 2,
		.y = (dh-size.y) / 2,
		.w = size.x,
		.h = size.y
	};
}

void GLRender_PresentFramebuffer(void)
{
	const int vw = VISIBLE_WIDTH;
	const int vh = VISIBLE_HEIGHT;

	bool didMakeCurrent = SDL_GL_MakeCurrent(gSDLWindow, gGLContext);
	GAME_ASSERT_MESSAGE(didMakeCurrent, SDL_GetError());

	//-------------------------------------------------------------------------
	// Update dimensions

	SDL_Rect viewportRect = GetViewportSize();
	if (!SDL_RectsEqual(&viewportRect, &gFrameViewport))
	{
		gFrameViewport = viewportRect;
		glViewport(viewportRect.x, viewportRect.y, viewportRect.w, viewportRect.h);
		gFramesToClear = 60;
	}

	int scale = gEffectiveScalingType == kScaling_HQStretch ? 2 : 1;
	if (gFramePixelZoom != scale || gFrameWidth != vw || gFrameHeight != vh)
	{
		if (gFrameWidth != vw || gFrameHeight != vh)
			GLRender_InitMatrices();
		DeleteFrameTexture();
		InitTexture(scale);
	}

	int zvw = scale * vw;
	int zvh = scale * vh;

	//-------------------------------------------------------------------------
	uint64_t startTicks = SDL_GetPerformanceCounter();
	color_t* pixels = gFramePixels[gCurrentFrameBuffer];
	bool needsConversion = !gHasUploadedFrame || FramebufferConversionNeeded();
	if (needsConversion)
		ConvertFramebufferMT(pixels);
	uint64_t endTicks = SDL_GetPerformanceCounter();
	gFramebufferConvertMs = GLRender_ElapsedMs(startTicks, endTicks);

	//-------------------------------------------------------------------------
	// Draw the quad

	// On a Mini G4, NOT clearing the screen increases the framerate by 8%
	// so don't do it unless the viewport rectangle has recently changed.
	if (gFramesToClear > 0)
	{
		gFramesToClear--;
		glClearColor(0,0,0,1);
#if _DEBUG
		if (gFramesToClear > 4)
			glClearColor(0,0,1,1);
#endif
		glClear(GL_COLOR_BUFFER_BIT);
	}

	glBindTexture(GL_TEXTURE_2D, gFrameTexture);

	GLenum magFilter = gEffectiveScalingType == kScaling_PixelPerfect ? GL_NEAREST : GL_LINEAR;
	if (magFilter != gFrameMagFilter)
	{
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, magFilter);
		gFrameMagFilter = magFilter;
	}

	startTicks = SDL_GetPerformanceCounter();
	RenderDamageRect damage[RENDER_DAMAGE_BANDS];
	int count = needsConversion ? RenderBuffer_GetDamage(pixels,
		gHasUploadedFrame ? gFramePixels[gCurrentFrameBuffer ^ 1] : NULL,
		zvw, zvh, kFrameBytesPerPixel, damage) : 0;
	gFramebufferUploadBytes = 0;
	if (count)
	{
		bool needsRowLength = count > 1 || damage[0].w != zvw;
		if (needsRowLength)
			glPixelStorei(GL_UNPACK_ROW_LENGTH, zvw);
		for (int i = 0; i < count; i++)
		{
			RenderDamageRect r = damage[i];
			glTexSubImage2D(GL_TEXTURE_2D, 0, r.x, r.y, r.w, r.h,
				kFramePixelFormat, kFramePixelType, pixels + r.y * zvw + r.x);
			gFramebufferUploadBytes += r.w * kFrameBytesPerPixel * r.h;
		}
		if (needsRowLength)
			glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
		CHECK_GL_ERROR();
		gHasUploadedFrame = true;
		gCurrentFrameBuffer ^= 1;
	}
	endTicks = SDL_GetPerformanceCounter();
	gFramebufferUpdateTextureMs = GLRender_ElapsedMs(startTicks, endTicks);

	const float umax = vw * (1.0f / kFrameTextureWidth);
	const float vmax = vh * (1.0f / kFrameTextureHeight);

	glBegin(GL_QUADS);
	glTexCoord2f(   0, vmax); glVertex3f( 0, vh, 0);
	glTexCoord2f(umax, vmax); glVertex3f(vw, vh, 0);
	glTexCoord2f(umax,    0); glVertex3f(vw,  0, 0);
	glTexCoord2f(   0,    0); glVertex3f( 0,  0, 0);
	startTicks = SDL_GetPerformanceCounter();
	glEnd();
	endTicks = SDL_GetPerformanceCounter();
	gFramebufferRenderTextureMs = GLRender_ElapsedMs(startTicks, endTicks);
	CHECK_GL_ERROR();

	startTicks = SDL_GetPerformanceCounter();
	SDL_GL_SwapWindow(gSDLWindow);
	endTicks = SDL_GetPerformanceCounter();
	gFramebufferPresentMs = GLRender_ElapsedMs(startTicks, endTicks);

}

#endif // GLRENDER
