#include "game.h"
#include "ScriptBespoke.h"
#include <assert.h>
#include <math.h>

PlayerInfoType gPlayerInfo;
Boolean gPlayerIsDead, gLevelCompleted, gNeedToReloadNextAmmoClip;
OGLSetupOutputType* gGameViewInfoPtr;
static int areaMode, fireCount, duelSide;
static PangeaScriptVector3 lastAim;

int GetBillyAreaMode(void) { return areaMode; }
short PlayEffect(short effect) { assert(effect == EFFECT_RELOAD); return -1; }
void SetSkeletonAnim(SkeletonObjDataType* skeleton, long animation) { skeleton->AnimNum = animation; }
void MorphToSkeletonAnim(SkeletonObjDataType* skeleton, long animation, float speed)
{
	assert(speed > 0);
	SetSkeletonAnim(skeleton, animation);
}
bool BillyScript_FireShootout(const PangeaScriptVector3* aim)
{
	assert(areaMode == BILLY_AREA_MODE_SHOOTOUT);
	if (aim) lastAim = *aim;
	fireCount++;
	return true;
}
bool BillyScript_FirePractice(const PangeaScriptVector3* aim)
{
	if (areaMode != BILLY_AREA_MODE_TARGET_PRACTICE) return false;
	if (aim) lastAim = *aim;
	fireCount++;
	return true;
}
bool BillyScript_FireDuel(int side) { duelSide = side; return side >= 0 && side <= 2; }

static void CheckActorModes(ObjNode* player, SkeletonDefType* definition)
{
	const struct { const char* name; int animation; int requiredMode; } modes[] = {
		{"stand", PLAYER_ANIM_STAND, -1},
		{"walk", PLAYER_ANIM_WALK, -2},
		{"draw", PLAYER_ANIM_DRAWSHOOT, BILLY_AREA_MODE_DUEL},
		{"drawLeft", PLAYER_ANIM_DRAWSHOOT2, BILLY_AREA_MODE_DUEL},
		{"drawThree", PLAYER_ANIM_DRAWSHOOT3, BILLY_AREA_MODE_DUEL},
		{"drawRight", PLAYER_ANIM_DRAWSHOOT4, BILLY_AREA_MODE_DUEL},
		{"run", PLAYER_ANIM_RUN, BILLY_AREA_MODE_STAMPEDE},
		{"jump", PLAYER_ANIM_STAMPEDEJUMP, BILLY_AREA_MODE_STAMPEDE},
		{"duck", PLAYER_ANIM_DUCK, BILLY_AREA_MODE_SHOOTOUT},
	};
	const int areas[] = {BILLY_AREA_MODE_DUEL, BILLY_AREA_MODE_SHOOTOUT, BILLY_AREA_MODE_STAMPEDE, BILLY_AREA_MODE_TARGET_PRACTICE};
	for (unsigned int area = 0; area < sizeof(areas) / sizeof(areas[0]); area++)
	{
		areaMode = areas[area];
		for (unsigned int index = 0; index < sizeof(modes) / sizeof(modes[0]); index++)
		{
			bool supported = modes[index].requiredMode == -1 || modes[index].requiredMode == areaMode
				|| (modes[index].requiredMode == -2 && areaMode != BILLY_AREA_MODE_STAMPEDE);
			player->Skeleton->AnimNum = 99;
			player->Flag[1] = player->Flag[2] = player->Flag[3] = true;
			PangeaScriptStatus status = BillyScript_SetActorMode(modes[index].name);
			assert(status == (supported ? PANGEA_SCRIPT_OK : PANGEA_SCRIPT_BAD_ARGUMENT));
			assert(player->Skeleton->AnimNum == (supported ? modes[index].animation : 99));
			assert(player->Flag[1] == !supported && player->Flag[2] == !supported && player->Flag[3] == !supported);
		}
	}
	assert(BillyScript_SetActorMode(NULL) == PANGEA_SCRIPT_BAD_ARGUMENT);
	assert(BillyScript_SetActorMode("unknown") == PANGEA_SCRIPT_BAD_ARGUMENT);
	definition->NumAnims = PLAYER_ANIM_STAND;
	assert(BillyScript_SetActorMode("stand") == PANGEA_SCRIPT_BAD_ARGUMENT);
	definition->NumAnims = 14;
	player->ScriptDeleteRequested = true;
	assert(BillyScript_SetActorMode("stand") == PANGEA_SCRIPT_BAD_ARGUMENT);
	player->ScriptDeleteRequested = false;
}

