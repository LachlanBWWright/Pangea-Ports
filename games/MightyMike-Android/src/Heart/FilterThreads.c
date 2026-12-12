// FRAMEBUFFER FILTER
// (C) 2025 Iliyas Jorio
// This file is part of Mighty Mike. https://github.com/jorio/mightymike

#include <SDL3/SDL_mutex.h>
#include <SDL3/SDL_thread.h>

#include "externs.h"
#include "misc.h"
#include "window.h"
#include "framebufferfilter.h"

int gNumThreads = 0;

static SDL_Thread* gRenderThreadPool[MAX_RENDER_THREADS];
static SDL_Mutex* gMutex;
static SDL_Condition* gCondition_GetToWork;			// Main thread tells worker threads to start processing the image
static SDL_Condition* gCondition_AllThreadsReady;	// Last thread tells main thread the image is complete
static bool gQuitRenderThreads = false;
static int gPendingWorkers;
static unsigned gFrameGeneration;

static color_t gScratch[1024*512];  // todo: actual size
static color_t* gFinalColor = NULL;
static uint8_t* gLastIndexedFrame;
static int gLastWidth, gLastHeight;
static uint32_t gLastPalette[256];
static uint16_t gLastPalette16[256];
static int gLastScalingType;
static bool gLastDithering;

bool FramebufferConversionNeeded(void)
{
	return !gLastIndexedFrame || gLastWidth != VISIBLE_WIDTH || gLastHeight != VISIBLE_HEIGHT ||
		gLastScalingType != gEffectiveScalingType ||
		gLastDithering != gGamePrefs.filterDithering ||
		SDL_memcmp(gLastPalette, gGamePalette.finalColors32, sizeof(gLastPalette)) != 0 ||
		SDL_memcmp(gLastPalette16, gGamePalette.finalColors16, sizeof(gLastPalette16)) != 0 ||
		SDL_memcmp(gLastIndexedFrame, gIndexedFramebuffer, (size_t) VISIBLE_WIDTH * VISIBLE_HEIGHT) != 0;
}

// ----------------------------------------------------------------------------

static void Convert(int threadNum, int firstRow, int numRows)
{
	bool doX2 = gEffectiveScalingType == kScaling_HQStretch;

	color_t* scratch = doX2 ? gScratch: gFinalColor;

	if (gGamePrefs.filterDithering)
		IndexedFramebufferToColor_FilterDithering(scratch, threadNum, firstRow, numRows);
	else
		IndexedFramebufferToColor_NoFilter(scratch, firstRow, numRows);

	if (gEffectiveScalingType == kScaling_HQStretch)
		DoublePixels(scratch, gFinalColor, firstRow, numRows);
}

static int ConverterThread(void* data)
{
	int threadNum = *(const int*) data;
	unsigned lastFrame = 0;

	SDL_LockMutex(gMutex);
	for (;;)
	{
		while (!gQuitRenderThreads && lastFrame == gFrameGeneration)
			SDL_WaitCondition(gCondition_GetToWork, gMutex);
		if (gQuitRenderThreads)
			break;
		lastFrame = gFrameGeneration;
		SDL_UnlockMutex(gMutex);

		int rowsPerThread = VISIBLE_HEIGHT / gNumThreads;
		int extraRows = VISIBLE_HEIGHT % gNumThreads;
		int firstRow = threadNum * rowsPerThread + SDL_min(threadNum, extraRows);
		Convert(threadNum, firstRow, rowsPerThread + (threadNum < extraRows));
		SDL_LockMutex(gMutex);
		if (--gPendingWorkers == 0)
			SDL_SignalCondition(gCondition_AllThreadsReady);
	}
	SDL_UnlockMutex(gMutex);

	return 0;
}

