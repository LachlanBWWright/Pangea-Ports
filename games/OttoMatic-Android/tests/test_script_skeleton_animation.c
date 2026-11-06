#include <assert.h>
#include <limits.h>
#include "../src/Skeleton/SkeletonObj.c"

int main(void)
{
	SkeletonDefType skeleton = {.NumAnims = 3};
	assert(!IsLoadedSkeletonAnimationValid(0, 0));
	assert(!IsLoadedSkeletonAnimationValid(-1, 0));
	assert(!IsLoadedSkeletonAnimationValid(MAX_SKELETON_TYPES, 0));
	gLoadedSkeletonsList[SKELETON_TYPE_SCRIPT_CUSTOM_BASE] = &skeleton;
	assert(IsLoadedSkeletonAnimationValid(SKELETON_TYPE_SCRIPT_CUSTOM_BASE, 0));
	assert(IsLoadedSkeletonAnimationValid(SKELETON_TYPE_SCRIPT_CUSTOM_BASE, 2));
	assert(!IsLoadedSkeletonAnimationValid(SKELETON_TYPE_SCRIPT_CUSTOM_BASE, -1));
	assert(!IsLoadedSkeletonAnimationValid(SKELETON_TYPE_SCRIPT_CUSTOM_BASE, 3));
	assert(!IsLoadedSkeletonAnimationValid(SKELETON_TYPE_SCRIPT_CUSTOM_BASE, INT_MAX));
	skeleton.NumAnims = 0;
	assert(!IsLoadedSkeletonAnimationValid(SKELETON_TYPE_SCRIPT_CUSTOM_BASE, 0));
	gLoadedSkeletonsList[SKELETON_TYPE_SCRIPT_CUSTOM_BASE] = NULL;
	assert(!IsLoadedSkeletonAnimationValid(SKELETON_TYPE_SCRIPT_CUSTOM_BASE, 0));
	return 0;
}
