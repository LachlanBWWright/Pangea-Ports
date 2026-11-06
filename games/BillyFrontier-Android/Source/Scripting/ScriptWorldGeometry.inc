#define PANGEA_SCRIPT_TERRAIN_READY (gMapYCoords && gMapSplitMode)
#define PANGEA_SCRIPT_TERRAIN_SIZE gTerrainPolygonSize
#define PANGEA_SCRIPT_TERRAIN_HEIGHT(row,col) gMapYCoords[row][col]
#define PANGEA_SCRIPT_TERRAIN_BACKWARD(row,col) (gMapSplitMode[row][col] == SPLIT_BACKWARD)
#define PANGEA_SCRIPT_FENCE_NUB(fence,nub) ((PangeaScriptVector3){fence->nubList[nub].x,fence->nubList[nub].y,fence->nubList[nub].z})
#include "pangea_native_world_geometry.inc"
