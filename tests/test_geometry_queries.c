#include "../shared/script/pangea_script_backend.h"

#include <assert.h>
#include <math.h>
#include <stdio.h>

typedef struct Collider { PangeaScriptBounds bounds; bool available; } Collider;
static Collider gNear, gFar, gMover;
static PangeaScriptObjectHandle gNearHandle, gFarHandle, gMoverHandle;
static bool gOverflow;
static bool gWorldEnabled;
static bool gDense;
static int gMalformedWorld;
static PangeaScriptBounds gQueriedBounds;

static bool get_position(void* collider, PangeaScriptVector3* output)
{
	Collider* object = collider;
	*output = (PangeaScriptVector3){(object->bounds.min.x+object->bounds.max.x)*.5f,
		(object->bounds.min.y+object->bounds.max.y)*.5f,(object->bounds.min.z+object->bounds.max.z)*.5f};
	return true;
}

static bool set_position(void* collider, const PangeaScriptVector3* position)
{
	Collider* object = collider;
	PangeaScriptVector3 old;
	get_position(collider,&old);
	object->bounds.min.x += position->x-old.x; object->bounds.max.x += position->x-old.x;
	object->bounds.min.y += position->y-old.y; object->bounds.max.y += position->y-old.y;
	object->bounds.min.z += position->z-old.z; object->bounds.max.z += position->z-old.z;
	return true;
}

static bool get_bounds(void* collider, PangeaScriptBounds* output)
{
	Collider* object = collider;
	*output = object->bounds;
	return object->available;
}

static bool overlap(const PangeaScriptBounds* bounds, unsigned int mask, PangeaScriptObjectHandle* output, int capacity, int* count)
{
	assert(mask == 1 && (capacity == PANGEA_SCRIPT_OBJECT_CAPACITY + 1 || capacity == 65));
	gQueriedBounds = *bounds;
	if (gOverflow)
	{
		for (int i = 0; i < capacity; i++) output[i] = gNearHandle;
		*count = capacity;
	}
	else
	{
		if (gDense) {
			int total=capacity<128 ? capacity : 128;
			for (int i = 0; i < total; i++) output[i] = i == 127 ? gNearHandle : gFarHandle;
			*count = total;
			return true;
		}
		output[0] = gFarHandle; output[1] = gNearHandle;
		*count = 2;
	}
	return true;
}

static bool close_float(float actual, float expected) { return fabsf(actual-expected) < .00001f; }

static bool visit_world(const PangeaScriptBounds* bounds, PangeaScriptSurface surface, PangeaScriptGeometryVisitor visitor, void* context)
{
	(void)bounds;
	if (!gWorldEnabled) return true;
	if (gMalformedWorld==3) return false;
	if (gMalformedWorld==4)
	{
		PangeaScriptTriangle partial={.vertices={{-20,0,-20},{20,0,-20},{20,0,20}},.surface=PANGEA_SCRIPT_SURFACE_TERRAIN};
		visitor(&partial,context);
		return false;
	}
	if (gMalformedWorld) {
		PangeaScriptTriangle invalid = {.surface = PANGEA_SCRIPT_SURFACE_TERRAIN};
		if (gMalformedWorld == 1) invalid.vertices[0].x = NAN;
		for (int i = 0; i < 131073; i++) if (!visitor(&invalid,context)) return false;
		return true;
	}
	const PangeaScriptTriangle floor[2] = {
		{.vertices = {{-20,0,-20},{20,0,-20},{20,0,20}}, .surface = PANGEA_SCRIPT_SURFACE_TERRAIN},
		{.vertices = {{-20,0,-20},{20,0,20},{-20,0,20}}, .surface = PANGEA_SCRIPT_SURFACE_TERRAIN},
	};
	const PangeaScriptTriangle fence[2] = {
		{.vertices = {{5,-3,-20},{5,6,-20},{5,6,20}}, .surface = PANGEA_SCRIPT_SURFACE_FENCE},
		{.vertices = {{5,-3,-20},{5,6,20},{5,-3,20}}, .surface = PANGEA_SCRIPT_SURFACE_FENCE},
	};
	for (int i = 0; i < 2; i++) {
		if (surface != PANGEA_SCRIPT_SURFACE_FENCE && !visitor(&floor[i],context)) return false;
		if (surface != PANGEA_SCRIPT_SURFACE_TERRAIN && !visitor(&fence[i],context)) return false;
	}
	return true;
}

