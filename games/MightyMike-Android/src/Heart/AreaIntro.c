#include "myglobals.h"
#include "externs.h"
#include "objecttypes.h"
#include "cinema.h"
#include "main.h"

void ShowAreaIntro(Byte area)
{
	// Editor launches must reach gameplay without waiting for music or cinema input.
	if (gSkipMenus) return;
	DoOverheadMap();
	if (!gAbortDemoFlag && area == 0) DoSceneScreen();
}
