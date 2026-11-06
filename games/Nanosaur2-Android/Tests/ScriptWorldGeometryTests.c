#include "game.h"
#include "ScriptBindings.h"
#include <assert.h>
#include <math.h>

extern const PangeaScriptGameplayOps kNanosaur2ScriptGameplay;
static PangeaScriptTriangle triangles[8];
static int triangleCount;
static bool acceptTriangle;

static bool CollectTriangle(const PangeaScriptTriangle* triangle, void* context)
{
	assert(context == triangles && triangleCount < 8);
	triangles[triangleCount++] = *triangle;
	return acceptTriangle;
}

void TestNanosaur2WorldGeometry(void)
{
	float row0[] = {10, 20}, row1[] = {30, 40};
	float* heights[] = {row0, row1};
	Byte split = SPLIT_BACKWARD;
	Byte* splits[] = {&split};
	gMapYCoords = heights;
	gMapSplitMode = splits;
	gTerrainTileWidth = gTerrainTileDepth = 1;
	gTerrainPolygonSize = 125;
	PangeaScriptBounds bounds = {{1, -100, 1}, {124, 100, 124}};
	acceptTriangle = true;
	assert(kNanosaur2ScriptGameplay.visitGeometry(&bounds, PANGEA_SCRIPT_SURFACE_TERRAIN, CollectTriangle, triangles));
	assert(triangleCount == 2 && triangles[0].surface == PANGEA_SCRIPT_SURFACE_TERRAIN);
	assert(triangles[0].vertices[0].y == 10 && triangles[0].vertices[1].y == 20);
	assert(triangles[0].vertices[2].y == 40 && triangles[0].vertices[2].x == 125);
	assert(triangles[1].vertices[2].y == 30 && triangles[1].vertices[2].z == 125);
	split = SPLIT_FORWARD;
	triangleCount = 0;
	assert(kNanosaur2ScriptGameplay.visitGeometry(&bounds, PANGEA_SCRIPT_SURFACE_TERRAIN, CollectTriangle, triangles));
	assert(triangleCount == 2 && triangles[0].vertices[2].y == 30 && triangles[1].vertices[0].y == 20);
	acceptTriangle = false;
	triangleCount = 0;
	assert(!kNanosaur2ScriptGameplay.visitGeometry(&bounds, PANGEA_SCRIPT_SURFACE_TERRAIN, CollectTriangle, triangles));
	assert(triangleCount == 1);
	acceptTriangle = true;
	triangleCount = 0;
	gTerrainPolygonSize = NAN;
	assert(!kNanosaur2ScriptGameplay.visitGeometry(&bounds, PANGEA_SCRIPT_SURFACE_TERRAIN, CollectTriangle, triangles));
	assert(triangleCount == 0);
	gTerrainPolygonSize = 125;
	OGLPoint3D nubs[] = {{10, 5, 10}, {20, 15, 20}};
	FenceDefType fence = {.type = 0, .numNubs = 2, .nubList = nubs};
	gFenceList = &fence;
	gNumFences = 1;
	assert(kNanosaur2ScriptGameplay.visitGeometry(&bounds, PANGEA_SCRIPT_SURFACE_FENCE, CollectTriangle, triangles));
	assert(triangleCount == 2 && triangles[0].surface == PANGEA_SCRIPT_SURFACE_FENCE);
	assert(triangles[0].vertices[0].y == 5 && triangles[0].vertices[2].y == 45);
	triangleCount = 0;
	PangeaScriptBounds outside = {{200, -100, 200}, {300, 100, 300}};
	assert(kNanosaur2ScriptGameplay.visitGeometry(&outside, PANGEA_SCRIPT_SURFACE_NONE, CollectTriangle, triangles));
	assert(triangleCount == 0);
	gMapYCoords = NULL;
	gMapSplitMode = NULL;
	gFenceList = NULL;
	gNumFences = 0;
}
