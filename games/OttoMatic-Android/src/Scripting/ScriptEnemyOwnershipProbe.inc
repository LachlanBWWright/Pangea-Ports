typedef struct
{
	ObjNode* node;
	PangeaScriptObjectHandle handle;
	char definitionId[96];
	int total;
	int kinds[NUM_ENEMY_KINDS];
} OttoEnemyOwnershipProbe;

static OttoEnemyOwnershipProbe gEnemyReloadProbe;

static ObjNode* FindLiveOwnershipProbeNode(ObjNode* candidate)
{
	for (ObjNode* node = gFirstNodePtr; node; node = node->NextNode)
		if (node == candidate) return node;
	return NULL;
}

static int StartEnemyOwnershipProbe(const char* id, bool nativeSpawn,
	OttoEnemyOwnershipProbe* probe, PangeaScriptObjectHandle* handle)
{
	if (!id || !gPlayerInfo.objNode) return -1;
	const PangeaScriptCustomObjectDefinition* definition = nativeSpawn
		? NULL : PangeaScript_GetCustomObjectDefinition(id);
	if (!nativeSpawn && !definition) return -2;
	probe->total = gNumEnemies;
	memcpy(probe->kinds, gNumEnemyOfKind, sizeof(probe->kinds));
	ObjNode* player = gPlayerInfo.objNode;
	const int params[4] = {0};
	PangeaScriptStatus status = nativeSpawn
		? PangeaScript_SpawnNative(id, player->Coord.x + 256.0f, player->Coord.y, player->Coord.z, params, handle)
		: PangeaScript_RegisterScriptedObject(id, player->Coord.x + 256.0f, player->Coord.y, player->Coord.z, handle);
	if (status != PANGEA_SCRIPT_OK) return -3;
	probe->node = ResolveCustomProbeNode(*handle);
	if (!probe->node) return -4;
	probe->handle = *handle;
	snprintf(probe->definitionId, sizeof(probe->definitionId), "%s", probe->node->ScriptDefinitionID);
	bool expectedNative = nativeSpawn || definition->visualKind == PANGEA_SCRIPT_VISUAL_NATIVE_ACTOR;
	if (probe->node->NativeEnemy != expectedNative) return -5;
	return 0;
}

static int FinishEnemyOwnershipProbe(OttoEnemyOwnershipProbe* probe)
{
	ObjNode* node = FindLiveOwnershipProbeNode(probe->node);
	if (node) OttoScript_DeleteObject(node);
	probe->node = NULL;
	if (gNumEnemies != probe->total ||
		memcmp(probe->kinds, gNumEnemyOfKind, sizeof(probe->kinds)) != 0) return -6;
	return 0;
}

static void RunPausedEnemyOwnershipFrame(void)
{
	Boolean paused = gGamePaused;
	OGLPoint3D coord = gCoord;
	OGLVector3D delta = gDelta;
	ObjNode* current = gCurrentNode;
	ObjNode* next = gNextNode;
	gGamePaused = true;
	MoveObjects();
	gGamePaused = paused;
	gCoord = coord;
	gDelta = delta;
	gCurrentNode = FindLiveOwnershipProbeNode(current);
	gNextNode = FindLiveOwnershipProbeNode(next);
}

static int VerifyEnemyOwnershipDeletion(OttoEnemyOwnershipProbe* probe)
{
	ObjNode* node = FindLiveOwnershipProbeNode(probe->node);
	if (PangeaScript_ObjectExists(probe->handle)) return -12;
	if (node && !node->ScriptDeleteRequested) return -11;
	RunPausedEnemyOwnershipFrame();
	return FindLiveOwnershipProbeNode(probe->node) ? -13 : 0;
}

EMSCRIPTEN_KEEPALIVE int OttoScript_ProbeEnemyOwnershipJS(const char* id, int nativeSpawn)
{
	OttoEnemyOwnershipProbe probe = {0};
	PangeaScriptObjectHandle handle = {0};
	int result = StartEnemyOwnershipProbe(id, nativeSpawn != 0, &probe, &handle);
	if (result == 0 && !PangeaScript_DeleteObject(handle)) result = -7;
	if (result == 0) result = VerifyEnemyOwnershipDeletion(&probe);
	if (probe.node)
	{
		int cleanup = FinishEnemyOwnershipProbe(&probe);
		if (result == 0) result = cleanup;
	}
	return result;
}

EMSCRIPTEN_KEEPALIVE int OttoScript_BeginEnemyOwnershipReloadProbeJS(const char* definitionId)
{
	if (gEnemyReloadProbe.node) return -8;
	PangeaScriptObjectHandle handle = {0};
	int result = StartEnemyOwnershipProbe(definitionId, false, &gEnemyReloadProbe, &handle);
	if (result != 0 && gEnemyReloadProbe.node)
		(void) FinishEnemyOwnershipProbe(&gEnemyReloadProbe);
	if (result == 0)
	{
		/* Reload removes other definitions' native bodies as well as this probe. */
		for (ObjNode* node = gFirstNodePtr; node; node = node->NextNode)
		{
			if (node == gEnemyReloadProbe.node || !node->NativeEnemy || !node->ScriptDefinitionID[0] ||
				(node->StatusBits & STATUS_BIT_ONSPLINE)) continue;
			gEnemyReloadProbe.kinds[node->Kind]--;
			if (!VIP_ENEMIES || (node->Kind != ENEMY_KIND_GIANTLIZARD && node->Kind != ENEMY_KIND_FLYTRAP))
				gEnemyReloadProbe.total--;
		}
	}
	return result;
}

EMSCRIPTEN_KEEPALIVE int OttoScript_EndEnemyOwnershipReloadProbeJS(void)
{
	if (!gEnemyReloadProbe.node) return -9;
	int result = 0;
	if (PangeaScript_GetCustomObjectDefinition(gEnemyReloadProbe.definitionId)) result = -10;
	if (result == 0) result = VerifyEnemyOwnershipDeletion(&gEnemyReloadProbe);
	int cleanup = FinishEnemyOwnershipProbe(&gEnemyReloadProbe);
	return result == 0 ? cleanup : result;
}
