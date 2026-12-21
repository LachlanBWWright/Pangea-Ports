#ifdef PANGEA_ENABLE_SCRIPTING

#include "game.h"
#include "pangea_presentation_game.h"
#include "ScriptBindings.h"
#include "ScriptRuntimeState.h"
#include "ScriptBespoke.h"

#include "structs.h"
#include "splineitems.h"

#include <stdio.h>
#include <math.h>
#include <stdint.h>
#include <string.h>

#ifdef __EMSCRIPTEN__
#include <emscripten/emscripten.h>
#else
#define EMSCRIPTEN_KEEPALIVE
#endif

#ifdef __EMSCRIPTEN__
#include <emscripten/emscripten.h>
#endif


extern bool PangeaScript_LoadCustomBG3D(FSSpec* spec, int group);
extern bool PangeaScript_LoadCustomSkeleton(Byte type, FSSpec* skeletonSpec, FSSpec* modelSpec);
static int GetScriptSkeletonFrame(const SkeletonObjDataType* skeleton);

static void LogScriptStatus(const char* action, PangeaScriptStatus status);
static bool ScriptSkeletonLoaded(int type) { return type>=0 && type<MAX_SKELETON_TYPES && IsSkeletonTypeLoaded((short)type); }

static TerrainItemEntryType gScriptTerrainItems[256];
static bool gScriptTerrainItemOccupied[256];
static bool gScriptTerrainItemReclaimable[256];

static TerrainItemEntryType* AcquireScriptTerrainItem(void)
{
	for (int i = 0; i < 256; i++)
	{
		bool referenced = false;
		if (gScriptTerrainItemOccupied[i] && !gScriptTerrainItemReclaimable[i]) continue;
		for (ObjNode* node = gFirstNodePtr; gScriptTerrainItemOccupied[i] && node; node = node->NextNode) referenced |= node->TerrainItemPtr == &gScriptTerrainItems[i];
		if (referenced) continue;
		gScriptTerrainItemOccupied[i] = true; gScriptTerrainItemReclaimable[i] = false; memset(&gScriptTerrainItems[i], 0, sizeof(gScriptTerrainItems[i])); return &gScriptTerrainItems[i];
	}
	return NULL;
}

static PangeaScriptStatus SpawnNativeItem(const char* id, float x, float y, float z, const int params[4], PangeaScriptObjectHandle* outHandle)
{
	(void) y;
	TerrainItemEntryType* item = AcquireScriptTerrainItem();
	if (!item) return PANGEA_SCRIPT_RUNTIME_ERROR;
	item->x = (uint32_t) x; item->y = (uint32_t) z;
	for (int i = 0; i < 4; i++) item->parm[i] = (Byte) params[i];
	if (!BillySpawnTerrainItem(PangeaScript_ResolveNativeItemType(id), item, x, z)) { gScriptTerrainItemOccupied[item - gScriptTerrainItems] = false; return PANGEA_SCRIPT_INCOMPATIBLE_ITEM; }
	for (ObjNode* node = gFirstNodePtr; node; node = node->NextNode) if (node->TerrainItemPtr == item)
	{
		BillyScript_RegisterObject(node, "billy.terrain-item", "terrain-item");
		gScriptTerrainItemReclaimable[item - gScriptTerrainItems] = true;
		if (outHandle) *outHandle = (PangeaScriptObjectHandle){node->ScriptObjectID, node->ScriptObjectGeneration};
		break;
	}
	return PANGEA_SCRIPT_OK;
}

static PangeaScriptFrameContext gScriptFrameContext;
static float gScriptAreaTime;
static bool gScriptAreaActive;
static PangeaScriptInputSnapshot gScriptInput;

static void SampleScriptInput(void)
{
	static const char* names[] = {"fire", "duck", "reload", "continue", "jump", "left", "right", "up", "down", "pause"};
	static const int needs[] = {kNeed_Shoot, kNeed_Duck, kNeed_Reload, kNeed_Continue, kNeed_Jump, kNeed_Left, kNeed_Right, kNeed_UIUp, kNeed_UIDown, kNeed_UIPause};
	gScriptInput.actionCount = (int)(sizeof(needs) / sizeof(needs[0]));
	for (int i = 0; i < gScriptInput.actionCount; i++)
	{
		bool held = GetNeedState(needs[i]);
		bool previous = gScriptInput.actions[i].held;
		gScriptInput.actions[i] = BillyScript_SampleAction(names[i], previous, held, GetNewNeedState(needs[i]));
	}
	gScriptInput.moveX = GetNeedState(kNeed_Right) - GetNeedState(kNeed_Left);
	gScriptInput.moveY = GetNeedState(kNeed_UIUp) - GetNeedState(kNeed_UIDown);
	gScriptInput.lookX = gMouseDeltaX;
	gScriptInput.lookY = gMouseDeltaY;
	gScriptInput.hasAim = false;
	if (gGameViewInfoPtr)
	{
		OGLPoint2D mouse = LogicalPointToWindow(GetLogicalMouseCoord());
		OGLRay ray;
		OGL_GetWorldRayAtScreenPoint(&mouse, &ray);
		gScriptInput.aim = (PangeaScriptVector3){ray.direction.x, ray.direction.y, ray.direction.z};
		gScriptInput.hasAim = true;
	}
}

static bool GetScriptInput(int playerNum, PangeaScriptInputSnapshot* output)
{
	if (playerNum != 0 || !output) return false;
	*output = gScriptInput;
	return true;
}

static bool SampleScriptTerrain(float x, float z, PangeaScriptTerrainSample* output)
{
	if (!output || !isfinite(x) || !isfinite(z) || x < 0 || z < 0 || x >= gTerrainUnitWidth || z >= gTerrainUnitDepth)
		return false;
	OGLVector3D previous = gRecentTerrainNormal;
	float height = GetTerrainY(x, z);
	OGLVector3D normal = gRecentTerrainNormal;
	gRecentTerrainNormal = previous;
	if (height == ILLEGAL_TERRAIN_Y || !isfinite(height)) return false;
	*output = (PangeaScriptTerrainSample){.height = height, .normal = {normal.x, normal.y, normal.z}, .surfaceType = -1};
	return true;
}

static bool OverlapScriptBox(const PangeaScriptBounds* bounds, unsigned int mask, PangeaScriptObjectHandle* results, int capacity, int* count)
{
	if (!BillyScript_ValidBounds(bounds) || !results || !count || capacity < 0) return false;
	*count = 0;
	for (ObjNode* node = gFirstNodePtr; node; node = node->NextNode)
	{
		if (node->CType == INVALID_NODE_FLAG || !(node->CType & mask) || node->ScriptInactive
			|| node->ScriptDeleteRequested || (node->StatusBits & STATUS_BIT_NOCOLLISION)
			|| node->NumCollisionBoxes > MAX_COLLISION_BOXES) continue;
		bool overlaps = false;
		for (int i = 0; i < node->NumCollisionBoxes; i++)
		{
			const CollisionBoxType* box = &node->CollisionBoxes[i];
			PangeaScriptBounds candidate = {{box->left, box->bottom, box->back}, {box->right, box->top, box->front}};
			if (!BillyScript_ValidBounds(&candidate)) continue;
			overlaps |= box->right >= bounds->min.x && box->left <= bounds->max.x
				&& box->top >= bounds->min.y && box->bottom <= bounds->max.y
				&& box->front >= bounds->min.z && box->back <= bounds->max.z;
		}
		if (!overlaps) continue;
		if (!node->ScriptObjectID) BillyScript_RegisterObject(node, "billy.overlap", "collision");
		if (!node->ScriptObjectID) continue;
		if (*count < capacity) results[(*count)++] = (PangeaScriptObjectHandle){node->ScriptObjectID, node->ScriptObjectGeneration};
	}
	return true;
}

static const PangeaScriptCollisionCategory kBillyCollisionCategories[] =
{
	{"player", CTYPE_PLAYER}, {"enemy", CTYPE_ENEMY}, {"solid", CTYPE_MISC | CTYPE_BUILDING},
	{"trigger", CTYPE_TRIGGER}, {"pickup", CTYPE_PICKUP | CTYPE_POWERUP},
	{"projectile", CTYPE_BULLET}, {"water", CTYPE_WATER}, {"platform", CTYPE_MPLATFORM},
};

#include "ScriptGameplayState.inc"

#include "ScriptWorldGeometry.inc"

static const PangeaScriptGameplayOps kBillyGameplayOps =
{
	.getInput = GetScriptInput,
	.sampleTerrain = SampleScriptTerrain,
	.overlapBox = OverlapScriptBox,
	.visitGeometry = ScriptVisitWorldGeometry,
	.geometrySurfaces = (1u << PANGEA_SCRIPT_SURFACE_TERRAIN) | (1u << PANGEA_SCRIPT_SURFACE_FENCE),
	.collisionCategories = kBillyCollisionCategories,
	.collisionCategoryCount = sizeof(kBillyCollisionCategories) / sizeof(kBillyCollisionCategories[0]),
	.getState = GetBillyState,
	.setState = SetBillyState,
	.stateFields = kBillyStateFields,
	.stateFieldCount = sizeof(kBillyStateFields) / sizeof(kBillyStateFields[0]),
	.complete = CompleteBillyArea,
	.operationMask = (1u << PANGEA_SCRIPT_OP_FIRE) | (1u << PANGEA_SCRIPT_OP_RELOAD)
		| (1u << PANGEA_SCRIPT_OP_TRANSFORM) | (1u << PANGEA_SCRIPT_OP_RESPAWN),
	.runOperation = BillyScript_RunOperation,
	.getRelations = BillyScript_GetRelations,
};

#ifdef __EMSCRIPTEN__
EMSCRIPTEN_KEEPALIVE int BillyScript_ProbeAreaCompletionJS(void)
{
	StartLevelCompletion(0.05f);
	return gLevelCompleted ? 1 : 0;
}

EMSCRIPTEN_KEEPALIVE int BillyScript_ProbeStampedeDeathJS(void)
{
	if (!gScriptAreaActive || GetBillyAreaMode() != BILLY_AREA_MODE_STAMPEDE
		|| !gPlayerInfo.objNode || gPlayerIsDead || gLevelCompleted)
		return -1;
	KillPlayer(PLAYER_DEATH_TYPE_TRAMPLED);
	return gPlayerIsDead && gPlayerInfo.objNode->Health == 0 ? 1 : 0;
}
#endif

static bool CompleteScriptReplacement(PangeaScriptObjectHandle handle, const char* action)
{
	PangeaScriptStatus status = PangeaScript_CallObjectEvent(handle, &gScriptFrameContext, "spawn");
	if (status == PANGEA_SCRIPT_OK && !PangeaScript_ObjectExists(handle))
		status = PANGEA_SCRIPT_RUNTIME_ERROR;
	if (status != PANGEA_SCRIPT_OK)
	{
		LogScriptStatus(action, status);
		if (PangeaScript_ObjectExists(handle))
			(void)PangeaScript_DeleteObject(handle);
		return false;
	}
	status = PangeaScript_ApplyObjectLifecycle(
		handle, &gScriptFrameContext, PANGEA_SCRIPT_OBJECT_STREAM_IN);
	if (status == PANGEA_SCRIPT_OK && !PangeaScript_ObjectExists(handle))
		status = PANGEA_SCRIPT_RUNTIME_ERROR;
	if (status == PANGEA_SCRIPT_OK && PangeaScript_ObjectExists(handle))
		return true;
	LogScriptStatus(action, status);
	if (PangeaScript_ObjectExists(handle))
		(void)PangeaScript_DeleteObject(handle);
	return false;
}

