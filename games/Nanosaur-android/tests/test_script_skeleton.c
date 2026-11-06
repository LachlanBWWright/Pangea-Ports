#include "../src/Skeleton/SkeletonObj.c"
#include <assert.h>

int main(void)
{
	SkeletonDefType definition = {.NumAnims = 3};
	Byte type = SKELETON_TYPE_SCRIPT_CUSTOM_BASE;
	assert(!IsSkeletonAnimationValid(type, 0));
	gLoadedSkeletonsList[type] = &definition;
	assert(IsSkeletonAnimationValid(type, 0));
	assert(IsSkeletonAnimationValid(type, 2));
	assert(!IsSkeletonAnimationValid(type, -1));
	assert(!IsSkeletonAnimationValid(type, 3));
	assert(!IsSkeletonAnimationValid(MAX_SKELETON_TYPES, 0));
	definition.NumAnims = 0;
	assert(!IsSkeletonAnimationValid(type, 0));
	gLoadedSkeletonsList[type] = NULL;
	assert(!IsSkeletonAnimationValid(type, 0));
	return 0;
}
