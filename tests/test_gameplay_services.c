#include "../shared/script/pangea_script_backend.h"

#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

typedef struct Actor { PangeaScriptVector3 position; float health, damage, opacity; } Actor;
static Actor gParent, gChild;
static PangeaScriptObjectHandle gParentHandle, gChildHandle;
static bool gBadInput, gBadTerrain, gBadOverlap;
static int gMutations;
static bool gSkeletonReady;
static int has_constructor(int type) { return type==8 || type==10; }
static bool skeleton_loaded(int type) { return type==3 && gSkeletonReady; }
static bool model_loaded(int group, int type) { return group==2 && type>=4 && type<=6 && gSkeletonReady; }
static double gFuel = 5;

static bool get_position(void* actor, PangeaScriptVector3* position) { *position = ((Actor*)actor)->position; return true; }
static bool set_position(void* actor, const PangeaScriptVector3* position) { ((Actor*)actor)->position = *position; return true; }
static bool set_health(void* actor, float value) { ((Actor*)actor)->health = value; gMutations++; return true; }
static bool set_damage(void* actor, float value) { ((Actor*)actor)->damage = value; gMutations++; return true; }
static bool set_opacity(void* actor, float value) { ((Actor*)actor)->opacity = value; return true; }
static bool get_opacity(void* actor, float* value) { *value = ((Actor*)actor)->opacity; return true; }
static bool get_health(void* actor, float* value) { *value = ((Actor*)actor)->health; return true; }
static int player_count(void) { return 2; }
static bool player_snapshot(int index, PangeaScriptPlayerSnapshot* output)
{
	if (index<0 || index>1) return false;
	*output=(PangeaScriptPlayerSnapshot){.object=gParentHandle,.active=true,.ai=index==1};
	return true;
}
static bool get_bounds(void* actor, PangeaScriptBounds* bounds)
{
	PangeaScriptVector3 position = ((Actor*)actor)->position;
	*bounds = (PangeaScriptBounds){{position.x-2,position.y-3,position.z-2},{position.x+2,position.y+4,position.z+2}};
	return true;
}
static bool joint_position(void* actor, int joint, PangeaScriptVector3* position)
{
	if (joint != 0) return false;
	*position = ((Actor*)actor)->position; position->y += 2;
	return true;
}
static bool input(int player, PangeaScriptInputSnapshot* output)
{
	if (player != 0) return false;
	*output = (PangeaScriptInputSnapshot){.actionCount = 1, .moveX = .5f};
	output->actions[0] = (PangeaScriptInputAction){.name = "fire", .held = true, .pressed = true};
	if (gBadInput) output->actionCount = PANGEA_SCRIPT_INPUT_ACTIONS + 1;
	return true;
}
static bool terrain(float x, float z, PangeaScriptTerrainSample* output)
{
	*output = (PangeaScriptTerrainSample){.height = x+z, .normal = {0,1,0}, .surfaceType = 2, .hasWater = true, .waterHeight = 4};
	if (gBadTerrain) output->height = NAN;
	return true;
}
static bool tile(float x, float y, PangeaScriptTileSample* output)
{
	(void)x; (void)y;
	*output = (PangeaScriptTileSample){.tileType = 7, .flags = 3, .solid = true};
	return true;
}
static bool overlap(const PangeaScriptBounds* bounds, unsigned int mask, PangeaScriptObjectHandle* results, int capacity, int* count)
{
	(void)bounds;
	assert(mask == 1 && capacity > 0);
	results[0] = gChildHandle;
	*count = gBadOverlap ? capacity+1 : 1;
	return true;
}
static bool get_state(int player, const char* key, PangeaScriptStateValue* output)
{
	if (player != 0 || strcmp(key,"fuel")) return false;
	*output = (PangeaScriptStateValue){.type = PANGEA_SCRIPT_STATE_NUMBER, .number = gFuel};
	return true;
}
static PangeaScriptStatus set_state(int player, const char* key, const PangeaScriptStateValue* value)
{
	if (player != 0 || strcmp(key,"fuel")) return PANGEA_SCRIPT_BAD_ARGUMENT;
	gFuel = value->number; gMutations++;
	return PANGEA_SCRIPT_OK;
}
static PangeaScriptStatus complete(int player, bool success)
{
	if (player != 0 || !success) return PANGEA_SCRIPT_INCOMPATIBLE_ITEM;
	gMutations++;
	return PANGEA_SCRIPT_OK;
}

