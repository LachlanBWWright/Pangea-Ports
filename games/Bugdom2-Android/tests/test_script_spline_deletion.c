#include <assert.h>
#include "../Source/Terrain/SplineItems.c"

static int gDeleted, gMoved, gCollisionUpdates;
static Boolean gControlled;

void DeleteObject(ObjNode* object)
{
	assert(gSplineObjectList[0] == object);
	gSplineObjectList[0] = NULL;
	gDeleted++;
}

Boolean Bugdom2Script_ShouldRunNativeMovement(ObjNode* object)
{
	return !gControlled && (!object->ScriptActiveStateInitialized || object->ScriptActive);
}

void KeepOldCollisionBoxes(ObjNode* object)
{
	assert(object != NULL);
	gCollisionUpdates++;
}

static void MoveFixture(ObjNode* object)
{
	assert(!object->ScriptDeleteRequested);
	gMoved++;
}

int main(void)
{
	ObjNode object = {.SplineMoveCall = MoveFixture, .ScriptDeleteRequested = true};
	gNumSplineObjects = 1;
	gSplineObjectList[0] = &object;
	MoveSplineObjects();
	assert(gDeleted == 1 && gMoved == 0 && gCollisionUpdates == 0);
	object.ScriptDeleteRequested = false;
	gSplineObjectList[0] = &object;
	MoveSplineObjects();
	assert(gMoved == 1 && gCollisionUpdates == 1);
	object.ScriptActiveStateInitialized = true;
	object.ScriptActive = false;
	MoveSplineObjects();
	assert(gMoved == 1 && gDeleted == 1);
	object.ScriptDeleteRequested = true;
	MoveSplineObjects();
	assert(gDeleted == 2 && gMoved == 1);
	gControlled = true;
	gSplineObjectList[0] = &object;
	MoveSplineObjects();
	assert(gDeleted == 3 && gMoved == 1);
	object.SplineMoveCall = NULL;
	gSplineObjectList[0] = &object;
	MoveSplineObjects();
	assert(gDeleted == 4 && gMoved == 1 && gCollisionUpdates == 1);
	return 0;
}
