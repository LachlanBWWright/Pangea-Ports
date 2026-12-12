#include <stdio.h>
#include <stdlib.h>

#include "externs.h"
#include "misc.h"
#include "framebufferfilter.h"

PrefsType gGamePrefs;
GamePalette gGamePalette;
int VISIBLE_WIDTH = 640;
int VISIBLE_HEIGHT = 480;
int gEffectiveScalingType;
uint8_t* gIndexedFramebuffer;
uint8_t* gRowDitherStrides;

void DoAssert(const char* message, const char* function, int line)
{
	fprintf(stderr, "%s:%d: %s\n", function, line, message);
	exit(EXIT_FAILURE);
}

static void CheckFrame(int width, int height, int scaleMode, bool dithering)
{
	VISIBLE_WIDTH = width;
	VISIBLE_HEIGHT = height;
	gEffectiveScalingType = scaleMode;
	gGamePrefs.filterDithering = dithering;
	size_t area = (size_t) width * height;
	int zoom = scaleMode == kScaling_HQStretch ? 2 : 1;
	size_t bytes = area * zoom * zoom * sizeof(color_t);

	gIndexedFramebuffer = SDL_malloc(area);
	gRowDitherStrides = SDL_calloc(gNumThreads, width);
	color_t* actual = SDL_malloc(bytes);
	color_t* expected = SDL_malloc(bytes);
	color_t* scratch = SDL_malloc(area * sizeof(color_t));
	GAME_ASSERT(gIndexedFramebuffer && gRowDitherStrides && actual && expected && scratch);

	for (size_t i = 0; i < area; i++)
		gIndexedFramebuffer[i] = (i / width + i % 2) % 256;
	for (int color = 0; color < 256; color++)
	{
		gGamePalette.finalColors16[color] = color * 253u;
		gGamePalette.finalColors32[color] = color * 0x1010100u | 0xffu;
	}

	for (int frame = 0; frame < 40; frame++)
	{
		GAME_ASSERT(FramebufferConversionNeeded());
		SDL_memset(actual, 0xcd, bytes);
		if (dithering)
			IndexedFramebufferToColor_FilterDithering(scratch, 0, 0, height);
		else
			IndexedFramebufferToColor_NoFilter(scratch, 0, height);
		if (zoom == 2)
			DoublePixels(scratch, expected, 0, height);
		else
			SDL_memcpy(expected, scratch, bytes);
		ConvertFramebufferMT(actual);
		GAME_ASSERT(SDL_memcmp(actual, expected, bytes) == 0);
		GAME_ASSERT(!FramebufferConversionNeeded());

		if (frame % 2 == 0)
			gIndexedFramebuffer[area - 1]++;
		else
			gGamePalette.finalColorsXX[gIndexedFramebuffer[area - 1]] ^= 1u << 5;
	}

	SDL_free(scratch);
	SDL_free(expected);
	SDL_free(actual);
	SDL_free(gRowDitherStrides);
	SDL_free(gIndexedFramebuffer);
}

int main(void)
{
	InitRenderThreads();
	CheckFrame(640, 480, kScaling_Stretch, false);
	CheckFrame(832, 479, kScaling_HQStretch, true);
	ShutdownRenderThreads();
	GAME_ASSERT(gNumThreads == 0);
	InitRenderThreads();
	CheckFrame(640, 480, kScaling_PixelPerfect, false);
	ShutdownRenderThreads();
	return EXIT_SUCCESS;
}