void InitRenderThreads(void)
{
	static int threadIndices[MAX_RENDER_THREADS];
	char name[32];

	GAME_ASSERT(gNumThreads == 0);
	GAME_ASSERT(gPendingWorkers == 0);
	GAME_ASSERT(!gMutex);
	GAME_ASSERT(!gCondition_GetToWork);
	GAME_ASSERT(!gCondition_AllThreadsReady);

#if defined(EMSCRIPTEN_SINGLE_THREAD)
	// WebAssembly build: force single-threaded rendering to avoid the
	// COOP/COEP header requirement that web-worker threads impose.
	gNumThreads = 1;
#else
	gNumThreads = SDL_GetNumLogicalCPUCores();
	gNumThreads = SDL_clamp(gNumThreads, 1, MAX_RENDER_THREADS);
#endif
	SDL_Log("Render thread pool: %d", gNumThreads);

	if (gNumThreads <= 1)	// single-threaded rendering: don't create extra threads
	{
		return;
	}

	gMutex = SDL_CreateMutex();
	gCondition_AllThreadsReady = SDL_CreateCondition();
	gCondition_GetToWork = SDL_CreateCondition();
	if (!gMutex || !gCondition_AllThreadsReady || !gCondition_GetToWork)
	{
		SDL_DestroyMutex(gMutex);
		SDL_DestroyCondition(gCondition_GetToWork);
		SDL_DestroyCondition(gCondition_AllThreadsReady);
		gMutex = NULL;
		gCondition_GetToWork = NULL;
		gCondition_AllThreadsReady = NULL;
		gNumThreads = 1;
		return;
	}
	gQuitRenderThreads = false;
	gFrameGeneration = 0;

	SDL_LockMutex(gMutex);

	for (int i = 0; i < gNumThreads; i++)
	{
		SDL_snprintf(name, sizeof(name), "Framebuffer filter %d", i);
		threadIndices[i] = i;
		gRenderThreadPool[i] = SDL_CreateThread(ConverterThread, name, &threadIndices[i]);
		if (!gRenderThreadPool[i])
		{
			gNumThreads = i;
			SDL_UnlockMutex(gMutex);
			ShutdownRenderThreads();
			gNumThreads = 1;
			return;
		}
	}

	SDL_UnlockMutex(gMutex);
}

void ConvertFramebufferMT(color_t* colorBuffer)
{
	GAME_ASSERT(gNumThreads != 0);

	gFinalColor = colorBuffer;
	gLastScalingType = gEffectiveScalingType;
	gLastDithering = gGamePrefs.filterDithering;
	SDL_memcpy(gLastPalette, gGamePalette.finalColors32, sizeof(gLastPalette));
	SDL_memcpy(gLastPalette16, gGamePalette.finalColors16, sizeof(gLastPalette16));
	size_t frameSize = (size_t) VISIBLE_WIDTH * VISIBLE_HEIGHT;
	if (!gLastIndexedFrame || gLastWidth != VISIBLE_WIDTH || gLastHeight != VISIBLE_HEIGHT)
	{
		SDL_free(gLastIndexedFrame);
		gLastIndexedFrame = SDL_malloc(frameSize);
		gLastWidth = VISIBLE_WIDTH;
		gLastHeight = VISIBLE_HEIGHT;
	}
	if (gLastIndexedFrame)
		SDL_memcpy(gLastIndexedFrame, gIndexedFramebuffer, frameSize);

	if (gNumThreads == 1)	// single-threaded: do rendering on main thread
	{
		Convert(0, 0, VISIBLE_HEIGHT);
		return;
	}

	SDL_LockMutex(gMutex);
	gPendingWorkers = gNumThreads;
	gFrameGeneration++;
	SDL_BroadcastCondition(gCondition_GetToWork);
	while (gPendingWorkers)
		SDL_WaitCondition(gCondition_AllThreadsReady, gMutex);
	SDL_UnlockMutex(gMutex);
}

void ShutdownRenderThreads(void)
{
	SDL_free(gLastIndexedFrame);
	gLastIndexedFrame = NULL;

	if (!gMutex)
	{
		gNumThreads = 0;
		return;
	}

	// Tell all threads to quit
	SDL_LockMutex(gMutex);
	gQuitRenderThreads = true;
	SDL_BroadcastCondition(gCondition_GetToWork);
	SDL_UnlockMutex(gMutex);

	// Join all threads
	for (int i = 0; i < gNumThreads; i++)
	{
		SDL_WaitThread(gRenderThreadPool[i], NULL);
		gRenderThreadPool[i] = NULL;
	}

	gNumThreads = 0;
	gPendingWorkers = 0;

	SDL_DestroyMutex(gMutex);
	SDL_DestroyCondition(gCondition_GetToWork);
	SDL_DestroyCondition(gCondition_AllThreadsReady);
	gMutex = NULL;
	gCondition_GetToWork = NULL;
	gCondition_AllThreadsReady = NULL;
}