static void test_boundaries(void)
{
	assert(PangeaScript_SetObjectScriptControlled(gChildHandle,true));
	assert(PangeaScript_ObjectIsScriptControlled(gChildHandle));
	assert(PangeaScript_SetObjectHealth(gChildHandle,2));
	assert(PangeaScript_SetObjectDamage(gChildHandle,3));
	assert(gChild.health == 2 && gChild.damage == 3);
	assert(!PangeaScript_SetObjectHealth(gChildHandle,NAN));
	assert(!PangeaScript_SetObjectDamage(gChildHandle,-1));
	assert(PangeaScript_SetObjectOpacity(gChildHandle, 0.5f) && gChild.opacity == 0.5f);
	assert(!PangeaScript_SetObjectOpacity(gChildHandle, NAN));
	assert(!PangeaScript_SetObjectOpacity(gChildHandle, -0.1f));
	assert(!PangeaScript_SetObjectOpacity(gChildHandle, 1.1f));
	PangeaScriptInputSnapshot actions;
	assert(PangeaScript_GetInput(0,&actions) && actions.actions[0].pressed);
	assert(!PangeaScript_GetInput(-1,&actions));
	gBadInput = true; assert(!PangeaScript_GetInput(0,&actions)); gBadInput = false;
	PangeaScriptTerrainSample sample;
	assert(PangeaScript_SampleTerrain(2,3,&sample) && sample.height == 5 && sample.waterHeight == 4);
	assert(!PangeaScript_SampleTerrain(NAN,3,&sample));
	gBadTerrain = true; assert(!PangeaScript_SampleTerrain(2,3,&sample)); gBadTerrain = false;
	PangeaScriptBounds bounds = {.min = {-1,-1,-1}, .max = {1,1,1}};
	PangeaScriptObjectHandle hits[2]; int count;
	assert(PangeaScript_OverlapBox(&bounds,"actors",hits,2,&count) && count == 1);
	assert(!PangeaScript_OverlapBox(&bounds,"unknown",hits,2,&count));
	gBadOverlap = true; assert(!PangeaScript_OverlapBox(&bounds,"actors",hits,2,&count)); gBadOverlap = false;
	bounds.min.x = 2; assert(!PangeaScript_OverlapBox(&bounds,"actors",hits,2,&count));
	PangeaScriptStateValue value = {.type = PANGEA_SCRIPT_STATE_NUMBER, .number = 8};
	assert(PangeaScript_SetState(0,"fuel",&value) == PANGEA_SCRIPT_OK && gFuel == 8);
	value.number = 11; assert(PangeaScript_SetState(0,"fuel",&value) == PANGEA_SCRIPT_BAD_ARGUMENT);
	value.type = PANGEA_SCRIPT_STATE_BOOLEAN; assert(PangeaScript_SetState(0,"fuel",&value) == PANGEA_SCRIPT_BAD_ARGUMENT);
	assert(PangeaScript_SetState(0,"readonly",&value) == PANGEA_SCRIPT_INCOMPATIBLE_ITEM);
	assert(PangeaScript_Complete(0,false) == PANGEA_SCRIPT_INCOMPATIBLE_ITEM);
}

static void test_attachments(void)
{
	PangeaScriptVector3 offset = {1,2,3};
	assert(PangeaScript_SetObjectScriptControlled(gChildHandle,false));
	assert(PangeaScript_AttachObject(gChildHandle,gParentHandle,0,&offset));
	assert(!PangeaScript_AttachObject(gParentHandle,gChildHandle,-1,&offset));
	assert(!PangeaScript_SetObjectScriptControlled(gChildHandle,false));
	PangeaScript_UpdateAttachments();
	assert(gChild.position.x == 11 && gChild.position.y == 24 && gChild.position.z == 33);
	assert(PangeaScript_DetachObject(gChildHandle));
	assert(!PangeaScript_ObjectIsScriptControlled(gChildHandle));
	assert(PangeaScript_AttachObject(gParentHandle,gChildHandle,-1,&offset));
	assert(PangeaScript_DetachObject(gParentHandle));
	assert(!PangeaScript_AttachObject(gChildHandle,gParentHandle,99,&offset));
}