static void MoveScriptedSplineObject(ObjNode* object)
{
	bool wasAttached;
	bool isAttached;
	PangeaScriptObjectHandle handle;

	if (!object || object->ScriptObjectID == 0)
		return;
	wasAttached = (object->StatusBits & STATUS_BIT_DETACHED) == 0;
	(void) UpdateSplineItemVisibilityOnActiveTerrain(object);
	if (object->ScriptObjectID == 0)
		return;
	isAttached = (object->StatusBits & STATUS_BIT_DETACHED) == 0;
	if (wasAttached == isAttached)
		return;
	handle = (PangeaScriptObjectHandle){(int)object->ScriptObjectID, object->ScriptObjectGeneration};
	(void) PangeaScript_ApplyObjectLifecycle(
		handle,
		&gScriptFrameContext,
		isAttached ? PANGEA_SCRIPT_OBJECT_ACTIVATE : PANGEA_SCRIPT_OBJECT_DEACTIVATE);
}

typedef struct ScriptModelCacheEntry { char path[260]; } ScriptModelCacheEntry;
static ScriptModelCacheEntry gScriptModelCache[MODEL_GROUP_SCRIPT_CUSTOM_COUNT];
typedef struct ScriptSkeletonCacheEntry { char modelPath[260]; char skeletonPath[260]; } ScriptSkeletonCacheEntry;
static ScriptSkeletonCacheEntry gScriptSkeletonCache[SKELETON_TYPE_SCRIPT_CUSTOM_COUNT];

static void BillyScript_ReleaseCustomAssets(void)
{
	for (int i = 0; i < SKELETON_TYPE_SCRIPT_CUSTOM_COUNT; i++)
	{
		Byte type = (Byte)(SKELETON_TYPE_SCRIPT_CUSTOM_BASE + i);
		if (IsSkeletonTypeLoaded(type))
			FreeSkeletonFile(type);
		gScriptSkeletonCache[i].modelPath[0] = '\0';
		gScriptSkeletonCache[i].skeletonPath[0] = '\0';
	}
	for (int i = 0; i < MODEL_GROUP_SCRIPT_CUSTOM_COUNT; i++)
	{
		short group = (short)(MODEL_GROUP_SCRIPT_CUSTOM_BASE + i);
		if (gBG3DContainerList[group])
			DisposeBG3DContainer(group);
		gNumObjectsInBG3DGroupList[group] = 0;
		gScriptModelCache[i].path[0] = '\0';
	}
}

static bool MakeDataAssetPath(const char* source, char* destination, size_t capacity)
{
	const char prefix[] = "Data/";
	size_t length;
	if (!source || strncmp(source, prefix, sizeof(prefix) - 1) != 0) return false;
	length = strlen(source + sizeof(prefix) - 1);
	if (length + 2 > capacity) return false;
	destination[0] = ':';
	for (size_t i = 0; i <= length; i++)
	{
		char c = source[sizeof(prefix) - 1 + i];
		destination[i + 1] = c == '/' ? ':' : c;
	}
	return true;
}

static Boolean IsSafeCustomAsset(const FSSpec* spec, bool resourceFork)
{
	short refNum;
	long size;
	if (!spec) return false;
	OSErr status = resourceFork ? FSpOpenRF(spec, fsRdPerm, &refNum) : FSpOpenDF(spec, fsRdPerm, &refNum);
	if (status != noErr) return false;
	Boolean valid = GetEOF(refNum, &size) == noErr && size > 0 && size <= 16 * 1024 * 1024;
	FSClose(refNum);
	return valid;
}

static int GetCustomModelGroup(const char* modelPath)
{
	char dataPath[260];
	FSSpec spec;
	if (!modelPath || modelPath[0] == '\0')
		return -1;
	for (int i = 0; i < MODEL_GROUP_SCRIPT_CUSTOM_COUNT; i++)
	{
		int group = MODEL_GROUP_SCRIPT_CUSTOM_BASE + i;
		if (gNumObjectsInBG3DGroupList[group] == 0) gScriptModelCache[i].path[0] = '\0';
		if (strcmp(gScriptModelCache[i].path, modelPath) == 0) return group;
	}
	if (!MakeDataAssetPath(modelPath, dataPath, sizeof(dataPath)) || FSMakeFSSpec(gDataSpec.vRefNum, gDataSpec.parID, dataPath, &spec) != noErr) return -1;
	if (!IsSafeCustomAsset(&spec, false)) return -1;
	for (int i = 0; i < MODEL_GROUP_SCRIPT_CUSTOM_COUNT; i++)
	{
		int group = MODEL_GROUP_SCRIPT_CUSTOM_BASE + i;
		if (gNumObjectsInBG3DGroupList[group] != 0) continue;
		if (!PangeaScript_LoadCustomBG3D(&spec, group))
		{
			if (gBG3DContainerList[group])
				DisposeBG3DContainer(group);
			gNumObjectsInBG3DGroupList[group] = 0;
			return -1;
		}
		snprintf(gScriptModelCache[i].path, sizeof(gScriptModelCache[i].path), "%s", modelPath);
		return group;
	}
	return -1;
}

static int GetCustomSkeletonType(const PangeaScriptCustomObjectDefinition* definition)
{
	char modelPath[260], skeletonPath[260];
	FSSpec modelSpec, skeletonSpec;
	if (!definition || definition->modelPath[0] == '\0' || definition->skeletonPath[0] == '\0')
		return -1;
	for (int i = 0; i < SKELETON_TYPE_SCRIPT_CUSTOM_COUNT; i++)
	{
		int type = SKELETON_TYPE_SCRIPT_CUSTOM_BASE + i;
		if (!IsSkeletonTypeLoaded(type)) { gScriptSkeletonCache[i].modelPath[0] = '\0'; gScriptSkeletonCache[i].skeletonPath[0] = '\0'; }
		if (strcmp(gScriptSkeletonCache[i].modelPath, definition->modelPath) == 0 && strcmp(gScriptSkeletonCache[i].skeletonPath, definition->skeletonPath) == 0) return type;
	}
	if (!MakeDataAssetPath(definition->modelPath, modelPath, sizeof(modelPath)) || !MakeDataAssetPath(definition->skeletonPath, skeletonPath, sizeof(skeletonPath))) return -1;
	if (FSMakeFSSpec(gDataSpec.vRefNum, gDataSpec.parID, modelPath, &modelSpec) != noErr || FSMakeFSSpec(gDataSpec.vRefNum, gDataSpec.parID, skeletonPath, &skeletonSpec) != noErr) return -1;
	if (!IsSafeCustomAsset(&modelSpec, false) || !IsSafeCustomAsset(&skeletonSpec, true)) return -1;
	for (int i = 0; i < SKELETON_TYPE_SCRIPT_CUSTOM_COUNT; i++)
	{
		int type = SKELETON_TYPE_SCRIPT_CUSTOM_BASE + i;
		if (IsSkeletonTypeLoaded(type)) continue;
		if (!PangeaScript_LoadCustomSkeleton(type, &skeletonSpec, &modelSpec)) return -1;
		snprintf(gScriptSkeletonCache[i].modelPath, sizeof(gScriptSkeletonCache[i].modelPath), "%s", definition->modelPath);
		snprintf(gScriptSkeletonCache[i].skeletonPath, sizeof(gScriptSkeletonCache[i].skeletonPath), "%s", definition->skeletonPath);
		return type;
	}
	return -1;
}

static bool BillyScript_GetObjectPosition(void* nativeObject, PangeaScriptVector3* outPosition)
{
	ObjNode* obj = (ObjNode*) nativeObject;
	if (!obj || !outPosition || obj->CType == INVALID_NODE_FLAG)
		return false;

	outPosition->x = obj->Coord.x;
	outPosition->y = obj->Coord.y;
	outPosition->z = obj->Coord.z;
	return true;
}

static bool BillyScript_SetObjectPosition(void* nativeObject, const PangeaScriptVector3* position)
{
	ObjNode* obj = (ObjNode*) nativeObject;
	if (!obj || !position || obj->CType == INVALID_NODE_FLAG || obj->NumCollisionBoxes > MAX_COLLISION_BOXES
		|| !isfinite(position->x) || !isfinite(position->y) || !isfinite(position->z))
		return false;
	PangeaScriptVector3 delta = {position->x - obj->Coord.x, position->y - obj->Coord.y, position->z - obj->Coord.z};
	PangeaScriptBounds moved[MAX_COLLISION_BOXES];
	for (int i = 0; i < obj->NumCollisionBoxes; i++)
	{
		const CollisionBoxType* box = &obj->CollisionBoxes[i];
		moved[i] = (PangeaScriptBounds){{box->left, box->bottom, box->back}, {box->right, box->top, box->front}};
		if (!BillyScript_TranslateBounds(&moved[i], &delta)) return false;
	}
	for (int i = 0; i < obj->NumCollisionBoxes; i++)
	{
		CollisionBoxType* box = &obj->CollisionBoxes[i];
		box->left = moved[i].min.x; box->bottom = moved[i].min.y; box->back = moved[i].min.z;
		box->right = moved[i].max.x; box->top = moved[i].max.y; box->front = moved[i].max.z;
	}

	obj->Coord.x = position->x;
	obj->Coord.y = position->y;
	obj->Coord.z = position->z;
	UpdateObjectTransforms(obj);
	if (obj == gPlayerInfo.objNode) gPlayerInfo.coord = obj->Coord;
	return true;
}

static bool BillyScript_GetObjectVelocity(void* nativeObject, PangeaScriptVector3* outVelocity)
{
	ObjNode* obj = (ObjNode*) nativeObject;
	if (!obj || !outVelocity || obj->CType == INVALID_NODE_FLAG)
		return false;
	*outVelocity = (PangeaScriptVector3){obj->Delta.x, obj->Delta.y, obj->Delta.z};
	return true;
}

static bool BillyScript_SetObjectVelocity(void* nativeObject, const PangeaScriptVector3* velocity)
{
	ObjNode* obj = (ObjNode*) nativeObject;
	if (!obj || !velocity || obj->CType == INVALID_NODE_FLAG)
		return false;

	obj->Delta.x = velocity->x;
	obj->Delta.y = velocity->y;
	obj->Delta.z = velocity->z;
	return true;
}

static bool BillyScript_GetObjectRotation(void* nativeObject, PangeaScriptVector3* outRotation)
{
	ObjNode* obj = (ObjNode*) nativeObject;
	if (!obj || !outRotation || obj->CType == INVALID_NODE_FLAG)
		return false;
	*outRotation = (PangeaScriptVector3){obj->Rot.x, obj->Rot.y, obj->Rot.z};
	return true;
}

static bool BillyScript_SetObjectRotation(void* nativeObject, const PangeaScriptVector3* rotation)
{
	ObjNode* obj = (ObjNode*)nativeObject;
	if (!obj || !rotation || obj->CType == INVALID_NODE_FLAG) return false;
	obj->Rot = (OGLVector3D){rotation->x, rotation->y, rotation->z};
	UpdateObjectTransforms(obj);
	return true;
}