static void test_world_surfaces(void)
{
	gWorldEnabled = true;
	PangeaScriptCollisionHit hit;
	PangeaScriptVector3 start = {0,10,0}, end = {0,-10,0};
	assert(PangeaScript_Raycast(&start,&end,"terrain",(PangeaScriptObjectHandle){0},&hit));
	assert(hit.surface == PANGEA_SCRIPT_SURFACE_TERRAIN && !hit.object.id && close_float(hit.fraction,.5f) && hit.normal.y == 1);
	start = (PangeaScriptVector3){0,2,0}; end = (PangeaScriptVector3){10,2,0};
	assert(PangeaScript_Raycast(&start,&end,"fence",(PangeaScriptObjectHandle){0},&hit));
	assert(hit.surface == PANGEA_SCRIPT_SURFACE_FENCE && close_float(hit.fraction,.5f) && hit.normal.x == -1);
	PangeaScriptBounds box = {.min = {-1,1,-1},.max = {1,3,1}};
	PangeaScriptVector3 delta = {0,-4,0};
	assert(PangeaScript_SweepBox(&box,&delta,"terrain",(PangeaScriptObjectHandle){0},&hit));
	assert(hit.surface == PANGEA_SCRIPT_SURFACE_TERRAIN && close_float(hit.fraction,.25f) && hit.normal.y == 1);
	box.min.y = 0; box.max.y = 2; delta = (PangeaScriptVector3){1,0,0};
	assert(PangeaScript_SweepBox(&box,&delta,"terrain",(PangeaScriptObjectHandle){0},&hit) && hit.surface == PANGEA_SCRIPT_SURFACE_NONE);
	PangeaScriptTriangle edge = {.vertices = {{0,0,0},{10,0,0},{10,0,10}}, .surface = PANGEA_SCRIPT_SURFACE_TERRAIN, .oneSided = true};
	start = (PangeaScriptVector3){5,-2,5}; delta = (PangeaScriptVector3){0,4,0};
	assert(PangeaScript_IntersectTriangle(&start,&delta,NULL,&edge,&hit));
	start.y = 2; delta.y = -4;
	assert(!PangeaScript_IntersectTriangle(&start,&delta,NULL,&edge,&hit));
	gWorldEnabled = false;
}

static void test_invalid_world_queries(void)
{
	gWorldEnabled = true;
	PangeaScriptVector3 origin = {0,10,0}, end = {0,-10,0}, delta = {0,-20,0};
	PangeaScriptCollisionHit hit;
	for (int mode = 1; mode <= 2; mode++) {
		gMalformedWorld = mode;
		PangeaScriptStatus expected=mode==1 ? PANGEA_SCRIPT_RUNTIME_ERROR : PANGEA_SCRIPT_BUDGET_EXCEEDED;
		assert(PangeaScript_RaycastResult(&origin,&end,"terrain",(PangeaScriptObjectHandle){0},&hit)==expected);
		assert(hit.surface==PANGEA_SCRIPT_SURFACE_NONE);
	}
	PangeaScriptVector3 before,after;
	get_position(&gMover,&before);
	PangeaScriptKinematicResult moved;
	assert(PangeaScript_MoveKinematic(gMoverHandle,&delta,"terrain",&moved)==PANGEA_SCRIPT_BUDGET_EXCEEDED);
	get_position(&gMover,&after);
	assert(before.x==after.x && before.y==after.y && before.z==after.z);
	gMalformedWorld = 0;
	PangeaScriptTriangle triangle = {.vertices = {{-10,0,-10},{10,0,-10},{0,0,10}},.surface = PANGEA_SCRIPT_SURFACE_TERRAIN};
	PangeaScriptVector3 invalidHalf = {-1,1,1};
	assert(!PangeaScript_IntersectTriangle(NULL,&delta,NULL,&triangle,&hit));
	assert(!PangeaScript_IntersectTriangle(&origin,&delta,&invalidHalf,&triangle,&hit));
	triangle.vertices[0].x = NAN;
	assert(!PangeaScript_IntersectTriangle(&origin,&delta,NULL,&triangle,&hit));
	gWorldEnabled = false;
}

