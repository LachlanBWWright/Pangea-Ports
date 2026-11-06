#include "ScriptAnimation.h"
#include <assert.h>
#include <float.h>

static int directCalls, morphCalls;
static float lastBlendRate;
void SetSkeletonAnim(SkeletonObjDataType* skeleton, long animation)
{
	assert(animation >= 0 && animation < skeleton->skeletonDefinition->NumAnims);
	directCalls++;
	skeleton->AnimNum = animation;
}
void MorphToSkeletonAnim(SkeletonObjDataType* skeleton, long animation, float rate)
{
	assert(animation >= 0 && animation < skeleton->skeletonDefinition->NumAnims);
	morphCalls++;
	lastBlendRate = rate;
	skeleton->AnimNum = animation;
}

int main(void)
{
	SkeletonDefType definition = {.NumAnims = 3};
	SkeletonObjDataType skeleton = {.skeletonDefinition = &definition, .AnimSpeed = 1};
	ObjNode object = {.Skeleton = &skeleton, .ScriptAnimationCompletionSent = true};
	assert(!Nanosaur2Script_ApplyAnimation(NULL, 0, 1, 0));
	assert(!Nanosaur2Script_ApplyAnimation(&object, -1, 1, 0));
	assert(!Nanosaur2Script_ApplyAnimation(&object, 3, 1, 0));
	assert(!Nanosaur2Script_ApplyAnimation(&object, 256, 1, 0));
	assert(!Nanosaur2Script_ApplyAnimation(&object, 0, NAN, 0));
	assert(!Nanosaur2Script_ApplyAnimation(&object, 0, -1, 0));
	assert(!Nanosaur2Script_ApplyAnimation(&object, 0, 1, INFINITY));
	assert(!Nanosaur2Script_ApplyAnimation(&object, 0, 1, -1));
	assert(!Nanosaur2Script_ApplyAnimation(&object, 0, 1, FLT_TRUE_MIN));
	assert(directCalls == 0 && morphCalls == 0 && object.ScriptAnimationCompletionSent);
	assert(Nanosaur2Script_ApplyAnimation(&object, 2, .5f, 0));
	assert(directCalls == 1 && skeleton.AnimNum == 2 && skeleton.AnimSpeed == .5f);
	assert(!object.ScriptAnimationCompletionSent);
	assert(Nanosaur2Script_ApplyAnimation(&object, 1, 0, .25f));
	assert(morphCalls == 1 && skeleton.AnimNum == 1 && lastBlendRate == 4 && skeleton.AnimSpeed == 0);
	definition.NumAnims = 0;
	assert(!Nanosaur2Script_ApplyAnimation(&object, 0, 1, 0));
	skeleton.skeletonDefinition = NULL;
	assert(!Nanosaur2Script_ApplyAnimation(&object, 0, 1, 0));
	object.CType = INVALID_NODE_FLAG;
	assert(!Nanosaur2Script_ApplyAnimation(&object, 0, 1, 0));
	assert(directCalls == 1 && morphCalls == 1);
	return 0;
}
