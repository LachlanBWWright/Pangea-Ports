#include "../shared/script/pangea_script_backend.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static char error[2048];

static void expect_frame(PangeaScriptBackend* backend, unsigned int frame, PangeaScriptStatus expected)
{
	PangeaScriptFrameContext context = {.frameNum = frame, .levelTimeSeconds = frame * .25f};
	error[0] = '\0';
	PangeaScriptStatus actual = PangeaScriptBackend_CallFrameHook(backend, &context, error, sizeof(error));
	if (actual != expected) fprintf(stderr, "frame %u: expected %d, got %d: %s\n", frame, expected, actual, error);
	assert(actual == expected);
}

static void load(PangeaScriptBackend* backend, const char* source)
{
	PangeaScriptStatus status = PangeaScriptBackend_Load(backend, source, error, sizeof(error));
	if (status != PANGEA_SCRIPT_OK) fprintf(stderr, "load: %s\n", error);
	assert(status == PANGEA_SCRIPT_OK);
}

/* The oracle describes deadlines and delivery, without assuming scheduler slot order. */
static const char* sequenceSource =
	"local random=function(n) seed=(seed*48271)%2147483647 return seed%n+1 end "
	"local records={} local expected={} local actual={} local events=0 "
	"local function hit(id) actual[id]=(actual[id] or 0)+1 end "
	"local function cancel(r) "
	" if r.kind==1 then return pangea.time.cancel(r.handle) "
	" elseif r.kind==2 then return pangea.task.cancel(r.handle) "
	" else return pangea.events.off(r.handle) end end "
	"local function active(r) if r.kind==1 then return pangea.time.isActive(r.handle) "
	"elseif r.kind==2 then return pangea.task.isActive(r.handle) end end "
	"return {onFrame=function(ctx) local frame=ctx.frameNum "
	" for id,r in ipairs(records) do "
	"  if r.live and r.kind~=3 and r.deadline<=frame then "
	"   expected[id]=(expected[id] or 0)+1 "
	"   if r.repeatEvery then r.deadline=frame+r.repeatEvery "
	"   elseif r.rounds and r.rounds>1 then r.rounds=r.rounds-1 r.deadline=frame+r.delay "
	"   else r.live=false end "
	"  end "
	"  assert((actual[id] or 0)==(expected[id] or 0),'delivery mismatch '..id) "
	"  if r.kind~=3 then assert(active(r)==r.live,'liveness mismatch '..id) end "
	" end "
	" for operation=1,5 do "
	"  if #records>0 and random(3)==1 then "
	"   local r=records[random(#records)] assert(cancel(r)==r.live) r.live=false "
	"  elseif frame<=48 then "
	"   local id=#records+1 local kind=random(3) local delay=random(4) "
	"   local r={kind=kind,live=true,deadline=frame+delay} records[id]=r "
	"   if kind==1 then "
	"    if random(2)==1 then r.repeatEvery=delay r.handle=pangea.time.every(delay*.25,function() hit(id) end) "
	"    else r.handle=pangea.time.after(delay*.25,function() hit(id) end) end "
	"   elseif kind==2 then local rounds=random(3) r.rounds=rounds r.delay=delay "
	"    r.handle=pangea.task.start(function() for i=1,rounds do pangea.task.wait(delay*.25) hit(id) end end) "
	"   else r.handle=pangea.events.on('sequence',function() events=events+id end) end "
	"  end "
	" end "
	" local sum=0 for id,r in ipairs(records) do if r.live and r.kind==3 then sum=sum+id end end "
	" local before=events pangea.events.emit('sequence') assert(events==before+sum,'event mismatch') "
	" if frame==49 then for _,r in ipairs(records) do if r.live then assert(cancel(r)) r.live=false end end end "
	" if frame>=50 then local d=pangea.api.diagnostics() "
	" assert(d.activeTimers==0 and d.activeTasks==0 and d.activeSubscriptions==0) end "
	"end}";

static void test_seeded_sequences(PangeaScriptBackend* backend)
{
	char source[8192];
	for (unsigned int seed = 1; seed <= 32; seed++)
	{
		int size = snprintf(source, sizeof(source), "local seed=%u %s", seed, sequenceSource);
		assert(size > 0 && size < (int)sizeof(source));
		load(backend, source);
		for (unsigned int frame = 1; frame <= 53; frame++) expect_frame(backend, frame, PANGEA_SCRIPT_OK);
	}
}

static void test_nested_delivery_matrix(PangeaScriptBackend* backend)
{
	const char* factories[] = {
		"pangea.time.after(.25,function() %s end)",
		"pangea.task.start(function() pangea.task.wait(.25) %s end)",
		"pangea.events.once('go',function() %s end)",
	};
	for (int outer = 0; outer < 3; outer++)
	{
		for (int inner = 0; inner < 3; inner++)
		{
			char child[256], parent[512], source[2048];
			snprintf(child, sizeof(child), factories[inner], "count=count+1");
			snprintf(parent, sizeof(parent), factories[outer], child);
			snprintf(source, sizeof(source),
				"local count=0 %s return {onFrame=function(ctx) "
				"pangea.events.emit('go') if ctx.frameNum==4 then assert(count==1) "
				"local d=pangea.api.diagnostics() assert(d.activeTimers==0 and d.activeTasks==0 and d.activeSubscriptions==0) end end}", parent);
			load(backend, source);
			for (unsigned int frame = 1; frame <= 4; frame++) expect_frame(backend, frame, PANGEA_SCRIPT_OK);
		}
	}
}

