static ObjNode* SpawnInteractionProbe(const char* definitionId,
	PangeaScriptCollisionPreset collision, PangeaScriptObjectHandle* handle)
{
	if (!definitionId || !gPlayerInfo.objNode || gPlayerIsDead) return NULL;
	const PangeaScriptCustomObjectDefinition* definition = PangeaScript_GetCustomObjectDefinition(definitionId);
	if (!definition || definition->collisionPreset != collision) return NULL;
	ObjNode* player = gPlayerInfo.objNode;
	if (!PangeaScript_ObjectExists((PangeaScriptObjectHandle){player->ScriptObjectID, player->ScriptObjectGeneration})) return NULL;
	if (PangeaScript_RegisterScriptedObject(definitionId, player->Coord.x,
		player->Coord.y, player->Coord.z, handle) != PANGEA_SCRIPT_OK) return NULL;
	return ResolveCustomProbeNode(*handle);
}

EMSCRIPTEN_KEEPALIVE int OttoScript_ProbeCustomPickupJS(
	const char* definitionId, const char* reward, float amount)
{
	if (!reward || !isfinite(amount) || amount <= 0.0f) return -1;
	bool health = strcmp(reward, "health") == 0;
	bool fuel = strcmp(reward, "fuel") == 0;
	bool score = strcmp(reward, "score") == 0;
	if ((!health && !fuel && !score) || (!score && amount > 0.75f) ||
		(score && (amount > 100000.0f || floorf(amount) != amount))) return -1;
	PangeaScriptObjectHandle handle = {0};
	ObjNode* pickup = SpawnInteractionProbe(definitionId, PANGEA_SCRIPT_COLLISION_PICKUP, &handle);
	if (!pickup) return -2;
	ObjNode* player = gPlayerInfo.objNode;
	float savedHealth = gPlayerInfo.health;
	float savedNodeHealth = player->Health;
	float savedFuel = gPlayerInfo.fuel;
	uint32_t savedScore = gScore;
	gPlayerInfo.health = player->Health = 0.25f;
	gPlayerInfo.fuel = 0.25f;
	gScore = 1000;
	(void) HandleTrigger(pickup, player, SIDE_BITS_BOTTOM);
	float expectedHealth = 0.25f + (health ? amount : 0.0f);
	float expectedFuel = 0.25f + (fuel ? amount : 0.0f);
	uint32_t expectedScore = 1000 + (score ? (uint32_t)amount : 0);
	int result = fabsf(gPlayerInfo.health - expectedHealth) > 0.001f ||
		fabsf(gPlayerInfo.fuel - expectedFuel) > 0.001f || gScore != expectedScore
		? -3 : 0;
	if (!pickup->ScriptDeleteRequested || PangeaScript_ObjectExists(handle)) result = -4;
	(void) HandleTrigger(pickup, player, SIDE_BITS_BOTTOM);
	if (fabsf(gPlayerInfo.health - expectedHealth) > 0.001f ||
		fabsf(gPlayerInfo.fuel - expectedFuel) > 0.001f || gScore != expectedScore) result = -5;
	OttoScript_DeleteObject(pickup);
	gPlayerInfo.health = savedHealth;
	player->Health = savedNodeHealth;
	gPlayerInfo.fuel = savedFuel;
	gScore = savedScore;
	return result;
}

EMSCRIPTEN_KEEPALIVE int OttoScript_ProbeCustomTriggerJS(const char* definitionId)
{
	PangeaScriptObjectHandle handle = {0};
	ObjNode* trigger = SpawnInteractionProbe(definitionId, PANGEA_SCRIPT_COLLISION_TRIGGER_BOX, &handle);
	if (!trigger) return -1;
	Boolean savedCompleted = gLevelCompleted;
	float savedCoolDown = gLevelCompletedCoolDownTimer;
	PangeaScriptFrameContext savedFrame = gCurrentFrameContext;
	gLevelCompleted = false;
	(void) HandleTrigger(trigger, gPlayerInfo.objNode, SIDE_BITS_BOTTOM);
	int result = gLevelCompleted ? 0 : -2;
	gLevelCompleted = false;
	gCurrentFrameContext.frameNum += 2;
	(void) HandleTrigger(trigger, gPlayerInfo.objNode, SIDE_BITS_BOTTOM);
	if (gLevelCompleted) result = -3;
	OttoScript_DeleteObject(trigger);
	gLevelCompleted = savedCompleted;
	gLevelCompletedCoolDownTimer = savedCoolDown;
	gCurrentFrameContext = savedFrame;
	return result;
}
