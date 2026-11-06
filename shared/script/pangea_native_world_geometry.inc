extern float PangeaScript_NativeFenceHeight(int type);
#include "pangea_mesh_quads.h"
#ifndef PANGEA_SCRIPT_TERRAIN_LAYERS
#define PANGEA_SCRIPT_TERRAIN_LAYERS 1
#endif
#ifndef PANGEA_SCRIPT_TERRAIN_SIZE
#define PANGEA_SCRIPT_TERRAIN_SIZE TERRAIN_POLYGON_SIZE
#endif

static bool ScriptVisitTerrainGeometry(const PangeaScriptBounds* bounds, PangeaScriptGeometryVisitor visitor, void* context)
{
	if (!(PANGEA_SCRIPT_TERRAIN_READY)) return true;
	const float cellSize = PANGEA_SCRIPT_TERRAIN_SIZE;
	if (!isfinite(cellSize) || cellSize <= 0) return false;
	if (bounds->max.x < 0 || bounds->max.z < 0 || bounds->min.x >= gTerrainTileWidth*cellSize || bounds->min.z >= gTerrainTileDepth*cellSize) return true;
	int left = (int)fmax(0, floor(bounds->min.x/cellSize));
	int right = (int)fmin(gTerrainTileWidth-1, floor(bounds->max.x/cellSize));
	int back = (int)fmax(0, floor(bounds->min.z/cellSize));
	int front = (int)fmin(gTerrainTileDepth-1, floor(bounds->max.z/cellSize));
	if ((double)(right-left+1)*(front-back+1)*PANGEA_SCRIPT_TERRAIN_LAYERS > 65536) return false;
	for (int layer = 0; layer < PANGEA_SCRIPT_TERRAIN_LAYERS; layer++)
	for (int row = back; row <= front; row++)
	for (int col = left; col <= right; col++) {
#ifdef PANGEA_SCRIPT_READ_TERRAIN_CELL
		PangeaScriptVector3 points[4];
		bool backward;
		if (!PANGEA_SCRIPT_READ_TERRAIN_CELL(row,col,points,&backward)) return false;
#else
		PangeaScriptVector3 points[4] = {
			{col*cellSize,PANGEA_SCRIPT_TERRAIN_HEIGHT(row,col),row*cellSize},
			{(col+1)*cellSize,PANGEA_SCRIPT_TERRAIN_HEIGHT(row,col+1),row*cellSize},
			{(col+1)*cellSize,PANGEA_SCRIPT_TERRAIN_HEIGHT(row+1,col+1),(row+1)*cellSize},
			{col*cellSize,PANGEA_SCRIPT_TERRAIN_HEIGHT(row+1,col),(row+1)*cellSize},
		};
		bool backward = PANGEA_SCRIPT_TERRAIN_BACKWARD(row,col);
#endif
		if (!ScriptVisitQuad(points,backward,PANGEA_SCRIPT_SURFACE_TERRAIN,visitor,context)) return false;
	}
	return true;
}

#ifndef PANGEA_SCRIPT_NO_FENCES
static bool ScriptVisitFenceGeometry(const PangeaScriptBounds* bounds, PangeaScriptGeometryVisitor visitor, void* context)
{
	for (int index = 0; gFenceList && index < gNumFences; index++) {
		FenceDefType* fence = &gFenceList[index];
		if (!fence->nubList) continue;
		float height = PangeaScript_NativeFenceHeight(fence->type);
		if (height <= 0) continue;
		for (int nub = 0; nub+1 < fence->numNubs; nub++) {
#ifdef PANGEA_SCRIPT_READ_FENCE_QUAD
			PangeaScriptVector3 points[4];
			if (!PANGEA_SCRIPT_READ_FENCE_QUAD(index,nub,points)) continue;
			PangeaScriptVector3 a = points[0], b = points[1];
#else
			PangeaScriptVector3 a = PANGEA_SCRIPT_FENCE_NUB(fence,nub), b = PANGEA_SCRIPT_FENCE_NUB(fence,nub+1);
			PangeaScriptVector3 points[4] = {a,b,{b.x,b.y+height,b.z},{a.x,a.y+height,a.z}};
#endif
			if (fmaxf(a.x,b.x) < bounds->min.x || fminf(a.x,b.x) > bounds->max.x || fmaxf(a.z,b.z) < bounds->min.z || fminf(a.z,b.z) > bounds->max.z) continue;
			if (!ScriptVisitQuad(points,true,PANGEA_SCRIPT_SURFACE_FENCE,visitor,context)) return false;
		}
	}
	return true;
}
#endif

static bool ScriptVisitWorldGeometry(const PangeaScriptBounds* bounds, PangeaScriptSurface surface,
	PangeaScriptGeometryVisitor visitor, void* context)
{
	if (surface != PANGEA_SCRIPT_SURFACE_FENCE && !ScriptVisitTerrainGeometry(bounds,visitor,context)) return false;
#ifdef PANGEA_SCRIPT_NO_FENCES
	return surface != PANGEA_SCRIPT_SURFACE_FENCE;
#else
	return surface == PANGEA_SCRIPT_SURFACE_TERRAIN || ScriptVisitFenceGeometry(bounds,visitor,context);
#endif
}

#undef PANGEA_SCRIPT_TERRAIN_READY
#undef PANGEA_SCRIPT_TERRAIN_HEIGHT
#undef PANGEA_SCRIPT_TERRAIN_BACKWARD
#undef PANGEA_SCRIPT_FENCE_NUB
#undef PANGEA_SCRIPT_READ_TERRAIN_CELL
#undef PANGEA_SCRIPT_READ_FENCE_QUAD
#undef PANGEA_SCRIPT_NO_FENCES
#undef PANGEA_SCRIPT_TERRAIN_LAYERS
#undef PANGEA_SCRIPT_TERRAIN_SIZE