static void test_error_and_budget_recovery(PangeaScriptBackend* backend)
{
	const char* factories[] = {
		"pangea.time.after(.25,function() %s end)",
		"pangea.time.every(.25,function() %s end)",
		"pangea.task.start(function() pangea.task.wait(.25) %s end)",
	};
	const char* failures[] = {"error('sequence failure')", "while true do end"};
	for (int kind = 0; kind < 3; kind++)
	{
		for (int failure = 0; failure < 2; failure++)
		{
			char body[256], scheduled[512], source[2048];
			snprintf(body, sizeof(body), "pangea.time.after(.25,function() delivered=delivered+1 end) %s", failures[failure]);
			snprintf(scheduled, sizeof(scheduled), factories[kind], body);
			snprintf(source, sizeof(source),
				"local delivered=0 %s return {onFrame=function(ctx) if ctx.frameNum>=2 then "
				"assert(delivered==1) local d=pangea.api.diagnostics() "
				"assert(d.activeTimers==0 and d.activeTasks==0) end end}", scheduled);
			load(backend, source);
			expect_frame(backend, 1, failure ? PANGEA_SCRIPT_BUDGET_EXCEEDED : PANGEA_SCRIPT_RUNTIME_ERROR);
			assert(strstr(error, failure ? "instruction budget" : "sequence failure"));
			expect_frame(backend, 2, PANGEA_SCRIPT_OK);
			expect_frame(backend, 3, PANGEA_SCRIPT_OK);
		}
	}
}

static void test_reload_scheduler_transaction(PangeaScriptBackend* backend)
{
	const char* source =
		"local count=0 local hits=0 local resumed=0 local events=0 "
		"pangea.events.on('reload',function() events=events+1 end) "
		"pangea.time.every(.25,function() hits=hits+1 end) "
		"pangea.task.start(function() for i=1,8 do pangea.task.wait(.25) resumed=resumed+1 end end) "
		"return {onFrame=function(ctx) count=count+1 assert(count==ctx.frameNum) "
		"assert(hits==count and resumed==count) pangea.events.emit('reload') assert(events==count) end}";
	const char* candidates[] = {
		"return {",
		"pangea.time.after(0,function() error('discarded timer') end) error('failed candidate')",
		"pangea.events.on('reload',function() error('discarded subscription') end) return false",
		"pangea.task.start(function() pangea.task.wait(0) error('discarded task') end) while true do end",
	};
	const PangeaScriptStatus statuses[] = {
		PANGEA_SCRIPT_PARSE_ERROR, PANGEA_SCRIPT_RUNTIME_ERROR,
		PANGEA_SCRIPT_PARSE_ERROR, PANGEA_SCRIPT_BUDGET_EXCEEDED,
	};
	load(backend, source);
	expect_frame(backend, 1, PANGEA_SCRIPT_OK);
	for (unsigned int i = 0; i < 4; i++)
	{
		assert(PangeaScriptBackend_Reload(backend, candidates[i], error, sizeof(error)) == statuses[i]);
		expect_frame(backend, i + 2, PANGEA_SCRIPT_OK);
	}
	assert(PangeaScriptBackend_Reload(backend,
		"local d=pangea.api.diagnostics() assert(d.activeTimers==0 and d.activeTasks==0 and d.activeSubscriptions==0) "
		"local hits=0 pangea.events.on('reload',function() hits=hits+1 end) "
		"return {onFrame=function() pangea.events.emit('reload') assert(hits==1) end}", error, sizeof(error)) == PANGEA_SCRIPT_OK);
	expect_frame(backend, 6, PANGEA_SCRIPT_OK);
}

static void test_owner_cleanup_isolation(PangeaScriptBackend* backend)
{
	const char* source =
		"local hits={} return {onObjectFrame=function(ctx) "
		"local id=ctx.object.id hits[id]=0 "
		"pangea.time.after(.25,function() hits[id]=hits[id]+1 end) "
		"pangea.task.start(function() pangea.task.wait(.25) hits[id]=hits[id]+1 end) "
		"pangea.events.on('owned',function() hits[id]=hits[id]+1 end) "
		"end,onFrame=function() pangea.events.emit('owned') "
		"assert(hits[1]==0 and hits[2]==0 and hits[3]==3) "
		"local d=pangea.api.diagnostics() assert(d.activeTimers==0 and d.activeTasks==0 and d.activeSubscriptions==1) end}";
	load(backend, source);
	for (unsigned int id = 1; id <= 3; id++)
	{
		PangeaScriptObjectFrameContext object = {.object = {.id = id, .generation = 1}, .event = "spawn"};
		PangeaScriptObjectFrameResult result = {0};
		assert(PangeaScriptBackend_CallObjectFrameHook(backend, &object, &result, error, sizeof(error)) == PANGEA_SCRIPT_OK);
	}
	/* Deactivation releases work; deletion additionally releases instance state. */
	PangeaScriptBackend_ClearObjectResources(backend, (PangeaScriptObjectHandle){.id = 1, .generation = 1});
	PangeaScriptBackend_ClearObjectState(backend, (PangeaScriptObjectHandle){.id = 2, .generation = 1});
	expect_frame(backend, 1, PANGEA_SCRIPT_OK);
}

int main(void)
{
	PangeaScriptGameInfo game = {.gameId = "OttoMatic-Android", .gameName = "Scheduler sequence tests"};
	PangeaScriptBackend* backend = PangeaScriptBackend_Create(&game);
	assert(backend);
	test_seeded_sequences(backend);
	test_nested_delivery_matrix(backend);
	test_error_and_budget_recovery(backend);
	test_reload_scheduler_transaction(backend);
	test_owner_cleanup_isolation(backend);
	PangeaScriptBackend_Destroy(backend);
	puts("Scheduler sequences passed: 32 seeds, 53 frames each, nesting/error/reload/owner matrices");
	return 0;
}