static bool BillyScript_GetObjectScale(void* nativeObject, float* outScale)
{
	ObjNode* obj = (ObjNode*) nativeObject;
	if (!obj || !outScale || obj->CType == INVALID_NODE_FLAG)
		return false;
	*outScale = obj->Scale.x;
	return true;
}

static bool BillyScript_SetObjectScale(void* nativeObject, float scale)
{
	ObjNode* obj = (ObjNode*)nativeObject;
	if (!obj || obj->CType == INVALID_NODE_FLAG || scale <= 0) return false;
	obj->Scale = (OGLVector3D){scale, scale, scale};
	UpdateObjectTransforms(obj);
	return true;
}

static bool BillyScript_SetObjectCollisionEnabled(void* nativeObject, bool enabled)
{
	ObjNode* obj = (ObjNode*)nativeObject;
	if (!obj || obj->CType == INVALID_NODE_FLAG) return false;
	if (enabled) obj->StatusBits &= ~STATUS_BIT_NOCOLLISION;
	else obj->StatusBits |= STATUS_BIT_NOCOLLISION;
	return true;
}

static bool BillyScript_GetObjectCollisionEnabled(void* nativeObject, bool* outEnabled)
{
	ObjNode* obj = (ObjNode*)nativeObject;
	if (!obj || !outEnabled || obj->CType == INVALID_NODE_FLAG) return false;
	*outEnabled = (obj->StatusBits & STATUS_BIT_NOCOLLISION) == 0;
	return true;
}

static int ResolveNamedAnimation(const ObjNode* obj, const char* animation)
{
	const PangeaScriptCustomObjectDefinition* definition;
	if (!obj || !animation || !obj->ScriptDefinitionID[0]) return -1;
	definition = PangeaScript_GetCustomObjectDefinition(obj->ScriptDefinitionID);
	if (!definition) return -1;
	for (int i = 0; i < definition->animationCount; i++)
		if (strcmp(definition->animationNames[i], animation) == 0) return definition->animationIndices[i];
	return -1;
}

static bool BillyScript_GetObjectAnimation(void* nativeObject, int* outAnimation)
{
	ObjNode* obj = (ObjNode*) nativeObject;
	if (!obj || !outAnimation || !obj->Skeleton || obj->CType == INVALID_NODE_FLAG)
		return false;
	*outAnimation = obj->Skeleton->AnimNum;
	return true;
}

static bool BillyScript_GetObjectAnimationSpeed(void* nativeObject, float* outSpeed)
{
	ObjNode* obj = (ObjNode*) nativeObject;
	if (!obj || !outSpeed || !obj->Skeleton || obj->CType == INVALID_NODE_FLAG) return false;
	*outSpeed = obj->Skeleton->AnimSpeed;
	return true;
}

static bool BillyScript_GetObjectAnimationFrame(void* nativeObject, int* outFrame)
{
	ObjNode* obj = (ObjNode*) nativeObject;
	if (!obj || !outFrame || !obj->Skeleton || obj->CType == INVALID_NODE_FLAG) return false;
	*outFrame = GetScriptSkeletonFrame(obj->Skeleton);
	return true;
}

static bool BillyScript_SetObjectAnimation(void* nativeObject, int animation, float speed, float blendSeconds)
{
	ObjNode* obj = (ObjNode*)nativeObject;
	if (!obj || !obj->Skeleton || !obj->Skeleton->skeletonDefinition || obj->CType == INVALID_NODE_FLAG
		|| animation < 0 || animation >= obj->Skeleton->skeletonDefinition->NumAnims
		|| !isfinite(speed) || speed < 0.0f || !isfinite(blendSeconds) || blendSeconds < 0.0f) return false;
	if (blendSeconds > 0) MorphToSkeletonAnim(obj->Skeleton, animation, 1.0f / blendSeconds);
	else SetSkeletonAnim(obj->Skeleton, animation);
	obj->Skeleton->AnimSpeed = speed;
	obj->ScriptAnimationCompletionSent = false;
	return true;
}

static bool BillyScript_SetObjectAnimationNamed(void* nativeObject, const char* animation, float speed, float blendSeconds)
{
	int index = ResolveNamedAnimation((ObjNode*)nativeObject, animation);
	return index >= 0 && BillyScript_SetObjectAnimation(nativeObject, index, speed, blendSeconds);
}

static bool BillyScript_DeleteObject(void* nativeObject)
{
	ObjNode* obj = (ObjNode*) nativeObject;
	if (!obj || obj->CType == INVALID_NODE_FLAG)
		return false;

	if (obj->ScriptDefinitionID[0])
	{
		if ((obj->TerrainItemPtr || obj->SplineItemPtr) && !obj->ScriptStreamOutSent)
		{
			PangeaScriptObjectHandle handle = {obj->ScriptObjectID, obj->ScriptObjectGeneration};
			if (PangeaScript_ObjectExists(handle))
				(void) PangeaScript_ApplyObjectLifecycle(handle, &gScriptFrameContext, PANGEA_SCRIPT_OBJECT_STREAM_OUT);
			obj->ScriptStreamOutSent = true;
		}
		obj->ScriptDeleteRequested = true;
	}
	else { BillyScript_UnregisterObject(obj); DeleteObject(obj); }
	return true;
}

static bool BillyScript_GetObjectActive(void* nativeObject, bool* outActive)
{
	ObjNode* obj = (ObjNode*) nativeObject;
	if (!obj || !outActive || obj->CType == INVALID_NODE_FLAG)
		return false;
	*outActive = !obj->ScriptInactive;
	return true;
}

static bool BillyScript_GetObjectHealth(void* nativeObject, float* outHealth)
{
	ObjNode* obj = (ObjNode*) nativeObject;
	if (!obj || !outHealth || obj->CType == INVALID_NODE_FLAG)
		return false;
	*outHealth = obj->Health;
	return true;
}

static bool BillyScript_GetObjectDamage(void* nativeObject, float* outDamage)
{
	ObjNode* obj = (ObjNode*) nativeObject;
	if (!obj || !outDamage || obj->CType == INVALID_NODE_FLAG)
		return false;
	*outDamage = obj->Damage;
	return true;
}

static bool BillyScript_SetObjectHealth(void* nativeObject, float health)
{
	ObjNode* obj = (ObjNode*)nativeObject;
	if (!obj || obj->CType == INVALID_NODE_FLAG || !isfinite(health) || health < 0.0f)
		return false;
	if (obj == gPlayerInfo.objNode && health > 1.0f) return false;
	uint32_t collisionType = obj->ScriptInactive ? obj->ScriptActiveCType : obj->CType;
	if (obj != gPlayerInfo.objNode && !(collisionType & CTYPE_ENEMY) && !obj->ScriptDefinitionID[0])
		return false;
	obj->Health = health;
	return true;
}

static bool BillyScript_SetObjectDamage(void* nativeObject, float damage)
{
	ObjNode* obj = (ObjNode*)nativeObject;
	if (!obj || obj->CType == INVALID_NODE_FLAG || !isfinite(damage) || damage < 0.0f)
		return false;
	uint32_t collisionType = obj->ScriptInactive ? obj->ScriptActiveCType : obj->CType;
	if (!(collisionType & (CTYPE_ENEMY | CTYPE_HURTENEMY | CTYPE_HURTME)) && !obj->ScriptDefinitionID[0])
		return false;
	obj->Damage = damage;
	return true;
}

static bool BillyScript_SetObjectActive(void* nativeObject, bool active)
{
	ObjNode* obj = (ObjNode*) nativeObject;
	if (!obj || obj->CType == INVALID_NODE_FLAG)
		return false;
	if (obj->ScriptInactive == !active) return true;
	if (!active)
	{
		obj->ScriptActiveCType = obj->CType;
		obj->ScriptActiveCBits = obj->CBits;
		obj->ScriptActiveWasHidden = (obj->StatusBits & STATUS_BIT_HIDDEN) != 0;
		obj->ScriptActiveStateInitialized = true;
	}
	obj->ScriptInactive = !active;
	if (active)
	{
		obj->CType = obj->ScriptActiveCType;
		obj->CBits = obj->ScriptActiveCBits;
		if (!obj->ScriptActiveWasHidden) ShowObject(obj);
	}
	else
	{
		obj->CType = 0;
		obj->CBits = 0;
		HideObject(obj);
	}
	return true;
}

static bool BillyScript_GetObjectBounds(void* nativeObject, PangeaScriptBounds* output)
{
	ObjNode* obj = nativeObject;
	if (!obj || !output || obj->CType == INVALID_NODE_FLAG || obj->ScriptDeleteRequested
		|| obj->NumCollisionBoxes == 0 || obj->NumCollisionBoxes > MAX_COLLISION_BOXES) return false;
	PangeaScriptBounds bounds;
	for (int i = 0; i < obj->NumCollisionBoxes; i++)
	{
		const CollisionBoxType* box = &obj->CollisionBoxes[i];
		PangeaScriptBounds candidate = {{box->left, box->bottom, box->back}, {box->right, box->top, box->front}};
		if (!BillyScript_ValidBounds(&candidate)) return false;
		if (i == 0) { bounds = candidate; continue; }
		bounds.min.x = fminf(bounds.min.x, candidate.min.x); bounds.max.x = fmaxf(bounds.max.x, candidate.max.x);
		bounds.min.y = fminf(bounds.min.y, candidate.min.y); bounds.max.y = fmaxf(bounds.max.y, candidate.max.y);
		bounds.min.z = fminf(bounds.min.z, candidate.min.z); bounds.max.z = fmaxf(bounds.max.z, candidate.max.z);
	}
	*output = bounds;
	return true;
}

static bool BillyScript_GetJointPosition(void* nativeObject, int joint, PangeaScriptVector3* output)
{
	ObjNode* obj = nativeObject;
	if (!obj || !output || obj->CType == INVALID_NODE_FLAG || !obj->Skeleton || !obj->Skeleton->skeletonDefinition
		|| joint < 0 || joint >= obj->Skeleton->skeletonDefinition->NumBones) return false;
	OGLPoint3D coord;
	FindCoordOfJoint(obj, joint, &coord);
	*output = (PangeaScriptVector3){coord.x, coord.y, coord.z};
	return true;
}

#define PANGEA_OBJECT_ALPHA ColorFilter.a
#include "pangea_object_opacity.inc"

static bool BillyScript_GetObjectDead(void* nativeObject, bool* dead)
{
	ObjNode* node = nativeObject;
	if (!node || !dead || node->CType == INVALID_NODE_FLAG) return false;
	*dead = node->ScriptDefinitionID[0] ? node->Health <= 0 : node->EnemyIsDead;
	return true;
}

