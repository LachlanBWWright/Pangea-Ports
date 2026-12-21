#pragma once
int CroMagHasNativeConstructor(int type);
#include <stdbool.h>

#ifdef PANGEA_ENABLE_SCRIPTING

#include "game.h"
#include "pangea_script.h"
void CroMagScript_OnProjectileImpact(ObjNode* weapon, const OGLPoint3D* point, float damage);

void CroMagScript_Init(void);
void CroMagScript_Shutdown(void);
void CroMagScript_LoadTrackConfig(int trackNum);
void CroMagScript_OnRaceLoad(int trackNum);
void CroMagScript_OnRaceStart(int trackNum);
void CroMagScript_OnRaceFrame(int trackNum, unsigned int frameNum, float deltaSeconds, float raceTimeSeconds);
void CroMagScript_OnRaceComplete(int trackNum);
void CroMagScript_OnRaceUnload(int trackNum);
int CroMagScript_ProbeRaceCompletionJS(void);
int CroMagScript_ProbeRaceProgressJS(void);
int CroMagScript_RemapTerrainItemType(int trackNum, int itemType);
Boolean CroMagScript_OnTerrainItem(TerrainItemEntryType* itemPtr, int trackNum, int playerNum, int originalType, int remappedType, float x, float z);
Boolean CroMagScript_OnSplineItem(SplineItemType* itemPtr, int trackNum, int splineNum);

// --- Live-object scripting extension ---
typedef struct ObjNode ObjNode;
void CroMagScript_ResetObjectRegistry(void);
void CroMagScript_RegisterPlayerObject(ObjNode* playerObj, short playerNum);
void CroMagScript_UnregisterPlayerObject(ObjNode* playerObj);
Boolean CroMagScript_OnPickupCollected(ObjNode* pickup, ObjNode* player, int pickupType, float amount, const char* pickupId);
Boolean CroMagScript_OnDamage(short playerNum, float damage, int cause, float* outDamage);
void CroMagScript_OnDamageApplied(short playerNum, float damage, int cause);
void CroMagScript_OnDeath(short playerNum, int eventValue);
void CroMagScript_OnCheckpointReached(short playerNum, short checkpointNum);
void CroMagScript_OnLapComplete(short playerNum, short lapNum);
void CroMagScript_OnRaceFinish(short playerNum, int placement);
void CroMagScript_RegisterObject(ObjNode* obj, const char* nativeId, const char* category);
void CroMagScript_UnregisterObject(ObjNode* obj);
void CroMagScript_CacheFrameContext(const PangeaScriptFrameContext* ctx);
void CroMagScript_ApplyObjectScripting(ObjNode* obj);
void CroMagScript_RunObjectFrame(ObjNode* obj);
void CroMagScript_OnAnimationEvent(ObjNode* obj, const PangeaScriptAnimationMarker* markers, int count);
void CroMagScript_OnObjectDeleted(ObjNode* obj);
Boolean CroMagScript_TryReplaceTerrainItem(TerrainItemEntryType* itemPtr, int itemIndex, int nativeType, float x, float z);
int CroMagScript_ProbeTerrainReplacementJS(int itemIndex, int nativeType, float x, float z);
int CroMagScript_ProbePickupSuppressionJS(int pickupKind);
Boolean CroMagScript_TryReplaceSplineItem(SplineItemType* itemPtr, int splineNum, int itemIndex);
void CroMagScript_OnCustomTrigger(ObjNode* trigger, ObjNode* who, Byte sideBits);


#endif

static inline bool CroMagScript_NativeRulesEnabled(void)
{
#ifdef PANGEA_ENABLE_SCRIPTING
	return !PangeaScript_RulesAreScriptControlled();
#else
	return true;
#endif
}
