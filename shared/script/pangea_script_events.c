#include "pangea_script_events.h"

#include <lauxlib.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>

int PangeaScriptEvents_Subscribe(PangeaScriptEvents* events, lua_State* lua, const char* name,
	int callbackIndex, bool once, bool hasOwner, PangeaScriptObjectHandle owner)
{
	if (events->nextId == INT_MAX) return 0;
	for (int i = 0; i < PANGEA_SCRIPT_EVENT_CAPACITY; i++)
	{
		PangeaScriptSubscription* entry = &events->entries[i];
		if (entry->active) continue;
		lua_pushvalue(lua, callbackIndex);
		*entry = (PangeaScriptSubscription){.active = true, .id = ++events->nextId,
			.callbackReference = luaL_ref(lua, LUA_REGISTRYINDEX), .once = once,
			.hasOwner = hasOwner, .owner = owner};
		snprintf(entry->eventName, sizeof(entry->eventName), "%s", name);
		return entry->id;
	}
	return 0;
}

bool PangeaScriptEvents_Cancel(PangeaScriptEvents* events, lua_State* lua, int id)
{
	for (int i = 0; i < PANGEA_SCRIPT_EVENT_CAPACITY; i++)
	{
		PangeaScriptSubscription* entry = &events->entries[i];
		if (!entry->active || entry->id != id) continue;
		entry->active = false;
		luaL_unref(lua, LUA_REGISTRYINDEX, entry->callbackReference);
		return true;
	}
	return false;
}

void PangeaScriptEvents_Clear(PangeaScriptEvents* events, lua_State* lua)
{
	for (int i = 0; i < PANGEA_SCRIPT_EVENT_CAPACITY; i++)
		if (events->entries[i].active)
			PangeaScriptEvents_Cancel(events, lua, events->entries[i].id);
}

void PangeaScriptEvents_ReleaseOwner(PangeaScriptEvents* events, lua_State* lua, PangeaScriptObjectHandle owner)
{
	for (int i = 0; i < PANGEA_SCRIPT_EVENT_CAPACITY; i++)
	{
		const PangeaScriptSubscription* entry = &events->entries[i];
		if (entry->active && entry->hasOwner && entry->owner.id == owner.id && entry->owner.generation == owner.generation)
			PangeaScriptEvents_Cancel(events, lua, entry->id);
	}
}

int PangeaScriptEvents_Count(const PangeaScriptEvents* events)
{
	int count = 0;
	for (int i = 0; i < PANGEA_SCRIPT_EVENT_CAPACITY; i++)
		if (events->entries[i].active) count++;
	return count;
}

const PangeaScriptSubscription* PangeaScriptEvents_Get(const PangeaScriptEvents* events, int index)
{
	return index >= 0 && index < PANGEA_SCRIPT_EVENT_CAPACITY ? &events->entries[index] : NULL;
}

PangeaScriptStatus PangeaScriptEvents_Emit(PangeaScriptEvents* events, lua_State* lua,
	const char* name, int payloadIndex, PangeaScriptEventDispatch dispatch, void* context,
	int* delivered, char* error, int errorCapacity)
{
	int lastId = events->nextId;
	int payload = payloadIndex ? lua_absindex(lua, payloadIndex) : 0;
	*delivered = 0;
	PangeaScriptStatus failure = PANGEA_SCRIPT_OK;
	for (int i = 0; i < PANGEA_SCRIPT_EVENT_CAPACITY; i++)
	{
		PangeaScriptSubscription entry = events->entries[i];
		if (!entry.active || entry.id > lastId || strcmp(entry.eventName, name)) continue;
		lua_rawgeti(lua, LUA_REGISTRYINDEX, entry.callbackReference);
		if (entry.once) PangeaScriptEvents_Cancel(events, lua, entry.id);
		if (payload) lua_pushvalue(lua, payload); else lua_pushnil(lua);
		char callbackError[1024] = {0};
		PangeaScriptStatus status = dispatch(context, name, entry.hasOwner, entry.owner, callbackError, sizeof(callbackError));
		if (status == PANGEA_SCRIPT_BUDGET_EXCEEDED) { snprintf(error, errorCapacity, "%s", callbackError); return status; }
		if (status != PANGEA_SCRIPT_OK)
		{
			failure = status;
			snprintf(error, errorCapacity, "%s", callbackError);
		}
		if (status == PANGEA_SCRIPT_OK) (*delivered)++;
	}
	return failure;
}