static const PangeaScriptObjectOps kBillyPlayerObjectOps =
{
	.getPosition = BillyScript_GetObjectPosition,
	.getBounds = BillyScript_GetObjectBounds,
	.getJointPosition = BillyScript_GetJointPosition,
	.getVelocity = BillyScript_GetObjectVelocity,
	.getRotation = BillyScript_GetObjectRotation,
	.getScale = BillyScript_GetObjectScale,
	.getAnimation = BillyScript_GetObjectAnimation,
	.getAnimationSpeed = BillyScript_GetObjectAnimationSpeed,
	.getAnimationFrame = BillyScript_GetObjectAnimationFrame,
	.getActive = BillyScript_GetObjectActive,
	.getHealth = BillyScript_GetObjectHealth,
	.getDamage = BillyScript_GetObjectDamage,
	.setHealth = BillyScript_SetObjectHealth,
	.setOpacity = ScriptServiceSetOpacity,
	.getOpacity = ScriptServiceGetOpacity,
	.getDead = BillyScript_GetObjectDead,
	.getAnimationCount = ScriptServiceGetAnimationCount,
	.setDamage = BillyScript_SetObjectDamage,
	.setPosition = BillyScript_SetObjectPosition,
	.setVelocity = BillyScript_SetObjectVelocity,
	.setRotation = BillyScript_SetObjectRotation,
	.setScale = BillyScript_SetObjectScale,
	.setAnimation = BillyScript_SetObjectAnimation,
	.setAnimationNamed = BillyScript_SetObjectAnimationNamed,
	.setCollisionEnabled = BillyScript_SetObjectCollisionEnabled,
	.getCollisionEnabled = BillyScript_GetObjectCollisionEnabled,
	.setActive = BillyScript_SetObjectActive,
	.deleteObject = BillyScript_DeleteObject,
};

void BillyScript_CacheFrameContext(const PangeaScriptFrameContext* ctx)
{
	if (ctx)
		gScriptFrameContext = *ctx;
}

void BillyScript_ResetObjectRegistry(void)
{
	(void) PangeaScript_ApplyObjectLifecycleToAll(&gScriptFrameContext, PANGEA_SCRIPT_OBJECT_DESTROY);
	BillyScript_ReleaseCustomAssets();
	gScriptFrameContext = (PangeaScriptFrameContext){0};
	memset(gScriptTerrainItemOccupied, 0, sizeof(gScriptTerrainItemOccupied));
	memset(gScriptTerrainItemReclaimable, 0, sizeof(gScriptTerrainItemReclaimable));
	PangeaScript_ResetObjects();
}

void BillyScript_RegisterObject(ObjNode* obj, const char* nativeId, const char* category)
{
	PangeaScriptObjectRegistration registration;
	PangeaScriptObjectHandle handle = {0};
	PangeaScriptStatus status;
	const char* tags[2];
	int tagCount = 0;

	if (!obj)
		return;

	if (obj->ScriptObjectID > 0)
		return;

	if (category)
	{
		tags[tagCount++] = category;
	}

	registration = (PangeaScriptObjectRegistration)
	{
		.nativeObject = obj,
		.ops = &kBillyPlayerObjectOps,
		.objectType = nativeId,
		.tags = tags,
		.tagCount = tagCount,
	};

	status = PangeaScript_RegisterObject(&registration, &handle);
	obj->ScriptVisualOffset = (OGLVector3D){0};
	if (status == PANGEA_SCRIPT_OK)
	{
		obj->ScriptObjectID = handle.id;
		obj->ScriptObjectGeneration = handle.generation;
	}
	else
	{
		obj->ScriptObjectID = 0;
		obj->ScriptObjectGeneration = 0;
	}
	LogScriptStatus("object registration", status);
}

void BillyScript_UnregisterObject(ObjNode* obj)
{
	PangeaScriptObjectHandle handle;

	if (!obj || obj->ScriptObjectID == 0)
		return;

	handle = (PangeaScriptObjectHandle)
	{
		.id = (int) obj->ScriptObjectID,
		.generation = obj->ScriptObjectGeneration,
	};
	if (PangeaScript_ObjectExists(handle))
		(void) PangeaScript_UnregisterObject(handle);
	obj->ScriptObjectID = 0;
	obj->ScriptObjectGeneration = 0;
	obj->ScriptVisualOffset = (OGLVector3D){0};
}

void BillyScript_RegisterPlayerObject(ObjNode* playerObj)
{
	BillyScript_RegisterObject(playerObj, "billy.player", "player");
	if (playerObj && playerObj->ScriptObjectID > 0)
	{
		PangeaScriptPlayerEventContext context = {
			.levelNum = gScriptFrameContext.levelNum,
			.playerNum = 0,
			.player = {playerObj->ScriptObjectID, playerObj->ScriptObjectGeneration},
			.position = {playerObj->Coord.x, playerObj->Coord.y, playerObj->Coord.z},
		};
		LogScriptStatus("onPlayerSpawn", PangeaScript_CallPlayerEvent(&context, "onPlayerSpawn"));
	}
}

void BillyScript_UnregisterPlayerObject(ObjNode* playerObj)
{
	BillyScript_UnregisterObject(playerObj);
}

Boolean BillyScript_OnDamage(ObjNode* source, float damage, int cause, float* outDamage)
{
	PangeaScriptDamageContext context;
	PangeaScriptDamageResult result = {0};
	PangeaScriptStatus status;
	ObjNode* player = gPlayerInfo.objNode;
	PangeaScriptObjectHandle target;

	if (!outDamage)
		return true;
	*outDamage = damage;
	if (!player || player->ScriptObjectID <= 0 || player->ScriptObjectGeneration <= 0)
		return true;
	target = (PangeaScriptObjectHandle){player->ScriptObjectID, (uint32_t) player->ScriptObjectGeneration};
	if (!PangeaScript_ObjectExists(target))
		return true;

	context = (PangeaScriptDamageContext)
	{
		.levelNum = gScriptFrameContext.levelNum,
		.playerNum = 0,
		.cause = cause,
		.damage = damage,
		.source = {0},
		.target = target,
		.position = {player->Coord.x, player->Coord.y, player->Coord.z},
	};
	if (source && source->ScriptObjectID > 0 && source->ScriptObjectGeneration > 0)
	{
		PangeaScriptObjectHandle handle = (PangeaScriptObjectHandle){source->ScriptObjectID, (uint32_t) source->ScriptObjectGeneration};
		if (PangeaScript_ObjectExists(handle))
			context.source = handle;
	}

	status = PangeaScript_CallDamageHook(&context, &result);
	LogScriptStatus("onDamage", status);
	if (status != PANGEA_SCRIPT_OK)
		return true;
	if (result.hasDamage)
		*outDamage = result.damage;
	return result.hasApplyDamage ? result.applyDamage : true;
}

Boolean BillyScript_OnWeaponHit(ObjNode* weapon, ObjNode* target, float damage, float* outDamage, Boolean* outDestroyTarget)
{
	PangeaScriptWeaponHitContext context;
	PangeaScriptWeaponHitResult result = {0};
	PangeaScriptStatus status;
	int64_t score;
	if (!outDamage || !outDestroyTarget)
		return true;
	*outDamage = damage;
	*outDestroyTarget = false;
	context = (PangeaScriptWeaponHitContext)
	{
		.levelNum = gScriptFrameContext.levelNum,
		.playerNum = 0,
		.weaponType = weapon ? weapon->Type : -1,
		.targetType = target ? target->Type : -1,
		.targetFlags = target ? target->StatusBits : 0,
		.damage = damage,
		.weaponId = weapon ? "billy.projectile" : "billy.particle",
		.attackKind = weapon ? "projectile" : "particle",
		.weapon = {0},
		.target = {0},
		.position = target ? (PangeaScriptVector3){target->Coord.x, target->Coord.y, target->Coord.z} : (PangeaScriptVector3){0},
	};
	if (weapon && weapon->ScriptObjectID > 0 && weapon->ScriptObjectGeneration > 0)
	{
		PangeaScriptObjectHandle handle = (PangeaScriptObjectHandle){weapon->ScriptObjectID, (uint32_t) weapon->ScriptObjectGeneration};
		if (PangeaScript_ObjectExists(handle))
			context.weapon = handle;
	}
	if (target && target->ScriptObjectID > 0 && target->ScriptObjectGeneration > 0)
	{
		PangeaScriptObjectHandle handle = (PangeaScriptObjectHandle){target->ScriptObjectID, (uint32_t) target->ScriptObjectGeneration};
		if (PangeaScript_ObjectExists(handle))
			context.target = handle;
	}
	status = PangeaScript_CallWeaponHitHook(&context, &result);
	LogScriptStatus("onWeaponHit", status);
	if (status != PANGEA_SCRIPT_OK)
		return true;
	score = (int64_t) gScore + (int64_t) result.scoreDelta;
	if (score < 0)
		gScore = 0;
	else if (score > UINT32_MAX)
		gScore = UINT32_MAX;
	else
		gScore = (uint32_t) score;
	*outDamage = result.damage;
	*outDestroyTarget = result.outcome == PANGEA_SCRIPT_HIT_DESTROY_TARGET;
	return result.outcome == PANGEA_SCRIPT_HIT_NATIVE_DAMAGE;
}

Boolean BillyScript_DispatchBulletHit(ObjNode* weapon, ObjNode* target, const OGLPoint3D* impact)
{
	if (!target || target->CType == INVALID_NODE_FLAG) return true;
	float damage = weapon && weapon->Damage > 0.0f ? weapon->Damage : 1.0f;
	Boolean destroyTarget = false;
	Boolean applyDamage = BillyScript_OnWeaponHit(weapon, target, damage, &damage, &destroyTarget);
	if (target->CType == INVALID_NODE_FLAG) return true;
	if (destroyTarget)
	{
		if ((target->CType & CTYPE_ENEMY) && !target->ScriptDefinitionID[0]) DeleteEnemy(target);
		else DeleteObject(target);
		return true;
	}
	if (!applyDamage || damage <= 0.0f) return true;
	PangeaScriptObjectHandle handle = {target->ScriptObjectID, target->ScriptObjectGeneration};
	if (target->ScriptDefinitionID[0] || PangeaScript_ObjectIsScriptControlled(handle))
	{
		target->Health = fmaxf(0.0f, target->Health - damage);
		return true;
	}
	if (!target->HitByBulletCallback) return false;
	float originalDamage = weapon ? weapon->Damage : 0.0f;
	if (weapon) weapon->Damage = damage;
	target->HitByBulletCallback(weapon, target, impact);
	if (weapon && weapon->CType != INVALID_NODE_FLAG) weapon->Damage = originalDamage;
	return true;
}

void BillyScript_OnDamageApplied(ObjNode* player, float damage, int cause)
{
	PangeaScriptDamageContext context;
	if (!player || player->ScriptObjectID <= 0 || player->ScriptObjectGeneration <= 0)
		return;
	context = (PangeaScriptDamageContext)
	{
		.levelNum = gScriptFrameContext.levelNum,
		.playerNum = 0,
		.cause = cause,
		.damage = damage,
		.source = {0},
		.target = {player->ScriptObjectID, (uint32_t)player->ScriptObjectGeneration},
		.position = {player->Coord.x, player->Coord.y, player->Coord.z},
	};
	LogScriptStatus("onDamageApplied", PangeaScript_CallDamageAppliedHook(&context));
}

