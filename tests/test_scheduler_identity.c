#include "../shared/script/pangea_script_backend.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static void load(PangeaScriptBackend* backend, const char* source)
{
	char error[1024] = {0};
	PangeaScriptStatus status = PangeaScriptBackend_Load(backend, source, error, sizeof(error));
	if (status != PANGEA_SCRIPT_OK) fprintf(stderr, "load: %s\n", error);
	assert(status == PANGEA_SCRIPT_OK);
}

static void frame(PangeaScriptBackend* backend, unsigned int number, const char* expectedError)
{
	char error[1024] = {0};
	PangeaScriptFrameContext context = {.frameNum = number, .levelTimeSeconds = (float)number};
	PangeaScriptStatus status = PangeaScriptBackend_CallFrameHook(backend, &context, error, sizeof(error));
	if (expectedError)
	{
		assert(status == PANGEA_SCRIPT_RUNTIME_ERROR);
		assert(strstr(error, expectedError));
		return;
	}
	if (status != PANGEA_SCRIPT_OK) fprintf(stderr, "frame %u: %s\n", number, error);
	assert(status == PANGEA_SCRIPT_OK);
}

static void test_repeating_timer_replacement(PangeaScriptBackend* backend)
{
	load(backend,
		"local old,replacement local calls=0 local events=0 "
		"old=pangea.time.every(1,function() "
		"assert(pangea.time.cancel(old)) "
		"replacement=pangea.time.after(1,function() calls=calls+1 end) "
		"pangea.events.on('survivor',function() events=events+1 end) "
		"error('retired repeating timer') end) "
		"return {onFrame=function(ctx) assert(ctx.frameNum>=2) "
		"assert(not pangea.time.isActive(old)) assert(calls==1) "
		"assert(not pangea.time.isActive(replacement)) "
		"assert(pangea.events.emit('survivor')==1) assert(events==ctx.frameNum-1) end}");
	frame(backend, 1, "retired repeating timer");
	frame(backend, 2, NULL);
	frame(backend, 3, NULL);
}

static void test_failed_timer_retires_only_itself(PangeaScriptBackend* backend)
{
	load(backend,
		"local failed local survivor local calls=0 "
		"failed=pangea.time.every(1,function() error('failed timer') end) "
		"survivor=pangea.time.every(1,function() calls=calls+1 end) "
		"return {onFrame=function(ctx) assert(ctx.frameNum>=2) "
		"assert(not pangea.time.isActive(failed)) assert(pangea.time.isActive(survivor)) "
		"assert(calls==ctx.frameNum-1) end}");
	frame(backend, 1, "failed timer");
	frame(backend, 2, NULL);
	frame(backend, 3, NULL);
}

static void test_one_shot_replacement(PangeaScriptBackend* backend)
{
	load(backend,
		"local old,replacement local calls=0 "
		"old=pangea.time.after(1,function() assert(not pangea.time.isActive(old)) "
		"assert(not pangea.time.cancel(old)) "
		"replacement=pangea.time.after(1,function() calls=calls+1 end) "
		"error('retired one shot') end) "
		"return {onFrame=function() assert(calls==1) "
		"assert(not pangea.time.isActive(replacement)) end}");
	frame(backend, 1, "retired one shot");
	frame(backend, 2, NULL);
	frame(backend, 3, NULL);
}

static void test_recursive_once_and_new_subscribers(PangeaScriptBackend* backend)
{
	load(backend,
		"local once,regular,replacement local onceCalls=0 local regularCalls=0 local newCalls=0 "
		"once=pangea.events.once('event',function(value) "
		"onceCalls=onceCalls+1 assert(value==1) assert(not pangea.events.off(once)) "
		"replacement=pangea.events.on('event',function(inner) assert(inner>=2) newCalls=newCalls+1 end) "
		"assert(pangea.events.emit('event',2)==2) end) "
		"regular=pangea.events.on('event',function() regularCalls=regularCalls+1 end) "
		"return {onFrame=function(ctx) if ctx.frameNum==1 then "
		"assert(pangea.events.emit('event',1)==2) "
		"assert(onceCalls==1 and regularCalls==2 and newCalls==1) "
		"assert(pangea.events.off(regular)) "
		"elseif ctx.frameNum==2 then assert(pangea.events.emit('event',3)==1) "
		"assert(onceCalls==1 and regularCalls==2 and newCalls==2) "
		"assert(pangea.events.off(replacement)) "
		"else assert(pangea.events.emit('event',4)==0) end end}");
	frame(backend, 1, NULL);
	frame(backend, 2, NULL);
	frame(backend, 3, NULL);
}

static void test_subscription_replacement_after_error(PangeaScriptBackend* backend)
{
	load(backend,
		"local old,new local count=0 "
		"old=pangea.events.on('event',function() assert(pangea.events.off(old)) "
		"new=pangea.events.once('event',function() count=count+1 end) "
		"error('retired subscriber') end) "
		"return {onFrame=function(ctx) if ctx.frameNum==1 then pangea.events.emit('event') "
		"elseif ctx.frameNum==2 then assert(pangea.events.emit('event')==1) "
		"assert(count==1 and not pangea.events.off(new)) "
		"else assert(pangea.events.emit('event')==0) assert(count==1) end end}");
	frame(backend, 1, "retired subscriber");
	frame(backend, 2, NULL);
	frame(backend, 3, NULL);
}

static void test_cancel_later_subscriber(PangeaScriptBackend* backend)
{
	load(backend,
		"local later local calls=0 "
		"pangea.events.once('event',function() assert(pangea.events.off(later)) "
		"pangea.events.once('event',function() calls=calls+1 end) end) "
		"later=pangea.events.on('event',function() error('cancelled subscriber ran') end) "
		"return {onFrame=function(ctx) if ctx.frameNum==1 then "
		"assert(pangea.events.emit('event')==1) assert(calls==0) "
		"elseif ctx.frameNum==2 then assert(pangea.events.emit('event')==1) assert(calls==1) "
		"else assert(pangea.events.emit('event')==0) end end}");
	frame(backend, 1, NULL);
	frame(backend, 2, NULL);
	frame(backend, 3, NULL);
}

int main(void)
{
	PangeaScriptGameInfo game = {.gameId = "OttoMatic-Android", .gameName = "Scheduler identity"};
	PangeaScriptBackend* backend = PangeaScriptBackend_Create(&game);
	assert(backend);
	test_repeating_timer_replacement(backend);
	test_failed_timer_retires_only_itself(backend);
	test_one_shot_replacement(backend);
	test_recursive_once_and_new_subscribers(backend);
	test_subscription_replacement_after_error(backend);
	test_cancel_later_subscriber(backend);
	PangeaScriptBackend_Destroy(backend);
	puts("Scheduler identity tests passed");
	return 0;
}
