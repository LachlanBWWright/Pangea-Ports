EMSCRIPTEN_KEEPALIVE int OttoScript_ProbeCustomPlatformJS(const char* definitionId)
{
	if (!definitionId || !gPlayerInfo.objNode) return -1;
	const PangeaScriptCustomObjectDefinition* definition = PangeaScript_GetCustomObjectDefinition(definitionId);
	if (!definition || definition->collisionPreset != PANGEA_SCRIPT_COLLISION_PLATFORM) return -2;
	OGLPoint3D savedCoord = gCoord;
	OGLVector3D savedDelta = gDelta;
	ObjNode* savedCurrentNode = gCurrentNode;
	ObjNode* savedNextNode = gNextNode;
	PangeaScriptFrameContext savedFrameContext = gCurrentFrameContext;
	PangeaScriptObjectHandle handle = {0};
	ObjNode* player = gPlayerInfo.objNode;
	PangeaScriptStatus status = PangeaScript_RegisterScriptedObject(definitionId,
		player->Coord.x + 512.0f, player->Coord.y + 512.0f, player->Coord.z, &handle);
	int result = -3;
	ObjNode* node = status == PANGEA_SCRIPT_OK ? ResolveCustomProbeNode(handle) : NULL;
	if (node && node->MoveCall == MoveScriptedCustomObject && (node->CType & CTYPE_MPLATFORM))
	{
		OGLPoint3D previous = node->Coord;
		gCurrentFrameContext.deltaSeconds = 0.25f;
		gCurrentFrameContext.levelTimeSeconds = 0.25f;
		gCurrentNode = node;
		gNextNode = node->NextNode;
		KeepOldCollisionBoxes(node);
		node->MoveCall(node);
		node = ResolveCustomProbeNode(handle);
		result = -4;
		if (node && !node->ScriptDeleteRequested)
		{
			OGLVector3D travel = {node->Coord.x - previous.x,
				node->Coord.y - previous.y, node->Coord.z - previous.z};
			if (fabsf(travel.x) + fabsf(travel.y) + fabsf(travel.z) > 0.01f &&
				fabsf(node->Delta.x * 0.25f - travel.x) < 0.01f &&
				fabsf(node->Delta.y * 0.25f - travel.y) < 0.01f &&
				fabsf(node->Delta.z * 0.25f - travel.z) < 0.01f)
			{
				result = OttoScript_ProbePlayerPlatformCarry(node);
				if (result != 0) result -= 10;
			}
		}
	}
	node = ResolveCustomProbeNode(handle);
	if (node)
	{
		(void) PangeaScript_DeleteObject(handle);
		node = ResolveCustomProbeNode(handle);
		if (node)
		{
			OttoScript_UnregisterObjectNode(node);
			DeleteObject(node);
		}
	}
	gCurrentFrameContext = savedFrameContext;
	gCoord = savedCoord;
	gDelta = savedDelta;
	gCurrentNode = savedCurrentNode;
	gNextNode = savedNextNode;
	return result;
}
