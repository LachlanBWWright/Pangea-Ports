#include "../src/Terrain/Terrain.c"
#include <assert.h>

int SUPERTILE_ACTIVE_RANGE = 1;
static SuperTileMemoryType tiles[6];

static void TestSplit(Byte split, bool backward, int secondCorner)
{
	PangeaScriptVector3 points[4];
	bool actualBackward = !backward;
	SuperTileMemoryType* tile = &tiles[1];
	tile->splitAngle[0][0] = split;
	tile->tilePlanes1[0][0] = (TQ3PlaneEquation){.normal = {0, 1, 0}, .constant = 10};
	tile->tilePlanes2[0][0] = (TQ3PlaneEquation){.normal = {0, 1, 0}, .constant = 20};
	assert(NanosaurScript_ReadTerrainCell(SUPERTILE_SIZE, SUPERTILE_SIZE, points, &actualBackward));
	assert(actualBackward == backward);
	for (int i = 0; i < 4; i++)
	{
		assert(points[i].x == (SUPERTILE_SIZE + (i == 1 || i == 2))*TERRAIN_POLYGON_SIZE);
		assert(points[i].z == (SUPERTILE_SIZE + (i >= 2))*TERRAIN_POLYGON_SIZE);
		assert(points[i].y == (i == secondCorner ? 20 : 10));
	}
}

int main(void)
{
	PangeaScriptVector3 points[4];
	bool backward;
	gTerrainTileDepth = gTerrainTileWidth = 2*SUPERTILE_SIZE;
	assert(!NanosaurScript_ReadTerrainCell(0, 0, points, &backward));
	gSuperTileMemoryList = tiles;
	gTerrainScrollBuffer[1][1] = 1;
	tiles[1].mode = SUPERTILE_MODE_USED;
	TestSplit(SPLIT_BACKWARD, true, 1);
	TestSplit(SPLIT_FORWARD, false, 2);
	TestSplit(SPLIT_ARBITRARY, false, -1);
	assert(!NanosaurScript_ReadTerrainCell(-1, 0, points, &backward));
	assert(!NanosaurScript_ReadTerrainCell(0, -1, points, &backward));
	assert(!NanosaurScript_ReadTerrainCell(gTerrainTileDepth, 0, points, &backward));
	assert(!NanosaurScript_ReadTerrainCell(0, gTerrainTileWidth, points, &backward));
	assert(!NanosaurScript_ReadTerrainCell(0, 0, NULL, &backward));
	assert(!NanosaurScript_ReadTerrainCell(0, 0, points, NULL));
	gTerrainScrollBuffer[1][1] = EMPTY_SUPERTILE;
	assert(!NanosaurScript_ReadTerrainCell(SUPERTILE_SIZE, SUPERTILE_SIZE, points, &backward));
	gTerrainScrollBuffer[1][1] = MAX_SUPERTILES;
	assert(!NanosaurScript_ReadTerrainCell(SUPERTILE_SIZE, SUPERTILE_SIZE, points, &backward));
	gTerrainScrollBuffer[1][1] = 1;
	tiles[1].mode = SUPERTILE_MODE_FREE;
	assert(!NanosaurScript_ReadTerrainCell(SUPERTILE_SIZE, SUPERTILE_SIZE, points, &backward));
	tiles[1].mode = SUPERTILE_MODE_USED;
	TestSplit(SPLIT_FORWARD, false, 2);
	return 0;
}
