#include <assert.h>
#include <limits.h>
#include "../Source/Scripting/ScriptBindings.c"
#include "../Source/Skeleton/SkeletonObj.c"

static int gSetCalls, gMorphCalls;
static PangeaScriptCustomObjectDefinition gDefinition;

const PangeaScriptCustomObjectDefinition* PangeaScript_GetCustomObjectDefinition(const char* id)
{
	return strcmp(id, "test.actor") == 0 ? &gDefinition : NULL;
}

void SetSkeletonAnim(SkeletonObjDataType* skeleton, long animation)
{
	gSetCalls++;
	skeleton->AnimNum = animation;
}

void MorphToSkeletonAnim(SkeletonObjDataType* skeleton, long animation, float speed)
{
	assert(speed == 2);
	gMorphCalls++;
	skeleton->AnimNum = animation;
}

int main(void)
{
	SkeletonDefType definition = {.NumAnims = 3};
	SkeletonObjDataType skeleton = {.skeletonDefinition = &definition};
	ObjNode object = {.Skeleton = &skeleton, .ScriptAnimationCompletionSent = true};
	snprintf(object.ScriptDefinitionID, sizeof(object.ScriptDefinitionID), "test.actor");
	gLoadedSkeletonsList[SKELETON_TYPE_SCRIPT_CUSTOM_BASE] = &definition;
	assert(GetSkeletonAnimationCount(-1) == 0);
	assert(GetSkeletonAnimationCount(MAX_SKELETON_TYPES) == 0);
	assert(GetSkeletonAnimationCount(INT_MAX) == 0);
	assert(GetSkeletonAnimationCount(SKELETON_TYPE_GNOME) == 0);
	assert(GetSkeletonAnimationCount(SKELETON_TYPE_SCRIPT_CUSTOM_BASE) == 3);
	gDefinition.visualKind = PANGEA_SCRIPT_VISUAL_NATIVE_SKELETON;
	gDefinition.skeletonType = SKELETON_TYPE_SCRIPT_CUSTOM_BASE;
	gDefinition.initialAnimation = 3;
	assert(ResolveInitialAnimation(&gDefinition, gDefinition.skeletonType) == -1);
	gDefinition.initialAnimation = 2;
	assert(ResolveInitialAnimation(&gDefinition, gDefinition.skeletonType) == 2);
	assert(ResolveInitialAnimation(&gDefinition, SKELETON_TYPE_GNOME) == -1);
	assert(ResolveInitialAnimation(&gDefinition, MAX_SKELETON_TYPES) == -1);
	assert(!Bugdom2Script_SetObjectAnimation(NULL, 0, 1, 0));
	assert(!Bugdom2Script_SetObjectAnimation(&object, -1, 1, 0));
	assert(!Bugdom2Script_SetObjectAnimation(&object, 3, 1, 0));
	assert(!Bugdom2Script_SetObjectAnimation(&object, INT_MAX, 1, 0));
	assert(!Bugdom2Script_SetObjectAnimation(&object, 0, NAN, 0));
	assert(!Bugdom2Script_SetObjectAnimation(&object, 0, -1, 0));
	assert(!Bugdom2Script_SetObjectAnimation(&object, 0, 1, INFINITY));
	assert(!Bugdom2Script_SetObjectAnimation(&object, 0, 1, -1));
	assert(gSetCalls == 0 && gMorphCalls == 0 && object.ScriptAnimationCompletionSent);
	assert(Bugdom2Script_SetObjectAnimation(&object, 2, 0, 0));
	assert(gSetCalls == 1 && skeleton.AnimNum == 2 && skeleton.AnimSpeed == 0);
	assert(!object.ScriptAnimationCompletionSent);
	gDefinition.animationCount = 2;
	snprintf(gDefinition.animationNames[0], sizeof(gDefinition.animationNames[0]), "walk");
	snprintf(gDefinition.animationNames[1], sizeof(gDefinition.animationNames[1]), "broken");
	gDefinition.animationIndices[0] = 1;
	gDefinition.animationIndices[1] = 3;
	snprintf(gDefinition.initialAnimationName, sizeof(gDefinition.initialAnimationName), "broken");
	assert(ResolveInitialAnimation(&gDefinition, gDefinition.skeletonType) == -1);
	snprintf(gDefinition.initialAnimationName, sizeof(gDefinition.initialAnimationName), "walk");
	assert(ResolveInitialAnimation(&gDefinition, gDefinition.skeletonType) == 1);
	snprintf(gDefinition.initialAnimationName, sizeof(gDefinition.initialAnimationName), "missing");
	assert(ResolveInitialAnimation(&gDefinition, gDefinition.skeletonType) == -1);
	assert(Bugdom2Script_SetObjectAnimationNamed(&object, "walk", 2, .5f));
	assert(gMorphCalls == 1 && skeleton.AnimNum == 1 && skeleton.AnimSpeed == 2);
	assert(!Bugdom2Script_SetObjectAnimationNamed(&object, "broken", 1, 0));
	assert(!Bugdom2Script_SetObjectAnimationNamed(&object, "missing", 1, 0));
	assert(!Bugdom2Script_SetObjectAnimationNamed(&object, NULL, 1, 0));
	object.CType = INVALID_NODE_FLAG;
	assert(!Bugdom2Script_SetObjectAnimation(&object, 0, 1, 0));
	object.CType = 0;
	skeleton.skeletonDefinition = NULL;
	assert(!Bugdom2Script_SetObjectAnimation(&object, 0, 1, 0));
	assert(gSetCalls == 1 && gMorphCalls == 1);
	gLoadedSkeletonsList[SKELETON_TYPE_SCRIPT_CUSTOM_BASE] = NULL;
	assert(GetSkeletonAnimationCount(SKELETON_TYPE_SCRIPT_CUSTOM_BASE) == 0);
	return 0;
}
