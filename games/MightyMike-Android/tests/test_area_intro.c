#include "myglobals.h"
#include "main.h"
#include <assert.h>

Boolean gSkipMenus;
Boolean gAbortDemoFlag;
static bool abortOverhead;
static int overheads, scenes;

void DoOverheadMap(void)
{
	overheads++;
	gAbortDemoFlag = abortOverhead;
}

void DoSceneScreen(void)
{
	assert(overheads > scenes);
	scenes++;
}

int main(void)
{
	ShowAreaIntro(0);
	assert(overheads == 1 && scenes == 1);
	ShowAreaIntro(1);
	ShowAreaIntro(2);
	assert(overheads == 3 && scenes == 1);
	abortOverhead = true;
	ShowAreaIntro(0);
	assert(gAbortDemoFlag && overheads == 4 && scenes == 1);
	gAbortDemoFlag = false;
	gSkipMenus = true;
	for (Byte area = 0; area < 3; area++) ShowAreaIntro(area);
	assert(!gAbortDemoFlag && overheads == 4 && scenes == 1);
	return 0;
}
