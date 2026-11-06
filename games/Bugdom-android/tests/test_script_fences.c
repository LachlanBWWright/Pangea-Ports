#include "game.h"
#include "pangea_script.h"
#include <assert.h>
#include <limits.h>
#include "../src/Terrain/Fences.c"

TQ3Vector3D gRecentTerrainNormal[2];
static int gHeightCalls;

float GetTerrainHeightAtCoord(float x, float z, long layer)
{
	(void)z;
	gHeightCalls++;
	gRecentTerrainNormal[layer] = (TQ3Vector3D){1, 2, 3};
	return x + (layer == CEILING ? 1000 : 100);
}

static void CheckPreservedNormals(void)
{
	assert(gRecentTerrainNormal[FLOOR].x == 4);
	assert(gRecentTerrainNormal[CEILING].x == 5);
}

int main(void)
{
	PangeaScriptVector3 points[4];
	FencePointType nubs[2] = {{.x = 0, .z = 1}, {.x = 10, .z = 2}};
	FencePointType* nubPointer = nubs;
	FenceDefType fence = {.type = FENCE_TYPE_HIVE, .numNubs = 2, .nubList = &nubPointer};
	gFenceList = &fence;
	gNumFences = 1;
	gRecentTerrainNormal[FLOOR].x = 4;
	gRecentTerrainNormal[CEILING].x = 5;
	assert(BugdomScript_ReadFenceQuad(0, 0, points));
	assert(points[0].y == 60 && points[1].y == 70);
	assert(points[3].y == 1040 && points[2].y == 1050);
	assert(points[0].x == 0 && points[1].x == 10 && points[2].z == 2);
	CheckPreservedNormals();
	fence.type = FENCE_TYPE_WOOD;
	gHeightCalls = 0;
	assert(BugdomScript_ReadFenceQuad(0, 0, points));
	assert(points[0].y == -400 && points[1].y == -400);
	assert(points[2].y == 5600 && points[3].y == 5600);
	assert(gHeightCalls == 0);
	fence.type = FENCE_TYPE_MOSS;
	assert(!BugdomScript_ReadFenceQuad(0, 0, points));
	fence.type = NUM_FENCE_SHADERS;
	assert(!BugdomScript_ReadFenceQuad(0, 0, points));
	fence.type = FENCE_TYPE_HIVE;
	assert(!BugdomScript_ReadFenceQuad(-1, 0, points));
	assert(!BugdomScript_ReadFenceQuad(1, 0, points));
	assert(!BugdomScript_ReadFenceQuad(0, -1, points));
	assert(!BugdomScript_ReadFenceQuad(0, 1, points));
	assert(!BugdomScript_ReadFenceQuad(0, INT_MAX, points));
	assert(!BugdomScript_ReadFenceQuad(0, 0, NULL));
	nubPointer = NULL;
	assert(!BugdomScript_ReadFenceQuad(0, 0, points));
	fence.nubList = NULL;
	assert(!BugdomScript_ReadFenceQuad(0, 0, points));
	gFenceList = NULL;
	assert(!BugdomScript_ReadFenceQuad(0, 0, points));
	CheckPreservedNormals();
	return 0;
}
