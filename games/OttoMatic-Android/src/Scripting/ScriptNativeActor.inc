static const PangeaScriptNativeItem* FindNativeActor(const char* id)
{
	int type = PangeaScript_ResolveNativeItemType(id);
	for (int i = 0; i < PangeaScript_GetNativeItemCount(); i++)
	{
		const PangeaScriptNativeItem* item = PangeaScript_GetNativeItem(i);
		if (item && item->nativeType == type && item->actorRequirements)
			return item;
	}
	return NULL;
}

static bool NativeActorAssetsLoaded(const PangeaScriptNativeItem* item)
{
#if PANGEA_SAFE_ITEM_LOADING
	(void)item;
	return true;
#else
	const PangeaScriptNativeActorRequirements* required = item->actorRequirements;
	if (required->skeletonType >= 0 &&
		!gBG3DContainerList[MODEL_GROUP_SKELETONBASE + required->skeletonType])
		return false;
	if (required->levelNum >= 0 && required->levelNum != gLevelNum)
		return false;
	return required->levelNum < 0 || gBG3DContainerList[GetOttoLevelModelGroup(required->levelNum)] != NULL;
#endif
}

static void ScaleNativeActor(ObjNode* object, float multiplier)
{
	if (multiplier == 1.0f) return;
	object->Scale.x *= multiplier;
	object->Scale.y *= multiplier;
	object->Scale.z *= multiplier;
	if (object->NumCollisionBoxes == 1)
		SetObjectCollisionBounds(object, object->TopOff * multiplier, object->BottomOff * multiplier,
			object->LeftOff * multiplier, object->RightOff * multiplier,
			object->FrontOff * multiplier, object->BackOff * multiplier);
	UpdateObjectTransforms(object);
}

static PangeaScriptStatus SpawnNativeActorVisual(
	const PangeaScriptCustomObjectDefinition* definition,
	float x, float y, float z, ObjNode** output)
{
	const PangeaScriptNativeItem* item = FindNativeActor(definition->nativeSpawnId);
	if (!item || !NativeActorAssetsLoaded(item))
	{
		SDL_Log("Script native actor '%s': required native assets are unavailable in level %d",
			definition->nativeSpawnId, gLevelNum);
		return PANGEA_SCRIPT_INCOMPATIBLE_ITEM;
	}
	PangeaScriptObjectHandle handle = {0};
	const int params[4] = {0};
	PangeaScriptStatus status = OttoSpawnNativeItem(item->id, x, y, z, params, &handle);
	if (status != PANGEA_SCRIPT_OK)
	{
		SDL_Log("Script native actor '%s': constructor rejected the spawn (enemies %d/%d)",
			item->id, gNumEnemies, gMaxEnemies);
		return status;
	}
	void* nativeObject = NULL;
	if (!PangeaScript_GetObjectNativeObject(handle, &nativeObject) || !nativeObject)
		return PANGEA_SCRIPT_RUNTIME_ERROR;
	ObjNode* object = nativeObject;
	ScaleNativeActor(object, definition->scale);
	*output = object;
	return PANGEA_SCRIPT_OK;
}