static void test_lua(const PangeaScriptGameInfo* game)
{
	char error[1024] = {0}, source[4096];
	snprintf(source,sizeof(source),
		"local child={id=%d,generation=%u} local parent={id=%d,generation=%u} "
		"return {onFrame=function() "
		"assert(not pangea.level.rulesControlled()) "
		"assert(not pangea.level.setRulesControlled(1).ok) "
		"assert(not pangea.level.setRulesControlled('true').ok) "
		"assert(pangea.level.setRulesControlled(true).ok) "
		"assert(pangea.level.rulesControlled()) "
		"assert(pangea.level.setRulesControlled(false).ok) "
		"assert(not pangea.level.rulesControlled()) "
		"assert(pangea.input.get(0).actions.fire.pressed) "
		"assert(pangea.world.sampleTerrain(2,3).height==5) "
		"assert(pangea.world.sampleTile(1,2).solid) "
		"assert(#pangea.world.overlapBox({min={x=-1,y=-1,z=-1},max={x=1,y=1,z=1}},'actors')==1) "
		"assert(pangea.object.setScriptControlledResult(child,true).ok) "
		"assert(pangea.object.setHealthResult(child,4).ok) "
		"assert(pangea.object.setDamageResult(child,2).ok) "
		"assert(pangea.object.setOpacityResult(child,0.25).ok) "
		"assert(not pangea.object.setOpacityResult(child,2).ok) "
		"assert(not pangea.object.setOpacityResult(child,'0.5').ok) "
		"assert(pangea.object.setOpacity(child,1)) "
		"assert(pangea.object.scriptControlled(child)) "
		"assert(pangea.player.getState(0,'fuel')==8) "
		"assert(pangea.player.setState(0,'fuel',7).ok) "
		"assert(not pangea.player.setState(0,'fuel',11).ok) "
		"assert(pangea.object.attach(child,parent,{joint=-1,offset={x=1,y=0,z=0}}).ok) "
		"assert(pangea.object.detach(child).ok) "
		"assert(pangea.level.complete(0,true).ok) end}",
		gChildHandle.id,gChildHandle.generation,gParentHandle.id,gParentHandle.generation);
	PangeaScriptBackend* backend = PangeaScriptBackend_Create(game);
	assert(backend);
	PangeaScriptStatus status = PangeaScriptBackend_Load(backend,source,error,sizeof(error));
	assert(status == PANGEA_SCRIPT_OK);
	PangeaScriptFrameContext frame = {.deltaSeconds = .1f};
	status = PangeaScriptBackend_CallFrameHook(backend,&frame,error,sizeof(error));
	if (status != PANGEA_SCRIPT_OK) fprintf(stderr,"Lua gameplay test failed: %s\n",error);
	assert(status == PANGEA_SCRIPT_OK);
	PangeaScriptBackend_Destroy(backend);
}

