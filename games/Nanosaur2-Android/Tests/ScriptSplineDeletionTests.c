#include "game.h"
#include <assert.h>
#include <stdlib.h>

static int deleted, moved, animated, skinned;
static bool controlled;
static void DeleteFixtureObject(ObjNode* object);
#define DeleteObject DeleteFixtureObject
#include "../Source/Terrain/SplineItems.c"
#undef DeleteObject

static void DeleteFixtureObject(ObjNode* object)
{
	assert(object->ScriptDeleteRequested);
	deleted++;
	gSplineObjectList[0] = NULL;
}
void UpdateSkeletonAnimation(ObjNode* object) { (void)object; animated++; }
void UpdateSkinnedGeometry(ObjNode* object) { (void)object; skinned++; }
void KeepOldCollisionBoxes(ObjNode* object) { (void)object; }
bool PangeaScript_ObjectIsScriptControlled(PangeaScriptObjectHandle handle) { (void)handle; return controlled; }
static void MoveFixtureObject(ObjNode* object) { (void)object; moved++; }
static void DeleteDuringMove(ObjNode* object)
{
	gSplineObjectList[0] = NULL;
	free(object);
}
static void RecycleDuringMove(ObjNode* object) { object->Cookie++; }

static void TestMoveLifetime(void)
{
	SkeletonObjDataType skeleton = {0};
	ObjNode* object = calloc(1, sizeof(*object));
	assert(object);
	*object = (ObjNode){.Cookie = 1, .Skeleton = &skeleton, .SplineMoveCall = DeleteDuringMove};
	gSplineObjectList[0] = object;
	MoveSplineObjects();
	assert(gSplineObjectList[0] == NULL && animated == 1 && skinned == 0);
	ObjNode replacement = {.Cookie = 2, .Skeleton = &skeleton, .SplineMoveCall = RecycleDuringMove};
	gSplineObjectList[0] = &replacement;
	MoveSplineObjects();
	assert(replacement.Cookie == 3 && animated == 2 && skinned == 0);
	replacement.SplineMoveCall = MoveFixtureObject;
	controlled = true;
	MoveSplineObjects();
	assert(moved == 1 && animated == 3 && skinned == 1);
	controlled = false;
	MoveSplineObjects();
	assert(moved == 2 && animated == 4 && skinned == 2);
}

int main(void)
{
	ObjNode object = {.ScriptDeleteRequested = true, .SplineMoveCall = MoveFixtureObject};
	gNumSplineObjects = 1;
	gSplineObjectList[0] = &object;
	MoveSplineObjects();
	assert(deleted == 1 && moved == 0 && animated == 0);
	object.ScriptDeleteRequested = false;
	gSplineObjectList[0] = &object;
	MoveSplineObjects();
	assert(deleted == 1 && moved == 1);
	object.ScriptActiveStateInitialized = true;
	object.ScriptActive = false;
	MoveSplineObjects();
	assert(deleted == 1 && moved == 1);
	object.ScriptDeleteRequested = true;
	MoveSplineObjects();
	assert(deleted == 2 && moved == 1 && animated == 0);
	TestMoveLifetime();
	return 0;
}