static void test_dense_queries(void)
{
	gDense = true;
	PangeaScriptVector3 from = {0}, to = {10,0,0};
	PangeaScriptCollisionHit hit;
	assert(PangeaScript_Raycast(&from,&to,"solid",(PangeaScriptObjectHandle){0},&hit));
	assert(hit.object.id == gNearHandle.id && close_float(hit.fraction,.2f));
	gDense = false;
}

static void test_world_kinematic(void)
{
	gWorldEnabled = true;
	gMover.bounds = (PangeaScriptBounds){.min = {-.5f,2,-.5f},.max = {.5f,3,.5f}};
	PangeaScriptVector3 delta = {2,-10,0};
	PangeaScriptKinematicResult result;
	assert(PangeaScript_MoveKinematic(gMoverHandle,&delta,"terrain",&result) == PANGEA_SCRIPT_OK);
	assert(result.contactCount >= 1 && result.contacts[0].surface == PANGEA_SCRIPT_SURFACE_TERRAIN);
	assert(result.position.y >= .5f && result.position.y < .51f && fabsf(result.position.x-2) < .01f);
	gWorldEnabled = false;
}

static void test_rays(void)
{
	PangeaScriptVector3 from = {0,0,0}, to = {10,0,0};
	PangeaScriptCollisionHit hit;
	assert(PangeaScript_Raycast(&from,&to,"solid",(PangeaScriptObjectHandle){0},&hit));
	assert(hit.object.id == gNearHandle.id && close_float(hit.fraction,.2f));
	assert(hit.position.x == 2 && hit.normal.x == -1);
	assert(gQueriedBounds.min.x == 0 && gQueriedBounds.max.x == 10);
	assert(PangeaScript_Raycast(&from,&to,"solid",gNearHandle,&hit));
	assert(hit.object.id == gFarHandle.id && close_float(hit.fraction,.6f));
	assert(PangeaScript_Raycast(&to,&from,"solid",(PangeaScriptObjectHandle){0},&hit));
	assert(hit.object.id == gFarHandle.id && close_float(hit.fraction,.3f) && hit.normal.x == 1);
	from.y = 3; to.y = 3;
	assert(PangeaScript_Raycast(&from,&to,"solid",(PangeaScriptObjectHandle){0},&hit) && hit.object.id == 0);
	from = (PangeaScriptVector3){2.5f,0,0}; to = (PangeaScriptVector3){10,0,0};
	assert(PangeaScript_Raycast(&from,&to,"solid",(PangeaScriptObjectHandle){0},&hit));
	assert(hit.object.id == gNearHandle.id && hit.fraction == 0);
	from.x = NAN;
	assert(!PangeaScript_Raycast(&from,&to,"solid",(PangeaScriptObjectHandle){0},&hit));
}

static void test_sweeps(void)
{
	PangeaScriptBounds bounds = {.min = {-.5f,-.5f,-.5f}, .max = {.5f,.5f,.5f}};
	PangeaScriptVector3 delta = {10,0,0};
	PangeaScriptCollisionHit hit;
	assert(PangeaScript_SweepBox(&bounds,&delta,"solid",(PangeaScriptObjectHandle){0},&hit));
	assert(hit.object.id == gNearHandle.id && close_float(hit.fraction,.15f));
	assert(close_float(hit.position.x,1.5f) && hit.normal.x == -1);
	assert(gQueriedBounds.min.x == -.5f && gQueriedBounds.max.x == 10.5f);
	bounds.min.x = 1; bounds.max.x = 2;
	delta = (PangeaScriptVector3){-1,0,0};
	assert(PangeaScript_SweepBox(&bounds,&delta,"solid",(PangeaScriptObjectHandle){0},&hit) && hit.object.id == 0);
	delta = (PangeaScriptVector3){0,1,0};
	assert(PangeaScript_SweepBox(&bounds,&delta,"solid",(PangeaScriptObjectHandle){0},&hit) && hit.object.id == 0);
	delta = (PangeaScriptVector3){1,0,0};
	assert(PangeaScript_SweepBox(&bounds,&delta,"solid",(PangeaScriptObjectHandle){0},&hit));
	assert(hit.object.id == gNearHandle.id && hit.fraction == 0);
	bounds.min.x = 5; bounds.max.x = 4;
	assert(!PangeaScript_SweepBox(&bounds,&delta,"solid",(PangeaScriptObjectHandle){0},&hit));
}

