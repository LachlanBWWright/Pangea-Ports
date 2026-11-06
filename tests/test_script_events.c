#include "pangea_script_events.h"
#include <lauxlib.h>
#include <assert.h>
#include <limits.h>
#include <string.h>

typedef struct DispatchContext
{
	lua_State* lua;
	PangeaScriptEvents* events;
	int calls;
	int replacement;
	bool replace;
	bool nested;
	bool fail;
} DispatchContext;

static int callback(lua_State* lua)
{
	(void)lua;
	return 0;
}

static PangeaScriptStatus dispatch(void* userData, const char* name, bool hasOwner,
	PangeaScriptObjectHandle owner, char* error, int errorCapacity)
{
	DispatchContext* context = userData;
	assert(!strcmp(name, "hit"));
	assert(hasOwner && owner.id == 7 && owner.generation == 9);
	assert(lua_isfunction(context->lua, -2));
	assert(lua_tointeger(context->lua, -1) == 42);
	context->calls++;
	if (context->replace)
	{
		context->replace = false;
		PangeaScriptEvents_Clear(context->events, context->lua);
		context->replacement = PangeaScriptEvents_Subscribe(context->events, context->lua,
			name, -2, false, hasOwner, owner);
	}
	if (context->nested)
	{
		context->nested = false;
		int delivered = -1;
		assert(PangeaScriptEvents_Emit(context->events, context->lua, name, -1,
			dispatch, context, &delivered, error, errorCapacity) == PANGEA_SCRIPT_OK);
		assert(delivered == 0);
	}
	lua_pop(context->lua, 2);
	return context->fail ? PANGEA_SCRIPT_RUNTIME_ERROR : PANGEA_SCRIPT_OK;
}

int main(void)
{
	lua_State* lua = luaL_newstate();
	assert(lua);
	PangeaScriptEvents events = {0};
	PangeaScriptObjectHandle owner = {7, 9};
	lua_pushcfunction(lua, callback);
	lua_pushinteger(lua, 42);
	DispatchContext context = {.lua = lua, .events = &events, .nested = true};
	int once = PangeaScriptEvents_Subscribe(&events, lua, "hit", 1, true, true, owner);
	int delivered = -1;
	assert(PangeaScriptEvents_Emit(&events, lua, "hit", 2, dispatch, &context,
		&delivered, NULL, 0) == PANGEA_SCRIPT_OK);
	assert(delivered == 1 && context.calls == 1);
	assert(!PangeaScriptEvents_Cancel(&events, lua, once));
	assert(PangeaScriptEvents_Count(&events) == 0);
	int first = PangeaScriptEvents_Subscribe(&events, lua, "hit", 1, false, true, owner);
	assert(PangeaScriptEvents_Subscribe(&events, lua, "hit", 1, false, true, owner));
	context.replace = true;
	assert(PangeaScriptEvents_Emit(&events, lua, "hit", 2, dispatch, &context,
		&delivered, NULL, 0) == PANGEA_SCRIPT_OK);
	assert(delivered == 1 && context.calls == 2);
	assert(!PangeaScriptEvents_Cancel(&events, lua, first));
	assert(context.replacement > first && PangeaScriptEvents_Count(&events) == 1);
	context.fail = true;
	assert(PangeaScriptEvents_Emit(&events, lua, "hit", 2, dispatch, &context,
		&delivered, NULL, 0) == PANGEA_SCRIPT_RUNTIME_ERROR);
	assert(PangeaScriptEvents_Count(&events) == 1);
	PangeaScriptEvents_ReleaseOwner(&events, lua, (PangeaScriptObjectHandle){7, 8});
	assert(PangeaScriptEvents_Count(&events) == 1);
	PangeaScriptEvents_ReleaseOwner(&events, lua, owner);
	assert(PangeaScriptEvents_Count(&events) == 0);
	events.nextId = INT_MAX;
	assert(!PangeaScriptEvents_Subscribe(&events, lua, "hit", 1, false, true, owner));
	assert(!PangeaScriptEvents_Get(&events, -1));
	assert(!PangeaScriptEvents_Get(&events, PANGEA_SCRIPT_EVENT_CAPACITY));
	assert(lua_gettop(lua) == 2);
	lua_close(lua);
	return 0;
}
