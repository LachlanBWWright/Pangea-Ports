#include "../Source/Scripting/ScriptBindings.h"
#include <assert.h>
#include <string.h>

int gGameMode;
ObjNode* gFirstNodePtr;
static TerrainItemEntryType gScriptTerrainItems[256];
static bool gScriptTerrainItemOccupied[256];
static bool gScriptTerrainItemReclaimable[256];
static ObjNode objects[256];
static int spawnCalls;
static int objectCount;
static bool nativeSuccess = true;
static bool createObject = true;
static bool registrationSucceeds = true;

#include "../Source/Scripting/ScriptNativeSpawn.inc"

int PangeaScript_ResolveNativeItemType(const char* id)
{
	if (strcmp(id, "token") == 0) return 11;
	if (strcmp(id, "torch") == 0) return 26;
	if (strcmp(id, "base") == 0) return 27;
	return 1;
}

Boolean CroMagSpawnTerrainItem(int type, TerrainItemEntryType* item, long x, long z)
{
	(void)type;
	assert(x == 10 && z == 30 && item->x == 10 && item->y == 30);
	assert(item->parm[0] == 1 && item->parm[1] == 2 && item->parm[2] == 3 && item->parm[3] == 4);
	spawnCalls++;
	if (!nativeSuccess || !createObject)
		return nativeSuccess;
	assert(objectCount < 256);
	ObjNode* object = &objects[objectCount++];
	*object = (ObjNode){.TerrainItemPtr = item, .NextNode = gFirstNodePtr};
	gFirstNodePtr = object;
	return true;
}

void CroMagScript_RegisterObject(ObjNode* object, const char* nativeId, const char* category)
{
	assert(strcmp(nativeId, "cromag.terrain-item") == 0 && strcmp(category, "terrain-item") == 0);
	if (!registrationSucceeds) return;
	object->ScriptObjectID = (uint32_t)(object - objects + 1);
	object->ScriptObjectGeneration = 7;
}

void DeleteObject(ObjNode* object)
{
	assert(object == gFirstNodePtr);
	gFirstNodePtr = object->NextNode;
	objectCount--;
}

static PangeaScriptStatus Spawn(const char* id, PangeaScriptObjectHandle* output)
{
	const int params[] = {1, 2, 3, 4};
	return SpawnNativeItem(id, 10, 20, 30, params, output);
}

static void CheckNoSlotsOccupied(void)
{
	for (int i = 0; i < 256; i++)
		assert(!gScriptTerrainItemOccupied[i]);
}

int main(void)
{
	const int modes[] = {GAME_MODE_PRACTICE, GAME_MODE_MULTIPLAYERRACE, GAME_MODE_TAG1,
		GAME_MODE_TAG2, GAME_MODE_SURVIVAL, GAME_MODE_CAPTUREFLAG, GAME_MODE_TOURNAMENT};
	const char* ids[] = {"token", "torch", "base"};
	PangeaScriptObjectHandle output;
	for (unsigned int mode = 0; mode < sizeof(modes) / sizeof(modes[0]); mode++)
	{
		gGameMode = modes[mode];
		for (unsigned int item = 0; item < sizeof(ids) / sizeof(ids[0]); item++)
		{
			bool compatible = item == 0 ? gGameMode == GAME_MODE_TOURNAMENT : gGameMode == GAME_MODE_CAPTUREFLAG;
			if (compatible) continue;
			for (int attempt = 0; attempt < 300; attempt++)
			{
				output = (PangeaScriptObjectHandle){99, 99};
				assert(Spawn(ids[item], &output) == PANGEA_SCRIPT_INCOMPATIBLE_ITEM);
				assert(output.id == 0 && output.generation == 0);
			}
		}
	}
	assert(spawnCalls == 0);
	CheckNoSlotsOccupied();

	// Both rejection and consumed-without-object native initializers leave capacity intact.
	for (int success = 0; success < 2; success++)
	{
		nativeSuccess = success;
		createObject = false;
		for (int attempt = 0; attempt < 300; attempt++)
		{
			output = (PangeaScriptObjectHandle){99, 99};
			assert(Spawn("objectless", &output) == PANGEA_SCRIPT_INCOMPATIBLE_ITEM);
			assert(output.id == 0 && output.generation == 0);
		}
		CheckNoSlotsOccupied();
	}
	assert(spawnCalls == 600);
	nativeSuccess = createObject = true;
	registrationSucceeds = false;
	for (int attempt = 0; attempt < 300; attempt++)
	{
		assert(Spawn("ordinary", &output) == PANGEA_SCRIPT_RUNTIME_ERROR && output.id == 0);
		assert(!gFirstNodePtr && objectCount == 0);
	}
	registrationSucceeds = true;
	gGameMode = GAME_MODE_TOURNAMENT;
	assert(Spawn("token", &output) == PANGEA_SCRIPT_OK && output.id == 1 && output.generation == 7);
	gGameMode = GAME_MODE_CAPTUREFLAG;
	assert(Spawn("torch", &output) == PANGEA_SCRIPT_OK && output.id == 2);
	assert(Spawn("base", &output) == PANGEA_SCRIPT_OK && output.id == 3);
	for (int i = 3; i < 256; i++)
		assert(Spawn("ordinary", &output) == PANGEA_SCRIPT_OK);
	assert(Spawn("ordinary", &output) == PANGEA_SCRIPT_RUNTIME_ERROR && output.id == 0);
	assert(spawnCalls == 1156);

	// Slots cannot be reused while referenced, but become available after deletion.
	TerrainItemEntryType* releasedItem = gFirstNodePtr->TerrainItemPtr;
	gFirstNodePtr = gFirstNodePtr->NextNode;
	objectCount--;
	assert(Spawn("base", NULL) == PANGEA_SCRIPT_OK);
	assert(gFirstNodePtr->TerrainItemPtr == releasedItem);
	return 0;
}