static void test_control_services(const PangeaScriptGameInfo* game)
{
	assert(PangeaScript_SetObjectOpacity(gChildHandle, .35f));
	bool originalControl = PangeaScript_ObjectIsScriptControlled(gChildHandle);
	uint32_t token = PangeaScript_AcquireObjectControl(gChildHandle);
	assert(token && !PangeaScript_AcquireObjectControl(gChildHandle));
	assert(!PangeaScript_SetObjectScriptControlled(gChildHandle, false));
	assert(!PangeaScript_ReleaseObjectControl(gChildHandle, token + 1));
	assert(PangeaScript_SetObjectOpacity(gChildHandle, .9f));
	assert(PangeaScript_ReleaseObjectControl(gChildHandle, token));
	assert(fabsf(gChild.opacity-.35f)<.001f && PangeaScript_ObjectIsScriptControlled(gChildHandle)==originalControl);
	assert(!PangeaScript_HasObjectControl(gChildHandle, token));
	PangeaScriptBounds bounds; PangeaScriptVector3 offset;
	assert(PangeaScript_GetObjectGeometry(gChildHandle, &bounds, &offset));
	assert(bounds.min.y == -3 && offset.y == 3);
	assert(!strcmp(PangeaScript_GetObjectLifeState(gChildHandle), "alive"));
	PangeaScript_MarkObjectDead(gChildHandle);
	assert(!strcmp(PangeaScript_GetObjectLifeState(gChildHandle), "dead"));
	assert(PangeaScript_SetObjectHealth(gChildHandle, 2));
	char source[2048], error[1024] = {0};
	snprintf(source, sizeof(source),
		"local h={id=%d,generation=%u} return {onFrame=function() "
		"local resources=require('pangea.resources') assert(resources==pangea.resources) "
		"local group,status=resources.create() assert(group and status.ok) "
		"assert(group:control(h).ok) assert(pangea.object.setOpacityResult(h,.8).ok) "
		"assert(pangea.object.capabilities(h).opacity) assert(pangea.object.geometry(h).groundOffset.y==3) "
		"assert(pangea.object.lifeState(h)=='alive') "
		"assert(not pangea.spawn.nativeResult(nil,{}).ok) "
		"assert(not pangea.spawn.scriptedResult(nil,{}).ok) "
		"end}", gChildHandle.id, gChildHandle.generation);
	PangeaScriptBackend* backend = PangeaScriptBackend_Create(game);
	assert(backend && PangeaScriptBackend_Load(backend, source, error, sizeof(error)) == PANGEA_SCRIPT_OK);
	PangeaScriptFrameContext frame = {.deltaSeconds=.1f};
	assert(PangeaScriptBackend_CallFrameHook(backend, &frame, error, sizeof(error)) == PANGEA_SCRIPT_OK);
	assert(fabsf(gChild.opacity-.8f)<.001f);
	PangeaScriptBackend_ResetObjectStates(backend);
	assert(fabsf(gChild.opacity-.35f)<.001f && PangeaScript_ObjectIsScriptControlled(gChildHandle)==originalControl);
	PangeaScriptBackend_Destroy(backend);
}

static void test_network_and_stale(void)
{
	int mutations = gMutations;
	assert(PangeaScript_SetRulesScriptControlled(true) == PANGEA_SCRIPT_OK);
	PangeaScript_SetNetworkedMode(true);
	assert(PangeaScript_SetRulesScriptControlled(false) != PANGEA_SCRIPT_OK);
	assert(PangeaScript_RulesAreScriptControlled());
	PangeaScriptStateValue value = {.type = PANGEA_SCRIPT_STATE_NUMBER, .number = 6};
	assert(!PangeaScript_SetObjectHealth(gChildHandle,1));
	assert(!PangeaScript_SetObjectOpacity(gChildHandle, 0.5f));
	assert(!PangeaScript_SetObjectScriptControlled(gChildHandle,false));
	assert(PangeaScript_SetState(0,"fuel",&value) != PANGEA_SCRIPT_OK);
	assert(PangeaScript_Complete(0,true) != PANGEA_SCRIPT_OK);
	assert(gMutations == mutations);
	PangeaScript_SetNetworkedMode(false);
	assert(PangeaScript_SetRulesScriptControlled(false) == PANGEA_SCRIPT_OK);
	assert(!PangeaScript_RulesAreScriptControlled());
	PangeaScriptVector3 offset = {0};
	assert(PangeaScript_AttachObject(gChildHandle,gParentHandle,-1,&offset));
	PangeaScript_UnregisterObject(gParentHandle);
	PangeaScriptObjectNotice notice;
	bool removed=false;
	while (PangeaScript_PollObjectNotice(&notice))
		if (notice.object.id==gParentHandle.id && notice.object.generation==gParentHandle.generation)
		{
			assert(!notice.death && !strcmp(notice.reason,"unknown"));
			removed=true;
		}
	assert(removed);
	PangeaScript_UpdateAttachments();
	assert(!PangeaScript_AttachObject(gChildHandle,gParentHandle,-1,&offset));
	assert(!PangeaScript_SetObjectHealth(gParentHandle,1));
	assert(!PangeaScript_SetObjectOpacity(gParentHandle, 0.5f));
}

