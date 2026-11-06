#include "pangea_script_timers.h"
#include <lauxlib.h>
#include <limits.h>
#include <math.h>

int PangeaScriptTimers_Schedule(PangeaScriptTimers* timers, lua_State* lua, int callbackIndex,
	float now, float delay, bool repeating, bool hasOwner, PangeaScriptObjectHandle owner)
{
	if (!isfinite(now) || !isfinite(delay) || delay < 0 || (repeating && delay == 0) || !isfinite(now + delay)) return 0;
	for (int i = 0; i < PANGEA_SCRIPT_TIMER_CAPACITY; i++)
	{
		PangeaScriptTimer* timer = &timers->entries[i];
		if (timer->active) continue;
		if (timers->nextId == INT_MAX) return 0;
		lua_pushvalue(lua, callbackIndex);
		*timer = (PangeaScriptTimer){
			.active = true, .id = ++timers->nextId,
			.callbackReference = luaL_ref(lua, LUA_REGISTRYINDEX),
			.dueTimeSeconds = now + delay, .intervalSeconds = delay,
			.repeating = repeating, .hasOwner = hasOwner, .owner = owner,
		};
		return timer->id;
	}
	return 0;
}

bool PangeaScriptTimers_Cancel(PangeaScriptTimers* timers, lua_State* lua, int id)
{
	for (int i = 0; i < PANGEA_SCRIPT_TIMER_CAPACITY; i++)
	{
		PangeaScriptTimer* timer = &timers->entries[i];
		if (!timer->active || timer->id != id) continue;
		luaL_unref(lua, LUA_REGISTRYINDEX, timer->callbackReference);
		timer->active = false;
		return true;
	}
	return false;
}

bool PangeaScriptTimers_IsActive(const PangeaScriptTimers* timers, int id)
{
	for (int i = 0; i < PANGEA_SCRIPT_TIMER_CAPACITY; i++)
		if (timers->entries[i].active && timers->entries[i].id == id) return true;
	return false;
}

int PangeaScriptTimers_Count(const PangeaScriptTimers* timers)
{
	int count = 0;
	for (int i = 0; i < PANGEA_SCRIPT_TIMER_CAPACITY; i++)
		if (timers->entries[i].active) count++;
	return count;
}

void PangeaScriptTimers_Clear(PangeaScriptTimers* timers, lua_State* lua)
{
	for (int i = 0; i < PANGEA_SCRIPT_TIMER_CAPACITY; i++)
	{
		PangeaScriptTimer* timer = &timers->entries[i];
		if (timer->active) luaL_unref(lua, LUA_REGISTRYINDEX, timer->callbackReference);
		timer->active = false;
	}
}

void PangeaScriptTimers_ReleaseOwner(PangeaScriptTimers* timers, lua_State* lua, PangeaScriptObjectHandle owner)
{
	for (int i = 0; i < PANGEA_SCRIPT_TIMER_CAPACITY; i++)
	{
		PangeaScriptTimer* timer = &timers->entries[i];
		if (!timer->active || !timer->hasOwner || timer->owner.id != owner.id || timer->owner.generation != owner.generation) continue;
		(void)PangeaScriptTimers_Cancel(timers, lua, timer->id);
	}
}

PangeaScriptStatus PangeaScriptTimers_DispatchDue(PangeaScriptTimers* timers, lua_State* lua,
	float now, PangeaScriptTimerDispatch dispatch, void* context, char* error, int errorCapacity)
{
	for (int i = 0; i < PANGEA_SCRIPT_TIMER_CAPACITY; i++)
	{
		PangeaScriptTimer* timer = &timers->entries[i];
		if (!timer->active || timer->dueTimeSeconds > now) continue;
		PangeaScriptTimer due = *timer;
		if (due.repeating)
		{
			double interval = due.intervalSeconds;
			double skipped = floor(((double)now - due.dueTimeSeconds) / interval) + 1;
			float deadline = (float)(due.dueTimeSeconds + skipped * interval);
			timer->dueTimeSeconds = deadline > now ? deadline : nextafterf(now, INFINITY);
		}
		else timer->active = false;
		/* Pin a one-shot callback before releasing its registry reference. */
		lua_rawgeti(lua, LUA_REGISTRYINDEX, due.callbackReference);
		if (!due.repeating) luaL_unref(lua, LUA_REGISTRYINDEX, due.callbackReference);
		PangeaScriptStatus status = dispatch(context, due.hasOwner, due.owner, error, errorCapacity);
		if (status == PANGEA_SCRIPT_OK) continue;
		if (due.repeating && timer->active && timer->id == due.id)
			(void)PangeaScriptTimers_Cancel(timers, lua, due.id);
		return status;
	}
	return PANGEA_SCRIPT_OK;
}
