#include "../Source/Skeleton/SkeletonObj.c"
#include <assert.h>
#include <limits.h>

int main(void)
{
	SkeletonDefType definition = {.NumAnims = 3};
	assert(!IsSkeletonAnimationValid(-1, 0));
	assert(!IsSkeletonAnimationValid(MAX_SKELETON_TYPES, 0));
	assert(!IsSkeletonAnimationValid(INT_MAX, 0));
	assert(!IsSkeletonAnimationValid(SKELETON_TYPE_BILLY, 0));
	for (int type = 0; type < MAX_SKELETON_TYPES; type++)
	{
		gLoadedSkeletonsList[type] = &definition;
		assert(IsSkeletonAnimationValid(type, 0));
		assert(IsSkeletonAnimationValid(type, 2));
		assert(!IsSkeletonAnimationValid(type, -1));
		assert(!IsSkeletonAnimationValid(type, 3));
		assert(!IsSkeletonAnimationValid(type, INT_MAX));
		definition.NumAnims = 0;
		assert(!IsSkeletonAnimationValid(type, 0));
		definition.NumAnims = 1;
		assert(IsSkeletonAnimationValid(type, 0));
		assert(!IsSkeletonAnimationValid(type, 1));
		definition.NumAnims = 3;
		gLoadedSkeletonsList[type] = NULL;
		assert(!IsSkeletonAnimationValid(type, 0));
	}
	return 0;
}