static void test_2d_and_diagonal(void)
{
	gNear.bounds = (PangeaScriptBounds){.min = {2,2,0}, .max = {3,3,0}};
	gFar.bounds.min.z = gFar.bounds.max.z = 0;
	PangeaScriptVector3 from = {0,0,0}, to = {10,10,0};
	PangeaScriptCollisionHit hit;
	assert(PangeaScript_Raycast(&from,&to,"solid",(PangeaScriptObjectHandle){0},&hit));
	assert(hit.object.id == gNearHandle.id && close_float(hit.fraction,.2f));
	PangeaScriptBounds bounds = {.min = {-.5f,-.5f,0}, .max = {.5f,.5f,0}};
	assert(PangeaScript_SweepBox(&bounds,&to,"solid",(PangeaScriptObjectHandle){0},&hit));
	assert(hit.object.id == gNearHandle.id && close_float(hit.fraction,.15f));
	assert(close_float(hit.position.y,1.5f));
}

static void test_incomplete_queries(void)
{
	PangeaScriptVector3 from = {0}, to = {10,0,0};
	PangeaScriptCollisionHit hit;
	gOverflow = true;
	assert(PangeaScript_RaycastResult(&from,&to,"solid",(PangeaScriptObjectHandle){0},&hit)==PANGEA_SCRIPT_BUDGET_EXCEEDED);
	gOverflow = false;
	gNear.available = false;
	assert(PangeaScript_RaycastResult(&from,&to,"solid",(PangeaScriptObjectHandle){0},&hit)==PANGEA_SCRIPT_RUNTIME_ERROR);
	assert(hit.surface==PANGEA_SCRIPT_SURFACE_NONE);
	gNear.available = true;
	gNear.bounds.min.x = NAN;
	assert(!PangeaScript_Raycast(&from,&to,"solid",(PangeaScriptObjectHandle){0},&hit));
	assert(!PangeaScript_Raycast(&from,&to,"unknown",(PangeaScriptObjectHandle){0},&hit));
}

static void test_kinematic_movement(void)
{
	PangeaScriptVector3 delta = {10,2,0};
	PangeaScriptKinematicResult result;
	assert(PangeaScript_MoveKinematic(gMoverHandle,&delta,"solid",&result) == PANGEA_SCRIPT_INCOMPATIBLE_ITEM);
	assert(PangeaScript_SetObjectScriptControlled(gMoverHandle,true));
	assert(PangeaScript_MoveKinematic(gMoverHandle,&delta,"solid",&result) == PANGEA_SCRIPT_OK);
	assert(result.position.x <= 1.5f && result.position.x > 1.49f);
	assert(fabsf(result.position.y-2) < .001f && result.contactCount >= 1);
	PangeaScriptVector3 previous = result.position;
	gOverflow = true;
	assert(PangeaScript_MoveKinematic(gMoverHandle,&delta,"solid",&result) == PANGEA_SCRIPT_BUDGET_EXCEEDED);
	gOverflow = false;
	PangeaScriptVector3 actual;
	get_position(&gMover,&actual);
	assert(close_float(actual.x,previous.x) && close_float(actual.y,previous.y));
	assert(PangeaScript_MoveKinematic(gMoverHandle,&delta,"unknown",&result) != PANGEA_SCRIPT_OK);
	get_position(&gMover,&actual);
	assert(close_float(actual.x,previous.x) && close_float(actual.y,previous.y));
}

static void test_lua_geometry(const PangeaScriptGameInfo* game)
{
	gMover.bounds = (PangeaScriptBounds){.min = {-.5f,-.5f,-.5f}, .max = {.5f,.5f,.5f}};
	char source[2048], error[1024] = {0};
	snprintf(source,sizeof(source),
		"local mover={id=%d,generation=%u} return {onFrame=function() "
		"local hit=pangea.world.raycast({x=0,y=0,z=0},{x=10,y=0,z=0},'solid') "
		"assert(hit and math.abs(hit.fraction-.2)<.00001 and hit.normal.x==-1) "
		"assert(pangea.world.raycast({x=0,y=3,z=0},{x=10,y=3,z=0},'solid')==nil) "
		"local swept=pangea.world.sweepBox(pangea.object.bounds(mover),{x=10,y=0,z=0},'solid',mover) "
		"assert(swept and math.abs(swept.fraction-.15)<.00001) "
		"assert(pangea.object.setScriptControlled(mover,true)) "
		"local moved=pangea.object.moveKinematic(mover,{x=10,y=2,z=0},'solid') "
		"assert(moved.ok and moved.position.x<=1.5 and #moved.contacts>=1) end}",
		gMoverHandle.id,gMoverHandle.generation);
	PangeaScriptBackend* backend = PangeaScriptBackend_Create(game);
	assert(backend);
	assert(PangeaScriptBackend_Load(backend,source,error,sizeof(error)) == PANGEA_SCRIPT_OK);
	PangeaScriptFrameContext frame = {.deltaSeconds = .1f};
	PangeaScriptStatus status = PangeaScriptBackend_CallFrameHook(backend,&frame,error,sizeof(error));
	if (status != PANGEA_SCRIPT_OK) fprintf(stderr,"Lua geometry failed: %s\n",error);
	assert(status == PANGEA_SCRIPT_OK);
	PangeaScriptBackend_Destroy(backend);
}