Boolean BillyScript_OnPickupCollected(ObjNode* pickup, ObjNode* player, int pickupType, float amount, const char* pickupId)
{
	PangeaScriptPickupContext context;
	PangeaScriptPickupResult result = {0};
	PangeaScriptStatus status;
	PangeaScriptObjectHandle pickupHandle;
	PangeaScriptObjectHandle playerHandle;
	int64_t score;
	if (!pickup || !player || pickup->ScriptObjectID <= 0 || pickup->ScriptObjectGeneration <= 0 ||
		player->ScriptObjectID <= 0 || player->ScriptObjectGeneration <= 0)
		return true;
	pickupHandle = (PangeaScriptObjectHandle){pickup->ScriptObjectID, (uint32_t) pickup->ScriptObjectGeneration};
	playerHandle = (PangeaScriptObjectHandle){player->ScriptObjectID, (uint32_t) player->ScriptObjectGeneration};
	if (!PangeaScript_ObjectExists(pickupHandle) || !PangeaScript_ObjectExists(playerHandle))
		return true;
	context = (PangeaScriptPickupContext)
	{
		.levelNum = gScriptFrameContext.levelNum,
		.playerNum = 0,
		.pickupType = pickupType,
		.amount = amount,
		.pickupId = pickupId,
		.pickup = pickupHandle,
		.player = playerHandle,
		.position = {pickup->Coord.x, pickup->Coord.y, pickup->Coord.z},
	};
	status = PangeaScript_CallPickupHook(&context, &result);
	LogScriptStatus("onPickupCollected", status);
	if (status != PANGEA_SCRIPT_OK)
		return true;
	if (isfinite(result.healthDelta))
	{
		player->Health += result.healthDelta;
		if (player->Health < 0.0f)
			player->Health = 0.0f;
		else if (player->Health > 1.0f)
			player->Health = 1.0f;
	}
	score = (int64_t) gScore + (int64_t) result.scoreDelta;
	if (score < 0)
		gScore = 0;
	else if (score > UINT32_MAX)
		gScore = UINT32_MAX;
	else
		gScore = (uint32_t) score;
	return result.hasConsumePickup ? result.consumePickup : true;
}

void BillyScript_OnDeath(ObjNode* player, int eventValue)
{
	PangeaScriptPlayerEventContext context;
	if (!player || player->ScriptObjectID <= 0 || player->ScriptObjectGeneration <= 0)
		return;
	context = (PangeaScriptPlayerEventContext)
	{
		.levelNum = gScriptFrameContext.levelNum,
		.playerNum = 0,
		.eventValue = eventValue,
		.player = {player->ScriptObjectID, (uint32_t)player->ScriptObjectGeneration},
		.position = {player->Coord.x, player->Coord.y, player->Coord.z},
	};
	LogScriptStatus("onDeath", PangeaScript_CallPlayerEvent(&context, "onDeath"));
}

void BillyScript_ApplyObjectScripting(ObjNode* obj)
{
	PangeaScriptObjectHandle handle;
	PangeaScriptObjectFrameResult result = {0};
	PangeaScriptStatus status;
	OGLPoint3D baseCoord;

	if (!obj || obj->ScriptObjectID == 0 || obj->CType == INVALID_NODE_FLAG)
		return;

	handle = (PangeaScriptObjectHandle)
	{
		.id = (int) obj->ScriptObjectID,
		.generation = obj->ScriptObjectGeneration,
	};
	if (!PangeaScript_ObjectExists(handle))
	{
		obj->ScriptObjectID = 0;
		obj->ScriptObjectGeneration = 0;
		return;
	}

	status = PangeaScript_CallObjectFrame(handle, &gScriptFrameContext, &result);
	if (!BillyScript_ObjectStillAlive(obj, handle))
	{
		PangeaScript_ClearLastError();
		return;
	}
	LogScriptStatus("onObjectFrame", status);
	if (status != PANGEA_SCRIPT_OK || obj->CType == INVALID_NODE_FLAG)
	{
		obj->ScriptVisualOffset = (OGLVector3D){0};
		return;
	}

	UpdateObjectTransforms(obj);
	CalcObjectBoxFromNode(obj);
	obj->ScriptVisualOffset = (OGLVector3D){0};
	if (!result.hasPositionOffset)
		return;

	obj->ScriptVisualOffset.x = result.positionOffset.x;
	obj->ScriptVisualOffset.y = result.positionOffset.y;
	obj->ScriptVisualOffset.z = result.positionOffset.z;
	baseCoord = obj->Coord;
	obj->Coord.x += result.positionOffset.x;
	obj->Coord.y += result.positionOffset.y;
	obj->Coord.z += result.positionOffset.z;
	UpdateObjectTransforms(obj);
	obj->Coord = baseCoord;
}

Boolean BillyScript_CanRunNativeBehavior(const ObjNode* obj)
{
	if (!obj || obj->ScriptInactive) return false;
	PangeaScriptObjectHandle handle = {obj->ScriptObjectID, obj->ScriptObjectGeneration};
	return !PangeaScript_ObjectIsScriptControlled(handle);
}

void BillyScript_RunObjectFrame(ObjNode* obj)
{
	PangeaScriptObjectHandle handle = {obj->ScriptObjectID, obj->ScriptObjectGeneration};
	if (!obj->ScriptDeleteRequested && !obj->ScriptInactive)
		BillyScript_ApplyObjectScripting(obj);
	if (!BillyScript_ObjectStillAlive(obj, handle)) return;
	if (obj->ScriptDeleteRequested) { DeleteObject(obj); return; }
	if (obj->ScriptInactive) return;
	if (obj->Skeleton && obj->Skeleton->AnimHasStopped && !obj->ScriptAnimationCompletionSent)
	{
		PangeaScriptObjectHandle handle = {(int)obj->ScriptObjectID, obj->ScriptObjectGeneration};
		obj->ScriptAnimationCompletionSent = true;
		if (PangeaScript_ObjectExists(handle))
			(void)PangeaScript_CallObjectEvent(handle, &gScriptFrameContext, "animationComplete");
	}
}

void BillyScript_OnObjectDeleted(ObjNode* obj)
{
	if (obj && obj->ScriptDefinitionID[0] && obj->ScriptObjectID > 0)
	{
		PangeaScriptObjectHandle handle = {(int)obj->ScriptObjectID, obj->ScriptObjectGeneration};
		if (!PangeaScript_ObjectExists(handle))
			return;
		if ((obj->TerrainItemPtr || obj->SplineItemPtr) && !obj->ScriptStreamOutSent)
		{
			(void)PangeaScript_ApplyObjectLifecycle(handle, &gScriptFrameContext, PANGEA_SCRIPT_OBJECT_STREAM_OUT);
			obj->ScriptStreamOutSent = true;
		}
		else if (!obj->ScriptStreamOutSent)
			(void)PangeaScript_ApplyObjectLifecycle(handle, &gScriptFrameContext, PANGEA_SCRIPT_OBJECT_DESTROY);
	}
}

static int ResolveDisplayGroup(const PangeaScriptCustomObjectDefinition* definition)
{
	if (definition->visualKind == PANGEA_SCRIPT_VISUAL_CUSTOM_DISPLAY_GROUP) return GetCustomModelGroup(definition->modelPath);
	if (strcmp(definition->nativeGroup, "global") == 0) return MODEL_GROUP_GLOBAL;
	if (strcmp(definition->nativeGroup, "levelSpecific") == 0) return MODEL_GROUP_LEVELSPECIFIC;
	if (strcmp(definition->nativeGroup, "buildings") == 0) return MODEL_GROUP_BUILDINGS;
	return -1;
}

static int ResolveInitialAnimation(const PangeaScriptCustomObjectDefinition* definition)
{
	if (!definition->initialAnimationName[0]) return definition->initialAnimation;
	for (int i = 0; i < definition->animationCount; i++)
		if (strcmp(definition->animationNames[i], definition->initialAnimationName) == 0) return definition->animationIndices[i];
	return -1;
}

static ObjNode* MakeScriptedVisual(const PangeaScriptCustomObjectDefinition* definition, float x, float y, float z)
{
	NewObjectDefinitionType objectDefinition;
	if (definition->visualKind == PANGEA_SCRIPT_VISUAL_NATIVE_DISPLAY_GROUP || definition->visualKind == PANGEA_SCRIPT_VISUAL_CUSTOM_DISPLAY_GROUP)
	{
		int group = ResolveDisplayGroup(definition);
		if (group < 0 || definition->modelObject < 0 || definition->modelObject >= gNumObjectsInBG3DGroupList[group]) return nil;
		objectDefinition = (NewObjectDefinitionType){.group=group,.type=definition->modelObject,.coord={x,y,z},.flags=0,.slot=definition->slot,.moveCall=nil,.rot=0,.scale=definition->scale};
		return MakeNewDisplayGroupObject(&objectDefinition);
	}
	if (definition->visualKind == PANGEA_SCRIPT_VISUAL_NATIVE_SKELETON || definition->visualKind == PANGEA_SCRIPT_VISUAL_CUSTOM_SKELETON)
	{
		int animation = ResolveInitialAnimation(definition);
		int skeletonType = definition->visualKind == PANGEA_SCRIPT_VISUAL_CUSTOM_SKELETON ? GetCustomSkeletonType(definition) : definition->skeletonType;
		if (!IsSkeletonAnimationValid(skeletonType, animation)) return nil;
		objectDefinition = (NewObjectDefinitionType){.type=skeletonType,.animNum=animation,.coord={x,y,z},.flags=0,.slot=definition->slot,.moveCall=nil,.rot=0,.scale=definition->scale};
		ObjNode* object = MakeNewSkeletonObject(&objectDefinition);
		if (object && object->Skeleton) object->Skeleton->AnimSpeed = definition->animationSpeed;
		return object;
	}
	return nil;
}

static Boolean ScriptedTriggerCallback(ObjNode* trigger, ObjNode* who, Byte sides)
{
	if (trigger && trigger->ScriptObjectID)
	{
		PangeaScriptObjectHandle handle = {(int)trigger->ScriptObjectID, trigger->ScriptObjectGeneration};
		PangeaScriptObjectHandle other = {0};
		if (!PangeaScript_ObjectExists(handle))
			return true;
		if (who && who->ScriptObjectID)
			other = (PangeaScriptObjectHandle){(int)who->ScriptObjectID, who->ScriptObjectGeneration};
		if (other.id > 0 && !PangeaScript_ObjectExists(other))
			other = (PangeaScriptObjectHandle){0};
		return PangeaScript_CallObjectTriggerWithOther(handle, &gScriptFrameContext, sides, true, other);
	}
	return true;
}

void BillyScript_OnAnimationEvent(ObjNode* obj, const PangeaScriptAnimationMarker* markers, int count)
{
	if (obj && obj->ScriptDefinitionID[0] && obj->ScriptObjectID)
	{
		PangeaScriptObjectHandle handle = {(int)obj->ScriptObjectID, obj->ScriptObjectGeneration};
		for (int i = 0; i < count && PangeaScript_ObjectExists(handle); i++)
			(void) PangeaScript_CallAnimationMarker(handle, &gScriptFrameContext, &markers[i]);
	}
}

static void ApplyScriptedCollision(ObjNode* object, const PangeaScriptCustomObjectDefinition* definition)
{
	PangeaScriptCollisionPreset preset = definition->collisionPreset;
	float radius;
	float halfWidth;
	float halfHeight;
	float halfDepth;
	if (preset == PANGEA_SCRIPT_COLLISION_NONE) return;
	radius = object->BoundingSphereRadius;
	halfWidth = definition->collisionBoundsSet ? definition->collisionWidth * 0.5f : radius;
	halfHeight = definition->collisionBoundsSet ? definition->collisionHeight * 0.5f : radius;
	halfDepth = definition->collisionBoundsSet ? definition->collisionDepth * 0.5f : radius;
	SetObjectCollisionBounds(object, halfHeight, -halfHeight, -halfWidth, halfWidth, halfDepth, -halfDepth);
	object->CBits = CBITS_ALLSOLID;
	if (preset == PANGEA_SCRIPT_COLLISION_ENEMY) object->CType = CTYPE_ENEMY | CTYPE_MISC | CTYPE_PICKABLE;
	else if (preset == PANGEA_SCRIPT_COLLISION_PICKUP) { object->CType = CTYPE_PICKUP | CTYPE_TRIGGER; object->TriggerCallback = ScriptedTriggerCallback; }
	else if (preset == PANGEA_SCRIPT_COLLISION_TRIGGER_BOX) { object->CType = CTYPE_TRIGGER; object->TriggerCallback = ScriptedTriggerCallback; }
	else object->CType = CTYPE_MISC;
}

