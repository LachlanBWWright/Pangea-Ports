#pragma once
#include "game.h"
#include <math.h>

static inline bool Nanosaur2Script_ApplyAnimation(ObjNode* object, int animation, float speed, float blendSeconds)
{
	if (!object || object->CType == INVALID_NODE_FLAG || !object->Skeleton ||
		!object->Skeleton->skeletonDefinition || animation < 0 ||
		animation >= object->Skeleton->skeletonDefinition->NumAnims ||
		!isfinite(speed) || speed < 0 || !isfinite(blendSeconds) || blendSeconds < 0)
		return false;
	if (blendSeconds > 0)
	{
		float blendRate = 1.0f / blendSeconds;
		if (!isfinite(blendRate)) return false;
		MorphToSkeletonAnim(object->Skeleton, animation, blendRate);
	}
	else
		SetSkeletonAnim(object->Skeleton, animation);
	object->Skeleton->AnimSpeed = speed;
	object->ScriptAnimationCompletionSent = false;
	return true;
}