static void test_lua_world_geometry(const PangeaScriptGameInfo* game)
{
	gWorldEnabled = true;
	char error[1024] = {0};
	PangeaScriptBackend* backend = PangeaScriptBackend_Create(game);
	const char* source = "return {onFrame=function() "
		"local hit=pangea.world.raycast({x=0,y=10,z=0},{x=0,y=-10,z=0},'terrain') "
		"assert(hit and hit.surface=='terrain' and hit.object==nil and hit.normal.y==1 and hit.fraction==.5) "
		"local fence=pangea.world.raycast({x=0,y=2,z=0},{x=10,y=2,z=0},'fence') "
		"assert(fence and fence.surface=='fence' and fence.object==nil) end}";
	assert(backend && PangeaScriptBackend_Load(backend,source,error,sizeof(error)) == PANGEA_SCRIPT_OK);
	PangeaScriptFrameContext frame = {.deltaSeconds = .1f};
	assert(PangeaScriptBackend_CallFrameHook(backend,&frame,error,sizeof(error)) == PANGEA_SCRIPT_OK);
	PangeaScriptBackend_Destroy(backend);
	gWorldEnabled = false;
}

static void run_lua_query_check(const PangeaScriptGameInfo* game, const char* assertions)
{
	char source[4096], error[1024]={0};
	snprintf(source,sizeof(source),"return {onFrame=function() %s end}",assertions);
	PangeaScriptBackend* backend=PangeaScriptBackend_Create(game);
	assert(backend && PangeaScriptBackend_Load(backend,source,error,sizeof(error))==PANGEA_SCRIPT_OK);
	PangeaScriptFrameContext frame={.deltaSeconds=.1f};
	PangeaScriptStatus status=PangeaScriptBackend_CallFrameHook(backend,&frame,error,sizeof(error));
	if (status!=PANGEA_SCRIPT_OK) fprintf(stderr,"Lua query status failed: %s\n",error);
	assert(status==PANGEA_SCRIPT_OK);
	PangeaScriptBackend_Destroy(backend);
}

static void test_lua_query_status(const PangeaScriptGameInfo* game)
{
	run_lua_query_check(game,
		"local a={x=0,y=3,z=0} local b={x=10,y=3,z=0} "
		"local hit,status=pangea.world.raycast(a,b,'solid') assert(hit==nil and status.ok and status.reason=='ok') "
		"hit,status=pangea.world.raycast(a,b,'missing') assert(hit==nil and not status.ok and status.reason=='bad-argument') "
		"hit,status=pangea.world.sweepBox({},b,'solid') assert(hit==nil and status.reason=='bad-argument') "
		"hit,status=pangea.world.overlapBox({},'solid') assert(hit==nil and status.reason=='bad-argument') "
		"local box={min={x=0,y=0,z=0},max={x=10,y=10,z=10}} "
		"hit,status=pangea.world.overlapBox(box,'solid') assert(#hit==2 and status.ok)");
	gDense=true;
	run_lua_query_check(game,
		"local box={min={x=0,y=0,z=0},max={x=10,y=10,z=10}} "
		"local hits,status=pangea.world.overlapBox(box,'solid') assert(hits==nil and status.reason=='budget-exceeded')");
	gDense=false;
	gWorldEnabled=true;
	for (int mode=1; mode<=4; mode++)
	{
		gMalformedWorld=mode;
		const char* expected=mode==2 ? "budget-exceeded" : "runtime-error";
		char assertions[2048];
		snprintf(assertions,sizeof(assertions),
			"local a={x=0,y=10,z=0} local b={x=0,y=-10,z=0} "
			"local hit,status=pangea.world.raycast(a,b,'terrain') assert(hit==nil and not status.ok and status.reason=='%s') "
			"local box={min={x=0,y=1,z=0},max={x=1,y=2,z=1}} "
			"hit,status=pangea.world.sweepBox(box,b,'terrain') assert(hit==nil and status.reason=='%s')",expected,expected);
		run_lua_query_check(game,assertions);
	}
	gMalformedWorld=0;
	gWorldEnabled=false;
}

