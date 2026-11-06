static TerrainItemEntryType* AcquireScriptTerrainItem(void)
{
	for (int i = 0; i < 256; i++)
	{
		bool referenced = false;
		if (gScriptTerrainItemOccupied[i] && !gScriptTerrainItemReclaimable[i])
			continue;
		for (ObjNode* node = gFirstNodePtr; gScriptTerrainItemOccupied[i] && node; node = node->NextNode)
			referenced |= node->TerrainItemPtr == &gScriptTerrainItems[i];
		if (referenced)
			continue;
		gScriptTerrainItemOccupied[i] = true;
		gScriptTerrainItemReclaimable[i] = false;
		memset(&gScriptTerrainItems[i], 0, sizeof(gScriptTerrainItems[i]));
		return &gScriptTerrainItems[i];
	}
	return NULL;
}

static bool NativeItemModeCompatible(int nativeType)
{
	enum { TOKEN_TERRAIN_ITEM = 11, TEAM_TORCH_TERRAIN_ITEM = 26, TEAM_BASE_TERRAIN_ITEM = 27 };
	if (nativeType == TOKEN_TERRAIN_ITEM)
		return gGameMode == GAME_MODE_TOURNAMENT;
	if (nativeType == TEAM_TORCH_TERRAIN_ITEM || nativeType == TEAM_BASE_TERRAIN_ITEM)
		return gGameMode == GAME_MODE_CAPTUREFLAG;
	return true;
}

static PangeaScriptStatus SpawnNativeItem(const char* id, float x, float y, float z, const int params[4], PangeaScriptObjectHandle* outHandle)
{
	(void) y;
	if (outHandle)
		*outHandle = (PangeaScriptObjectHandle){0};
	int nativeType = PangeaScript_ResolveNativeItemType(id);
	if (!NativeItemModeCompatible(nativeType))
		return PANGEA_SCRIPT_INCOMPATIBLE_ITEM;
	TerrainItemEntryType* item = AcquireScriptTerrainItem();
	if (!item)
		return PANGEA_SCRIPT_RUNTIME_ERROR;
	item->x = (uint32_t) x;
	item->y = (uint32_t) z;
	for (int i = 0; i < 4; i++)
		item->parm[i] = (Byte) params[i];
	if (CroMagSpawnTerrainItem(nativeType, item, (long) x, (long) z))
	{
		for (ObjNode* node = gFirstNodePtr; node; node = node->NextNode)
		{
			if (node->TerrainItemPtr != item)
				continue;
			gScriptTerrainItemReclaimable[item - gScriptTerrainItems] = true;
			CroMagScript_RegisterObject(node, "cromag.terrain-item", "terrain-item");
			if (node->ScriptObjectID == 0)
			{
				DeleteObject(node);
				return PANGEA_SCRIPT_RUNTIME_ERROR;
			}
			if (outHandle)
				*outHandle = (PangeaScriptObjectHandle){node->ScriptObjectID, node->ScriptObjectGeneration};
			return PANGEA_SCRIPT_OK;
		}
	}
	// Native map initializers may consume an item without creating a spawnable object.
	gScriptTerrainItemOccupied[item - gScriptTerrainItems] = false;
	return PANGEA_SCRIPT_INCOMPATIBLE_ITEM;
}
