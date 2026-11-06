static int ResolveShapeGroup(const PangeaScriptCustomObjectDefinition* definition)
{
	if (definition->visualKind == PANGEA_SCRIPT_VISUAL_CUSTOM_DISPLAY_GROUP) return GetCustomShapeGroup(definition->modelPath);
	if (strcmp(definition->nativeGroup, "global") == 0) return GROUP_MAIN;
	if (strcmp(definition->nativeGroup, "levelSpecific") == 0) return GROUP_AREA_SPECIFIC;
	if (strcmp(definition->nativeGroup, "levelSpecific2") == 0) return GROUP_AREA_SPECIFIC2;
	if (strcmp(definition->nativeGroup, "weapons") == 0) return GROUP_WEAPONS;
	return -1;
}

static int ResolveInitialAnimation(const PangeaScriptCustomObjectDefinition* definition)
{
	if (!definition->initialAnimationName[0]) return definition->initialAnimation;
	for (int i = 0; i < definition->animationCount; i++)
		if (strcmp(definition->animationNames[i], definition->initialAnimationName) == 0) return definition->animationIndices[i];
	return 0;
}

static void ApplyScriptedCollision(ObjNode* object, const PangeaScriptCustomObjectDefinition* definition)
{
	const FrameHeader* frame;
	PangeaScriptCollisionPreset preset = definition->collisionPreset;
	if (preset == PANGEA_SCRIPT_COLLISION_NONE) return;
	if (definition->collisionBoundsSet)
	{
		// Round outward so subpixel and odd widths cannot collapse the collision box.
		object->LeftOff = (short)floorf(-definition->collisionWidth * 0.5f);
		object->RightOff = (short)ceilf(definition->collisionWidth * 0.5f);
		object->TopOff = (short)floorf(-definition->collisionHeight * 0.5f);
		object->BottomOff = (short)ceilf(definition->collisionHeight * 0.5f);
	}
	else
	{
		frame = GetFrameHeader(object->SpriteGroupNum, object->Type, object->CurrentFrame, NULL, NULL);
		object->LeftOff = -frame->width / 2;
		object->RightOff = object->LeftOff + frame->width;
		object->TopOff = -frame->height / 2;
		object->BottomOff = object->TopOff + frame->height;
	}
	object->CBits = ALL_SOLID_SIDES;
	if (preset == PANGEA_SCRIPT_COLLISION_ENEMY) object->CType = CTYPE_ENEMYA;
	else if (preset == PANGEA_SCRIPT_COLLISION_PICKUP || preset == PANGEA_SCRIPT_COLLISION_TRIGGER_BOX)
	{
		object->CType = CTYPE_TRIGGER;
		object->TriggerType = TRIGTYPE_SCRIPTED;
		object->TriggerSides = ALL_SOLID_SIDES;
	}
	else if (preset == PANGEA_SCRIPT_COLLISION_PLATFORM) object->CType = CTYPE_MPLATFORM;
	else object->CType = CTYPE_MISC;
	CalcObjectBox2(object);
}

Boolean MikeScript_OnCustomTrigger(ObjNode* trigger, Byte sideBits)
{
	PangeaScriptObjectHandle player = {0};
	if (!trigger || !trigger->ScriptObjectID) return true;
	PangeaScriptObjectHandle handle = {(int)trigger->ScriptObjectID, trigger->ScriptObjectGeneration};
	if (!PangeaScript_ObjectExists(handle)) return true;
	if (gMyNodePtr && gMyNodePtr->ScriptObjectID > 0)
	{
		player = (PangeaScriptObjectHandle){(int)gMyNodePtr->ScriptObjectID, gMyNodePtr->ScriptObjectGeneration};
		if (!PangeaScript_ObjectExists(player)) player = (PangeaScriptObjectHandle){0};
	}
	bool solid = PangeaScript_CallObjectTriggerWithOther(handle, &gScriptFrameContext, sideBits, true, player);
	return solid && trigger->CType != INVALID_NODE_FLAG && !trigger->ScriptDeleteRequested;
}

static PangeaScriptStatus SpawnScriptedObject(const char* id, float x, float y, float z, PangeaScriptObjectHandle* outHandle)
{
	const PangeaScriptCustomObjectDefinition* definition = PangeaScript_GetCustomObjectDefinition(id);
	ObjNode* object;
	int group;
	int animation;
	if (!MikeScript_CoordinateValid(x) || !MikeScript_CoordinateValid(y) || !MikeScript_CoordinateValid(z))
		return PANGEA_SCRIPT_BAD_ARGUMENT;
	if (!definition || (definition->visualKind != PANGEA_SCRIPT_VISUAL_NATIVE_DISPLAY_GROUP && definition->visualKind != PANGEA_SCRIPT_VISUAL_CUSTOM_DISPLAY_GROUP)) return PANGEA_SCRIPT_INCOMPATIBLE_ITEM;
	group = ResolveShapeGroup(definition);
	animation = ResolveInitialAnimation(definition);
	if (definition->collisionBoundsSet && (!isfinite(definition->collisionWidth) || !isfinite(definition->collisionHeight)
		|| definition->collisionWidth <= 0 || definition->collisionHeight <= 0
		|| definition->collisionWidth > INT16_MAX * 2.0f || definition->collisionHeight > INT16_MAX * 2.0f))
		return PANGEA_SCRIPT_BAD_ARGUMENT;
	if (group < 0 || definition->modelObject < 0 || definition->modelObject >= MAX_SHAPES_IN_FILE || !gSHAPE_HEADER_Ptrs[group][definition->modelObject]) return PANGEA_SCRIPT_RUNTIME_ERROR;
	const char* shape = gSHAPE_HEADER_Ptrs[group][definition->modelObject];
	int32_t animationOffset;
	memcpy(&animationOffset, shape + SHAPE_HEADER_ANIM_LIST, sizeof(animationOffset));
	if (!MikeScript_AnimationValid(shape + animationOffset + sizeof(int16_t), animation))
		return PANGEA_SCRIPT_BAD_ARGUMENT;
	object = MakeNewShape(group, definition->modelObject, animation, (short)x, (short)y, (short)z, nil, PLAYFIELD_RELATIVE);
	if (!object) return PANGEA_SCRIPT_RUNTIME_ERROR;
	ApplyScriptedCollision(object, definition);
	snprintf(object->ScriptDefinitionID, sizeof(object->ScriptDefinitionID), "%s", definition->id);
	MikeScript_RegisterObject(object, definition->id, "customObject");
	if (!object->ScriptObjectID) { DeleteObject(object); return PANGEA_SCRIPT_RUNTIME_ERROR; }
	if (outHandle) *outHandle = (PangeaScriptObjectHandle){(int)object->ScriptObjectID, object->ScriptObjectGeneration};
	return PANGEA_SCRIPT_OK;
}