int main(void)
{
	PangeaScriptBounds target={.min={-1,-1,-1},.max={1,1,1}};
	PangeaScriptVector3 from={-10,0,0},to={10,0,0};
	PangeaScriptCollisionHit targetHit;
	assert(PangeaScript_IntersectBoundsSegment(&target,&from,&to,&targetHit));
	assert(fabsf(targetHit.fraction-.45f)<.0001f && targetHit.normal.x==-1);
	from.y=to.y=2;
	assert(!PangeaScript_IntersectBoundsSegment(&target,&from,&to,&targetHit));
	from.y=NAN;
	assert(!PangeaScript_IntersectBoundsSegment(&target,&from,&to,&targetHit));
	const PangeaScriptCollisionCategory categories[] = {{"solid",1}};
	const PangeaScriptGameplayOps gameplay = {.overlapBox = overlap, .collisionCategories = categories, .collisionCategoryCount = 1,
		.visitGeometry = visit_world, .geometrySurfaces = (1u << PANGEA_SCRIPT_SURFACE_TERRAIN) | (1u << PANGEA_SCRIPT_SURFACE_FENCE)};
	const PangeaScriptGameInfo game = {.gameId = "OttoMatic-Android", .gameName = "Geometry", .gameplay = &gameplay};
	assert(PangeaScript_Init(&game) == PANGEA_SCRIPT_OK);
	gNear = (Collider){.bounds = {.min = {2,-1,-1}, .max = {3,1,1}}, .available = true};
	gFar = (Collider){.bounds = {.min = {6,-1,-1}, .max = {7,1,1}}, .available = true};
	const PangeaScriptObjectOps ops = {.getPosition = get_position, .setPosition = set_position, .getBounds = get_bounds};
	PangeaScriptObjectRegistration registration = {.nativeObject = &gNear, .ops = &ops, .objectType = "near", .capabilityLevel = PANGEA_SCRIPT_CAPABILITY_FULL};
	assert(PangeaScript_RegisterObject(&registration,&gNearHandle) == PANGEA_SCRIPT_OK);
	registration.nativeObject = &gFar; registration.objectType = "far";
	assert(PangeaScript_RegisterObject(&registration,&gFarHandle) == PANGEA_SCRIPT_OK);
	gMover = (Collider){.bounds = {.min = {-.5f,-.5f,-.5f}, .max = {.5f,.5f,.5f}}, .available = true};
	registration.nativeObject = &gMover; registration.objectType = "mover";
	assert(PangeaScript_RegisterObject(&registration,&gMoverHandle) == PANGEA_SCRIPT_OK);
	test_rays(); test_dense_queries(); test_sweeps(); test_kinematic_movement(); test_lua_geometry(&game);
	test_world_kinematic(); test_lua_world_geometry(&game); test_2d_and_diagonal(); test_incomplete_queries(); test_world_surfaces();
	test_invalid_world_queries();
	gNear.bounds=(PangeaScriptBounds){.min={2,-1,-1},.max={3,1,1}};
	test_lua_query_status(&game);
	PangeaScript_Shutdown();
	const PangeaScriptGameInfo unavailable={.gameId="OttoMatic-Android",.gameName="No geometry"};
	assert(PangeaScript_Init(&unavailable)==PANGEA_SCRIPT_OK);
	run_lua_query_check(&unavailable,
		"local a={x=0,y=10,z=0} local b={x=0,y=-10,z=0} "
		"local hit,status=pangea.world.raycast(a,b,'terrain') assert(hit==nil and status.reason=='incompatible-item') "
		"local box={min={x=0,y=1,z=0},max={x=1,y=2,z=1}} "
		"hit,status=pangea.world.overlapBox(box,'solid') assert(hit==nil and status.reason=='incompatible-item')");
	PangeaScript_Shutdown();
	puts("Geometry query tests passed");
	return 0;
}
