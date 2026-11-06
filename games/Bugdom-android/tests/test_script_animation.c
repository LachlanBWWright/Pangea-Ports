#include "game.h"
#include "ScriptBindings.h"
#include <assert.h>
#include <float.h>
#include <math.h>
#include <string.h>

#include "../src/Skeleton/SkeletonObj.c"

static int gSetCalls, gMorphCalls;
static float gMorphSpeed;
static PangeaScriptCustomObjectDefinition gDefinition;

const PangeaScriptCustomObjectDefinition* PangeaScript_GetCustomObjectDefinition(const char* id)
{
	return strcmp(id, "test.bugdom") == 0 ? &gDefinition : NULL;
}

void SetSkeletonAnim(SkeletonObjDataType* skeleton, long animation)
{
	assert(animation >= 0 && animation < skeleton->skeletonDefinition->NumAnims);
	gSetCalls++;
	skeleton->AnimNum = animation;
}

void MorphToSkeletonAnim(SkeletonObjDataType* skeleton, long animation, float speed)
{
	assert(animation >= 0 && animation < skeleton->skeletonDefinition->NumAnims);
	gMorphCalls++;
	gMorphSpeed = speed;
	skeleton->AnimNum = animation;
}

static void TestLoadedAnimationBounds(SkeletonDefType* definition)
{
	const int type = SKELETON_TYPE_SCRIPT_CUSTOM_BASE;
	assert(!IsSkeletonAnimationValid(type, 0));
	gLoadedSkeletonsList[type] = definition;
	assert(IsSkeletonAnimationValid(type, 0));
	assert(IsSkeletonAnimationValid(type, 2));
	assert(!IsSkeletonAnimationValid(type, -1));
	assert(!IsSkeletonAnimationValid(type, 3));
	assert(!IsSkeletonAnimationValid(-1, 0));
	assert(!IsSkeletonAnimationValid(MAX_SKELETON_TYPES, 0));
	definition->NumAnims = 0;
	assert(!IsSkeletonAnimationValid(type, 0));
	definition->NumAnims = 3;
	gLoadedSkeletonsList[type] = NULL;
	assert(!IsSkeletonAnimationValid(type, 0));
}

static void TestRejectedAnimations(ObjNode* object)
{
	const float values[] = {-1, INFINITY, NAN};
	assert(!BugdomScript_SetObjectAnimation(NULL, 0, 1, 0));
	assert(!BugdomScript_SetObjectAnimation(object, -1, 1, 0));
	assert(!BugdomScript_SetObjectAnimation(object, 3, 1, 0));
	assert(!BugdomScript_SetObjectAnimation(object, 3, 1, 0.25f));
	for (unsigned i = 0; i < sizeof(values) / sizeof(values[0]); i++)
	{
		assert(!BugdomScript_SetObjectAnimation(object, 0, values[i], 0));
		assert(!BugdomScript_SetObjectAnimation(object, 0, 1, values[i]));
	}
	assert(!BugdomScript_SetObjectAnimation(object, 0, 1, FLT_TRUE_MIN));
	assert(gSetCalls == 0 && gMorphCalls == 0);
	assert(object->Skeleton->AnimNum == 1 && object->Skeleton->AnimSpeed == 0.5f);
	assert(object->ScriptAnimationCompletionSent);
}

int main(void)
{
	SkeletonDefType definition = {.NumAnims = 3};
	TestLoadedAnimationBounds(&definition);
	SkeletonObjDataType skeleton = {.skeletonDefinition = &definition, .AnimNum = 1, .AnimSpeed = 0.5f};
	ObjNode object = {.Skeleton = &skeleton, .ScriptAnimationCompletionSent = true};
	TestRejectedAnimations(&object);
	assert(BugdomScript_SetObjectAnimation(&object, 2, 0, 0));
	assert(gSetCalls == 1 && skeleton.AnimNum == 2 && skeleton.AnimSpeed == 0);
	assert(!object.ScriptAnimationCompletionSent);
	assert(BugdomScript_SetObjectAnimation(&object, 0, 2, 0.25f));
	assert(gMorphCalls == 1 && gMorphSpeed == 4 && skeleton.AnimSpeed == 2);
	strcpy(object.ScriptDefinitionID, "test.bugdom");
	gDefinition.animationCount = 2;
	strcpy(gDefinition.animationNames[0], "walk");
	strcpy(gDefinition.animationNames[1], "invalid");
	gDefinition.animationIndices[0] = 1;
	gDefinition.animationIndices[1] = 3;
	assert(BugdomScript_SetObjectAnimationNamed(&object, "walk", 1, 0));
	assert(!BugdomScript_SetObjectAnimationNamed(&object, "invalid", 1, 0));
	assert(!BugdomScript_SetObjectAnimationNamed(&object, "missing", 1, 0));
	assert(!BugdomScript_SetObjectAnimationNamed(&object, NULL, 1, 0));
	object.CType = INVALID_NODE_FLAG;
	assert(!BugdomScript_SetObjectAnimationNamed(&object, "walk", 1, 0));
	object.CType = 0;
	skeleton.skeletonDefinition = NULL;
	assert(!BugdomScript_SetObjectAnimation(&object, 0, 1, 0));
	object.Skeleton = NULL;
	assert(!BugdomScript_SetObjectAnimation(&object, 0, 1, 0));
	return 0;
}