static PangeaScriptStatus SpawnScriptedObject(const char* id, float x, float y, float z, PangeaScriptObjectHandle* outHandle)
{
	const PangeaScriptCustomObjectDefinition* definition = PangeaScript_GetCustomObjectDefinition(id);
	ObjNode* object;
	if (!definition) return PANGEA_SCRIPT_INCOMPATIBLE_ITEM;
	object = MakeScriptedVisual(definition, x, y, z);
	if (!object) return PANGEA_SCRIPT_RUNTIME_ERROR;
	ApplyScriptedCollision(object, definition);
	snprintf(object->ScriptDefinitionID, sizeof(object->ScriptDefinitionID), "%s", definition->id);
	BillyScript_RegisterObject(object, definition->id, "customObject");
	if (!object->ScriptObjectID) { DeleteObject(object); return PANGEA_SCRIPT_RUNTIME_ERROR; }
	if (outHandle) *outHandle = (PangeaScriptObjectHandle){(int)object->ScriptObjectID, object->ScriptObjectGeneration};
	return PANGEA_SCRIPT_OK;
}

static const PangeaScriptNativeItem kNativeItems[] =
{
	{
		.id = "billy.peso",
		.nativeType = 36,
		.category = "pickup",
		.dependencySummary = "peso pickup assets, score, and terrain systems",
	},
	{
		.id = "billy.freeLifePow",
		.nativeType = 32,
		.category = "pickup",
		.dependencySummary = "free-life powerup assets, player state, and terrain systems",
	},
	{
		.id = "billy.boost",
		.nativeType = 21,
		.category = "pickup",
		.dependencySummary = "stampede boost assets, stampede speed state, and terrain systems",
	},
	{
		.id = "billy.flame",
		.nativeType = 15,
		.category = "hazard",
		.dependencySummary = "flame assets, mode terrain, and native hazard behavior",
	},
	{
		.id = "billy.electricFence",
		.nativeType = 26,
		.category = "hazard",
		.dependencySummary = "electric-fence assets, mode terrain, and native hazard collision",
	},
	{
		.id = "billy.tremorGrave",
		.nativeType = 28,
		.category = "hazard",
		.dependencySummary = "tremor-grave assets, mode terrain, and native hazard behavior",
	},
	{
		.id = "billy.spearSkull",
		.nativeType = 33,
		.category = "hazard",
		.dependencySummary = "spear-skull assets, mode terrain, and native hazard collision",
	},
	{
		.id = "billy.dueler",
		.nativeType = 1,
		.category = "enemy",
		.dependencySummary = "dueler assets, duel mode, and native enemy behavior",
	},
	{
		.id = "billy.frogman",
		.actorRequirements = &(const PangeaScriptNativeActorRequirements){SKELETON_TYPE_FROGMAN,-1},
		.nativeType = 7,
		.category = "enemy",
		.dependencySummary = "frogman assets, shootout mode, and native enemy behavior",
	},
	{
		.id = "billy.bandito",
		.actorRequirements = &(const PangeaScriptNativeActorRequirements){SKELETON_TYPE_BANDITO,-1},
		.nativeType = 8,
		.category = "enemy",
		.dependencySummary = "bandito assets, shootout mode, and native enemy behavior",
	},
	{
		.id = "billy.tremorAlien",
		.actorRequirements = &(const PangeaScriptNativeActorRequirements){SKELETON_TYPE_TREMORALIEN,-1},
		.nativeType = 31,
		.category = "enemy",
		.dependencySummary = "tremor-alien assets, shootout mode, and native enemy behavior",
	},
	{
		.id = "billy.shorty",
		.actorRequirements = &(const PangeaScriptNativeActorRequirements){SKELETON_TYPE_SHORTY,-1},
		.nativeType = 35,
		.category = "enemy",
		.dependencySummary = "Shorty assets, shootout mode, and native enemy behavior",
	},
#define BILLY_TERRAIN_NATIVE_ITEM(type) { .id = #type, .nativeType = type, .category = "terrain", .dependencySummary = "current area assets, terrain systems, and the native item initializer" },
	BILLY_TERRAIN_NATIVE_ITEM(1) BILLY_TERRAIN_NATIVE_ITEM(2) BILLY_TERRAIN_NATIVE_ITEM(3) BILLY_TERRAIN_NATIVE_ITEM(4) BILLY_TERRAIN_NATIVE_ITEM(5) BILLY_TERRAIN_NATIVE_ITEM(6) BILLY_TERRAIN_NATIVE_ITEM(7) BILLY_TERRAIN_NATIVE_ITEM(8) BILLY_TERRAIN_NATIVE_ITEM(9) BILLY_TERRAIN_NATIVE_ITEM(10)
	BILLY_TERRAIN_NATIVE_ITEM(11) BILLY_TERRAIN_NATIVE_ITEM(12) BILLY_TERRAIN_NATIVE_ITEM(13) BILLY_TERRAIN_NATIVE_ITEM(14) BILLY_TERRAIN_NATIVE_ITEM(15) BILLY_TERRAIN_NATIVE_ITEM(16) BILLY_TERRAIN_NATIVE_ITEM(17) BILLY_TERRAIN_NATIVE_ITEM(18) BILLY_TERRAIN_NATIVE_ITEM(19) BILLY_TERRAIN_NATIVE_ITEM(20)
	BILLY_TERRAIN_NATIVE_ITEM(21) BILLY_TERRAIN_NATIVE_ITEM(22) BILLY_TERRAIN_NATIVE_ITEM(23) BILLY_TERRAIN_NATIVE_ITEM(24) BILLY_TERRAIN_NATIVE_ITEM(25) BILLY_TERRAIN_NATIVE_ITEM(26) BILLY_TERRAIN_NATIVE_ITEM(27) BILLY_TERRAIN_NATIVE_ITEM(28) BILLY_TERRAIN_NATIVE_ITEM(29) BILLY_TERRAIN_NATIVE_ITEM(30)
	BILLY_TERRAIN_NATIVE_ITEM(31) BILLY_TERRAIN_NATIVE_ITEM(32) BILLY_TERRAIN_NATIVE_ITEM(33) BILLY_TERRAIN_NATIVE_ITEM(34) BILLY_TERRAIN_NATIVE_ITEM(35) BILLY_TERRAIN_NATIVE_ITEM(36)
#undef BILLY_TERRAIN_NATIVE_ITEM
};

static void LogScriptStatus(const char* action, PangeaScriptStatus status)
{
	static Boolean runtimeUnavailableLogged = false;

	if (status == PANGEA_SCRIPT_OK || status == PANGEA_SCRIPT_FILE_NOT_FOUND || status == PANGEA_SCRIPT_NOT_ENABLED)
		return;

	if (status == PANGEA_SCRIPT_RUNTIME_ERROR && runtimeUnavailableLogged)
		return;

	if (status == PANGEA_SCRIPT_RUNTIME_ERROR)
		runtimeUnavailableLogged = true;

	SDL_Log("Billy Frontier scripting %s failed: %s", action, PangeaScript_GetLastError());
}

static int GetScriptPlayerCount(void)
{
	return BillyScript_LogicalPlayerCount(gScriptAreaActive, gPlayerInfo.objNode != NULL,
		GetBillyAreaMode() == BILLY_AREA_MODE_TARGET_PRACTICE);
}

static int GetScriptSkeletonFrame(const SkeletonObjDataType* skeleton)
{
	const JointKeyFrameHeader* header;
	int frame;
	int frameCount;

	if (!skeleton || !skeleton->skeletonDefinition || skeleton->AnimNum >= MAX_ANIMS)
		return 0;
	header = &skeleton->skeletonDefinition->JointKeyframes[0];
	frameCount = header->numKeyFrames[skeleton->AnimNum];
	if (frameCount <= 0 || !header->keyFrames || !header->keyFrames[skeleton->AnimNum])
		return 0;
	frame = 0;
	while (frame + 1 < frameCount && skeleton->CurrentAnimTime >= header->keyFrames[skeleton->AnimNum][frame + 1].tick)
		frame++;
	return frame;
}

static bool GetScriptPlayer(int playerNum, PangeaScriptPlayerSnapshot* outPlayer)
{
	if (playerNum != 0 || !outPlayer || GetScriptPlayerCount() == 0) return false;
	if (!gPlayerInfo.objNode)
	{
		*outPlayer = (PangeaScriptPlayerSnapshot){
			.active = true, .score = gScore, .hasScore = true,
			.lives = gPlayerInfo.lives, .hasLives = true,
			.activeWeapon = 0, .hasWeaponState = true, .weaponCount = 1,
			.weapons = {{0, gPlayerInfo.ammoCount}},
			.dead = gPlayerIsDead, .hasDeathState = true,
			.levelComplete = gLevelCompleted, .hasLevelCompletionState = true,
		};
		if (gGameViewInfoPtr)
		{
			OGLPoint3D camera = gGameViewInfoPtr->cameraPlacement.cameraLocation;
			outPlayer->camera = (PangeaScriptVector3){camera.x, camera.y, camera.z};
			outPlayer->hasCameraState = true;
		}
		return true;
	}
	*outPlayer = (PangeaScriptPlayerSnapshot){
		.position = {gPlayerInfo.coord.x, gPlayerInfo.coord.y, gPlayerInfo.coord.z},
		.object = {gPlayerInfo.objNode->ScriptObjectID, gPlayerInfo.objNode->ScriptObjectGeneration},
		.velocity = {gPlayerInfo.objNode->Delta.x, gPlayerInfo.objNode->Delta.y, gPlayerInfo.objNode->Delta.z},
		.hasVelocity = true,
		.grounded = (gPlayerInfo.objNode->StatusBits & STATUS_BIT_ONGROUND) != 0,
		.hasGroundedState = true,
		.heightOffGround = gPlayerInfo.distToFloor,
		.hasTerrainHeightState = true,
		.collisionEnabled = gPlayerInfo.objNode->CType != 0 && (gPlayerInfo.objNode->StatusBits & STATUS_BIT_NOCOLLISION) == 0,
		.hasCollisionEnabled = true,
		.health = gPlayerInfo.objNode->Health,
		.hasHealth = true,
		.score = (int64_t) gScore,
		.hasScore = true,
		.pesoCount = gPlayerInfo.pesos,
		.hasPesoState = true,
		.lives = gPlayerInfo.lives,
		.hasLives = true,
		.activeWeapon = 0,
		.hasWeaponState = true,
		.weaponCount = 1,
		.weapons = {{0, gPlayerInfo.ammoCount}},
		.shieldActive = gPlayerInfo.shieldPower > 0.0f,
		.hasShieldState = true,
		.invulnerable = gPlayerInfo.invincibilityTimer > 0.0f,
		.hasInvulnerabilityState = true,
		.dead = gPlayerIsDead,
		.hasDeathState = true,
		.levelComplete = gLevelCompleted,
		.hasLevelCompletionState = true,
		.invulnerabilityTimeRemaining = gPlayerInfo.invincibilityTimer,
		.hasInvulnerabilityTimerState = true,
		.knockedDown = gPlayerInfo.knockDownTimer > 0.0f,
		.knockdownTimeRemaining = gPlayerInfo.knockDownTimer,
		.hasKnockdownState = true,
		.active = !gPlayerInfo.objNode->ScriptInactive,
	};
	if (gGameViewInfoPtr)
	{
		outPlayer->camera = (PangeaScriptVector3){gGameViewInfoPtr->cameraPlacement.cameraLocation.x, gGameViewInfoPtr->cameraPlacement.cameraLocation.y, gGameViewInfoPtr->cameraPlacement.cameraLocation.z};
		outPlayer->hasCameraState = true;
	}
	outPlayer->weapons[0].quantity = gPlayerInfo.ammoCount;
	outPlayer->rotation = (PangeaScriptVector3){gPlayerInfo.objNode->Rot.x, gPlayerInfo.objNode->Rot.y, gPlayerInfo.objNode->Rot.z};
	outPlayer->hasRotation = true;
	outPlayer->aim = (PangeaScriptVector3){
		-sinf(gPlayerInfo.objNode->Rot.y),
		0.0f,
		-cosf(gPlayerInfo.objNode->Rot.y),
	};
	outPlayer->hasAimState = true;
	if (gPlayerInfo.objNode->Skeleton)
	{
		outPlayer->animation = gPlayerInfo.objNode->Skeleton->AnimNum;
		outPlayer->hasAnimationState = true;
		outPlayer->animationSpeed = gPlayerInfo.objNode->Skeleton->AnimSpeed;
		outPlayer->hasAnimationSpeedState = true;
		outPlayer->animationFrame = GetScriptSkeletonFrame(gPlayerInfo.objNode->Skeleton);
		outPlayer->hasAnimationFrameState = true;
	}
	return true;
}

