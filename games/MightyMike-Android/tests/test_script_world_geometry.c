#include "myglobals.h"
#include "externs.h"
#include "playfield.h"
#include "pangea_script.h"
#include <assert.h>
#include <math.h>

short gPlayfieldWidth = 96, gPlayfieldHeight = 96;
static uint16_t tile;
static uint16_t* row = &tile;
uint16_t** gPlayfield = &row;
static TileAttribType attributes;
TileAttribType* gTileAttributes = &attributes;
static TileAttribType empty;

const TileAttribType* GetFullMapTileAttribs(uint16_t x, uint16_t y)
{
	assert(x < gPlayfieldWidth && y < gPlayfieldHeight);
	return x == 32 && y == 32 ? &attributes : &empty;
}

#include "../src/Scripting/ScriptWorldGeometry.inc"

typedef struct Query
{
	PangeaScriptVector3 origin, delta;
	int contacts;
	float expectedFraction;
} Query;

static bool TestTriangle(const PangeaScriptTriangle* triangle, void* context)
{
	Query* query = context;
	PangeaScriptCollisionHit hit;
	assert(triangle->oneSided && triangle->surface == PANGEA_SCRIPT_SURFACE_TERRAIN);
	if (PangeaScript_IntersectTriangle(&query->origin,&query->delta,NULL,triangle,&hit)) {
		assert(fabsf(hit.fraction-query->expectedFraction) < .0001f);
		query->contacts++;
	}
	return true;
}

static void TestFace(unsigned bits, PangeaScriptVector3 origin, PangeaScriptVector3 delta)
{
	attributes.bits = bits;
	PangeaScriptBounds bounds = {.min = {0,0,0},.max = {95,95,0}};
	Query query = {origin,delta,0,.5f};
	assert(VisitTileGeometry(&bounds,PANGEA_SCRIPT_SURFACE_TERRAIN,TestTriangle,&query));
	assert(query.contacts > 0);
	query.origin = (PangeaScriptVector3){origin.x+delta.x,origin.y+delta.y,0};
	query.delta = (PangeaScriptVector3){-delta.x,-delta.y,0};
	query.contacts = 0;
	assert(VisitTileGeometry(&bounds,PANGEA_SCRIPT_SURFACE_TERRAIN,TestTriangle,&query));
	assert(query.contacts == 0);
}

static bool StopVisitor(const PangeaScriptTriangle* triangle, void* context)
{
	(void)triangle;
	int* calls = context;
	(*calls)++;
	return false;
}

static void TestCellBoundaries(void)
{
	attributes.bits = TILE_ATTRIB_RIGHTSOLID;
	PangeaScriptBounds bounds = {.min = {64,40,0}, .max = {80,56,0}};
	Query query = {.origin = {80,48,0}, .delta = {-16,0,0}, .expectedFraction = 1};
	assert(VisitTileGeometry(&bounds,PANGEA_SCRIPT_SURFACE_TERRAIN,TestTriangle,&query));
	assert(query.contacts > 0);
	attributes.bits = TILE_ATTRIB_BOTTOMSOLID;
	bounds = (PangeaScriptBounds){.min = {40,64,0}, .max = {56,80,0}};
	query = (Query){.origin = {48,80,0}, .delta = {0,-16,0}, .expectedFraction = 1};
	assert(VisitTileGeometry(&bounds,PANGEA_SCRIPT_SURFACE_TERRAIN,TestTriangle,&query));
	assert(query.contacts > 0);
	int calls = 0;
	assert(!VisitTileGeometry(&bounds,PANGEA_SCRIPT_SURFACE_TERRAIN,StopVisitor,&calls));
	assert(calls == 1);
	bounds = (PangeaScriptBounds){.min = {-10,-10,0}, .max = {-1,-1,0}};
	assert(VisitTileGeometry(&bounds,PANGEA_SCRIPT_SURFACE_TERRAIN,StopVisitor,&calls));
	assert(calls == 1);
}

int main(void)
{
	TestFace(TILE_ATTRIB_TOPSOLID,(PangeaScriptVector3){48,16,0},(PangeaScriptVector3){0,32,0});
	TestFace(TILE_ATTRIB_BOTTOMSOLID,(PangeaScriptVector3){48,80,0},(PangeaScriptVector3){0,-32,0});
	TestFace(TILE_ATTRIB_LEFTSOLID,(PangeaScriptVector3){16,48,0},(PangeaScriptVector3){32,0,0});
	TestFace(TILE_ATTRIB_RIGHTSOLID,(PangeaScriptVector3){80,48,0},(PangeaScriptVector3){-32,0,0});
	TestCellBoundaries();
	PangeaScriptBounds bounds = {.min = {0,0,0},.max = {20000,20000,0}};
	Query query = {0};
	gPlayfieldWidth = gPlayfieldHeight = 20000;
	assert(!VisitTileGeometry(&bounds,PANGEA_SCRIPT_SURFACE_TERRAIN,TestTriangle,&query));
	assert(!VisitTileGeometry(&bounds,PANGEA_SCRIPT_SURFACE_FENCE,TestTriangle,&query));
	return 0;
}