static void test_encounter_services(const PangeaScriptGameInfo* game)
{
	char error[1024]={0},source[4096];
	snprintf(source,sizeof(source),
		"local p=require('pangea') return {onFrame=function(ctx) "
		"assert(#p.player.list({kind='localHuman'})==1,'local player discovery') "
		"assert(#p.player.list({kind='ai'})==1 and p.player.get(1).ai and not p.player.get(1).localPlayer) "
		"assert(p.player.get(0).human and p.player.get(0).viewport==0) "
		"local state=p.level.state() state.phase='ready' state.nested={score=3} "
		"p.level.captureCheckpoint() state.phase='changed' state.nested.score=99 "
		"assert(p.level.restoreCheckpoint() and state.phase=='ready' and state.nested.score==3,'level checkpoint') "
		"local from,to={x=-10,y=0,z=0},{x=10,y=0,z=0} "
		"local hit=p.spatial.crossing(from,to,{kind='sphere',center={x=0,y=0,z=0},radius=1}) "
		"assert(hit.ok and hit.crossed and math.abs(hit.fraction-.45)<.001) "
		"hit=p.spatial.crossing(from,to,{kind='box',min={x=-1,y=-1,z=-1},max={x=1,y=1,z=1}}) "
		"assert(hit.ok and hit.crossed and math.abs(hit.fraction-.45)<.001) "
		"hit=p.spatial.crossing(from,to,{kind='checkpoint',center={x=0,y=0,z=0},normal={x=1,y=0,z=0},radius=2}) "
		"assert(hit.ok and hit.crossed and hit.fraction==.5) "
		"assert(not p.spatial.crossing(to,from,{kind='checkpoint',center={x=0,y=0,z=0},normal={x=1,y=0,z=0},radius=2}).crossed) "
		"local placed=p.spatial.findGround({{x=100,y=0,z=100}},{halfExtents={x=2,y=1,z=2},category='actors',ignore={id=%d,generation=%u}}) "
		"assert(placed.ok and placed.position.y==204,placed.message) "
		"assert(not p.spatial.findGround({{x=0,y=0,z=0}}).ok) "
		"local group=assert(p.resources.create({scope='level',checkpoint='retain'})) "
		"local objective=p.ui.objective('owned',{text='Owned by level',current=0,total=1}) "
		"if objective.ok then assert(group:hud(objective.handle).ok,'HUD ownership') end "
		"assert(group:clear().ok,'group cleanup') "
		"if objective.ok then assert(not p.ui.isActive(objective.handle),'HUD cleanup') end "
		"assert(not p.spawn.canSpawn('unregistered').ok) "
		"local preflight=p.spawn.canSpawn('test.enemy') "
		"assert(preflight.constructor and preflight.spawnable==(ctx.frameNum==2),'asset readiness') "
		"assert(p.spawn.canSpawn(8).spawnable==preflight.spawnable,'numeric alias readiness') "
		"assert(p.spawn.canSpawn('test.no-constructor').reason=='no-constructor') "
		"local model=p.spawn.canSpawn('test.models') assert(model.spawnable==(ctx.frameNum==2),'model readiness') "
		"assert(model.reason==(ctx.frameNum==2 and 'ready' or 'missing-model')) "
		"assert(p.spawn.canSpawn(10).spawnable==model.spawnable,'numeric model alias readiness') "
		"end}",gChildHandle.id,gChildHandle.generation);
	PangeaScriptBackend* backend=PangeaScriptBackend_Create(game);
	assert(backend && PangeaScriptBackend_Load(backend,source,error,sizeof(error))==PANGEA_SCRIPT_OK);
	PangeaScriptFrameContext frame={.deltaSeconds=.1f,.levelNum=2,.frameNum=1};
	PangeaScriptStatus status=PangeaScriptBackend_CallFrameHook(backend,&frame,error,sizeof(error));
	if (status!=PANGEA_SCRIPT_OK) fprintf(stderr,"encounter services: %s\n",error);
	assert(status==PANGEA_SCRIPT_OK);
	gSkeletonReady=true;
	frame.frameNum=2;
	assert(PangeaScriptBackend_CallFrameHook(backend,&frame,error,sizeof(error))==PANGEA_SCRIPT_OK);
	PangeaScriptBackend_Destroy(backend);
}

