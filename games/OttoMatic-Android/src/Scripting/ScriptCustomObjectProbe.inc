extern ObjNode* gNextNode;

EMSCRIPTEN_KEEPALIVE const char* OttoScript_ProbeStreamingSourceJS(void)
{
	static char json[256];
	int closest = -1;
	float closestDistance = INFINITY;
	if (!gPlayerInfo.objNode || !gMasterItemList) return "null";
	for (int i = 0; i < gNumTerrainItems; i++)
	{
		const TerrainItemEntryType* item = &(*gMasterItemList)[i];
		if (item->type != 1) continue;
		float dx = item->x - gPlayerInfo.objNode->Coord.x;
		float dz = item->y - gPlayerInfo.objNode->Coord.z;
		float distance = dx * dx + dz * dz;
		if (distance >= closestDistance) continue;
		closestDistance = distance;
		closest = i;
	}
	if (closest < 0) return "null";
	const TerrainItemEntryType* item = &(*gMasterItemList)[closest];
	snprintf(json, sizeof(json), "{\"itemIndex\":%d,\"nativeType\":1,\"x\":%ld,\"z\":%ld,\"width\":%d,\"depth\":%d}",
		closest, (long)item->x, (long)item->y, gTerrainUnitWidth, gTerrainUnitDepth);
	return json;
}

EMSCRIPTEN_KEEPALIVE int OttoScript_ProbeMeleeDamageJS(
	const char* definitionId, int weaponType, float expectedDamage)
{
	if (!definitionId || !isfinite(expectedDamage) || expectedDamage < -1.0f ||
		(expectedDamage < 0.0f && expectedDamage != -1.0f) ||
		(weaponType != WEAPON_TYPE_FIST && weaponType != WEAPON_TYPE_SUPERNOVA) ||
		!gPlayerInfo.objNode) return -1;
	int savedCount = gNumEnemies;
	OGLPoint3D savedCoord = gCoord;
	OGLVector3D savedDelta = gDelta;
	PangeaScriptObjectHandle handle = {0};
	ObjNode* player = gPlayerInfo.objNode;
	PangeaScriptStatus status = PangeaScript_RegisterScriptedObject(definitionId,
		player->Coord.x + 128.0f, player->Coord.y, player->Coord.z, &handle);
	if (status != PANGEA_SCRIPT_OK) return -(30 + (int) status);
	void* nativeObject = NULL;
	int result = -2;
	if (PangeaScript_GetObjectNativeObject(handle, &nativeObject) && nativeObject)
	{
		ObjNode* target = nativeObject;
		float initialHealth = target->Health;
		if (!target->HitByWeaponHandler[weaponType] || initialHealth <= expectedDamage)
			result = -3;
		else
		{
			float nativeDamage = weaponType == WEAPON_TYPE_FIST ? .2f : 1.0f;
			Boolean nativeHandler = OttoScript_AllowMeleeDamage(target, weaponType, nativeDamage);
			if (nativeHandler)
				(void) target->HitByWeaponHandler[weaponType](
					weaponType == WEAPON_TYPE_FIST ? gPlayerInfo.rightHandObj : NULL,
					target, &target->Coord, NULL);
			if (expectedDamage == -1.0f)
				result = !PangeaScript_ObjectExists(handle) && target->CType == INVALID_NODE_FLAG ? 0 : -4;
			else
				result = PangeaScript_ObjectExists(handle) && target->CType != INVALID_NODE_FLAG &&
					fabsf(target->Health - (initialHealth - expectedDamage)) < 0.001f ? 0 : -4;
			if (result == 0 && nativeHandler && weaponType == WEAPON_TYPE_FIST &&
				fabsf(target->Delta.x) + fabsf(target->Delta.z) < 1.0f) result = -6;
		}
		if (target->CType != INVALID_NODE_FLAG) OttoScript_DeleteObject(target);
	}
	gCoord = savedCoord;
	gDelta = savedDelta;
	return gNumEnemies == savedCount ? result : -5;
}

static ObjNode* ResolveCustomProbeNode(PangeaScriptObjectHandle handle)
{
	void* nativeObject = NULL;
	if (!PangeaScript_ObjectExists(handle) ||
		!PangeaScript_GetObjectNativeObject(handle, &nativeObject))
		return NULL;
	return nativeObject;
}

static int CheckCustomProbeObject(const PangeaScriptCustomObjectDefinition* definition,
	ObjNode* node, float expectedHealth)
{
	if (strcmp(node->ScriptDefinitionID, definition->id) != 0) return -5;
	if ((definition->visualKind == PANGEA_SCRIPT_VISUAL_NATIVE_SKELETON ||
		definition->visualKind == PANGEA_SCRIPT_VISUAL_CUSTOM_SKELETON) && !node->Skeleton)
		return -6;
	if (!node->MoveCall) return -7;
	if (definition->visualKind == PANGEA_SCRIPT_VISUAL_NATIVE_ACTOR)
	{
		if (node->MoveCall == MoveScriptedCustomObject || !node->HurtCallback ||
			node->HurtCallback == HurtScriptedEnemy) return -7;
	}
	else if (definition->collisionPreset == PANGEA_SCRIPT_COLLISION_ENEMY)
	{
		if (node->MoveCall != MoveScriptedCustomObject ||
			node->HurtCallback != HurtScriptedEnemy || !node->HitByWeaponHandler[0] ||
			(node->CType & (CTYPE_ENEMY | CTYPE_HURTENEMY | CTYPE_HURTME)) !=
				(CTYPE_ENEMY | CTYPE_HURTENEMY | CTYPE_HURTME)) return -8;
	}
	if (fabsf(node->Health - expectedHealth) > 0.001f) return -9;
	PangeaScriptObjectHandle handle = {node->ScriptObjectID, node->ScriptObjectGeneration};
	float opacity = node->ColorFilter.a;
	if (!PangeaScript_SetObjectOpacity(handle, 0.25f) || fabsf(node->ColorFilter.a - 0.25f) > 0.001f)
		return -18;
	if (!PangeaScript_SetObjectOpacity(handle, opacity)) return -19;
	return 0;
}

