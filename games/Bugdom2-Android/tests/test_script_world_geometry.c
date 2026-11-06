#include <assert.h>
#include "../Source/Scripting/ScriptGameplay.c"

float** gMapYCoords;
Byte** gMapSplitMode;
float gTerrainPolygonSize = 125;
int gTerrainTileWidth = 1, gTerrainTileDepth = 1;
FenceDefType* gFenceList;
int gNumFences;

typedef struct
{
	PangeaScriptTriangle triangles[8];
	int count;
	bool stop;
} GeometryCapture;

float PangeaScript_NativeFenceHeight(int type)
{
	return type == 1 ? 75 : 0;
}

static bool Capture(const PangeaScriptTriangle* triangle, void* context)
{
	GeometryCapture* capture = context;
	assert(capture->count < 8);
	capture->triangles[capture->count++] = *triangle;
	return !capture->stop;
}

int main(void)
{
	float heights0[] = {10, 20}, heights1[] = {30, 40};
	float* heights[] = {heights0, heights1};
	Byte split0[] = {SPLIT_BACKWARD};
	Byte* splits[] = {split0};
	gMapYCoords = heights;
	gMapSplitMode = splits;
	PangeaScriptBounds bounds = {.min = {1, -100, 1}, .max = {124, 200, 124}};
	GeometryCapture capture = {0};
	assert(ScriptVisitWorldGeometry(&bounds, PANGEA_SCRIPT_SURFACE_TERRAIN, Capture, &capture));
	assert(capture.count == 2);
	assert(capture.triangles[0].surface == PANGEA_SCRIPT_SURFACE_TERRAIN);
	assert(capture.triangles[0].vertices[1].x == 125);
	assert(capture.triangles[0].vertices[1].y == 20);
	assert(capture.triangles[0].vertices[2].z == 125);
	assert(capture.triangles[0].vertices[2].y == 40);
	split0[0] = SPLIT_FORWARD;
	capture = (GeometryCapture){0};
	assert(ScriptVisitWorldGeometry(&bounds, PANGEA_SCRIPT_SURFACE_TERRAIN, Capture, &capture));
	assert(capture.count == 2 && capture.triangles[0].vertices[2].x == 0);
	assert(capture.triangles[0].vertices[2].y == 30);
	gTerrainPolygonSize = 250;
	capture = (GeometryCapture){0};
	assert(ScriptVisitWorldGeometry(&bounds, PANGEA_SCRIPT_SURFACE_TERRAIN, Capture, &capture));
	assert(capture.triangles[0].vertices[1].x == 250);
	capture = (GeometryCapture){.stop = true};
	assert(!ScriptVisitWorldGeometry(&bounds, PANGEA_SCRIPT_SURFACE_TERRAIN, Capture, &capture));
	assert(capture.count == 1);
	gTerrainPolygonSize = 0;
	assert(!ScriptVisitWorldGeometry(&bounds, PANGEA_SCRIPT_SURFACE_TERRAIN, Capture, &capture));
	gTerrainPolygonSize = 125;
	PangeaScriptBounds outside = {.min = {125, 0, 0}, .max = {150, 10, 10}};
	capture = (GeometryCapture){0};
	assert(ScriptVisitWorldGeometry(&outside, PANGEA_SCRIPT_SURFACE_TERRAIN, Capture, &capture));
	assert(capture.count == 0);
	gMapYCoords = NULL;
	assert(ScriptVisitWorldGeometry(&bounds, PANGEA_SCRIPT_SURFACE_TERRAIN, Capture, &capture));
	assert(capture.count == 0);
	OGLPoint3D nubs[] = {{10, 5, 10}, {100, 15, 100}};
	FenceDefType fence = {.type = 1, .numNubs = 2, .nubList = nubs};
	gFenceList = &fence;
	gNumFences = 1;
	assert(ScriptVisitWorldGeometry(&bounds, PANGEA_SCRIPT_SURFACE_FENCE, Capture, &capture));
	assert(capture.count == 2 && capture.triangles[0].surface == PANGEA_SCRIPT_SURFACE_FENCE);
	assert(capture.triangles[0].vertices[2].y == 90);
	assert(capture.triangles[1].vertices[2].y == 80);
	fence.type = 2;
	capture = (GeometryCapture){0};
	assert(ScriptVisitWorldGeometry(&bounds, PANGEA_SCRIPT_SURFACE_FENCE, Capture, &capture));
	assert(capture.count == 0);
	fence.type = 1;
	assert(ScriptVisitWorldGeometry(&outside, PANGEA_SCRIPT_SURFACE_FENCE, Capture, &capture));
	assert(capture.count == 0);
	return 0;
}
