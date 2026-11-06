#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/Enemies/Enemy.c"

NewObjectDefinitionType gNewObjectDefinition;
uint32_t gAutoFadeStatusBits;
static ObjNode allocatedSkeleton;
static int deletedObjects;

ObjNode* MakeNewSkeletonObject(NewObjectDefinitionType* definition)
{
	allocatedSkeleton = (ObjNode){.Coord = definition->coord};
	return &allocatedSkeleton;
}

float GetTerrainY(float x, float z) { return 0.0f; }
void UpdateObjectTransforms(ObjNode* node) {}
void StopAChannel(short* channel) { *channel = -1; }
void DoAlert(const char* format, ...) { abort(); }
void DeleteObject(ObjNode* node) { deletedObjects++; }
void DetachObjectFromSpline(ObjNode* node, void (*movement)(ObjNode*))
{
	node->StatusBits &= ~STATUS_BIT_ONSPLINE;
	node->MoveCall = movement;
}

static void ResetCounts(int total, int kind, int count)
{
	memset(gNumEnemyOfKind, 0, sizeof(gNumEnemyOfKind));
	gNumEnemies = total;
	gNumEnemyOfKind[kind] = count;
}

int main(void)
{
	ObjNode* native = MakeEnemySkeleton(SKELETON_TYPE_CORN, 10, 20, 1.0f, 0.0f, NULL);
	assert(native->NativeEnemy);
	native->Kind = ENEMY_KIND_CORN;
	ResetCounts(3, ENEMY_KIND_CORN, 2);
	DeleteEnemy(native);
	assert(gNumEnemies == 2 && gNumEnemyOfKind[ENEMY_KIND_CORN] == 1);
	assert(!native->NativeEnemy && deletedObjects == 1);

	ObjNode imported = {.Kind = ENEMY_KIND_CORN, .CType = CTYPE_ENEMY};
	DeleteEnemy(&imported);
	assert(gNumEnemies == 2 && gNumEnemyOfKind[ENEMY_KIND_CORN] == 1);
	assert(deletedObjects == 2);

	ObjNode variant = {.NativeEnemy = true, .Kind = ENEMY_KIND_CORN, .CType = 0};
	snprintf(variant.ScriptDefinitionID, sizeof(variant.ScriptDefinitionID), "removed-definition");
	DeleteEnemy(&variant);
	assert(gNumEnemies == 1 && gNumEnemyOfKind[ENEMY_KIND_CORN] == 0);
	assert(!variant.NativeEnemy);

	ObjNode spline = {.NativeEnemy = true, .Kind = ENEMY_KIND_CORN, .StatusBits = STATUS_BIT_ONSPLINE};
	DeleteEnemy(&spline);
	assert(gNumEnemies == 1 && gNumEnemyOfKind[ENEMY_KIND_CORN] == 0);
	assert(!spline.NativeEnemy);

	spline = (ObjNode){.NativeEnemy = true, .Kind = ENEMY_KIND_CORN, .StatusBits = STATUS_BIT_ONSPLINE};
	DetachEnemyFromSpline(&spline, NULL);
	assert(gNumEnemies == 2 && gNumEnemyOfKind[ENEMY_KIND_CORN] == 1);
	DeleteEnemy(&spline);
	assert(gNumEnemies == 1 && gNumEnemyOfKind[ENEMY_KIND_CORN] == 0);

	ResetCounts(1, ENEMY_KIND_GIANTLIZARD, 1);
	ObjNode vip = {.NativeEnemy = true, .Kind = ENEMY_KIND_GIANTLIZARD};
	DeleteEnemy(&vip);
	assert(gNumEnemies == 1 && gNumEnemyOfKind[ENEMY_KIND_GIANTLIZARD] == 0);
	return 0;
}
