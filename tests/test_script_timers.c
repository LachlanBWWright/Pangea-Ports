#include "pangea_script_timers.h"
#include <lauxlib.h>
#include <assert.h>
#include <limits.h>
#include <math.h>

typedef struct DispatchContext
{
	lua_State* lua;
	PangeaScriptTimers* timers;
	int calls;
	bool replace;
	int replacement;
} DispatchContext;

static int callback(lua_State* lua)
{
	(void)lua;
	return 0;
}

static PangeaScriptStatus dispatch(void* userData, bool hasOwner, PangeaScriptObjectHandle owner,
	char* error, int errorCapacity)
{
	DispatchContext* context = userData;
	(void)error;
	(void)errorCapacity;
	assert(hasOwner && owner.id == 7 && owner.generation == 9);
	assert(lua_isfunction(context->lua, -1));
	context->calls++;
	if (context->replace)
	{
		PangeaScriptTimers_Clear(context->timers, context->lua);
		context->replacement = PangeaScriptTimers_Schedule(context->timers, context->lua, -1,
			100, 1, false, hasOwner, owner);
	}
	lua_pop(context->lua, 1);
	return context->replace ? PANGEA_SCRIPT_RUNTIME_ERROR : PANGEA_SCRIPT_OK;
}

int main(void)
{
	lua_State* lua = luaL_newstate();
	assert(lua);
	PangeaScriptTimers timers = {0};
	PangeaScriptObjectHandle owner = {7, 9};
	lua_pushcfunction(lua, callback);
	assert(!PangeaScriptTimers_Schedule(&timers, lua, -1, 0, INFINITY, false, true, owner));
	assert(!PangeaScriptTimers_Schedule(&timers, lua, -1, 0, 0, true, true, owner));
	int first = PangeaScriptTimers_Schedule(&timers, lua, -1, 0, 1, true, true, owner);
	DispatchContext context = {.lua = lua, .timers = &timers};
	assert(PangeaScriptTimers_DispatchDue(&timers, lua, 100, dispatch, &context, NULL, 0) == PANGEA_SCRIPT_OK);
	assert(context.calls == 1);
	assert(PangeaScriptTimers_DispatchDue(&timers, lua, 100, dispatch, &context, NULL, 0) == PANGEA_SCRIPT_OK);
	assert(context.calls == 1);
	context.replace = true;
	assert(PangeaScriptTimers_DispatchDue(&timers, lua, 101, dispatch, &context, NULL, 0) == PANGEA_SCRIPT_RUNTIME_ERROR);
	assert(!PangeaScriptTimers_IsActive(&timers, first));
	assert(PangeaScriptTimers_IsActive(&timers, context.replacement));
	PangeaScriptTimers_ReleaseOwner(&timers, lua, (PangeaScriptObjectHandle){7, 8});
	assert(PangeaScriptTimers_Count(&timers) == 1);
	PangeaScriptTimers_ReleaseOwner(&timers, lua, owner);
	assert(PangeaScriptTimers_Count(&timers) == 0);
	timers.nextId = INT_MAX;
	assert(!PangeaScriptTimers_Schedule(&timers, lua, -1, 0, 1, false, false, owner));
	assert(lua_gettop(lua) == 1);
	lua_close(lua);
	return 0;
}
