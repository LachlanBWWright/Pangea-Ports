#pragma once

#include "game.h"
#include "pangea_script.h"

static inline PangeaScriptStatus Bugdom2Script_ReadNativeItemHandle(ObjNode* node, PangeaScriptObjectHandle* outHandle)
{
	if (outHandle) *outHandle = (PangeaScriptObjectHandle){0};
	PangeaScriptObjectHandle handle = {node->ScriptObjectID, (uint32_t)node->ScriptObjectGeneration};
	if (handle.id <= 0 || handle.generation == 0 || !PangeaScript_ObjectExists(handle))
		return PANGEA_SCRIPT_RUNTIME_ERROR;
	if (outHandle) *outHandle = handle;
	return PANGEA_SCRIPT_OK;
}

static inline PangeaScriptStatus Bugdom2Script_ResolveNativeItemResult(
	TerrainItemEntryType* item,
	Boolean factoryAccepted,
	ObjNode* nodes,
	void (*registerObject)(ObjNode*, const char*, const char*),
	bool* occupied,
	bool* reclaimable,
	PangeaScriptObjectHandle* outHandle)
{
	ObjNode* primary = NULL;
	if (outHandle) *outHandle = (PangeaScriptObjectHandle){0};
	for (ObjNode* node = nodes; node; node = node->NextNode)
	{
		if (node->TerrainItemPtr != item) continue;
		primary = node;
		break;
	}
	// A failed factory may retain a live node referencing the synthetic item.
	*occupied = primary != NULL;
	*reclaimable = primary != NULL;
	if (!factoryAccepted || !primary)
		return PANGEA_SCRIPT_INCOMPATIBLE_ITEM;
	registerObject(primary, "bugdom2.terrain-item", "terrain-item");
	return Bugdom2Script_ReadNativeItemHandle(primary, outHandle);
}
