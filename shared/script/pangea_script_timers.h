#ifndef PANGEA_SCRIPT_TIMERS_H
#define PANGEA_SCRIPT_TIMERS_H

#include "pangea_script.h"
#include <lua.h>

#define PANGEA_SCRIPT_TIMER_CAPACITY 128

typedef struct PangeaScriptTimer
{
	bool active;
	int id;
	int callbackReference;
	float dueTimeSeconds;
	float intervalSeconds;
	bool repeating;
	bool hasOwner;
	PangeaScriptObjectHandle owner;
} PangeaScriptTimer;

typedef struct PangeaScriptTimers
{
	PangeaScriptTimer entries[PANGEA_SCRIPT_TIMER_CAPACITY];
	int nextId;
} PangeaScriptTimers;

/* Dispatch consumes the callback already pinned on the Lua stack. */
typedef PangeaScriptStatus (*PangeaScriptTimerDispatch)(void* context,
	bool hasOwner, PangeaScriptObjectHandle owner, char* error, int errorCapacity);

int PangeaScriptTimers_Schedule(PangeaScriptTimers* timers, lua_State* lua, int callbackIndex,
	float now, float delay, bool repeating, bool hasOwner, PangeaScriptObjectHandle owner);
bool PangeaScriptTimers_Cancel(PangeaScriptTimers* timers, lua_State* lua, int id);
bool PangeaScriptTimers_IsActive(const PangeaScriptTimers* timers, int id);
int PangeaScriptTimers_Count(const PangeaScriptTimers* timers);
void PangeaScriptTimers_Clear(PangeaScriptTimers* timers, lua_State* lua);
void PangeaScriptTimers_ReleaseOwner(PangeaScriptTimers* timers, lua_State* lua, PangeaScriptObjectHandle owner);
PangeaScriptStatus PangeaScriptTimers_DispatchDue(PangeaScriptTimers* timers, lua_State* lua,
	float now, PangeaScriptTimerDispatch dispatch, void* context, char* error, int errorCapacity);

#endif