static void CheckFireArguments(void)
{
	PangeaScriptOperationRequest request = {.operation = PANGEA_SCRIPT_OP_FIRE};
	PangeaScriptOperationResult result;
	areaMode = BILLY_AREA_MODE_DUEL;
	const char* directions[] = {"forward", "left", "right"};
	for (int side = 0; side < 3; side++)
	{
		request.mode = directions[side];
		assert(BillyScript_RunOperation(&request, &result) == PANGEA_SCRIPT_OK && duelSide == side);
	}
	request.hasWeapon = true;
	assert(BillyScript_RunOperation(&request, &result) == PANGEA_SCRIPT_BAD_ARGUMENT);
	request.mode = NULL;
	request.weapon = -1;
	assert(BillyScript_RunOperation(&request, &result) == PANGEA_SCRIPT_BAD_ARGUMENT);
	request.weapon = 3;
	assert(BillyScript_RunOperation(&request, &result) == PANGEA_SCRIPT_BAD_ARGUMENT);
	request.hasWeapon = false;
	request.hasAim = true;
	request.aim = (PangeaScriptVector3){1, 0, 0};
	assert(BillyScript_RunOperation(&request, &result) == PANGEA_SCRIPT_BAD_ARGUMENT);
	areaMode = BILLY_AREA_MODE_SHOOTOUT;
	const PangeaScriptVector3 invalid[] = {{NAN, 0, 0}, {0, INFINITY, 0}, {0, 0, 0}, {1e-8f, 0, 0}};
	int initialFireCount = fireCount;
	for (unsigned int index = 0; index < sizeof(invalid) / sizeof(invalid[0]); index++)
	{
		request.aim = invalid[index];
		assert(BillyScript_RunOperation(&request, &result) == PANGEA_SCRIPT_BAD_ARGUMENT);
		assert(fireCount == initialFireCount);
	}
	request.aim = (PangeaScriptVector3){3, 0, 4};
	request.playerNum = 1;
	assert(BillyScript_RunOperation(&request, &result) == PANGEA_SCRIPT_BAD_ARGUMENT);
	request.playerNum = 0;
	assert(BillyScript_RunOperation(NULL, &result) == PANGEA_SCRIPT_BAD_ARGUMENT);
	assert(BillyScript_RunOperation(&request, NULL) == PANGEA_SCRIPT_BAD_ARGUMENT);
	assert(BillyScript_RunOperation(&request, &result) == PANGEA_SCRIPT_OK);
	assert(fireCount == initialFireCount + 1 && fabsf(lastAim.x - 0.6f) < 0.0001f);
}