static void test_immediate_death_and_removal(void)
{
	PangeaScriptObjectNotice event;
	while (PangeaScript_PollObjectNotice(&event)) {}
	PangeaScript_MarkObjectDead(gChildHandle);
	assert(PangeaScript_UnregisterObject(gChildHandle));
	assert(PangeaScript_PollObjectNotice(&event) && event.death && !strcmp(event.reason,"killed"));
	assert(PangeaScript_PollObjectNotice(&event) && !event.death && !strcmp(event.reason,"killed"));
	assert(!PangeaScript_PollObjectNotice(&event));
}

#include "test_encounter_reliability.inc"

int main(void)
{
	const PangeaScriptStateField fields[] = {{"fuel",PANGEA_SCRIPT_STATE_NUMBER,true,0,10,true},{"readonly",PANGEA_SCRIPT_STATE_BOOLEAN,false,0,0,true}};
	const PangeaScriptCollisionCategory categories[] = {{"actors",1}};
	const PangeaScriptGameplayOps gameplay = {.getInput = input, .sampleTerrain = terrain, .sampleTile = tile, .overlapBox = overlap,
		.collisionCategories = categories, .collisionCategoryCount = 1, .getState = get_state, .setState = set_state,
		.stateFields = fields, .stateFieldCount = 2, .complete = complete};
	const PangeaScriptGameInfo game = {.gameId = "OttoMatic-Android", .gameName = "Gameplay services", .gameplay = &gameplay,
		.getPlayerCount=player_count,.getPlayer=player_snapshot,.hasNativeConstructor=has_constructor,.isSkeletonLoaded=skeleton_loaded,.isModelLoaded=model_loaded};
	assert(PangeaScript_Init(&game) == PANGEA_SCRIPT_OK);
	const PangeaScriptNativeActorRequirements requirements={3,2};
	const PangeaScriptNativeItem items[]={
		{.id="test.enemy",.nativeType=8,.category="enemy",.dependencySummary="Test skeleton in level 2",.actorRequirements=&requirements},
		{.id="test.no-constructor",.nativeType=9,.category="terrain",.dependencySummary="No terrain constructor"},
		{.id="test.models",.nativeType=10,.category="pickup",.dependencySummary="Test global model range",.modelRequirements=(const PangeaScriptNativeModelRequirement[]){{2,4,6}},.modelRequirementCount=1},
	};
	assert(PangeaScript_RegisterNativeItems(items,3)==PANGEA_SCRIPT_OK);
	const PangeaScriptObjectOps ops = {.getPosition = get_position, .setPosition = set_position, .getBounds = get_bounds, .getHealth = get_health, .setHealth = set_health, .setDamage = set_damage, .setOpacity = set_opacity, .getOpacity = get_opacity, .getJointPosition = joint_position};
	gParent.position = (PangeaScriptVector3){10,20,30};
	PangeaScriptObjectRegistration registration = {.nativeObject = &gParent, .ops = &ops, .objectType = "parent", .capabilityLevel = PANGEA_SCRIPT_CAPABILITY_FULL};
	assert(PangeaScript_RegisterObject(&registration,&gParentHandle) == PANGEA_SCRIPT_OK);
	registration.nativeObject = &gChild; registration.objectType = "child";
	const char* tags[] = {"enemy"}; registration.tags = tags; registration.tagCount = 1;
	assert(PangeaScript_RegisterObject(&registration,&gChildHandle) == PANGEA_SCRIPT_OK);
	test_boundaries(); test_attachments(); test_control_services(&game); test_lua(&game); test_encounter_services(&game); test_encounter_reliability(&game); test_network_and_stale(); test_immediate_death_and_removal();
	assert(PangeaScript_SetRulesScriptControlled(true) == PANGEA_SCRIPT_OK);
	assert(PangeaScript_RulesAreScriptControlled());
	PangeaScript_Shutdown();
	assert(!PangeaScript_RulesAreScriptControlled());
	puts("Gameplay service tests passed");
	return 0;
}
