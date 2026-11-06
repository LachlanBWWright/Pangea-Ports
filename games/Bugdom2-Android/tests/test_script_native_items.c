#include <assert.h>
#include "../Source/Scripting/ScriptNativeItemResult.h"

static int gRegistrations;
static bool gRegistrationSucceeds = true;
static bool gHandleExists = true;

bool PangeaScript_ObjectExists(PangeaScriptObjectHandle handle)
{
	return gHandleExists && handle.id == 7 && handle.generation == 2;
}

static void RegisterObject(ObjNode* node, const char* nativeId, const char* category)
{
	(void)nativeId;
	(void)category;
	gRegistrations++;
	node->ScriptObjectID = gRegistrationSucceeds ? 7 : 0;
	node->ScriptObjectGeneration = gRegistrationSucceeds ? 2 : 0;
}

int main(void)
{
	TerrainItemEntryType item = {0}, other = {0};
	ObjNode unrelated = {.TerrainItemPtr = &other};
	ObjNode node = {.TerrainItemPtr = &item, .NextNode = &unrelated};
	bool occupied = true, reclaimable = false;
	PangeaScriptObjectHandle handle = {99, 99};
	for (int attempt = 0; attempt < 300; attempt++)
	{
		assert(Bugdom2Script_ResolveNativeItemResult(&item, true, &unrelated, RegisterObject,
			&occupied, &reclaimable, &handle) == PANGEA_SCRIPT_INCOMPATIBLE_ITEM);
		assert(!occupied && !reclaimable && handle.id == 0 && handle.generation == 0);
	}
	assert(gRegistrations == 0);
	assert(Bugdom2Script_ResolveNativeItemResult(&item, false, &node, RegisterObject,
		&occupied, &reclaimable, &handle) == PANGEA_SCRIPT_INCOMPATIBLE_ITEM);
	assert(occupied && reclaimable && gRegistrations == 0);
	assert(Bugdom2Script_ResolveNativeItemResult(&item, true, &node, RegisterObject,
		&occupied, &reclaimable, &handle) == PANGEA_SCRIPT_OK);
	assert(occupied && reclaimable && handle.id == 7 && handle.generation == 2);
	gRegistrationSucceeds = false;
	assert(Bugdom2Script_ResolveNativeItemResult(&item, true, &node, RegisterObject,
		&occupied, &reclaimable, &handle) == PANGEA_SCRIPT_RUNTIME_ERROR);
	assert(occupied && reclaimable && handle.id == 0 && handle.generation == 0);
	gRegistrationSucceeds = true;
	gHandleExists = false;
	assert(Bugdom2Script_ResolveNativeItemResult(&item, true, &node, RegisterObject,
		&occupied, &reclaimable, &handle) == PANGEA_SCRIPT_RUNTIME_ERROR);
	assert(handle.id == 0 && handle.generation == 0);
	return 0;
}