static int ExerciseCustomProbeDamage(const PangeaScriptCustomObjectDefinition* definition,
	PangeaScriptObjectHandle handle, float expectedHealth)
{
	ObjNode* node = ResolveCustomProbeNode(handle);
	if (!node || node->ScriptDeleteRequested) return -10;
	if (fabsf(node->Health - expectedHealth) > 0.001f) return -11;
	float damage = expectedHealth * 0.25f;
	if (definition->visualKind == PANGEA_SCRIPT_VISUAL_NATIVE_ACTOR)
		(void) node->HurtCallback(node, damage);
	else
	{
		NewObjectDefinitionType weaponDefinition =
		{
			.genre = CUSTOM_GENRE,
			.coord = node->Coord,
			.slot = SLOT_OF_DUMB,
			.scale = 1.0f,
		};
		ObjNode* weapon = MakeNewObject(&weaponDefinition);
		if (!weapon) return -12;
		weapon->Damage = damage;
		OGLPoint3D impact = node->Coord;
		OGLVector3D velocity = {0};
		(void) node->HitByWeaponHandler[0](weapon, node, &impact, &velocity);
		DeleteObject(weapon);
	}
	node = ResolveCustomProbeNode(handle);
	if (!node || node->ScriptDeleteRequested ||
		fabsf(node->Health - (expectedHealth - damage)) > 0.001f) return -14;
	if (definition->visualKind != PANGEA_SCRIPT_VISUAL_NATIVE_ACTOR)
	{
		const int meleeTypes[] = {WEAPON_TYPE_FIST, WEAPON_TYPE_SUPERNOVA};
		for (int i = 0; i < 2; i++)
		{
			float healthBefore = node->Health;
			if (OttoScript_AllowMeleeDamage(node, meleeTypes[i], damage * 0.25f)) return -16;
			node = ResolveCustomProbeNode(handle);
			if (!node || node->ScriptDeleteRequested ||
				fabsf(node->Health - (healthBefore - damage * 0.25f)) > 0.001f) return -17;
		}
	}
	return 0;
}

/* Runs against loaded engine assets and Lua callbacks. */
EMSCRIPTEN_KEEPALIVE int OttoScript_ProbeCustomObjectGameplayJS(
	const char* definitionId, float expectedHealth, float expectedDamage)
{
	if (!definitionId || !isfinite(expectedHealth) || expectedHealth <= 0.0f ||
		!isfinite(expectedDamage) || expectedDamage < 0.0f || !gPlayerInfo.objNode) return -1;
	const PangeaScriptCustomObjectDefinition* definition = PangeaScript_GetCustomObjectDefinition(definitionId);
	if (!definition || (definition->visualKind != PANGEA_SCRIPT_VISUAL_NATIVE_ACTOR &&
		definition->collisionPreset != PANGEA_SCRIPT_COLLISION_ENEMY)) return -2;
	OGLPoint3D savedCoord = gCoord;
	OGLVector3D savedDelta = gDelta;
	ObjNode* savedCurrentNode = gCurrentNode;
	ObjNode* savedNextNode = gNextNode;
	PangeaScriptObjectHandle handle = {0};
	ObjNode* player = gPlayerInfo.objNode;
	PangeaScriptStatus status = PangeaScript_RegisterScriptedObject(definitionId,
		player->Coord.x + 256.0f, player->Coord.y, player->Coord.z, &handle);
	int result = -(30 + (int)status);
	if (status != PANGEA_SCRIPT_OK)
		LogScriptStatus("custom object gameplay probe spawn", status);
	if (status == PANGEA_SCRIPT_OK)
	{
		ObjNode* node = ResolveCustomProbeNode(handle);
		result = node ? CheckCustomProbeObject(definition, node, expectedHealth) : -4;
		if (result == 0)
		{
			gCurrentNode = node;
			gNextNode = node->NextNode;
			KeepOldCollisionBoxes(node);
			node->MoveCall(node);
			if (definition->visualKind == PANGEA_SCRIPT_VISUAL_NATIVE_ACTOR)
				OttoScript_RunNativeVariantFrame(handle);
			node = ResolveCustomProbeNode(handle);
			result = !node || fabsf(node->Damage - expectedDamage) > 0.001f
				? -15 : ExerciseCustomProbeDamage(definition, handle, expectedHealth);
			if (result == 0 && definition->visualKind != PANGEA_SCRIPT_VISUAL_NATIVE_ACTOR &&
				expectedDamage > 0.0f && expectedDamage < 1.0f)
			{
				int contactResult = OttoScript_ProbePlayerEnemyContact(node, expectedDamage);
				if (contactResult != 0) result = contactResult - 20;
			}
		}
	}
	ObjNode* remaining = ResolveCustomProbeNode(handle);
	if (remaining && definition->visualKind == PANGEA_SCRIPT_VISUAL_NATIVE_ACTOR)
		DeleteEnemy(remaining);
	else if (remaining)
	{
		(void) PangeaScript_DeleteObject(handle);
		remaining = ResolveCustomProbeNode(handle);
		if (remaining)
		{
			OttoScript_UnregisterObjectNode(remaining);
			DeleteObject(remaining);
		}
	}
	gCoord = savedCoord;
	gDelta = savedDelta;
	gCurrentNode = savedCurrentNode;
	gNextNode = savedNextNode;
	return result;
}
