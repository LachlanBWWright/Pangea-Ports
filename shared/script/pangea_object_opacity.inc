static bool ScriptServiceGetOpacity(void* nativeObject, float* opacity)
{
	ObjNode* node = nativeObject;
	if (!node || !opacity || node->CType == INVALID_NODE_FLAG) return false;
	*opacity = node->PANGEA_OBJECT_ALPHA;
	return true;
}

static bool ScriptServiceSetOpacity(void* nativeObject, float opacity)
{
	ObjNode* node = nativeObject;
	if (!node || node->CType == INVALID_NODE_FLAG || !isfinite(opacity) || opacity < 0 || opacity > 1) return false;
	node->PANGEA_OBJECT_ALPHA = opacity;
	return true;
}

static bool ScriptServiceGetAnimationCount(void* nativeObject, int* count)
{
	ObjNode* node = nativeObject;
	if (!node || !count || node->CType == INVALID_NODE_FLAG || !node->Skeleton || !node->Skeleton->skeletonDefinition) return false;
	*count = node->Skeleton->skeletonDefinition->NumAnims;
	return *count > 0 && *count <= 256;
}

#undef PANGEA_OBJECT_ALPHA