static PangeaScriptStatus SetScriptPlayerPosition(int playerNum, const PangeaScriptVector3* position)
{
	if (playerNum != 0 || !position || !gPlayerInfo.objNode)
		return PANGEA_SCRIPT_BAD_ARGUMENT;
	gPlayerInfo.coord = (OGLPoint3D){position->x, position->y, position->z};
	gPlayerInfo.objNode->Coord = gPlayerInfo.coord;
	UpdateObjectTransforms(gPlayerInfo.objNode);
	return PANGEA_SCRIPT_OK;
}

static PangeaScriptStatus SetScriptPlayerVelocity(int playerNum, const PangeaScriptVector3* velocity)
{
	if (playerNum != 0 || !velocity || !gPlayerInfo.objNode)
		return PANGEA_SCRIPT_BAD_ARGUMENT;
	return BillyScript_SetObjectVelocity(gPlayerInfo.objNode, velocity) ? PANGEA_SCRIPT_OK : PANGEA_SCRIPT_RUNTIME_ERROR;
}

static PangeaScriptStatus SetScriptPlayerHealth(int playerNum, float health)
{
	if (playerNum != 0 || !gPlayerInfo.objNode || !isfinite(health) || health < 0.0f || health > 1.0f)
		return PANGEA_SCRIPT_BAD_ARGUMENT;
	gPlayerInfo.objNode->Health = health;
	return PANGEA_SCRIPT_OK;
}

static PangeaScriptStatus SetScriptPlayerLives(int playerNum, int lives)
{
	if (playerNum != 0 || lives < 0 || lives > 255 || !gPlayerInfo.objNode)
		return PANGEA_SCRIPT_BAD_ARGUMENT;
	gPlayerInfo.lives = (Byte) lives;
	return PANGEA_SCRIPT_OK;
}

static PangeaScriptStatus SetScriptPlayerScore(int playerNum, int64_t score)
{
	if (playerNum != 0 || score < 0 || score > UINT32_MAX || !gPlayerInfo.objNode)
		return PANGEA_SCRIPT_BAD_ARGUMENT;
	gScore = (uint32_t) score;
	return PANGEA_SCRIPT_OK;
}

static PangeaScriptStatus SetScriptPlayerWeaponQuantity(int playerNum, int weaponType, int quantity)
{
	if (playerNum != 0 || weaponType != 0 || quantity < 0 || quantity > 999 || !gPlayerInfo.objNode)
		return PANGEA_SCRIPT_BAD_ARGUMENT;
	gPlayerInfo.ammoCount = quantity;
	return PANGEA_SCRIPT_OK;
}

static PangeaScriptStatus SetScriptPlayerShieldActive(int playerNum, bool active)
{
	if (playerNum != 0 || !gPlayerInfo.objNode) return PANGEA_SCRIPT_BAD_ARGUMENT;
	gPlayerInfo.shieldPower = active ? MAX_SHIELD : 0.0f;
	return PANGEA_SCRIPT_OK;
}

static PangeaScriptStatus SetScriptPlayerInvulnerable(int playerNum, float durationSeconds)
{
	if (playerNum != 0 || !isfinite(durationSeconds) || durationSeconds < 0.0f || !gPlayerInfo.objNode)
		return PANGEA_SCRIPT_BAD_ARGUMENT;
	gPlayerInfo.invincibilityTimer = durationSeconds;
	return PANGEA_SCRIPT_OK;
}

void BillyScript_Init(void)
{
	ScriptPresentation_Configure();
	const PangeaScriptGameInfo gameInfo =
	{
		.gameId = "BillyFrontier-Android",
		.gameName = "Billy Frontier",
		.gameplay = &kBillyGameplayOps,
		.spawnNative = SpawnNativeItem,
		.hasNativeConstructor = BillyHasNativeConstructor,
		.isSkeletonLoaded = ScriptSkeletonLoaded,
		.spawnScripted = SpawnScriptedObject,
		.getPlayerCount = GetScriptPlayerCount,
		.getPlayer = GetScriptPlayer,
		.setPlayerPosition = SetScriptPlayerPosition,
		.setPlayerVelocity = SetScriptPlayerVelocity,
		.setPlayerHealth = SetScriptPlayerHealth,
		.setPlayerLives = SetScriptPlayerLives,
		.setPlayerScore = SetScriptPlayerScore,
		.setPlayerWeaponQuantity = SetScriptPlayerWeaponQuantity,
		.setPlayerShieldActive = SetScriptPlayerShieldActive,
		.setPlayerInvulnerable = SetScriptPlayerInvulnerable,
		.capabilities = PANGEA_SCRIPT_BILLY_FRONTIER_CAPABILITIES,
	};

	PangeaScriptStatus status = PangeaScript_Init(&gameInfo);
	LogScriptStatus("init", status);

	status = PangeaScript_RegisterNativeItems(kNativeItems, (int)(sizeof(kNativeItems) / sizeof(kNativeItems[0])));
	LogScriptStatus("native item registration", status);

	BillyScript_ResetObjectRegistry();
	status = PangeaScript_Reload();
	LogScriptStatus("reload", status);
	if (status == PANGEA_SCRIPT_OK)
		LogScriptStatus("onGameStart", PangeaScript_CallLevelHook(PANGEA_SCRIPT_HOOK_GAME_START, &(PangeaScriptLevelContext){0}));
}

void BillyScript_Shutdown(void)
{
	LogScriptStatus("onGameShutdown", PangeaScript_CallLevelHook(PANGEA_SCRIPT_HOOK_GAME_SHUTDOWN, &(PangeaScriptLevelContext){0}));
	BillyScript_ResetObjectRegistry();
	PangeaScript_Shutdown();
}

void BillyScript_LoadAreaConfig(int areaNum)
{
	PangeaScriptStatus status = PangeaScript_LoadLevelConfig(areaNum);
	LogScriptStatus("area config load", status);
}

static const char* BillyScript_AreaMode(int areaNum)
{
	switch (areaNum)
	{
		case AREA_TOWN_DUEL1:
		case AREA_TOWN_DUEL2:
		case AREA_TOWN_DUEL3:
		case AREA_SWAMP_DUEL1:
		case AREA_SWAMP_DUEL2:
		case AREA_SWAMP_DUEL3:
			return "duel";
		case AREA_TOWN_SHOOTOUT:
		case AREA_SWAMP_SHOOTOUT:
			return "shootout";
		case AREA_TOWN_STAMPEDE:
		case AREA_SWAMP_STAMPEDE:
			return "stampede";
		case AREA_TARGETPRACTICE1:
		case AREA_TARGETPRACTICE2:
			return "targetPractice";
		default:
			return "duel";
	}
}

static void BillyScript_ModeState(int areaNum, int* phase, int* wave, float* timer, int* sequenceIndex, int* sequenceLength, int* enemyCount, int* reflex, bool* canAdvance)
{
	const char* mode = BillyScript_AreaMode(areaNum);
	*phase = 0;
	*wave = 0;
	*timer = 0.0f;
	*sequenceIndex = 0;
	*sequenceLength = 0;
	*enemyCount = 0;
	*reflex = 0;
	*canAdvance = false;
	if (strcmp(mode, "targetPractice") == 0)
	{
		*timer = gTargetPracticeTimer;
		return;
	}
	if (strcmp(mode, "duel") == 0)
	{
		*phase = gDuelKeySequenceMode;
		*sequenceIndex = gDuelKeyBufferIndex;
		*sequenceLength = gDuelKeySequenceLength;
		*reflex = gDuelReflex;
		return;
	}
	if (strcmp(mode, "stampede") == 0)
	{
		*timer = gScriptAreaTime;
		if (gPlayerInfo.objNode && gPlayerInfo.objNode->Skeleton)
			*phase = gPlayerInfo.objNode->Skeleton->AnimNum;
		return;
	}
	*phase = gShootoutMode;
	*wave = gStopPointNum;
	if (gStopPointNum >= 0 && gStopPointNum < 20)
		*enemyCount = gNumEnemiesThisStopPoint[gStopPointNum];
	*canAdvance = gShootoutCanProceedToNextStopPoint;
}

static void CallAreaHook(PangeaScriptHook hook, int areaNum, const char* action)
{
	int modePhase, modeWave, modeSequenceIndex, modeSequenceLength, modeEnemyCount, modeReflex;
	float modeTimer;
	bool modeCanAdvance;
	BillyScript_ModeState(areaNum, &modePhase, &modeWave, &modeTimer, &modeSequenceIndex, &modeSequenceLength, &modeEnemyCount, &modeReflex, &modeCanAdvance);
	const PangeaScriptLevelContext context =
	{
		.levelNum = areaNum,
		.levelName = NULL,
		.mode = BillyScript_AreaMode(areaNum),
		.networked = false,
		.modePhase = modePhase,
		.modeWave = modeWave,
		.modeTimer = modeTimer,
		.hasModeState = true,
		.modeSequenceIndex = modeSequenceIndex,
		.modeSequenceLength = modeSequenceLength,
		.modeEnemyCount = modeEnemyCount,
		.modeReflex = modeReflex,
		.modeCanAdvance = modeCanAdvance,
		.hasModeDetails = true,
	};

	PangeaScriptStatus status = PangeaScript_CallLevelHook(hook, &context);
	LogScriptStatus(action, status);
}

void BillyScript_OnAreaLoad(int areaNum)
{
	gScriptAreaActive = true;
	gScriptAreaTime = 0.0f;
	gScriptInput = (PangeaScriptInputSnapshot){0};
	CallAreaHook(PANGEA_SCRIPT_HOOK_LEVEL_LOAD, areaNum, "onAreaLoad");
}

