#ifndef PANGEA_SCRIPT_EVENTS_H
#define PANGEA_SCRIPT_EVENTS_H

#include "pangea_script.h"
#include <lua.h>

#define PANGEA_SCRIPT_EVENT_CAPACITY 128

typedef struct PangeaScriptSubscription
{
	bool active;
	int id;
	char eventName[64];
	int callbackReference;
	bool once;
	bool hasOwner;
	PangeaScriptObjectHandle owner;
} PangeaScriptSubscription;

typedef struct PangeaScriptEvents
{
	PangeaScriptSubscription entries[PANGEA_SCRIPT_EVENT_CAPACITY];
	int nextId;
} PangeaScriptEvents;

/* Execution consumes the pinned function and payload through the protected backend. */
typedef PangeaScriptStatus (*PangeaScriptEventDispatch)(void* context, const char* eventName,
	bool hasOwner, PangeaScriptObjectHandle owner, char* error, int errorCapacity);

int PangeaScriptEvents_Subscribe(PangeaScriptEvents* events, lua_State* lua, const char* name,
	int callbackIndex, bool once, bool hasOwner, PangeaScriptObjectHandle owner);
bool PangeaScriptEvents_Cancel(PangeaScriptEvents* events, lua_State* lua, int id);
void PangeaScriptEvents_Clear(PangeaScriptEvents* events, lua_State* lua);
void PangeaScriptEvents_ReleaseOwner(PangeaScriptEvents* events, lua_State* lua, PangeaScriptObjectHandle owner);
int PangeaScriptEvents_Count(const PangeaScriptEvents* events);
const PangeaScriptSubscription* PangeaScriptEvents_Get(const PangeaScriptEvents* events, int index);
PangeaScriptStatus PangeaScriptEvents_Emit(PangeaScriptEvents* events, lua_State* lua,
	const char* name, int payloadIndex, PangeaScriptEventDispatch dispatch, void* context,
	int* delivered, char* error, int errorCapacity);

#endif