int main(void)
{
	OGLSetupOutputType view = {0};
	SkeletonDefType definition = {.NumAnims = 14};
	SkeletonObjDataType skeleton = {.skeletonDefinition = &definition};
	ObjNode player = {.Skeleton = &skeleton, .CType = CTYPE_PLAYER, .Health = 0.3f};
	gGameViewInfoPtr = &view;
	gPlayerInfo.objNode = &player;
	gPlayerInfo.ammoCount = 20;
	PangeaScriptOperationResult result;
	PangeaScriptOperationRequest request = {.operation = PANGEA_SCRIPT_OP_FIRE, .hasAim = true, .aim = {0, 3, 4}};
	areaMode = BILLY_AREA_MODE_SHOOTOUT;
	assert(BillyScript_RunOperation(&request, &result) == PANGEA_SCRIPT_OK);
	assert(fireCount == 1 && fabsf(lastAim.y - 0.6f) < 0.0001f && fabsf(lastAim.z - 0.8f) < 0.0001f);
	request.aim = (PangeaScriptVector3){0};
	assert(BillyScript_RunOperation(&request, &result) == PANGEA_SCRIPT_BAD_ARGUMENT && fireCount == 1);
	request.hasAim = false;
	request.hasTarget = true;
	assert(BillyScript_RunOperation(&request, &result) == PANGEA_SCRIPT_BAD_ARGUMENT);
	request.hasTarget = false;
	request.operation = PANGEA_SCRIPT_OP_TRANSFORM;
	request.form = "jump";
	assert(BillyScript_RunOperation(&request, &result) == PANGEA_SCRIPT_BAD_ARGUMENT);
	areaMode = BILLY_AREA_MODE_STAMPEDE;
	request.hasAim = true;
	assert(BillyScript_RunOperation(&request, &result) == PANGEA_SCRIPT_BAD_ARGUMENT);
	request.hasAim = false;
	request.mode = "ignored";
	assert(BillyScript_RunOperation(&request, &result) == PANGEA_SCRIPT_BAD_ARGUMENT);
	request.mode = NULL;
	assert(BillyScript_RunOperation(&request, &result) == PANGEA_SCRIPT_OK && skeleton.AnimNum == PLAYER_ANIM_STAMPEDEJUMP);
	gPlayerIsDead = true;
	request.operation = PANGEA_SCRIPT_OP_RESPAWN;
	player.Delta.z = 200;
	assert(BillyScript_RunOperation(&request, &result) == PANGEA_SCRIPT_BAD_ARGUMENT && gPlayerIsDead);
	request.form = NULL;
	request.mode = "ignored";
	assert(BillyScript_RunOperation(&request, &result) == PANGEA_SCRIPT_BAD_ARGUMENT && gPlayerIsDead);
	request.mode = NULL;
	assert(BillyScript_RunOperation(&request, &result) == PANGEA_SCRIPT_OK);
	assert(!gPlayerIsDead && player.Health == 1 && player.Delta.z == 0 && skeleton.AnimNum == PLAYER_ANIM_RUN);
	areaMode = BILLY_AREA_MODE_SHOOTOUT;
	request.operation = PANGEA_SCRIPT_OP_RELOAD;
	assert(BillyScript_RunOperation(&request, &result) == PANGEA_SCRIPT_BAD_ARGUMENT);
	gNeedToReloadNextAmmoClip = true;
	request.hasAim = true;
	assert(BillyScript_RunOperation(&request, &result) == PANGEA_SCRIPT_BAD_ARGUMENT && gNeedToReloadNextAmmoClip);
	request.hasAim = false;
	request.mode = "ignored";
	assert(BillyScript_RunOperation(&request, &result) == PANGEA_SCRIPT_BAD_ARGUMENT && gNeedToReloadNextAmmoClip);
	request.mode = NULL;
	assert(BillyScript_RunOperation(&request, &result) == PANGEA_SCRIPT_OK && !gNeedToReloadNextAmmoClip);
	areaMode = BILLY_AREA_MODE_DUEL;
	request.operation = PANGEA_SCRIPT_OP_FIRE;
	request.hasWeapon = true;
	request.weapon = 2;
	assert(BillyScript_RunOperation(&request, &result) == PANGEA_SCRIPT_OK && duelSide == 2);
	gLevelCompleted = true;
	assert(BillyScript_RunOperation(&request, &result) == PANGEA_SCRIPT_BAD_ARGUMENT);
	PangeaScriptPlayerRelations relations;
	assert(BillyScript_GetRelations(0, &relations) && strcmp(relations.form, "billy") == 0);
	assert(!BillyScript_GetRelations(1, &relations));
	gLevelCompleted = false;
	areaMode = BILLY_AREA_MODE_TARGET_PRACTICE;
	gPlayerInfo.objNode = NULL;
	request.hasWeapon = false;
	assert(BillyScript_RunOperation(&request, &result) == PANGEA_SCRIPT_OK && fireCount == 2);
	request.operation = PANGEA_SCRIPT_OP_RESPAWN;
	assert(BillyScript_RunOperation(&request, &result) == PANGEA_SCRIPT_BAD_ARGUMENT);
	gPlayerInfo.objNode = &player;
	CheckActorModes(&player, &definition);
	CheckFireArguments();
	return 0;
}