void BillyScript_OnAreaStart(int areaNum)
{
	CallAreaHook(PANGEA_SCRIPT_HOOK_LEVEL_START, areaNum, "onAreaStart");
}

void BillyScript_OnAreaFrame(int areaNum, unsigned int frameNum, float deltaSeconds, float areaTimeSeconds)
{
	(void)areaTimeSeconds;
	gScriptAreaTime = BillyScript_AdvanceClock(gScriptAreaTime, deltaSeconds);
	SampleScriptInput();
	int modePhase, modeWave, modeSequenceIndex, modeSequenceLength, modeEnemyCount, modeReflex;
	float modeTimer;
	bool modeCanAdvance;
	BillyScript_ModeState(areaNum, &modePhase, &modeWave, &modeTimer, &modeSequenceIndex, &modeSequenceLength, &modeEnemyCount, &modeReflex, &modeCanAdvance);
	const PangeaScriptFrameContext context =
	{
		.levelNum = areaNum,
		.frameNum = frameNum,
		.deltaSeconds = deltaSeconds,
		.levelTimeSeconds = gScriptAreaTime,
		.mode = BillyScript_AreaMode(areaNum),
		.networked = false,
		.modePhase = modePhase,
		.modeWave = modeWave,
		.modeTimer = modeTimer,
		.hasModeState = true,
		.modeSequenceIndex = modeSequenceIndex,
		.modeSequenceLength = modeSequenceLength,
		.modeEnemyCount = modeEnemyCount,
		.modeReflex = modeReflex,
		.modeCanAdvance = modeCanAdvance,
		.hasModeDetails = true,
	};
	BillyScript_CacheFrameContext(&context);
	PangeaScript_ExpireTriggerContacts(&context);
	(void)PangeaScript_ApplyDeferredActions(&context);

	PangeaScriptStatus status = PangeaScript_CallFrameHook(&context);
	LogScriptStatus("onAreaFrame", status);
}

void BillyScript_OnAreaComplete(int areaNum)
{
	CallAreaHook(PANGEA_SCRIPT_HOOK_LEVEL_COMPLETE, areaNum, "onAreaComplete");
}

void BillyScript_OnAreaUnload(int areaNum)
{
	gScriptAreaActive = false;
	CallAreaHook(PANGEA_SCRIPT_HOOK_LEVEL_UNLOAD, areaNum, "onAreaUnload");
	(void) PangeaScript_ApplyObjectLifecycleToAll(&gScriptFrameContext, PANGEA_SCRIPT_OBJECT_DESTROY);
	PangeaScript_ResetObjects();
}

int BillyScript_RemapTerrainItemType(int areaNum, int itemType)
{
	return PangeaScript_RemapTerrainItemType(areaNum, itemType);
}

Boolean BillyScript_OnTerrainItem(TerrainItemEntryType* itemPtr, int areaNum, int originalType, int remappedType, float x, float z)
{
	const unsigned char params[] =
	{
		itemPtr->parm[0],
		itemPtr->parm[1],
		itemPtr->parm[2],
		itemPtr->parm[3],
	};

	PangeaScriptTerrainItemContext context =
	{
		.levelNum = areaNum,
		.itemType = originalType,
		.remappedItemType = remappedType,
		.x = x,
		.z = z,
		.mode = BillyScript_AreaMode(areaNum),
		.networked = false,
		.flags = itemPtr->flags,
		.params = params,
		.paramCount = (int)(sizeof(params) / sizeof(params[0])),
		.handled = false,
		.markInUse = false,
	};

	PangeaScriptStatus status = PangeaScript_CallTerrainItemHook(&context);
	LogScriptStatus("onTerrainItem", status);
	if (context.handled && context.markInUse)
		itemPtr->flags |= ITEM_FLAGS_INUSE;
	return context.handled;
}

Boolean BillyScript_OnSplineItem(SplineItemType* itemPtr, int areaNum, int splineNum)
{
	const unsigned char params[] =
	{
		itemPtr->parm[0],
		itemPtr->parm[1],
		itemPtr->parm[2],
		itemPtr->parm[3],
	};

	PangeaScriptSplineItemContext context =
	{
		.levelNum = areaNum,
		.itemType = itemPtr->type,
		.splineNum = splineNum,
		.placement = itemPtr->placement,
		.mode = BillyScript_AreaMode(areaNum),
		.networked = false,
		.params = params,
		.paramCount = (int)(sizeof(params) / sizeof(params[0])),
		.handled = false,
		.markInUse = false,
	};

	PangeaScriptStatus status = PangeaScript_CallSplineItemHook(&context);
	LogScriptStatus("onSplineItem", status);
	if (context.handled && context.markInUse)
		itemPtr->flags |= ITEM_FLAGS_INUSE;
	return context.handled;
}

Boolean BillyScript_TryReplaceTerrainItem(TerrainItemEntryType* itemPtr, int itemIndex, int nativeType, float x, float z)
{
	const PangeaScriptTerrainReplacement* replacement = PangeaScript_GetTerrainReplacement(itemIndex, nativeType, x, z);
	PangeaScriptObjectHandle handle = {0};
	PangeaScriptStatus status;
	void* nativeObject = NULL;
	const PangeaScriptObjectSource source = {
		.kind = PANGEA_SCRIPT_SOURCE_TERRAIN, .itemIndex = itemIndex, .nativeType = nativeType,
		.x = x, .y = GetTerrainY(x, z), .z = z};
	if (!replacement) return false;
	if (PangeaScript_FindObjectBySource(&source, &handle))
	{
		itemPtr->flags |= ITEM_FLAGS_INUSE;
		return true;
	}
	status = SpawnScriptedObject(replacement->customObjectId, source.x, source.y, source.z, &handle);
	if (status == PANGEA_SCRIPT_OK && PangeaScript_GetObjectNativeObject(handle, &nativeObject))
	{
		((ObjNode*)nativeObject)->TerrainItemPtr = itemPtr;
		status = PangeaScript_AssociateObjectSource(handle, &source);
		if (status != PANGEA_SCRIPT_OK)
		{
			LogScriptStatus("terrain replacement source association", status);
			(void)PangeaScript_DeleteObject(handle);
			if (!replacement->strict)
				PangeaScript_ClearLastError();
			return replacement->strict;
		}
		itemPtr->flags |= ITEM_FLAGS_INUSE;
		if (!CompleteScriptReplacement(handle, "terrain replacement stream-in"))
		{
			if (!replacement->strict)
				PangeaScript_ClearLastError();
			return replacement->strict;
		}
		return true;
	}
	if (status == PANGEA_SCRIPT_OK)
	{
		status = PANGEA_SCRIPT_RUNTIME_ERROR;
		if (PangeaScript_ObjectExists(handle))
			(void)PangeaScript_DeleteObject(handle);
	}
	if (replacement->strict)
		LogScriptStatus("terrain replacement", status);
	else
		PangeaScript_ClearLastError();
	return replacement->strict;
}

int BillyScript_ProbeTerrainReplacementJS(int itemIndex, int nativeType, float x, float z)
{
	static TerrainItemEntryType probeItem;
	PangeaScriptObjectHandle handle = {0};
	const PangeaScriptObjectSource source = {
		.kind = PANGEA_SCRIPT_SOURCE_TERRAIN, .itemIndex = itemIndex, .nativeType = nativeType,
		.x = x, .y = GetTerrainY(x, z), .z = z};
	memset(&probeItem, 0, sizeof(probeItem));
	if (!PangeaScript_GetTerrainReplacement(itemIndex, nativeType, x, z))
		return PANGEA_SCRIPT_INCOMPATIBLE_ITEM;
	if (!BillyScript_TryReplaceTerrainItem(&probeItem, itemIndex, nativeType, x, z))
		return PANGEA_SCRIPT_RUNTIME_ERROR;
	if (!PangeaScript_FindObjectBySource(&source, &handle) || handle.id <= 0 || handle.generation == 0)
		return PANGEA_SCRIPT_RUNTIME_ERROR;
	if (!PangeaScript_DeleteObject(handle))
		return PANGEA_SCRIPT_RUNTIME_ERROR;
	return PANGEA_SCRIPT_OK;
}

Boolean BillyScript_TryReplaceSplineItem(SplineItemType* itemPtr, int splineNum, int itemIndex)
{
	const PangeaScriptSplineReplacement* replacement = PangeaScript_GetSplineReplacement(splineNum, itemIndex, itemPtr->type, itemPtr->placement);
	PangeaScriptObjectHandle handle = {0};
	PangeaScriptStatus status;
	void* nativeObject = NULL;
	float x;
	float z;
	if (!replacement) return false;
	GetCoordOnSpline(&(*gSplineList)[splineNum], itemPtr->placement, &x, &z);
	const PangeaScriptObjectSource source = {
		.kind = PANGEA_SCRIPT_SOURCE_SPLINE, .itemIndex = itemIndex, .nativeType = itemPtr->type,
		.splineNum = splineNum, .x = x, .y = GetTerrainY(x, z), .z = z,
		.placement = itemPtr->placement};
	if (PangeaScript_FindObjectBySource(&source, &handle))
		return true;
	status = SpawnScriptedObject(replacement->customObjectId, source.x, source.y, source.z, &handle);
	if (status == PANGEA_SCRIPT_OK && PangeaScript_GetObjectNativeObject(handle, &nativeObject))
	{
		ObjNode* object = (ObjNode*)nativeObject;
		object->SplineItemPtr = itemPtr;
		object->SplineNum = (uint8_t)splineNum;
		object->SplinePlacement = itemPtr->placement;
		object->SplineMoveCall = MoveScriptedSplineObject;
		object->StatusBits |= STATUS_BIT_ONSPLINE;
		DetachObject(object, true);
		AddToSplineObjectList(object, true);
		status = PangeaScript_AssociateObjectSource(handle, &source);
		if (status != PANGEA_SCRIPT_OK)
		{
			LogScriptStatus("spline replacement source association", status);
			(void)PangeaScript_DeleteObject(handle);
			if (!replacement->strict)
				PangeaScript_ClearLastError();
			return replacement->strict;
		}
		if (!CompleteScriptReplacement(handle, "spline replacement stream-in"))
		{
			if (!replacement->strict)
				PangeaScript_ClearLastError();
			return replacement->strict;
		}
		return true;
	}
	if (status == PANGEA_SCRIPT_OK)
	{
		status = PANGEA_SCRIPT_RUNTIME_ERROR;
		if (PangeaScript_ObjectExists(handle))
			(void)PangeaScript_DeleteObject(handle);
	}
	if (replacement->strict)
		LogScriptStatus("spline replacement", status);
	else
		PangeaScript_ClearLastError();
	return replacement->strict;
}

EMSCRIPTEN_KEEPALIVE int BillyScript_ProbeSaveLoadJS(int saveSlot)
{
	SaveGameType saveData;
	if (saveSlot < 0)
		return PANGEA_SCRIPT_BAD_ARGUMENT;
	if (SaveGame(saveSlot) != noErr || LoadSavedGame(saveSlot, &saveData) != noErr)
		return PANGEA_SCRIPT_RUNTIME_ERROR;
	UseSavedGame(&saveData);
	return PANGEA_SCRIPT_OK;
}

#endif
