#include "game.h"
#include "pangea_script.h"
#include <assert.h>
#include <math.h>

float gTerrainPolygonSize;
int gTerrainTileWidth, gTerrainTileDepth;
float** gMapYCoords;
Byte** gMapSplitMode;

#include "ScriptWorldGeometry.inc"

typedef struct GeometryCapture
{
	int count;
	int stopAfter;
	PangeaScriptTriangle triangles[8];
} GeometryCapture;

static bool CaptureTriangle(const PangeaScriptTriangle* triangle, void* context)
{
	GeometryCapture* capture = context;
	assert(capture->count < 8);
	capture->triangles[capture->count++] = *triangle;
	return capture->stopAfter == 0 || capture->count < capture->stopAfter;
}

int main(void)
{
	float heights[2][2] = {{10, 20}, {30, 40}};
	float* heightRows[] = {heights[0], heights[1]};
	Byte split[1] = {SPLIT_BACKWARD};
	Byte* splitRows[] = {split};
	gMapYCoords = heightRows;
	gMapSplitMode = splitRows;
	gTerrainTileWidth = gTerrainTileDepth = 1;
	PangeaScriptBounds bounds = {{-10, -100, -10}, {1000, 1000, 1000}};
	const float sizes[] = {100, 225};
	for (unsigned int index = 0; index < sizeof(sizes) / sizeof(sizes[0]); index++)
	{
		gTerrainPolygonSize = sizes[index];
		GeometryCapture capture = {0};
		assert(ScriptVisitWorldGeometry(&bounds, PANGEA_SCRIPT_SURFACE_TERRAIN, CaptureTriangle, &capture));
		assert(capture.count == 2);
		assert(capture.triangles[0].surface == PANGEA_SCRIPT_SURFACE_TERRAIN);
		assert(capture.triangles[0].vertices[2].x == sizes[index] && capture.triangles[0].vertices[2].z == sizes[index]);
		assert(capture.triangles[0].vertices[2].y == 40);
		assert(capture.triangles[1].vertices[2].y == 30);
		split[0] = SPLIT_FORWARD;
		capture.count = 0;
		assert(ScriptVisitWorldGeometry(&bounds, PANGEA_SCRIPT_SURFACE_TERRAIN, CaptureTriangle, &capture));
		assert(capture.count == 2 && capture.triangles[0].vertices[2].x == 0 && capture.triangles[0].vertices[2].y == 30);
		split[0] = SPLIT_BACKWARD;
	}
	GeometryCapture capture = {.stopAfter = 1};
	assert(!ScriptVisitWorldGeometry(&bounds, PANGEA_SCRIPT_SURFACE_TERRAIN, CaptureTriangle, &capture));
	assert(capture.count == 1);
	capture = (GeometryCapture){0};
	PangeaScriptBounds outside = {{1000, -100, 1000}, {2000, 1000, 2000}};
	assert(ScriptVisitWorldGeometry(&outside, PANGEA_SCRIPT_SURFACE_TERRAIN, CaptureTriangle, &capture));
	assert(capture.count == 0);
	gTerrainPolygonSize = NAN;
	assert(!ScriptVisitWorldGeometry(&bounds, PANGEA_SCRIPT_SURFACE_TERRAIN, CaptureTriangle, &capture));
	gTerrainPolygonSize = 0;
	assert(!ScriptVisitWorldGeometry(&bounds, PANGEA_SCRIPT_SURFACE_TERRAIN, CaptureTriangle, &capture));
	gMapYCoords = NULL;
	assert(ScriptVisitWorldGeometry(&bounds, PANGEA_SCRIPT_SURFACE_TERRAIN, CaptureTriangle, &capture));
	assert(capture.count == 0);
	OGLPoint3D nubs[] = {{10, 50, 10}, {50, 70, 10}, {60, 60, 20}};
	FenceDefType fence = {.type = 2, .numNubs = 3, .nubList = nubs};
	gFenceList = &fence;
	gNumFences = 1;
	assert(PangeaScript_NativeFenceHeight(2) == 900);
	assert(PangeaScript_NativeFenceHeight(-1) == 0);
	assert(PangeaScript_NativeFenceHeight(999) == 0);
	assert(ScriptVisitWorldGeometry(&bounds, PANGEA_SCRIPT_SURFACE_FENCE, CaptureTriangle, &capture));
	assert(capture.count == 4 && capture.triangles[0].surface == PANGEA_SCRIPT_SURFACE_FENCE);
	assert(capture.triangles[0].vertices[0].y == 50 && capture.triangles[0].vertices[2].y == 970);
	capture.count = 0;
	assert(ScriptVisitWorldGeometry(&outside, PANGEA_SCRIPT_SURFACE_FENCE, CaptureTriangle, &capture));
	assert(capture.count == 0);
	fence.type = 999;
	assert(ScriptVisitWorldGeometry(&bounds, PANGEA_SCRIPT_SURFACE_FENCE, CaptureTriangle, &capture));
	assert(capture.count == 0);
	fence.type = 2;
	fence.nubList = NULL;
	assert(ScriptVisitWorldGeometry(&bounds, PANGEA_SCRIPT_SURFACE_FENCE, CaptureTriangle, &capture));
	assert(capture.count == 0);
	return 0;
}
