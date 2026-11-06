#ifdef PANGEA_ENABLE_SCRIPTING

#include "game.h"
#include "ScriptBindings.h"
#include <math.h>
#include <string.h>

bool BugdomScript_SetObjectAnimation(void* nativeObject, int animation, float speed, float blendSeconds)
{
	ObjNode* object = nativeObject;
	if (!object || object->CType == INVALID_NODE_FLAG || !object->Skeleton
		|| !object->Skeleton->skeletonDefinition || animation < 0
		|| animation >= object->Skeleton->skeletonDefinition->NumAnims
		|| !isfinite(speed) || speed < 0 || !isfinite(blendSeconds) || blendSeconds < 0)
		return false;
	if (blendSeconds > 0)
	{
		float morphSpeed = 1.0f / blendSeconds;
		if (!isfinite(morphSpeed)) return false;
		MorphToSkeletonAnim(object->Skeleton, animation, morphSpeed);
	}
	else SetSkeletonAnim(object->Skeleton, animation);
	object->Skeleton->AnimSpeed = speed;
	object->ScriptAnimationCompletionSent = false;
	return true;
}

bool BugdomScript_SetObjectAnimationNamed(void* nativeObject, const char* animation, float speed, float blendSeconds)
{
	ObjNode* object = nativeObject;
	if (!object || !animation || !object->ScriptDefinitionID[0]) return false;
	const PangeaScriptCustomObjectDefinition* definition =
		PangeaScript_GetCustomObjectDefinition(object->ScriptDefinitionID);
	if (!definition) return false;
	for (int i = 0; i < definition->animationCount; i++)
		if (strcmp(definition->animationNames[i], animation) == 0)
			return BugdomScript_SetObjectAnimation(object, definition->animationIndices[i], speed, blendSeconds);
	return false;
}

#endif
