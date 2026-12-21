#include "pangea_script_backend.h"
#include "pangea_script_contract.h"
#include "pangea_script_timers.h"
#include "pangea_script_events.h"
#include "pangea_presentation.h"
#include "pangea_presentation_lua.h"
#include "pangea_resources_source.h"
#include "pangea_spatial_source.h"

#include <lauxlib.h>
#include <lua.h>
#include <lualib.h>

#include <math.h>
#include <float.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PANGEA_LUA_PERSISTENCE_MAX_ENTRIES 64
#define PANGEA_LUA_PERSISTENCE_MAX_KEY_BYTES 64
#define PANGEA_LUA_PERSISTENCE_MAX_VALUE_BYTES 4096
#define PANGEA_LUA_PERSISTENCE_MAX_TOTAL_BYTES 16384
#define PANGEA_LUA_OBJECTIVE_RESULT_CAPACITY 16
#define PANGEA_LUA_CHECKPOINT_RESULT_CAPACITY 16

typedef struct PangeaScriptPersistenceEntry
{
	bool active;
	char key[PANGEA_LUA_PERSISTENCE_MAX_KEY_BYTES];
	int encodedBytes;
} PangeaScriptPersistenceEntry;

typedef struct PangeaScriptObjectiveResult
{
	bool active;
	int levelNum;
	int playerNum;
	int outcome;
} PangeaScriptObjectiveResult;

typedef struct PangeaScriptCheckpointResult
{
	bool active;
	int levelNum;
	int playerNum;
	int checkpoint;
} PangeaScriptCheckpointResult;

#define PANGEA_LUA_DIAGNOSTIC_ENTRIES 32
typedef struct ScriptDiagnosticLocation
{
	char callback[64];
	char source[128];
	int line;
	bool hasObject;
	PangeaScriptObjectHandle object;
} ScriptDiagnosticLocation;

typedef struct ScriptInstructionUsage
{
	ScriptDiagnosticLocation location;
	unsigned int instructions;
} ScriptInstructionUsage;

typedef struct ScriptFrameDiagnostics
{
	int level;
	unsigned int frame;
	unsigned int instructions;
	unsigned int unattributedInstructions;
	int count;
	bool truncated;
	ScriptInstructionUsage entries[PANGEA_LUA_DIAGNOSTIC_ENTRIES];
} ScriptFrameDiagnostics;

struct PangeaScriptBackend
{
	lua_State* lua;
	PangeaScriptGameInfo gameInfo;
	PangeaScriptRuntimeLimits limits;
	int entryReference;
	size_t allocatedBytes;
	size_t memoryLimitBytes;
	int currentLevelNum;
	unsigned int currentFrameNum;
	float currentDeltaSeconds;
	float currentLevelTimeSeconds;
	uint32_t randomState;
	bool hasCurrentObject;
	PangeaScriptObjectHandle currentObject;
	int callbackDepth;
	bool lastHookExecuted;
	int remainingInstructions;
	bool hasFrameBudget;
	int budgetLevelNum;
	unsigned int budgetFrameNum;
	int remainingFrameInstructions;
	char pendingCallback[64];
	ScriptDiagnosticLocation activeLocation;
	int activeUsageIndex;
	bool hasActiveLocation;
	bool hasPreviousFrameDiagnostics;
	ScriptFrameDiagnostics frameDiagnostics;
	ScriptFrameDiagnostics previousFrameDiagnostics;
	ScriptDiagnosticLocation failureLocation;
	ScriptDiagnosticLocation lastCallbackLocation;
	char failureKind[24];
	char failureMessage[512];
	ScriptDiagnosticLocation rejectionLocation;
	char rejectionMessage[512];
	unsigned int rejectionCount;
	unsigned int failureSerial;
	unsigned int activeFailureSerial;
	bool stagingNativeGuard;
	PangeaScriptTimers timers;
	struct
	{
		bool active;
		bool running;
		int id;
		int threadReference;
		lua_State* thread;
		float dueTimeSeconds;
		bool hasOwner;
		PangeaScriptObjectHandle owner;
	} tasks[64];
	int nextTaskId;
	PangeaScriptEvents events;
	PangeaScriptPersistenceEntry persistence[PANGEA_LUA_PERSISTENCE_MAX_ENTRIES];
	int persistentBytes;
	PangeaScriptObjectiveResult objectiveResults[PANGEA_LUA_OBJECTIVE_RESULT_CAPACITY];
	PangeaScriptCheckpointResult checkpointResults[PANGEA_LUA_CHECKPOINT_RESULT_CAPACITY];
};

static PangeaScriptBackend* current_backend(lua_State* lua);

enum
{
	PANGEA_LUA_MEMORY_LIMIT = 16 * 1024 * 1024,
	PANGEA_LUA_LOAD_BUDGET = 1000000,
	PANGEA_LUA_EVENT_BUDGET = 100000,
	PANGEA_LUA_FRAME_BUDGET = 50000,
	PANGEA_LUA_AGGREGATE_FRAME_BUDGET = 1000000,
	PANGEA_LUA_API_VERSION = PANGEA_SCRIPT_API_VERSION,
	PANGEA_LUA_MIN_API_VERSION = PANGEA_SCRIPT_API_VERSION,
};

static PangeaScriptRuntimeLimits runtime_limits(const PangeaScriptGameInfo* info)
{
	PangeaScriptRuntimeLimits limits={PANGEA_LUA_MEMORY_LIMIT,PANGEA_LUA_LOAD_BUDGET,PANGEA_LUA_EVENT_BUDGET,PANGEA_LUA_FRAME_BUDGET,PANGEA_LUA_AGGREGATE_FRAME_BUDGET};
	if (!info->getRuntimeLimits) return limits;
	PangeaScriptRuntimeLimits requested=info->getRuntimeLimits();
	if (requested.memoryBytes<1024u*1024u || requested.memoryBytes>512u*1024u*1024u ||
		requested.loadInstructions<1000 || requested.loadInstructions>500000000 || requested.eventInstructions<1000 || requested.eventInstructions>500000000 ||
		requested.frameInstructions<1000 || requested.frameInstructions>5000000 || requested.aggregateFrameInstructions<requested.frameInstructions || requested.aggregateFrameInstructions>50000000)
		return limits;
	return requested;
}

static int instruction_limit(const PangeaScriptBackend* backend,int budget)
{
	if (!backend) return budget;
	if (budget==PANGEA_LUA_LOAD_BUDGET) return backend->limits.loadInstructions;
	if (budget==PANGEA_LUA_EVENT_BUDGET) return backend->limits.eventInstructions;
	if (budget==PANGEA_LUA_FRAME_BUDGET) return backend->limits.frameInstructions;
	return budget;
}

#include "pangea_script_backend_inspector.inc"

static int reject_context_write(lua_State* lua)
{
	return luaL_error(lua, "callback contexts are read-only");
}

static int iterate_read_only_context(lua_State* lua)
{
	lua_getglobal(lua, "next");
	lua_pushvalue(lua, lua_upvalueindex(1));
	lua_pushnil(lua);
	return 3;
}

static int read_only_context_length(lua_State* lua)
{
	lua_len(lua, lua_upvalueindex(1));
	return 1;
}

static void freeze_table(lua_State* lua, int index, int depth)
{
	if (depth > 8 || !lua_istable(lua, index)) return;
	int tableIndex = lua_absindex(lua, index);
	lua_pushnil(lua);
	while (lua_next(lua, tableIndex) != 0)
	{
		if (lua_istable(lua, -1))
		{
			freeze_table(lua, -1, depth + 1);
			lua_pushvalue(lua, -2);
			lua_pushvalue(lua, -2);
			lua_rawset(lua, tableIndex);
		}
		lua_pop(lua, 1);
	}
	lua_createtable(lua, 0, 0);
	lua_createtable(lua, 0, 5);
	lua_pushvalue(lua, tableIndex); lua_setfield(lua, -2, "__index");
	lua_pushcfunction(lua, reject_context_write); lua_setfield(lua, -2, "__newindex");
	lua_pushvalue(lua, tableIndex); lua_pushcclosure(lua, iterate_read_only_context, 1); lua_setfield(lua, -2, "__pairs");
	lua_pushvalue(lua, tableIndex); lua_pushcclosure(lua, read_only_context_length, 1); lua_setfield(lua, -2, "__len");
	lua_pushboolean(lua, false); lua_setfield(lua, -2, "__metatable");
	lua_setmetatable(lua, -2);
	lua_replace(lua, tableIndex);
}

static void freeze_context_argument(lua_State* lua, int functionIndex, int arguments)
{
	if (arguments != 1 || !lua_istable(lua, functionIndex + 1)) return;
	freeze_table(lua, functionIndex + 1, 0);
}

static void* limited_allocator(void* userData, void* pointer, size_t oldSize, size_t newSize)
{
	PangeaScriptBackend* backend = userData;
	size_t accountedOldSize = pointer ? oldSize : 0;
	if (newSize == 0)
	{
		free(pointer);
		backend->allocatedBytes = accountedOldSize <= backend->allocatedBytes ? backend->allocatedBytes - accountedOldSize : 0;
		return NULL;
	}

	size_t retainedBytes = accountedOldSize <= backend->allocatedBytes ? backend->allocatedBytes - accountedOldSize : 0;
	if (newSize > backend->memoryLimitBytes - retainedBytes)
		return NULL;

	void* resized = realloc(pointer, newSize);
	if (resized)
		backend->allocatedBytes = retainedBytes + newSize;
	return resized;
}

static void copy_error(char* error, int capacity, const char* message)
{
	if (error && capacity > 0) snprintf(error, (size_t) capacity, "%s", message ? message : "Lua error");
}

#include "pangea_script_diagnostics.inc"

static void instruction_budget_hook(lua_State* lua, lua_Debug* debug)
{
	(void) debug;
	PangeaScriptBackend* backend = *(PangeaScriptBackend**)lua_getextraspace(lua);
	if (backend->hasFrameBudget)
	{
		DiagnosticScope diagnostic = begin_diagnostic_scope(backend, lua, 0, backend->activeLocation.callback);
		record_instruction_usage(backend, backend->remainingFrameInstructions < 100 ? backend->remainingFrameInstructions : 100);
		end_diagnostic_scope(backend, diagnostic);
		backend->remainingFrameInstructions -= 100;
		if (backend->remainingFrameInstructions <= 0)
		{
			backend->remainingFrameInstructions = 0;
			luaL_error(lua, "script aggregate frame instruction budget exceeded");
		}
	}
	backend->remainingInstructions -= 100;
	if (backend->remainingInstructions <= 0) luaL_error(lua, "script instruction budget exceeded");
}

static bool admit_frame_instructions(PangeaScriptBackend* backend, char* error, int errorCapacity)
{
	if (!backend->hasFrameBudget) return true;
	if (backend->remainingFrameInstructions <= 0)
	{
		copy_error(error, errorCapacity, "script aggregate frame instruction budget exceeded");
		return false;
	}
	/* Reserve a hook quantum so short callbacks cannot evade the shared bound. */
	backend->remainingFrameInstructions -= 100;
	record_instruction_usage(backend, 100);
	return true;
}

static int dispatch_callback(lua_State* lua)
{
	int arguments=lua_gettop(lua)-1;
	freeze_context_argument(lua,1,arguments);
	lua_call(lua,arguments,LUA_MULTRET);
	return lua_gettop(lua);
}

static int traceback_handler(lua_State* lua)
{
	const char* message = lua_tostring(lua, 1);
	PangeaScriptBackend* backend = *(PangeaScriptBackend**)lua_getextraspace(lua);
	bool nestedFailure = backend->failureSerial != backend->activeFailureSerial &&
		strcmp(backend->failureKind, "rejected-command") != 0;
	if (!nestedFailure) record_diagnostic_failure(backend, "callback-error", message);
	lua_Debug info = {0};
	for (int level = 1; !nestedFailure && level < 32 && lua_getstack(lua, level, &info); level++)
	{
		if (!lua_getinfo(lua, "Sl", &info) || !info.what || !strcmp(info.what, "C")) continue;
		snprintf(backend->failureLocation.source, sizeof(backend->failureLocation.source), "%s", info.source ? info.source : "");
		backend->failureLocation.line = info.currentline > 0 ? info.currentline : 0;
		break;
	}
	luaL_traceback(lua, lua, message ? message : "Lua error", 1);
	return 1;
}

static int protected_call(lua_State* lua, int arguments, int results, int budget, char* error, int errorCapacity)
{
	int functionIndex = lua_gettop(lua) - arguments;
	PangeaScriptBackend* backend=*(PangeaScriptBackend**)lua_getextraspace(lua);
	DiagnosticScope diagnostic = begin_diagnostic_scope(backend, lua, functionIndex, backend->pendingCallback);
	backend->lastCallbackLocation = backend->activeLocation;
	if (!admit_frame_instructions(backend, error, errorCapacity))
	{
		record_diagnostic_failure(backend, "budget-exceeded", error);
		end_diagnostic_scope(backend, diagnostic);
		lua_settop(lua, functionIndex - 1);
		return PANGEA_SCRIPT_BUDGET_EXCEEDED;
	}
	backend->lastHookExecuted = true;
	lua_Hook previousHook=lua_gethook(lua);
	int previousMask=lua_gethookmask(lua), previousCount=lua_gethookcount(lua);
	if (!backend->callbackDepth) backend->remainingInstructions=instruction_limit(backend,budget);
	backend->callbackDepth++;
	lua_pushcfunction(lua,dispatch_callback);
	lua_insert(lua,functionIndex);
	lua_pushcfunction(lua, traceback_handler);
	lua_insert(lua, functionIndex);
	lua_sethook(lua, instruction_budget_hook, LUA_MASKCOUNT, 100);
	int status = lua_pcall(lua, arguments+1, results, functionIndex);
	lua_sethook(lua, previousHook, previousMask, previousCount);
	backend->callbackDepth--;
	lua_remove(lua, functionIndex);
	if (status == LUA_OK)
	{
		backend->lastCallbackLocation = backend->activeLocation;
		end_diagnostic_scope(backend, diagnostic);
		return PANGEA_SCRIPT_OK;
	}
	const char* message = lua_type(lua, -1) == LUA_TSTRING ? lua_tostring(lua, -1) : "Lua error";
	bool budgetExceeded = status == LUA_ERRMEM || strstr(message, "instruction budget") ||
		backend->remainingInstructions <= 0 || (backend->hasFrameBudget && backend->remainingFrameInstructions <= 0);
	if (backend->failureSerial == backend->activeFailureSerial)
		record_diagnostic_failure(backend, budgetExceeded ? "budget-exceeded" : "callback-error", message);
	snprintf(backend->failureKind, sizeof(backend->failureKind), "%s", budgetExceeded ? "budget-exceeded" : "callback-error");
	snprintf(backend->failureMessage, sizeof(backend->failureMessage), "%s", message);
	end_diagnostic_scope(backend, diagnostic);
	copy_error(error, errorCapacity, message);
	lua_pop(lua, 1);
	return budgetExceeded ? PANGEA_SCRIPT_BUDGET_EXCEEDED : PANGEA_SCRIPT_RUNTIME_ERROR;
}

static PangeaScriptStatus validate_hook_result(lua_State* lua, const char* hookName, char* error, int errorCapacity)
{
	if (lua_isnil(lua, -1) || lua_istable(lua, -1)) return PANGEA_SCRIPT_OK;
	char message[160];
	snprintf(message, sizeof(message), "%s must return a table or nil, received %s", hookName, luaL_typename(lua, -1));
	copy_error(error, errorCapacity, message);
	lua_pop(lua, 1);
	return PANGEA_SCRIPT_RUNTIME_ERROR;
}

typedef struct LuaResultField
{
	const char* name;
	int type;
	bool integerOnly;
} LuaResultField;

static const LuaResultField kItemResultFields[] = {{"handled", LUA_TBOOLEAN, false}, {"markInUse", LUA_TBOOLEAN, false}, {"remappedItemType", LUA_TNUMBER, true}};
static const LuaResultField kTriggerResultFields[] = {{"handled", LUA_TBOOLEAN, false}, {"solid", LUA_TBOOLEAN, false}, {"deleteSelf", LUA_TBOOLEAN, false}, {"deleteOther", LUA_TBOOLEAN, false}, {"damagePlayer", LUA_TNUMBER, false}, {"healthDelta", LUA_TNUMBER, false}, {"scoreDelta", LUA_TNUMBER, true}};
static const LuaResultField kPickupResultFields[] = {{"handled", LUA_TBOOLEAN, false}, {"consumePickup", LUA_TBOOLEAN, false}, {"healthDelta", LUA_TNUMBER, false}, {"scoreDelta", LUA_TNUMBER, true}};
static const LuaResultField kWeaponResultFields[] = {{"handled", LUA_TBOOLEAN, false}, {"applyDamage", LUA_TBOOLEAN, false}, {"destroyTarget", LUA_TBOOLEAN, false}, {"damage", LUA_TNUMBER, false}, {"scoreDelta", LUA_TNUMBER, true}};
static const LuaResultField kDamageResultFields[] = {{"handled", LUA_TBOOLEAN, false}, {"applyDamage", LUA_TBOOLEAN, false}, {"damage", LUA_TNUMBER, false}};

static PangeaScriptStatus validate_result_fields(lua_State* lua, const char* hookName, const LuaResultField* fields, int fieldCount, char* error, int errorCapacity)
{
	if (lua_isnil(lua, -1)) return PANGEA_SCRIPT_OK;
	for (int i = 0; i < fieldCount; i++)
	{
		lua_getfield(lua, -1, fields[i].name);
		int actualType = lua_type(lua, -1);
		bool finiteNumber = actualType != LUA_TNUMBER || (isfinite((double) lua_tonumber(lua, -1)) && fabs((double)lua_tonumber(lua, -1)) <= FLT_MAX);
		bool validInteger = !fields[i].integerOnly || (lua_isinteger(lua, -1) && lua_tointeger(lua, -1) >= INT_MIN && lua_tointeger(lua, -1) <= INT_MAX);
		lua_pop(lua, 1);
		if (actualType == LUA_TNIL || (actualType == fields[i].type && finiteNumber && validInteger)) continue;
		char message[192];
		snprintf(message, sizeof(message), fields[i].integerOnly
			? "%s result field '%s' must be an integer or nil"
			: fields[i].type == LUA_TNUMBER
			? "%s result field '%s' must be a finite %s or nil"
			: "%s result field '%s' must be %s or nil", hookName, fields[i].name, lua_typename(lua, fields[i].type));
		copy_error(error, errorCapacity, message);
		lua_pop(lua, 1);
		return PANGEA_SCRIPT_RUNTIME_ERROR;
	}
	return PANGEA_SCRIPT_OK;
}

static void push_vector(lua_State* lua, float x, float y, float z)
{
	lua_createtable(lua, 0, 8);
	lua_pushnumber(lua, x); lua_setfield(lua, -2, "x");
	lua_pushnumber(lua, y); lua_setfield(lua, -2, "y");
	lua_pushnumber(lua, z); lua_setfield(lua, -2, "z");
}

static void push_vector2(lua_State* lua, float x, float y)
{
	lua_createtable(lua, 0, 2);
	lua_pushnumber(lua, x); lua_setfield(lua, -2, "x");
	lua_pushnumber(lua, y); lua_setfield(lua, -2, "y");
}

static bool read_vector(lua_State* lua, int index, PangeaScriptVector3* vector)
{
	if (!lua_istable(lua, index) || !vector) return false;
	float values[3];
	const char* fields[] = {"x", "y", "z"};
	for (int i = 0; i < 3; i++)
	{
		lua_getfield(lua, index, fields[i]);
		if (lua_type(lua, -1) != LUA_TNUMBER || !isfinite((double) lua_tonumber(lua, -1)) || fabs((double)lua_tonumber(lua, -1)) > FLT_MAX)
		{
			lua_pop(lua, 1);
			return false;
		}
		values[i] = (float) lua_tonumber(lua, -1);
		lua_pop(lua, 1);
	}
	*vector = (PangeaScriptVector3){values[0], values[1], values[2]};
	return true;
}

static void push_handle(lua_State* lua, PangeaScriptObjectHandle handle)
{
	lua_createtable(lua, 0, 2);
	lua_pushinteger(lua, handle.id); lua_setfield(lua, -2, "id");
	lua_pushinteger(lua, handle.generation); lua_setfield(lua, -2, "generation");
}

static void push_optional_handle(lua_State* lua, PangeaScriptObjectHandle handle)
{
	if (handle.id <= 0 || handle.generation == 0)
	{
		lua_pushnil(lua);
		return;
	}
	push_handle(lua, handle);
}

static bool read_handle(lua_State* lua, int index, PangeaScriptObjectHandle* handle)
{
	if (!lua_istable(lua, index) || !handle) return false;
	lua_getfield(lua, index, "id");
	if (!lua_isinteger(lua, -1)) { lua_pop(lua, 1); return false; }
	lua_Integer id = lua_tointeger(lua, -1); lua_pop(lua, 1);
	if (id <= 0 || id > INT_MAX) return false;
	lua_getfield(lua, index, "generation");
	if (!lua_isinteger(lua, -1)) { lua_pop(lua, 1); return false; }
	lua_Integer generation = lua_tointeger(lua, -1); lua_pop(lua, 1);
	if (generation <= 0 || (lua_Unsigned)generation > UINT32_MAX) return false;
	*handle = (PangeaScriptObjectHandle){(int)id, (uint32_t)generation};
	return true;
}

static int lua_log(lua_State* lua)
{
	PangeaScript_Log((PangeaScriptLogLevel) lua_tointeger(lua, lua_upvalueindex(1)), "Lua", luaL_checkstring(lua, 1));
	return 0;
}

static int read_optional_native_byte(lua_State* lua, int tableIndex, const char* key, int* value)
{
	lua_getfield(lua, tableIndex, key);
	if (lua_isnil(lua, -1)) { lua_pop(lua, 1); return 0; }
	if (!lua_isinteger(lua, -1)) { lua_pop(lua, 1); return -1; }
	lua_Integer number = lua_tointeger(lua, -1);
	lua_pop(lua, 1);
	if (number < 0 || number > 255) return -1;
	*value = (int) number;
	return 1;
}

static int lua_spawn_native_legacy(lua_State* lua)
{
	char id[96];
	if (lua_isinteger(lua, 1)) snprintf(id, sizeof(id), "%lld", (long long) lua_tointeger(lua, 1));
	else snprintf(id, sizeof(id), "%s", luaL_checkstring(lua, 1));
	PangeaScriptVector3 position;
	if (!read_vector(lua, 2, &position)) return luaL_error(lua, "position must be a Vector3 table");
	int params[4] = {0, 0, 0, 0};
	if (lua_istable(lua, 3))
	{
		if (read_optional_native_byte(lua, 3, "subtype", &params[0]) < 0 || read_optional_native_byte(lua, 3, "amount", &params[1]) < 0)
			return luaL_error(lua, "native spawn subtype and amount must be integers from 0 through 255");
		for (int i = 0; i < 4; i++)
		{
			char key[8]; snprintf(key, sizeof(key), "param%d", i);
			if (read_optional_native_byte(lua, 3, key, &params[i]) < 0)
				return luaL_error(lua, "%s must be an integer from 0 through 255", key);
		}
	}
	PangeaScriptObjectHandle handle = {0};
	PangeaScriptStatus status = PangeaScript_SpawnNative(id, position.x, position.y, position.z, params, &handle);
	PangeaScript_RecordCommandWithMessage("pangea.spawn.native", handle, status, PangeaScript_GetLastError());
	if (status == PANGEA_SCRIPT_OK && handle.id > 0) push_handle(lua, handle); else lua_pushnil(lua);
	return 1;
}

static int lua_spawn_native_result(lua_State* lua)
;

static const char* status_name(PangeaScriptStatus status)
{
	static const char* names[] = {"ok", "not-enabled", "file-not-found", "parse-error", "runtime-error", "bad-argument", "budget-exceeded", "incompatible-item", "config-error"};
	int index = (int) status;
	return index >= 0 && index < (int)(sizeof(names) / sizeof(names[0])) ? names[index] : "unknown";
}

static int push_object_command_result(lua_State* lua, PangeaScriptStatus status, const char* message, bool hasPrimary, PangeaScriptObjectHandle primary)
{
	lua_createtable(lua, 0, 5);
	lua_pushboolean(lua, status == PANGEA_SCRIPT_OK); lua_setfield(lua, -2, "ok");
	lua_pushinteger(lua, status); lua_setfield(lua, -2, "code");
	lua_pushstring(lua, status_name(status)); lua_setfield(lua, -2, "reason");
	lua_pushstring(lua, message ? message : ""); lua_setfield(lua, -2, "message");
	if (hasPrimary) { push_handle(lua, primary); lua_setfield(lua, -2, "primary"); }
	return 1;
}

static int push_object_argument_error(lua_State* lua, const char* message)
{
	return push_object_command_result(lua, PANGEA_SCRIPT_BAD_ARGUMENT, message, false, (PangeaScriptObjectHandle){0});
}

static int push_player_command_result(lua_State* lua, PangeaScriptStatus status, const char* message, int playerNum)
{
	lua_createtable(lua, 0, 5);
	lua_pushboolean(lua, status == PANGEA_SCRIPT_OK); lua_setfield(lua, -2, "ok");
	lua_pushinteger(lua, status); lua_setfield(lua, -2, "code");
	lua_pushstring(lua, status_name(status)); lua_setfield(lua, -2, "reason");
	lua_pushstring(lua, message ? message : ""); lua_setfield(lua, -2, "message");
	lua_pushinteger(lua, playerNum); lua_setfield(lua, -2, "playerNum");
	return 1;
}

static int record_player_command_result(lua_State* lua, const char* command, PangeaScriptStatus status, const char* message, int playerNum)
{
	PangeaScript_RecordCommandWithMessage(command, (PangeaScriptObjectHandle){playerNum, 0}, status, message);
	return push_player_command_result(lua, status, message, playerNum);
}

static int lua_spawn_scripted_legacy(lua_State* lua)
{
	const char* id = luaL_checkstring(lua, 1);
	PangeaScriptVector3 position;
	if (!read_vector(lua, 2, &position)) return luaL_error(lua, "position must be a Vector3 table");
	bool hasScale = false;
	float scale = 1.0f;
	bool hasAnimation = false;
	bool animationIsInteger = false;
	int animationIndex = 0;
	const char* animationName = NULL;
	float animationSpeed = 1.0f;
	float animationBlend = 0.0f;
	if (lua_istable(lua, 3))
	{
		lua_getfield(lua, 3, "scale");
		if (!lua_isnil(lua, -1))
		{
			if (!lua_isnumber(lua, -1))
			{
				lua_pop(lua, 1);
				return luaL_error(lua, "scripted spawn scale must be a number");
			}
			scale = (float) lua_tonumber(lua, -1);
			if (!isfinite(scale) || scale <= 0.0f)
			{
				lua_pop(lua, 1);
				return luaL_error(lua, "scripted spawn scale must be finite and greater than zero");
			}
			hasScale = true;
		}
		lua_pop(lua, 1);

		lua_getfield(lua, 3, "animation");
		if (!lua_isnil(lua, -1))
		{
			hasAnimation = true;
			if (lua_isinteger(lua, -1))
			{
				animationIsInteger = true;
				animationIndex = (int) lua_tointeger(lua, -1);
			}
			else if (lua_isstring(lua, -1))
			{
				animationName = lua_tostring(lua, -1);
			}
			else
			{
				lua_pop(lua, 1);
				return luaL_error(lua, "scripted spawn animation must be a string or integer");
			}
			lua_getfield(lua, 3, "animationSpeed");
			if (!lua_isnil(lua, -1))
			{
				if (!lua_isnumber(lua, -1))
				{
					lua_pop(lua, 2);
					return luaL_error(lua, "scripted spawn animation speed must be a number");
				}
				animationSpeed = (float) lua_tonumber(lua, -1);
			}
			lua_pop(lua, 1);
			lua_getfield(lua, 3, "blendSeconds");
			if (!lua_isnil(lua, -1))
			{
				if (!lua_isnumber(lua, -1))
				{
					lua_pop(lua, 2);
					return luaL_error(lua, "scripted spawn blend seconds must be a number");
				}
				animationBlend = (float) lua_tonumber(lua, -1);
			}
			lua_pop(lua, 1);
			if (!isfinite(animationSpeed) || !isfinite(animationBlend) || animationSpeed < 0.0f || animationBlend < 0.0f)
			{
				lua_pop(lua, 1);
				return luaL_error(lua, "scripted spawn animation values must be finite and non-negative");
			}
		}
		lua_pop(lua, 1);
	}
	PangeaScriptObjectHandle handle = {0};
	PangeaScriptStatus status = PangeaScript_RegisterScriptedObject(id, position.x, position.y, position.z, &handle);
	PangeaScript_RecordCommandWithMessage("pangea.spawn.scripted", handle, status, PangeaScript_GetLastError());
	if (status != PANGEA_SCRIPT_OK || handle.id <= 0) { lua_pushnil(lua); return 1; }
	if (hasScale && !PangeaScript_SetObjectScale(handle, scale))
	{
		(void) PangeaScript_DeleteObject(handle);
		lua_pushnil(lua);
		return 1;
	}
	if (hasAnimation)
	{
		bool applied = animationIsInteger
			? PangeaScript_SetObjectAnimation(handle, animationIndex, animationSpeed, animationBlend)
			: PangeaScript_SetObjectAnimationNamed(handle, animationName, animationSpeed, animationBlend);
		if (!applied)
		{
			(void) PangeaScript_DeleteObject(handle);
			lua_pushnil(lua);
			return 1;
		}
	}
	push_handle(lua, handle);
	return 1;
}

static int lua_object_position(lua_State* lua)
{
	PangeaScriptObjectHandle handle; PangeaScriptVector3 position;
	if (read_handle(lua, 1, &handle) && PangeaScript_GetObjectPosition(handle, &position)) push_vector(lua, position.x, position.y, position.z); else lua_pushnil(lua);
	return 1;
}

static int lua_object_velocity(lua_State* lua)
{
	PangeaScriptObjectHandle handle;
	PangeaScriptVector3 velocity;
	if (read_handle(lua, 1, &handle) && PangeaScript_GetObjectVelocity(handle, &velocity))
		push_vector(lua, velocity.x, velocity.y, velocity.z);
	else
		lua_pushnil(lua);
	return 1;
}

static int lua_object_rotation(lua_State* lua)
{
	PangeaScriptObjectHandle handle;
	PangeaScriptVector3 rotation;
	if (read_handle(lua, 1, &handle) && PangeaScript_GetObjectRotation(handle, &rotation))
		push_vector(lua, rotation.x, rotation.y, rotation.z);
	else
		lua_pushnil(lua);
	return 1;
}

static int lua_object_scale(lua_State* lua)
{
	PangeaScriptObjectHandle handle;
	float scale;
	if (read_handle(lua, 1, &handle) && PangeaScript_GetObjectScale(handle, &scale))
		lua_pushnumber(lua, scale);
	else
		lua_pushnil(lua);
	return 1;
}

static int lua_object_animation(lua_State* lua)
{
	PangeaScriptObjectHandle handle;
	int animation;
	if (read_handle(lua, 1, &handle) && PangeaScript_GetObjectAnimation(handle, &animation))
		lua_pushinteger(lua, animation);
	else
		lua_pushnil(lua);
	return 1;
}

static int lua_object_animation_speed(lua_State* lua)
{
	PangeaScriptObjectHandle handle;
	float speed;
	if (read_handle(lua, 1, &handle) && PangeaScript_GetObjectAnimationSpeed(handle, &speed))
		lua_pushnumber(lua, speed);
	else
		lua_pushnil(lua);
	return 1;
}

static int lua_object_animation_frame(lua_State* lua)
{
	PangeaScriptObjectHandle handle;
	int frame;
	if (read_handle(lua, 1, &handle) && PangeaScript_GetObjectAnimationFrame(handle, &frame))
	{
		lua_pushinteger(lua, frame);
		return 1;
	}
	lua_pushnil(lua);
	return 1;
}

static int lua_object_active(lua_State* lua)
{
	PangeaScriptObjectHandle handle;
	bool active;
	if (read_handle(lua, 1, &handle) && PangeaScript_GetObjectActive(handle, &active))
		lua_pushboolean(lua, active);
	else
		lua_pushnil(lua);
	return 1;
}

static int lua_object_health(lua_State* lua)
{
	PangeaScriptObjectHandle handle;
	float health;
	if (read_handle(lua, 1, &handle) && PangeaScript_GetObjectHealth(handle, &health))
		lua_pushnumber(lua, health);
	else
		lua_pushnil(lua);
	return 1;
}

static int lua_object_damage(lua_State* lua)
{
	PangeaScriptObjectHandle handle;
	float damage;
	if (read_handle(lua, 1, &handle) && PangeaScript_GetObjectDamage(handle, &damage))
		lua_pushnumber(lua, damage);
	else
		lua_pushnil(lua);
	return 1;
}

static int lua_object_collision_enabled(lua_State* lua)
{
	PangeaScriptObjectHandle handle;
	bool enabled;
	if (read_handle(lua, 1, &handle) && PangeaScript_GetObjectCollisionEnabled(handle, &enabled))
		lua_pushboolean(lua, enabled);
	else
		lua_pushnil(lua);
	return 1;
}

static const char* object_source_kind_name(PangeaScriptObjectSourceKind kind)
{
	if (kind == PANGEA_SCRIPT_SOURCE_TERRAIN) return "terrain";
	if (kind == PANGEA_SCRIPT_SOURCE_SPLINE) return "spline";
	if (kind == PANGEA_SCRIPT_SOURCE_MAP) return "map";
	return "none";
}

static int lua_object_source(lua_State* lua)
{
	PangeaScriptObjectHandle handle;
	PangeaScriptObjectSource source;
	if (!read_handle(lua, 1, &handle) || !PangeaScript_GetObjectSource(handle, &source))
	{
		lua_pushnil(lua);
		return 1;
	}
	lua_createtable(lua, 0, 8);
	lua_pushstring(lua, object_source_kind_name(source.kind)); lua_setfield(lua, -2, "kind");
	lua_pushinteger(lua, source.itemIndex); lua_setfield(lua, -2, "itemIndex");
	lua_pushinteger(lua, source.nativeType); lua_setfield(lua, -2, "nativeType");
	lua_pushinteger(lua, source.splineNum); lua_setfield(lua, -2, "splineNum");
	lua_pushnumber(lua, source.x); lua_setfield(lua, -2, "x");
	lua_pushnumber(lua, source.y); lua_setfield(lua, -2, "y");
	lua_pushnumber(lua, source.z); lua_setfield(lua, -2, "z");
	lua_pushnumber(lua, source.placement); lua_setfield(lua, -2, "placement");
	return 1;
}

static int lua_object_set_position(lua_State* lua)
{
	PangeaScriptObjectHandle handle; PangeaScriptVector3 position;
	lua_pushboolean(lua, read_handle(lua, 1, &handle) && read_vector(lua, 2, &position) && PangeaScript_SetObjectPosition(handle, &position)); return 1;
}

static int lua_object_set_position_result(lua_State* lua)
{
	PangeaScriptObjectHandle handle; PangeaScriptVector3 position;
	if (!read_handle(lua, 1, &handle)) return push_object_argument_error(lua, "Object handle must contain a positive id and generation");
	if (!read_vector(lua, 2, &position)) return push_object_argument_error(lua, "Object position must contain finite x, y, and z values");
	(void) PangeaScript_SetObjectPosition(handle, &position);
	return push_object_command_result(lua, PangeaScript_GetLastStatus(), PangeaScript_GetLastError(), true, handle);
}

static int lua_object_set_position_offset(lua_State* lua)
{
	PangeaScriptObjectHandle handle; PangeaScriptVector3 offset;
	lua_pushboolean(lua, read_handle(lua, 1, &handle) && read_vector(lua, 2, &offset) && PangeaScript_SetObjectPositionOffset(handle, &offset)); return 1;
}

static int lua_object_set_position_offset_result(lua_State* lua)
{
	PangeaScriptObjectHandle handle; PangeaScriptVector3 offset;
	if (!read_handle(lua, 1, &handle)) return push_object_argument_error(lua, "Object handle must contain a positive id and generation");
	if (!read_vector(lua, 2, &offset)) return push_object_argument_error(lua, "Object position offset must contain finite x, y, and z values");
	(void) PangeaScript_SetObjectPositionOffset(handle, &offset);
	return push_object_command_result(lua, PangeaScript_GetLastStatus(), PangeaScript_GetLastError(), true, handle);
}

static int lua_object_set_velocity(lua_State* lua)
{
	PangeaScriptObjectHandle handle; PangeaScriptVector3 velocity;
	lua_pushboolean(lua, read_handle(lua, 1, &handle) && read_vector(lua, 2, &velocity) && PangeaScript_SetObjectVelocity(handle, &velocity)); return 1;
}

static int lua_object_set_velocity_result(lua_State* lua)
{
	PangeaScriptObjectHandle handle; PangeaScriptVector3 velocity;
	if (!read_handle(lua, 1, &handle)) return push_object_argument_error(lua, "Object handle must contain a positive id and generation");
	if (!read_vector(lua, 2, &velocity)) return push_object_argument_error(lua, "Object velocity must contain finite x, y, and z values");
	(void) PangeaScript_SetObjectVelocity(handle, &velocity);
	return push_object_command_result(lua, PangeaScript_GetLastStatus(), PangeaScript_GetLastError(), true, handle);
}

static int lua_object_set_rotation_result(lua_State* lua)
{
	PangeaScriptObjectHandle handle; PangeaScriptVector3 rotation;
	if (!read_handle(lua, 1, &handle)) return push_object_argument_error(lua, "Object handle must contain a positive id and generation");
	if (!read_vector(lua, 2, &rotation)) return push_object_argument_error(lua, "Object rotation must contain finite x, y, and z values");
	(void) PangeaScript_SetObjectRotation(handle, &rotation);
	return push_object_command_result(lua, PangeaScript_GetLastStatus(), PangeaScript_GetLastError(), true, handle);
}

static int lua_object_set_scale_result(lua_State* lua)
{
	PangeaScriptObjectHandle handle;
	if (!read_handle(lua, 1, &handle)) return push_object_argument_error(lua, "Object handle must contain a positive id and generation");
	if (!lua_isnumber(lua, 2)) return push_object_argument_error(lua, "Object scale must be a number");
	(void) PangeaScript_SetObjectScale(handle, (float) lua_tonumber(lua, 2));
	return push_object_command_result(lua, PangeaScript_GetLastStatus(), PangeaScript_GetLastError(), true, handle);
}

static bool read_animation_values(lua_State* lua, float* speed, float* blend)
{
	if (lua_isnoneornil(lua, 3)) *speed = 1.0f;
	else if (lua_isnumber(lua, 3)) *speed = (float) lua_tonumber(lua, 3);
	else return false;
	if (lua_isnoneornil(lua, 4)) *blend = 0.0f;
	else if (lua_isnumber(lua, 4)) *blend = (float) lua_tonumber(lua, 4);
	else return false;
	return isfinite(*speed) && isfinite(*blend) && *speed >= 0.0f && *blend >= 0.0f;
}

static int lua_object_set_animation_result(lua_State* lua)
{
	PangeaScriptObjectHandle handle;
	float speed; float blend;
	if (!read_handle(lua, 1, &handle)) return push_object_argument_error(lua, "Object handle must contain a positive id and generation");
	if (!read_animation_values(lua, &speed, &blend)) return push_object_argument_error(lua, "Animation speed and blend must be finite and non-negative");
	if (lua_isinteger(lua, 2))
		(void) PangeaScript_SetObjectAnimation(handle, (int) lua_tointeger(lua, 2), speed, blend);
	else if (lua_isstring(lua, 2))
		(void) PangeaScript_SetObjectAnimationNamed(handle, lua_tostring(lua, 2), speed, blend);
	else return push_object_argument_error(lua, "Animation must be a string or integer");
	return push_object_command_result(lua, PangeaScript_GetLastStatus(), PangeaScript_GetLastError(), true, handle);
}

static int lua_object_script_controlled(lua_State* lua)
{
	PangeaScriptObjectHandle handle;
	lua_pushboolean(lua,read_handle(lua,1,&handle) && PangeaScript_ObjectIsScriptControlled(handle));
	return 1;
}

static int lua_object_set_script_controlled(lua_State* lua)
{
	PangeaScriptObjectHandle handle;
	lua_pushboolean(lua,read_handle(lua,1,&handle) && lua_isboolean(lua,2) && PangeaScript_SetObjectScriptControlled(handle,lua_toboolean(lua,2)));
	return 1;
}

static int lua_object_set_script_controlled_result(lua_State* lua)
{
	PangeaScriptObjectHandle handle;
	if (!read_handle(lua,1,&handle) || !lua_isboolean(lua,2)) return push_object_argument_error(lua,"A live handle and boolean controller ownership are required");
	(void)PangeaScript_SetObjectScriptControlled(handle,lua_toboolean(lua,2));
	return push_object_command_result(lua,PangeaScript_GetLastStatus(),PangeaScript_GetLastError(),true,handle);
}

static int set_combat_value(lua_State* lua, bool health, bool result)
{
	PangeaScriptObjectHandle handle;
	if (!read_handle(lua,1,&handle) || lua_type(lua,2)!=LUA_TNUMBER)
	{
		if (result) return push_object_argument_error(lua,"A live handle and numeric combat value are required");
		lua_pushboolean(lua,false); return 1;
	}
	float value=(float)lua_tonumber(lua,2);
	bool success=health ? PangeaScript_SetObjectHealth(handle,value) : PangeaScript_SetObjectDamage(handle,value);
	if (result) return push_object_command_result(lua,PangeaScript_GetLastStatus(),PangeaScript_GetLastError(),true,handle);
	lua_pushboolean(lua,success); return 1;
}

static int lua_object_set_health(lua_State* lua) { return set_combat_value(lua,true,false); }
static int lua_object_set_health_result(lua_State* lua) { return set_combat_value(lua,true,true); }
static int lua_object_set_damage(lua_State* lua) { return set_combat_value(lua,false,false); }
static int lua_object_set_damage_result(lua_State* lua) { return set_combat_value(lua,false,true); }

static int lua_object_set_opacity_result(lua_State* lua)
{
	PangeaScriptObjectHandle handle;
	if (!read_handle(lua, 1, &handle) || lua_type(lua, 2) != LUA_TNUMBER)
		return push_object_argument_error(lua, "A live handle and numeric opacity are required");
	(void) PangeaScript_SetObjectOpacity(handle, (float)lua_tonumber(lua, 2));
	return push_object_command_result(lua, PangeaScript_GetLastStatus(), PangeaScript_GetLastError(), true, handle);
}

static int lua_object_set_opacity(lua_State* lua)
{
	PangeaScriptObjectHandle handle;
	lua_pushboolean(lua, read_handle(lua, 1, &handle) && lua_type(lua, 2) == LUA_TNUMBER &&
		PangeaScript_SetObjectOpacity(handle, (float)lua_tonumber(lua, 2)));
	return 1;
}

static int lua_input_get(lua_State* lua)
{
	lua_Integer player=lua_isnoneornil(lua,1) ? 0 : lua_isinteger(lua,1) ? lua_tointeger(lua,1) : -1;
	PangeaScriptInputSnapshot input;
	if (player<0 || player>INT_MAX || !PangeaScript_GetInput((int)player,&input)) { lua_pushnil(lua); return 1; }
	lua_createtable(lua,0,6);
	lua_pushnumber(lua,input.moveX); lua_setfield(lua,-2,"moveX");
	lua_pushnumber(lua,input.moveY); lua_setfield(lua,-2,"moveY");
	lua_pushnumber(lua,input.lookX); lua_setfield(lua,-2,"lookX");
	lua_pushnumber(lua,input.lookY); lua_setfield(lua,-2,"lookY");
	if (input.hasAim) { push_vector(lua,input.aim.x,input.aim.y,input.aim.z); lua_setfield(lua,-2,"aim"); }
	lua_createtable(lua,0,input.actionCount);
	for (int i=0; i<input.actionCount; i++)
	{
		lua_createtable(lua,0,3);
		lua_pushboolean(lua,input.actions[i].held); lua_setfield(lua,-2,"held");
		lua_pushboolean(lua,input.actions[i].pressed); lua_setfield(lua,-2,"pressed");
		lua_pushboolean(lua,input.actions[i].released); lua_setfield(lua,-2,"released");
		lua_setfield(lua,-2,input.actions[i].name);
	}
	lua_setfield(lua,-2,"actions"); return 1;
}

static int lua_world_sample_terrain(lua_State* lua)
{
	PangeaScriptTerrainSample sample;
	if (lua_type(lua,1)!=LUA_TNUMBER || lua_type(lua,2)!=LUA_TNUMBER || !PangeaScript_SampleTerrain((float)lua_tonumber(lua,1),(float)lua_tonumber(lua,2),&sample)) { lua_pushnil(lua); return 1; }
	lua_createtable(lua,0,4);
	lua_pushnumber(lua,sample.height); lua_setfield(lua,-2,"height");
	push_vector(lua,sample.normal.x,sample.normal.y,sample.normal.z); lua_setfield(lua,-2,"normal");
	lua_pushinteger(lua,sample.surfaceType); lua_setfield(lua,-2,"surfaceType");
	if (sample.hasWater) { lua_pushnumber(lua,sample.waterHeight); lua_setfield(lua,-2,"waterHeight"); }
	return 1;
}

static int lua_world_sample_tile(lua_State* lua)
{
	PangeaScriptTileSample sample;
	if (lua_type(lua,1)!=LUA_TNUMBER || lua_type(lua,2)!=LUA_TNUMBER || !PangeaScript_SampleTile((float)lua_tonumber(lua,1),(float)lua_tonumber(lua,2),&sample)) { lua_pushnil(lua); return 1; }
	lua_createtable(lua,0,3);
	lua_pushinteger(lua,sample.tileType); lua_setfield(lua,-2,"tileType");
	lua_pushinteger(lua,sample.flags); lua_setfield(lua,-2,"flags");
	lua_pushboolean(lua,sample.solid); lua_setfield(lua,-2,"solid");
	return 1;
}

static bool read_bounds(lua_State* lua, int index, PangeaScriptBounds* bounds)
{
	if (!lua_istable(lua,index)) return false;
	lua_getfield(lua,index,"min"); bool valid=read_vector(lua,-1,&bounds->min); lua_pop(lua,1);
	lua_getfield(lua,index,"max"); valid=read_vector(lua,-1,&bounds->max) && valid; lua_pop(lua,1);
	return valid;
}

static int lua_world_categories(lua_State* lua)
{
	const PangeaScriptGameplayOps* ops=PangeaScript_GetGameplayOps();
	lua_createtable(lua,ops ? ops->collisionCategoryCount : 0,0);
	for (int i=0; ops && ops->collisionCategories && i<ops->collisionCategoryCount; i++)
	{
		lua_pushstring(lua,ops->collisionCategories[i].name); lua_rawseti(lua,-2,i+1);
	}
	int next = ops ? ops->collisionCategoryCount+1 : 1;
	if (ops && ops->visitGeometry) {
		lua_pushstring(lua,"world"); lua_rawseti(lua,-2,next++);
		if (ops->geometrySurfaces & (1u << PANGEA_SCRIPT_SURFACE_TERRAIN)) { lua_pushstring(lua,"terrain"); lua_rawseti(lua,-2,next++); }
		if (ops->geometrySurfaces & (1u << PANGEA_SCRIPT_SURFACE_FENCE)) { lua_pushstring(lua,"fence"); lua_rawseti(lua,-2,next++); }
	}
	return 1;
}

static int push_query_status(lua_State* lua, PangeaScriptStatus status)
{
	const char* message=status==PANGEA_SCRIPT_OK ? "" :
		status==PANGEA_SCRIPT_BAD_ARGUMENT ? "Query requires finite coordinates, ordered bounds and a supported category" :
		status==PANGEA_SCRIPT_INCOMPATIBLE_ITEM ? "Requested collision geometry is unavailable in this game mode" :
		status==PANGEA_SCRIPT_BUDGET_EXCEEDED ? "Collision query exceeded its traversal or result budget" :
		"Native collision traversal did not complete; no partial result is returned";
	push_object_command_result(lua,status,message,false,(PangeaScriptObjectHandle){0});
	return 2;
}

static int lua_world_overlap_box(lua_State* lua)
{
	PangeaScriptBounds bounds; PangeaScriptObjectHandle results[65]; int count=0;
	PangeaScriptStatus status=PANGEA_SCRIPT_BAD_ARGUMENT;
	if (read_bounds(lua,1,&bounds) && lua_type(lua,2)==LUA_TSTRING) status=PangeaScript_OverlapBoxResult(&bounds,lua_tostring(lua,2),results,65,&count);
	if (status==PANGEA_SCRIPT_OK && count>64) status=PANGEA_SCRIPT_BUDGET_EXCEEDED;
	if (status!=PANGEA_SCRIPT_OK) { lua_pushnil(lua); return push_query_status(lua,status); }
	lua_createtable(lua,count,0);
	for (int i=0; i<count; i++) { push_handle(lua,results[i]); lua_rawseti(lua,-2,i+1); }
	return push_query_status(lua,status);
}

static int lua_player_state_fields(lua_State* lua)
{
	const PangeaScriptGameplayOps* ops=PangeaScript_GetGameplayOps();
	lua_createtable(lua,ops ? ops->stateFieldCount : 0,0);
	for (int i=0; ops && ops->stateFields && i<ops->stateFieldCount; i++)
	{
		const PangeaScriptStateField* field=&ops->stateFields[i];
		lua_createtable(lua,0,6);
		lua_pushstring(lua,field->key); lua_setfield(lua,-2,"key");
		lua_pushstring(lua,field->type==PANGEA_SCRIPT_STATE_BOOLEAN ? "boolean" : "number"); lua_setfield(lua,-2,"type");
		lua_pushboolean(lua,field->writable); lua_setfield(lua,-2,"writable");
		lua_pushnumber(lua,field->min); lua_setfield(lua,-2,"min");
		lua_pushnumber(lua,field->max); lua_setfield(lua,-2,"max");
		lua_pushboolean(lua,field->playerScoped); lua_setfield(lua,-2,"playerScoped");
		lua_rawseti(lua,-2,i+1);
	}
	return 1;
}

static bool read_player_index(lua_State* lua, int index, int* player)
{
	if (!lua_isinteger(lua,index)) return false;
	lua_Integer value=lua_tointeger(lua,index);
	if (value<0 || value>INT_MAX) return false;
	*player=(int)value; return true;
}

static int lua_player_get_state(lua_State* lua)
{
	int player; PangeaScriptStateValue value;
	if (!read_player_index(lua,1,&player) || lua_type(lua,2)!=LUA_TSTRING || !PangeaScript_GetState(player,lua_tostring(lua,2),&value)) { lua_pushnil(lua); return 1; }
	if (value.type==PANGEA_SCRIPT_STATE_BOOLEAN) lua_pushboolean(lua,value.boolean);
	else lua_pushnumber(lua,value.number);
	return 1;
}

static int lua_player_set_state(lua_State* lua)
{
	int player; PangeaScriptStateValue value={0};
	if (!read_player_index(lua,1,&player) || lua_type(lua,2)!=LUA_TSTRING || (lua_type(lua,3)!=LUA_TNUMBER && !lua_isboolean(lua,3))) return push_object_argument_error(lua,"Player index, named field and numeric or boolean value are required");
	value.type=lua_isboolean(lua,3) ? PANGEA_SCRIPT_STATE_BOOLEAN : PANGEA_SCRIPT_STATE_NUMBER;
	value.boolean=lua_toboolean(lua,3); value.number=lua_tonumber(lua,3);
	PangeaScriptStatus status=PangeaScript_SetState(player,lua_tostring(lua,2),&value);
	return push_object_command_result(lua,status,PangeaScript_GetLastError(),false,(PangeaScriptObjectHandle){0});
}

static int lua_level_complete(lua_State* lua)
{
	int player;
	if (!read_player_index(lua,1,&player) || !lua_isboolean(lua,2)) return push_object_argument_error(lua,"Player index and boolean outcome are required");
	PangeaScriptStatus status=PangeaScript_Complete(player,lua_toboolean(lua,2));
	return push_object_command_result(lua,status,PangeaScript_GetLastError(),false,(PangeaScriptObjectHandle){0});
}

static int lua_level_rules_controlled(lua_State* lua)
{
	lua_pushboolean(lua,PangeaScript_RulesAreScriptControlled()); return 1;
}

static int lua_level_set_rules_controlled(lua_State* lua)
{
	if (!lua_isboolean(lua,1)) return push_object_argument_error(lua,"Rule ownership must be boolean");
	PangeaScriptStatus status=PangeaScript_SetRulesScriptControlled(lua_toboolean(lua,1));
	return push_object_command_result(lua,status,PangeaScript_GetLastError(),false,(PangeaScriptObjectHandle){0});
}

static int lua_object_joint_position(lua_State* lua)
{
	PangeaScriptObjectHandle handle; PangeaScriptVector3 position; int joint;
	if (!read_handle(lua,1,&handle) || !read_player_index(lua,2,&joint) || !PangeaScript_GetJointPosition(handle,joint,&position)) { lua_pushnil(lua); return 1; }
	push_vector(lua,position.x,position.y,position.z); return 1;
}

static int lua_object_attach(lua_State* lua)
{
	PangeaScriptObjectHandle child,parent; int joint=-1; PangeaScriptVector3 offset={0};
	if (!read_handle(lua,1,&child) || !read_handle(lua,2,&parent)) return push_object_argument_error(lua,"Attachment requires child and parent handles");
	if (!lua_isnoneornil(lua,3))
	{
		if (!lua_istable(lua,3)) return push_object_argument_error(lua,"Attachment options must be a table");
		lua_getfield(lua,3,"joint");
		if (!lua_isnil(lua,-1))
		{
			if (!lua_isinteger(lua,-1) || lua_tointeger(lua,-1)< -1 || lua_tointeger(lua,-1)>INT_MAX) { lua_pop(lua,1); return push_object_argument_error(lua,"Joint index must be an integer greater than or equal to -1"); }
			joint=(int)lua_tointeger(lua,-1);
		}
		lua_pop(lua,1); lua_getfield(lua,3,"offset");
		if (!lua_isnil(lua,-1) && !read_vector(lua,-1,&offset)) { lua_pop(lua,1); return push_object_argument_error(lua,"Offset must contain finite coordinates"); }
		lua_pop(lua,1);
	}
	(void)PangeaScript_AttachObject(child,parent,joint,&offset);
	return push_object_command_result(lua,PangeaScript_GetLastStatus(),PangeaScript_GetLastError(),true,child);
}

static int lua_object_detach(lua_State* lua)
{
	PangeaScriptObjectHandle handle;
	if (!read_handle(lua,1,&handle)) return push_object_argument_error(lua,"Object handle is required");
	(void)PangeaScript_DetachObject(handle);
	return push_object_command_result(lua,PangeaScript_GetLastStatus(),PangeaScript_GetLastError(),true,handle);
}

static void push_bounds(lua_State* lua, const PangeaScriptBounds* bounds)
{
	lua_createtable(lua,0,2);
	push_vector(lua,bounds->min.x,bounds->min.y,bounds->min.z); lua_setfield(lua,-2,"min");
	push_vector(lua,bounds->max.x,bounds->max.y,bounds->max.z); lua_setfield(lua,-2,"max");
}

static int lua_object_bounds(lua_State* lua)
{
	PangeaScriptObjectHandle handle; PangeaScriptBounds bounds;
	if (!read_handle(lua,1,&handle) || !PangeaScript_GetObjectBounds(handle,&bounds)) { lua_pushnil(lua); return 1; }
	push_bounds(lua,&bounds); return 1;
}

static void push_collision_hit(lua_State* lua, const PangeaScriptCollisionHit* hit)
{
	lua_createtable(lua,0,5);
	if (hit->object.id) { push_handle(lua,hit->object); lua_setfield(lua,-2,"object"); }
	lua_pushstring(lua, hit->surface == PANGEA_SCRIPT_SURFACE_TERRAIN ? "terrain" : hit->surface == PANGEA_SCRIPT_SURFACE_FENCE ? "fence" : "object"); lua_setfield(lua,-2,"surface");
	lua_pushnumber(lua,hit->fraction); lua_setfield(lua,-2,"fraction");
	push_vector(lua,hit->position.x,hit->position.y,hit->position.z); lua_setfield(lua,-2,"position");
	push_vector(lua,hit->normal.x,hit->normal.y,hit->normal.z); lua_setfield(lua,-2,"normal");
}

static int lua_world_raycast(lua_State* lua)
{
	PangeaScriptVector3 from,to; PangeaScriptObjectHandle ignore={0}; PangeaScriptCollisionHit hit={0};
	PangeaScriptStatus status=PANGEA_SCRIPT_BAD_ARGUMENT;
	if (read_vector(lua,1,&from) && read_vector(lua,2,&to) && lua_type(lua,3)==LUA_TSTRING &&
		(lua_isnoneornil(lua,4) || read_handle(lua,4,&ignore))) status=PangeaScript_RaycastResult(&from,&to,lua_tostring(lua,3),ignore,&hit);
	if (status==PANGEA_SCRIPT_OK && hit.surface) push_collision_hit(lua,&hit); else lua_pushnil(lua);
	return push_query_status(lua,status);
}

static int lua_world_sweep_box(lua_State* lua)
{
	PangeaScriptBounds bounds; PangeaScriptVector3 delta; PangeaScriptObjectHandle ignore={0}; PangeaScriptCollisionHit hit={0};
	PangeaScriptStatus status=PANGEA_SCRIPT_BAD_ARGUMENT;
	if (read_bounds(lua,1,&bounds) && read_vector(lua,2,&delta) && lua_type(lua,3)==LUA_TSTRING &&
		(lua_isnoneornil(lua,4) || read_handle(lua,4,&ignore))) status=PangeaScript_SweepBoxResult(&bounds,&delta,lua_tostring(lua,3),ignore,&hit);
	if (status==PANGEA_SCRIPT_OK && hit.surface) push_collision_hit(lua,&hit); else lua_pushnil(lua);
	return push_query_status(lua,status);
}

static int lua_object_move_kinematic(lua_State* lua)
{
	PangeaScriptObjectHandle handle={0}; PangeaScriptVector3 delta; PangeaScriptKinematicResult result={0};
	PangeaScriptVector3 before = {0};
	PangeaScriptStatus status=PANGEA_SCRIPT_BAD_ARGUMENT;
	if (read_handle(lua,1,&handle) && read_vector(lua,2,&delta) && lua_type(lua,3)==LUA_TSTRING)
	{
		(void) PangeaScript_GetObjectPosition(handle, &before);
		status=PangeaScript_MoveKinematic(handle,&delta,lua_tostring(lua,3),&result);
	}
	push_object_command_result(lua,status,status==PANGEA_SCRIPT_BAD_ARGUMENT ? "Live handle, finite displacement and collision category are required" : PangeaScript_GetLastError(),handle.id>0,handle);
	if (status==PANGEA_SCRIPT_OK)
	{
		push_vector(lua,result.position.x,result.position.y,result.position.z); lua_setfield(lua,-2,"position");
		PangeaScriptVector3 applied = {result.position.x-before.x, result.position.y-before.y, result.position.z-before.z};
		push_vector(lua, applied.x, applied.y, applied.z); lua_setfield(lua, -2, "appliedDelta");
		bool reached = fabsf(delta.x-applied.x)<0.01f && fabsf(delta.y-applied.y)<0.01f && fabsf(delta.z-applied.z)<0.01f;
		lua_pushboolean(lua, reached); lua_setfield(lua, -2, "completed");
		lua_pushboolean(lua, !reached); lua_setfield(lua, -2, "blocked");
	}
	lua_createtable(lua,status==PANGEA_SCRIPT_OK ? result.contactCount : 0,0);
	for (int i=0; status==PANGEA_SCRIPT_OK && i<result.contactCount; i++) { push_collision_hit(lua,&result.contacts[i]); lua_rawseti(lua,-2,i+1); }
	lua_setfield(lua,-2,"contacts"); return 1;
}

static int lua_object_set_active(lua_State* lua)
{
	PangeaScriptObjectHandle handle;
	if (!read_handle(lua, 1, &handle) || !lua_isboolean(lua, 2))
	{
		lua_pushboolean(lua, false);
		return 1;
	}
	lua_pushboolean(lua, PangeaScript_SetObjectActive(handle, lua_toboolean(lua, 2)));
	return 1;
}

static int lua_object_set_collision_enabled(lua_State* lua)
{
	PangeaScriptObjectHandle handle;
	if (!read_handle(lua, 1, &handle) || !lua_isboolean(lua, 2))
	{
		lua_pushboolean(lua, false);
		return 1;
	}
	lua_pushboolean(lua, PangeaScript_SetObjectCollisionEnabled(handle, lua_toboolean(lua, 2)));
	return 1;
}

static int lua_object_set_collision_enabled_result(lua_State* lua)
{
	PangeaScriptObjectHandle handle;
	if (!read_handle(lua, 1, &handle))
		return push_object_argument_error(lua, "Object handle must contain a positive id and generation");
	if (!lua_isboolean(lua, 2))
		return push_object_argument_error(lua, "Object collision state must be boolean");
	(void) PangeaScript_SetObjectCollisionEnabled(handle, lua_toboolean(lua, 2));
	return push_object_command_result(lua, PangeaScript_GetLastStatus(), PangeaScript_GetLastError(), true, handle);
}

static int lua_object_set_active_result(lua_State* lua)
{
	PangeaScriptObjectHandle handle;
	if (!read_handle(lua, 1, &handle))
		return push_object_argument_error(lua, "Object handle must contain a positive id and generation");
	if (!lua_isboolean(lua, 2))
		return push_object_argument_error(lua, "Object active state must be boolean");
	(void) PangeaScript_SetObjectActive(handle, lua_toboolean(lua, 2));
	return push_object_command_result(lua, PangeaScript_GetLastStatus(), PangeaScript_GetLastError(), true, handle);
}

static int lua_object_delete(lua_State* lua)
{
	PangeaScriptObjectHandle handle; lua_pushboolean(lua, read_handle(lua, 1, &handle) && PangeaScript_DeleteObject(handle)); return 1;
}

static int lua_object_delete_result(lua_State* lua)
{
	PangeaScriptObjectHandle handle;
	if (!read_handle(lua, 1, &handle)) return push_object_argument_error(lua, "Object handle must contain a positive id and generation");
	(void) PangeaScript_DeleteObject(handle);
	return push_object_command_result(lua, PangeaScript_GetLastStatus(), PangeaScript_GetLastError(), true, handle);
}

static int lua_object_exists(lua_State* lua)
{
	PangeaScriptObjectHandle handle; lua_pushboolean(lua, read_handle(lua, 1, &handle) && PangeaScript_ObjectExists(handle)); return 1;
}

static int lua_object_tags(lua_State* lua)
{
	PangeaScriptObjectHandle handle;
	if (!read_handle(lua, 1, &handle)) { lua_createtable(lua, 0, 0); return 1; }
	int count = PangeaScript_GetObjectTagCount(handle); lua_createtable(lua, count, 0);
	for (int i = 0; i < count; i++) { lua_pushstring(lua, PangeaScript_GetObjectTag(handle, i)); lua_rawseti(lua, -2, i + 1); }
	return 1;
}

static int lua_object_has_tag(lua_State* lua)
{
	PangeaScriptObjectHandle handle; const char* expected = luaL_checkstring(lua, 2); bool found = false;
	if (read_handle(lua, 1, &handle)) for (int i = 0; i < PangeaScript_GetObjectTagCount(handle); i++) found |= strcmp(PangeaScript_GetObjectTag(handle, i), expected) == 0;
	lua_pushboolean(lua, found); return 1;
}

static int lua_object_type(lua_State* lua)
{
	PangeaScriptObjectHandle handle;
	const char* objectType;
	if (!read_handle(lua, 1, &handle) || (objectType = PangeaScript_GetObjectType(handle)) == NULL)
	{
		lua_pushnil(lua);
		return 1;
	}
	lua_pushstring(lua, objectType);
	return 1;
}

static int lua_object_category(lua_State* lua)
{
	PangeaScriptObjectHandle handle;
	const char* category;
	if (!read_handle(lua, 1, &handle) || (category = PangeaScript_GetObjectCategory(handle)) == NULL)
	{
		lua_pushnil(lua);
		return 1;
	}
	lua_pushstring(lua, category);
	return 1;
}

static bool object_has_tag(PangeaScriptObjectHandle handle, const char* expected)
{
	for (int i = 0; i < PangeaScript_GetObjectTagCount(handle); i++)
		if (strcmp(PangeaScript_GetObjectTag(handle, i), expected) == 0) return true;
	return false;
}

static int lua_object_all(lua_State* lua)
{
	int count = PangeaScript_GetRegisteredObjectCount();
	lua_createtable(lua, count, 0);
	int outputIndex = 1;
	for (int i = 0; i < count; i++)
	{
		PangeaScriptObjectHandle handle;
		if (!PangeaScript_GetRegisteredObjectHandle(i, &handle)) continue;
		push_handle(lua, handle);
		lua_rawseti(lua, -2, outputIndex++);
	}
	return 1;
}

static int lua_object_find_by_tag(lua_State* lua)
{
	const char* tag = luaL_checkstring(lua, 1);
	int count = PangeaScript_GetRegisteredObjectCount();
	lua_createtable(lua, count, 0);
	int outputIndex = 1;
	for (int i = 0; i < count; i++)
	{
		PangeaScriptObjectHandle handle;
		if (!PangeaScript_GetRegisteredObjectHandle(i, &handle) || !object_has_tag(handle, tag)) continue;
		push_handle(lua, handle);
		lua_rawseti(lua, -2, outputIndex++);
	}
	return 1;
}

static int lua_object_nearest(lua_State* lua)
{
	PangeaScriptVector3 origin;
	if (!read_vector(lua, 1, &origin)) return luaL_error(lua, "origin must be a finite Vector3 table");
	const char* tag = luaL_optstring(lua, 2, NULL);
	PangeaScriptObjectHandle nearest = {0};
	double nearestDistanceSquared = 0.0;
	int count = PangeaScript_GetRegisteredObjectCount();
	for (int i = 0; i < count; i++)
	{
		PangeaScriptObjectHandle handle;
		PangeaScriptVector3 position;
		if (!PangeaScript_GetRegisteredObjectHandle(i, &handle) || (tag && !object_has_tag(handle, tag)) || !PangeaScript_GetObjectPosition(handle, &position)) continue;
		double dx = (double) position.x - origin.x;
		double dy = (double) position.y - origin.y;
		double dz = (double) position.z - origin.z;
		double distanceSquared = dx * dx + dy * dy + dz * dz;
		if (nearest.id > 0 && distanceSquared >= nearestDistanceSquared) continue;
		nearest = handle;
		nearestDistanceSquared = distanceSquared;
	}
	if (nearest.id > 0) push_handle(lua, nearest); else lua_pushnil(lua);
	return 1;
}

static int lua_object_state(lua_State* lua)
{
	PangeaScriptObjectHandle handle; if (!read_handle(lua, 1, &handle) || !PangeaScript_ObjectExists(handle)) { lua_pushnil(lua); return 1; }
	char key[48]; snprintf(key, sizeof(key), "%d:%u", handle.id, handle.generation);
	lua_getfield(lua, LUA_REGISTRYINDEX, "PangeaObjectStates");
	if (!lua_istable(lua, -1)) { lua_pop(lua, 1); lua_createtable(lua, 0, 32); lua_pushvalue(lua, -1); lua_setfield(lua, LUA_REGISTRYINDEX, "PangeaObjectStates"); }
	lua_getfield(lua, -1, key);
	if (!lua_istable(lua, -1)) { lua_pop(lua, 1); lua_createtable(lua, 0, 8); lua_pushvalue(lua, -1); lua_setfield(lua, -3, key); }
	lua_remove(lua, -2); return 1;
}

static int lua_object_capture_checkpoint(lua_State* lua)
{
	PangeaScriptBackend* backend = current_backend(lua);
	PangeaScriptObjectHandle handle;
	if (!read_handle(lua, 1, &handle) || !PangeaScript_ObjectExists(handle))
	{
		lua_pushboolean(lua, false);
		return 1;
	}
	lua_pushboolean(lua, PangeaScriptBackend_CaptureObjectCheckpointState(backend, handle));
	return 1;
}

static int lua_object_restore_checkpoint(lua_State* lua)
{
	PangeaScriptBackend* backend = current_backend(lua);
	PangeaScriptObjectHandle handle;
	if (!read_handle(lua, 1, &handle) || !PangeaScript_ObjectExists(handle))
	{
		lua_pushboolean(lua, false);
		return 1;
	}
	lua_pushboolean(lua, PangeaScriptBackend_RestoreObjectCheckpointState(backend, handle));
	return 1;
}

static bool clone_checkpoint_value(lua_State* lua, int index, int depth, int* remaining, const char* path, char* error, int capacity)
{
	int stackBase = lua_gettop(lua);
	if (--*remaining<0) { snprintf(error,capacity,"Checkpoint exceeds 4096 values at %s",path); return false; }
	if (lua_isnil(lua, index))
	{
		lua_pushnil(lua);
		return true;
	}
	if (lua_isboolean(lua, index))
	{
		lua_pushboolean(lua, lua_toboolean(lua, index));
		return true;
	}
	if (lua_type(lua, index)==LUA_TNUMBER)
	{
		if (!isfinite(lua_tonumber(lua,index))) { snprintf(error,capacity,"Nonfinite checkpoint number at %s",path); return false; }
		if (lua_isinteger(lua,index)) lua_pushinteger(lua,lua_tointeger(lua,index));
		else lua_pushnumber(lua, lua_tonumber(lua, index));
		return true;
	}
	if (lua_isstring(lua, index))
	{
		size_t length = 0;
		const char* value = lua_tolstring(lua, index, &length);
		if (!value) return false;
		lua_pushlstring(lua, value, length);
		return true;
	}
	if (!lua_istable(lua, index) || depth >= 8)
	{
		snprintf(error,capacity,"Unsupported checkpoint value or nesting beyond eight tables at %s",path);
		return false;
	}

	int sourceIndex = lua_absindex(lua, index);
	lua_createtable(lua, 0, 8);
	int destinationIndex = lua_absindex(lua, -1);
	lua_pushnil(lua);
	while (lua_next(lua, sourceIndex) != 0)
	{
		char childPath[256];
		if (lua_type(lua,-2)==LUA_TSTRING) snprintf(childPath,sizeof(childPath),"%.160s.%.80s",path,lua_tostring(lua,-2));
		else if (lua_isinteger(lua,-2)) snprintf(childPath,sizeof(childPath),"%.200s[%lld]",path,(long long)lua_tointeger(lua,-2));
		else snprintf(childPath,sizeof(childPath),"%.220s[unsupported-key]",path);
		if ((lua_type(lua,-2)!=LUA_TSTRING && lua_type(lua,-2)!=LUA_TNUMBER && lua_type(lua,-2)!=LUA_TBOOLEAN) ||
			!clone_checkpoint_value(lua, -2, depth + 1,remaining,childPath,error,capacity) ||
			!clone_checkpoint_value(lua, -2, depth + 1,remaining,childPath,error,capacity))
		{
			if (!error[0]) snprintf(error,capacity,"Unsupported checkpoint key at %s",childPath);
			lua_settop(lua, stackBase);
			return false;
		}
		lua_rawset(lua, destinationIndex);
		lua_pop(lua, 1);
	}
	return true;
}

static bool push_object_registry_table(lua_State* lua, const char* registryName, PangeaScriptObjectHandle handle, bool create)
{
	char key[48];
	snprintf(key, sizeof(key), "%d:%u", handle.id, handle.generation);
	lua_getfield(lua, LUA_REGISTRYINDEX, registryName);
	if (!lua_istable(lua, -1))
	{
		lua_pop(lua, 1);
		if (!create) return false;
		lua_createtable(lua, 0, 32);
		lua_pushvalue(lua, -1);
		lua_setfield(lua, LUA_REGISTRYINDEX, registryName);
	}
	lua_getfield(lua, -1, key);
	if (!lua_istable(lua, -1))
	{
		lua_pop(lua, 1);
		if (!create)
		{
			lua_pop(lua, 1);
			return false;
		}
		lua_createtable(lua, 0, 8);
		lua_pushvalue(lua, -1);
		lua_setfield(lua, -3, key);
	}
	lua_remove(lua, -2);
	return true;
}

static void clear_object_registry_table(lua_State* lua, const char* registryName, PangeaScriptObjectHandle handle)
{
	char key[48];
	snprintf(key, sizeof(key), "%d:%u", handle.id, handle.generation);
	lua_getfield(lua, LUA_REGISTRYINDEX, registryName);
	if (lua_istable(lua, -1))
	{
		lua_pushnil(lua);
		lua_setfield(lua, -2, key);
	}
	lua_pop(lua, 1);
}

#include "pangea_resources_lua.inc"

void PangeaScriptBackend_ClearObjectState(PangeaScriptBackend* backend, PangeaScriptObjectHandle handle)
{
	if (!backend || !backend->lua) return;
	clear_object_registry_table(backend->lua, "PangeaObjectStates", handle);
	clear_object_registry_table(backend->lua, "PangeaObjectCheckpointStates", handle);
	PangeaScriptBackend_ClearObjectResources(backend, handle);
}

void PangeaScriptBackend_ClearObjectResources(PangeaScriptBackend* backend, PangeaScriptObjectHandle handle)
{
	if (!backend || !backend->lua) return;
	PangeaScriptBackend_ClearResourceGroups(backend, handle, "owner-destroy");
	PangeaPresentation_ClearOwner(handle.id,handle.generation);
	PangeaScriptTimers_ReleaseOwner(&backend->timers, backend->lua, handle);
	for (int i = 0; i < (int)(sizeof(backend->tasks) / sizeof(backend->tasks[0])); i++)
	{
		if (!backend->tasks[i].active || !backend->tasks[i].hasOwner ||
			backend->tasks[i].owner.id != handle.id || backend->tasks[i].owner.generation != handle.generation)
			continue;
		if (!backend->tasks[i].running)
			luaL_unref(backend->lua, LUA_REGISTRYINDEX, backend->tasks[i].threadReference);
		backend->tasks[i].active = false;
	}
	PangeaScriptEvents_ReleaseOwner(&backend->events, backend->lua, handle);
}

static void clear_lua_table(lua_State* lua, int index)
{
	int tableIndex = lua_absindex(lua, index);
	lua_pushnil(lua);
	while (lua_next(lua, tableIndex) != 0)
	{
		lua_pop(lua, 1);
		lua_pushvalue(lua, -1);
		lua_pushnil(lua);
		lua_rawset(lua, tableIndex);
	}
}

static bool capture_checkpoint_state(PangeaScriptBackend* backend, PangeaScriptObjectHandle handle, char* error, int capacity)
{
	if (!backend || !backend->lua) return false;
	int stackBase=lua_gettop(backend->lua);
	if (!push_object_registry_table(backend->lua, "PangeaObjectStates", handle, true)) return false;
	int stateIndex = lua_absindex(backend->lua, -1);

	/* Build the snapshot off to the side so unsupported values cannot publish
	 * a partially copied or empty baseline. */
	lua_getfield(backend->lua, LUA_REGISTRYINDEX, "PangeaObjectCheckpointStates");
	if (!lua_istable(backend->lua, -1))
	{
		lua_pop(backend->lua, 1);
		lua_createtable(backend->lua, 0, 32);
		lua_pushvalue(backend->lua, -1);
		lua_setfield(backend->lua, LUA_REGISTRYINDEX, "PangeaObjectCheckpointStates");
	}
	int checkpointRegistryIndex = lua_absindex(backend->lua, -1);
	int remaining=4096;
	if (!clone_checkpoint_value(backend->lua,stateIndex,0,&remaining,"state",error,capacity))
	{
		lua_settop(backend->lua,stackBase);
		return false;
	}
	char key[48];
	snprintf(key, sizeof(key), "%d:%u", handle.id, handle.generation);
	lua_setfield(backend->lua, checkpointRegistryIndex, key);
	lua_settop(backend->lua, stackBase);
	return true;
}

bool PangeaScriptBackend_CaptureObjectCheckpointState(PangeaScriptBackend* backend, PangeaScriptObjectHandle handle)
{
	char error[512]={0};
	return capture_checkpoint_state(backend,handle,error,sizeof(error));
}

bool PangeaScriptBackend_RestoreObjectCheckpointState(PangeaScriptBackend* backend, PangeaScriptObjectHandle handle)
{
	if (!backend || !backend->lua || !push_object_registry_table(backend->lua, "PangeaObjectCheckpointStates", handle, false))
		return false;
	int snapshotIndex = lua_absindex(backend->lua, -1);
	if (!push_object_registry_table(backend->lua, "PangeaObjectStates", handle, true))
	{
		lua_pop(backend->lua, 1);
		return false;
	}
	int stateIndex = lua_absindex(backend->lua, -1);
	int stackBase = lua_gettop(backend->lua) - 2;
	int remaining=4096;
	char error[512]={0};
	if (!clone_checkpoint_value(backend->lua,snapshotIndex,0,&remaining,"state",error,sizeof(error)))
	{
		lua_settop(backend->lua,stackBase);
		return false;
	}
	int restoredIndex=lua_absindex(backend->lua,-1);
	clear_lua_table(backend->lua, stateIndex);
	lua_pushnil(backend->lua);
	while (lua_next(backend->lua, restoredIndex) != 0)
	{
		lua_pushvalue(backend->lua,-2);
		lua_pushvalue(backend->lua,-2);
		lua_rawset(backend->lua, stateIndex);
		lua_pop(backend->lua, 1);
	}
	lua_settop(backend->lua, stackBase);
	return true;
}

void PangeaScriptBackend_ResetObjectStates(PangeaScriptBackend* backend)
{
	if (!backend || !backend->lua) return;
	PangeaScriptBackend_ClearResourceGroups(backend, (PangeaScriptObjectHandle){0}, "level-unload");
	PangeaScriptTimers_Clear(&backend->timers, backend->lua);
	for (int i = 0; i < (int)(sizeof(backend->tasks) / sizeof(backend->tasks[0])); i++)
	{
		if (backend->tasks[i].active && !backend->tasks[i].running)
			luaL_unref(backend->lua, LUA_REGISTRYINDEX, backend->tasks[i].threadReference);
		backend->tasks[i].active = false;
	}
	PangeaScriptEvents_Clear(&backend->events, backend->lua);
	lua_pushnil(backend->lua);
	lua_setfield(backend->lua, LUA_REGISTRYINDEX, "PangeaObjectStates");
	lua_pushnil(backend->lua);
	lua_setfield(backend->lua, LUA_REGISTRYINDEX, "PangeaObjectCheckpointStates");
}

static int lua_object_set_rotation(lua_State* lua)
{
	PangeaScriptObjectHandle handle; PangeaScriptVector3 rotation; lua_pushboolean(lua, read_handle(lua, 1, &handle) && read_vector(lua, 2, &rotation) && PangeaScript_SetObjectRotation(handle, &rotation)); return 1;
}

static int lua_object_set_scale(lua_State* lua)
{
	PangeaScriptObjectHandle handle;
	float scale = (float) luaL_checknumber(lua, 2);
	if (!isfinite(scale) || scale < 0.000001f || scale > 100.0f) return luaL_error(lua, "scale must be finite and between 0.000001 and 100");
	lua_pushboolean(lua, read_handle(lua, 1, &handle) && PangeaScript_SetObjectScale(handle, scale)); return 1;
}

static int lua_object_set_animation(lua_State* lua)
{
	PangeaScriptObjectHandle handle; if (!read_handle(lua, 1, &handle)) { lua_pushboolean(lua, false); return 1; }
	float speed = (float) luaL_optnumber(lua, 3, 1.0); float blend = (float) luaL_optnumber(lua, 4, 0.0);
	if (!isfinite(speed) || !isfinite(blend) || speed < 0.0f || blend < 0.0f) return luaL_error(lua, "animation speed and blend must be finite and non-negative");
	bool result = lua_isinteger(lua, 2) ? PangeaScript_SetObjectAnimation(handle, (int) lua_tointeger(lua, 2), speed, blend) : PangeaScript_SetObjectAnimationNamed(handle, luaL_checkstring(lua, 2), speed, blend);
	lua_pushboolean(lua, result); return 1;
}

static int lua_level_setting(lua_State* lua)
{
	const char* key = luaL_checkstring(lua, 1); float floatValue; int intValue; bool boolValue; char stringValue[256];
	if (PangeaScript_GetLevelStringSetting(key, stringValue, sizeof(stringValue))) lua_pushstring(lua, stringValue);
	else if (PangeaScript_GetLevelBoolSetting(key, &boolValue)) lua_pushboolean(lua, boolValue);
	else if (PangeaScript_GetLevelIntSetting(key, &intValue)) lua_pushinteger(lua, intValue);
	else if (PangeaScript_GetLevelFloatSetting(key, &floatValue)) lua_pushnumber(lua, floatValue);
	else lua_pushnil(lua);
	return 1;
}

static PangeaScriptBackend* current_backend(lua_State* lua)
{
	return lua_touserdata(lua, lua_upvalueindex(1));
}

static bool persistent_key(lua_State* lua, int index, char* outKey, size_t capacity)
{
	if (!outKey || capacity == 0 || lua_type(lua, index) != LUA_TSTRING)
		return false;
	size_t length = 0;
	const char* value = lua_tolstring(lua, index, &length);
	if (!value || length == 0 || length >= capacity || length > 63)
		return false;
	for (size_t i = 0; i < length; i++)
	{
		unsigned char character = (unsigned char)value[i];
		bool valid = (character >= 'a' && character <= 'z') ||
			(character >= 'A' && character <= 'Z') ||
			(character >= '0' && character <= '9') ||
			character == '_' || character == '-' || character == '.';
		if (!valid)
			return false;
	}
	memcpy(outKey, value, length);
	outKey[length] = '\0';
	return true;
}

static bool persistent_version(lua_State* lua, int index, int* outVersion)
{
	if (!outVersion || !lua_isinteger(lua, index))
		return false;
	lua_Integer value = lua_tointeger(lua, index);
	if (value < 0 || value > 65535)
		return false;
	*outVersion = (int)value;
	return true;
}

static void write_persistent_u16(unsigned char* bytes, unsigned int value)
{
	bytes[0] = (unsigned char)(value & 0xffu);
	bytes[1] = (unsigned char)((value >> 8) & 0xffu);
}

static unsigned int read_persistent_u16(const unsigned char* bytes)
{
	return (unsigned int)bytes[0] | ((unsigned int)bytes[1] << 8);
}

static void write_persistent_u32(unsigned char* bytes, uint32_t value)
{
	for (int index = 0; index < 4; index++)
	{
		bytes[index] = (unsigned char)(value & 0xffu);
		value >>= 8;
	}
}

static uint32_t read_persistent_u32(const unsigned char* bytes)
{
	uint32_t value = 0;
	for (int index = 3; index >= 0; index--)
		value = (value << 8) | bytes[index];
	return value;
}

static bool encode_persistent_value(lua_State* lua, int index, int version, unsigned char* outBytes, int capacity, int* outSize)
{
	if (!outBytes || !outSize || capacity < 8 || version < 0 || version > 65535)
		return false;
	unsigned char valueType = 0;
	const char* payload = NULL;
	char numberBuffer[128];
	int payloadSize = 0;
	if (lua_type(lua, index) == LUA_TSTRING)
	{
		size_t length = 0;
		payload = lua_tolstring(lua, index, &length);
		if (!payload || length > PANGEA_LUA_PERSISTENCE_MAX_VALUE_BYTES - 8)
			return false;
		valueType = 1;
		payloadSize = (int)length;
	}
	else if (lua_type(lua, index) == LUA_TBOOLEAN)
	{
		payload = lua_toboolean(lua, index) ? "1" : "0";
		valueType = 2;
		payloadSize = 1;
	}
	else if (lua_isinteger(lua, index))
	{
		int written = snprintf(numberBuffer, sizeof(numberBuffer), "%lld", (long long)lua_tointeger(lua, index));
		if (written <= 0 || written >= (int)sizeof(numberBuffer))
			return false;
		payload = numberBuffer;
		valueType = 3;
		payloadSize = written;
	}
	else if (lua_isnumber(lua, index))
	{
		lua_Number number = lua_tonumber(lua, index);
		if (!isfinite((double)number))
			return false;
		int written = snprintf(numberBuffer, sizeof(numberBuffer), "%.17g", (double)number);
		if (written <= 0 || written >= (int)sizeof(numberBuffer))
			return false;
		payload = numberBuffer;
		valueType = 4;
		payloadSize = written;
	}
	else
	{
		return false;
	}

	if (payloadSize < 0 || payloadSize > capacity - 8 || payloadSize > PANGEA_LUA_PERSISTENCE_MAX_VALUE_BYTES - 8)
		return false;
	outBytes[0] = 1;
	outBytes[1] = valueType;
	write_persistent_u16(outBytes + 2, (unsigned int)version);
	write_persistent_u32(outBytes + 4, (uint32_t)payloadSize);
	if (payloadSize > 0)
		memcpy(outBytes + 8, payload, (size_t)payloadSize);
	*outSize = payloadSize + 8;
	return true;
}

static int find_persistent_entry(PangeaScriptBackend* backend, const char* key)
{
	for (int index = 0; index < PANGEA_LUA_PERSISTENCE_MAX_ENTRIES; index++)
		if (backend->persistence[index].active && strcmp(backend->persistence[index].key, key) == 0)
			return index;
	return -1;
}

static int find_free_persistent_entry(PangeaScriptBackend* backend)
{
	for (int index = 0; index < PANGEA_LUA_PERSISTENCE_MAX_ENTRIES; index++)
		if (!backend->persistence[index].active)
			return index;
	return -1;
}

static bool decode_persistent_value(lua_State* lua, const unsigned char* bytes, int size, int version)
{
	if (!bytes || size < 8 || bytes[0] != 1 || read_persistent_u16(bytes + 2) != (unsigned int)version)
		return false;
	uint32_t payloadSize = read_persistent_u32(bytes + 4);
	if (payloadSize > (uint32_t)(size - 8) || payloadSize > PANGEA_LUA_PERSISTENCE_MAX_VALUE_BYTES - 8)
		return false;
	const char* payload = (const char*)(bytes + 8);
	if (bytes[1] == 1)
	{
		lua_pushlstring(lua, payload, payloadSize);
		return true;
	}
	if (bytes[1] == 2 && payloadSize == 1 && (payload[0] == '0' || payload[0] == '1'))
	{
		lua_pushboolean(lua, payload[0] == '1');
		return true;
	}
	if (bytes[1] == 3 || bytes[1] == 4)
	{
		char numberBuffer[128];
		if (payloadSize == 0 || payloadSize >= sizeof(numberBuffer))
			return false;
		memcpy(numberBuffer, payload, payloadSize);
		numberBuffer[payloadSize] = '\0';
		char* end = NULL;
		if (bytes[1] == 3)
		{
			long long value = strtoll(numberBuffer, &end, 10);
			if (!end || *end != '\0') return false;
			lua_pushinteger(lua, (lua_Integer)value);
			return true;
		}
		double value = strtod(numberBuffer, &end);
		if (!end || *end != '\0' || !isfinite(value)) return false;
		lua_pushnumber(lua, (lua_Number)value);
		return true;
	}
	return false;
}

static int lua_persistence_get(lua_State* lua)
{
	PangeaScriptBackend* backend = current_backend(lua);
	char key[PANGEA_LUA_PERSISTENCE_MAX_KEY_BYTES];
	int version = 0;
	if (!persistent_key(lua, 1, key, sizeof(key)) || !persistent_version(lua, 2, &version))
	{
		lua_pushnil(lua);
		return 1;
	}
	if (!backend->gameInfo.loadPersistent)
	{
		lua_pushnil(lua);
		return 1;
	}
	unsigned char bytes[PANGEA_LUA_PERSISTENCE_MAX_VALUE_BYTES];
	int size = 0;
	PangeaScriptStatus status = backend->gameInfo.loadPersistent(key, bytes, sizeof(bytes), &size);
	if (status != PANGEA_SCRIPT_OK || size < 8 || size > (int)sizeof(bytes) || !decode_persistent_value(lua, bytes, size, version))
	{
		lua_pushnil(lua);
		return 1;
	}
	int entryIndex = find_persistent_entry(backend, key);
	if (entryIndex < 0) entryIndex = find_free_persistent_entry(backend);
	if (entryIndex < 0)
	{
		lua_pop(lua, 1);
		lua_pushnil(lua);
		return 1;
	}
	int previousSize = backend->persistence[entryIndex].active ? backend->persistence[entryIndex].encodedBytes : 0;
	if (backend->persistentBytes - previousSize + size > PANGEA_LUA_PERSISTENCE_MAX_TOTAL_BYTES)
	{
		lua_pop(lua, 1);
		lua_pushnil(lua);
		return 1;
	}
	if (!backend->persistence[entryIndex].active)
	{
		backend->persistence[entryIndex].active = true;
		snprintf(backend->persistence[entryIndex].key, sizeof(backend->persistence[entryIndex].key), "%s", key);
	}
	backend->persistentBytes = backend->persistentBytes - previousSize + size;
	backend->persistence[entryIndex].encodedBytes = size;
	return 1;
}

static int lua_persistence_set(lua_State* lua)
{
	PangeaScriptBackend* backend = current_backend(lua);
	char key[PANGEA_LUA_PERSISTENCE_MAX_KEY_BYTES];
	unsigned char bytes[PANGEA_LUA_PERSISTENCE_MAX_VALUE_BYTES];
	int size = 0;
	int version = 0;
	if (!persistent_key(lua, 1, key, sizeof(key)) || !persistent_version(lua, 2, &version) || !encode_persistent_value(lua, 3, version, bytes, sizeof(bytes), &size) || !backend->gameInfo.savePersistent)
	{
		lua_pushboolean(lua, false);
		return 1;
	}
	int entryIndex = find_persistent_entry(backend, key);
	if (entryIndex < 0) entryIndex = find_free_persistent_entry(backend);
	if (entryIndex < 0) { lua_pushboolean(lua, false); return 1; }
	int previousSize = backend->persistence[entryIndex].active ? backend->persistence[entryIndex].encodedBytes : 0;
	if (backend->persistentBytes - previousSize + size > PANGEA_LUA_PERSISTENCE_MAX_TOTAL_BYTES)
	{
		lua_pushboolean(lua, false);
		return 1;
	}
	if (backend->gameInfo.savePersistent(key, bytes, size) != PANGEA_SCRIPT_OK)
	{
		lua_pushboolean(lua, false);
		return 1;
	}
	if (!backend->persistence[entryIndex].active)
	{
		backend->persistence[entryIndex].active = true;
		snprintf(backend->persistence[entryIndex].key, sizeof(backend->persistence[entryIndex].key), "%s", key);
	}
	backend->persistentBytes = backend->persistentBytes - previousSize + size;
	backend->persistence[entryIndex].encodedBytes = size;
	lua_pushboolean(lua, true);
	return 1;
}

static int lua_persistence_delete(lua_State* lua)
{
	PangeaScriptBackend* backend = current_backend(lua);
	char key[PANGEA_LUA_PERSISTENCE_MAX_KEY_BYTES];
	if (!persistent_key(lua, 1, key, sizeof(key)) || !backend->gameInfo.savePersistent)
	{
		lua_pushboolean(lua, false);
		return 1;
	}
	if (backend->gameInfo.savePersistent(key, NULL, 0) != PANGEA_SCRIPT_OK)
	{
		lua_pushboolean(lua, false);
		return 1;
	}
	int entryIndex = find_persistent_entry(backend, key);
	if (entryIndex >= 0)
	{
		backend->persistentBytes -= backend->persistence[entryIndex].encodedBytes;
		backend->persistence[entryIndex] = (PangeaScriptPersistenceEntry){0};
	}
	lua_pushboolean(lua, true);
	return 1;
}

static int lua_player_count(lua_State* lua)
{
	PangeaScriptBackend* backend = current_backend(lua);
	int count = backend->gameInfo.getPlayerCount ? backend->gameInfo.getPlayerCount() : 0;
	lua_pushinteger(lua, count);
	return 1;
}

static bool get_active_player(PangeaScriptBackend* backend, int playerNum, PangeaScriptPlayerSnapshot* outPlayer)
{
	return backend->gameInfo.getPlayer != NULL && outPlayer != NULL && backend->gameInfo.getPlayer(playerNum, outPlayer) && outPlayer->active;
}

static int lua_player_get(lua_State* lua)
{
	PangeaScriptBackend* backend = current_backend(lua);
	if (!lua_isinteger(lua, 1))
	{
		lua_pushnil(lua);
		return 1;
	}
	int playerNum = (int) lua_tointeger(lua, 1);
	PangeaScriptPlayerSnapshot player = {0};
	if (!get_active_player(backend, playerNum, &player))
	{
		lua_pushnil(lua);
		return 1;
	}
	lua_createtable(lua, 0, 9);
	lua_pushinteger(lua, playerNum); lua_setfield(lua, -2, "playerNum");
	PangeaScriptInputSnapshot input = {0};
	bool local = !player.ai && (player.hasIdentity ? player.local : PangeaScript_GetInput(playerNum, &input));
	lua_pushboolean(lua, player.ai); lua_setfield(lua, -2, "ai");
	lua_pushboolean(lua, !player.ai); lua_setfield(lua, -2, "human");
	lua_pushboolean(lua, local); lua_setfield(lua, -2, "localPlayer");
	if (local) { lua_pushinteger(lua, player.hasIdentity ? player.viewport : playerNum); lua_setfield(lua, -2, "viewport"); }
	push_vector(lua, player.position.x, player.position.y, player.position.z); lua_setfield(lua, -2, "position");
	if (PangeaScript_ObjectExists(player.object)) { push_handle(lua, player.object); lua_setfield(lua, -2, "object"); }
	if (player.hasVelocity)
	{
		push_vector(lua, player.velocity.x, player.velocity.y, player.velocity.z);
		lua_setfield(lua, -2, "velocity");
	}
	if (player.hasCollisionEnabled)
	{
		lua_pushboolean(lua, player.collisionEnabled);
		lua_setfield(lua, -2, "collisionEnabled");
	}
	if (player.hasRotation)
	{
		push_vector(lua, player.rotation.x, player.rotation.y, player.rotation.z);
		lua_setfield(lua, -2, "rotation");
	}
	if (player.hasAimState)
	{
		push_vector(lua, player.aim.x, player.aim.y, player.aim.z);
		lua_setfield(lua, -2, "aim");
	}
	if (player.hasHealth)
	{
		lua_pushnumber(lua, player.health);
		lua_setfield(lua, -2, "health");
	}
	if (player.hasFuelState)
	{
		lua_pushnumber(lua, player.fuel);
		lua_setfield(lua, -2, "fuel");
	}
	if (player.hasScore)
	{
		lua_pushinteger(lua, (lua_Integer) player.score);
		lua_setfield(lua, -2, "score");
	}
	if (player.hasCoinState)
	{
		lua_pushinteger(lua, player.coinCount);
		lua_setfield(lua, -2, "coinCount");
	}
	if (player.hasBunnyState)
	{
		lua_pushinteger(lua, player.bunnyCount);
		lua_setfield(lua, -2, "bunnyCount");
	}
	if (player.hasPesoState)
	{
		lua_pushinteger(lua, player.pesoCount);
		lua_setfield(lua, -2, "pesoCount");
	}
	if (player.hasLives)
	{
		lua_pushinteger(lua, player.lives);
		lua_setfield(lua, -2, "lives");
	}
	if (player.hasWeaponState)
	{
		lua_pushinteger(lua, player.activeWeapon); lua_setfield(lua, -2, "activeWeapon");
		lua_createtable(lua, player.weaponCount, 0);
		int weaponCount = player.weaponCount;
		if (weaponCount < 0) weaponCount = 0;
		if (weaponCount > PANGEA_SCRIPT_PLAYER_INVENTORY_CAPACITY) weaponCount = PANGEA_SCRIPT_PLAYER_INVENTORY_CAPACITY;
		for (int i = 0; i < weaponCount; i++)
		{
			lua_createtable(lua, 0, 2);
			lua_pushinteger(lua, player.weapons[i].type); lua_setfield(lua, -2, "type");
			lua_pushinteger(lua, player.weapons[i].quantity); lua_setfield(lua, -2, "quantity");
			lua_rawseti(lua, -2, i + 1);
		}
		lua_setfield(lua, -2, "weapons");
	}
	if (player.hasWeaponChargeState)
	{
		lua_pushnumber(lua, player.weaponCharge);
		lua_setfield(lua, -2, "weaponCharge");
	}
	if (player.hasGiantState)
	{
		lua_pushboolean(lua, player.giant);
		lua_setfield(lua, -2, "giant");
		lua_pushnumber(lua, player.giantTimeRemaining);
		lua_setfield(lua, -2, "giantTimeRemaining");
	}
	if (player.hasKeyState)
	{
		int keyCount = player.keyCount;
		if (keyCount < 0) keyCount = 0;
		if (keyCount > PANGEA_SCRIPT_PLAYER_KEY_CAPACITY) keyCount = PANGEA_SCRIPT_PLAYER_KEY_CAPACITY;
		lua_createtable(lua, keyCount, 0);
		for (int i = 0; i < keyCount; i++)
		{
			lua_pushinteger(lua, player.keys[i]);
			lua_rawseti(lua, -2, i + 1);
		}
		lua_setfield(lua, -2, "keys");
	}
	if (player.hasTokenState)
	{
		lua_pushinteger(lua, player.tokenCount);
		lua_setfield(lua, -2, "tokenCount");
	}
	if (player.hasCollectibleState)
	{
		lua_pushinteger(lua, player.greenCloverCount); lua_setfield(lua, -2, "greenCloverCount");
		lua_pushinteger(lua, player.blueCloverCount); lua_setfield(lua, -2, "blueCloverCount");
		lua_pushinteger(lua, player.goldCloverCount); lua_setfield(lua, -2, "goldCloverCount");
	}
	if (player.hasShieldState)
	{
		lua_pushboolean(lua, player.shieldActive);
		lua_setfield(lua, -2, "shieldActive");
	}
	if (player.hasShieldTimerState)
	{
		lua_pushnumber(lua, player.shieldTimeRemaining);
		lua_setfield(lua, -2, "shieldTimeRemaining");
	}
	if (player.hasInvulnerabilityState)
	{
		lua_pushboolean(lua, player.invulnerable);
		lua_setfield(lua, -2, "invulnerable");
	}
	if (player.hasDeathState)
	{
		lua_pushboolean(lua, player.dead);
		lua_setfield(lua, -2, "dead");
	}
	if (player.hasInvulnerabilityTimerState)
	{
		lua_pushnumber(lua, player.invulnerabilityTimeRemaining);
		lua_setfield(lua, -2, "invulnerabilityTimeRemaining");
	}
	if (player.hasKnockdownState)
	{
		lua_pushboolean(lua, player.knockedDown);
		lua_setfield(lua, -2, "knockedDown");
		lua_pushnumber(lua, player.knockdownTimeRemaining);
		lua_setfield(lua, -2, "knockdownTimeRemaining");
	}
	if (player.hasBurnState)
	{
		lua_pushboolean(lua, player.burning);
		lua_setfield(lua, -2, "burning");
		lua_pushnumber(lua, player.burnTimeRemaining);
		lua_setfield(lua, -2, "burnTimeRemaining");
	}
	if (player.hasForm)
	{
		lua_pushstring(lua, player.form == PANGEA_SCRIPT_PLAYER_FORM_BALL ? "ball" : "bug");
		lua_setfield(lua, -2, "form");
	}
	if (player.hasFormTimerState)
	{
		lua_pushnumber(lua, player.formTimeRemaining);
		lua_setfield(lua, -2, "formTimeRemaining");
	}
	if (player.hasGroundPhysicsState)
	{
		lua_pushnumber(lua, player.groundTraction); lua_setfield(lua, -2, "groundTraction");
		lua_pushnumber(lua, player.groundFriction); lua_setfield(lua, -2, "groundFriction");
		lua_pushnumber(lua, player.groundAcceleration); lua_setfield(lua, -2, "groundAcceleration");
		if (player.hasGroundSteeringState)
		{
			lua_pushnumber(lua, player.groundSteering); lua_setfield(lua, -2, "groundSteering");
		}
	}
	if (player.hasVehicleModifierState)
	{
		lua_pushboolean(lua, player.nitroActive); lua_setfield(lua, -2, "nitroActive");
		lua_pushnumber(lua, player.nitroTimeRemaining); lua_setfield(lua, -2, "nitroTimeRemaining");
		lua_pushboolean(lua, player.greasedTiresActive); lua_setfield(lua, -2, "greasedTiresActive");
		lua_pushnumber(lua, player.greasedTiresTimeRemaining); lua_setfield(lua, -2, "greasedTiresTimeRemaining");
		lua_pushboolean(lua, player.stickyTiresActive); lua_setfield(lua, -2, "stickyTiresActive");
		lua_pushnumber(lua, player.stickyTiresTimeRemaining); lua_setfield(lua, -2, "stickyTiresTimeRemaining");
		lua_pushboolean(lua, player.superSuspensionActive); lua_setfield(lua, -2, "superSuspensionActive");
		lua_pushnumber(lua, player.superSuspensionTimeRemaining); lua_setfield(lua, -2, "superSuspensionTimeRemaining");
		lua_pushboolean(lua, player.invisibilityActive); lua_setfield(lua, -2, "invisibilityActive");
		lua_pushnumber(lua, player.invisibilityTimeRemaining); lua_setfield(lua, -2, "invisibilityTimeRemaining");
		lua_pushboolean(lua, player.frozen); lua_setfield(lua, -2, "frozen");
		lua_pushnumber(lua, player.frozenTimeRemaining); lua_setfield(lua, -2, "frozenTimeRemaining");
		lua_pushboolean(lua, player.flaming); lua_setfield(lua, -2, "flaming");
		lua_pushnumber(lua, player.flamingTimeRemaining); lua_setfield(lua, -2, "flamingTimeRemaining");
		lua_pushboolean(lua, player.submarineImmobilized); lua_setfield(lua, -2, "submarineImmobilized");
		lua_pushnumber(lua, player.submarineImmobilizedTimeRemaining); lua_setfield(lua, -2, "submarineImmobilizedTimeRemaining");
		lua_pushboolean(lua, player.planing); lua_setfield(lua, -2, "planing");
	}
	if (player.hasRammingState)
	{
		lua_pushboolean(lua, player.ramming); lua_setfield(lua, -2, "ramming");
		lua_pushnumber(lua, player.rammingTimeRemaining); lua_setfield(lua, -2, "rammingTimeRemaining");
	}
	if (player.hasRidingBallState)
	{
		lua_pushboolean(lua, player.ridingBall);
		lua_setfield(lua, -2, "ridingBall");
	}
	if (player.hasTunnelState)
	{
		lua_pushnumber(lua, player.tunnelSpeed); lua_setfield(lua, -2, "tunnelSpeed");
		lua_pushnumber(lua, player.tunnelAngle); lua_setfield(lua, -2, "tunnelAngle");
		lua_pushnumber(lua, player.tunnelBanking); lua_setfield(lua, -2, "tunnelBanking");
	}
	if (player.hasFlightState)
	{
		lua_pushnumber(lua, player.jetThrust);
		lua_setfield(lua, -2, "jetThrust");
	}
	if (player.hasGlideState)
	{
		lua_pushnumber(lua, player.glidePower);
		lua_setfield(lua, -2, "glidePower");
	}
	if (player.hasGroundedState)
	{
		lua_pushboolean(lua, player.grounded);
		lua_setfield(lua, -2, "grounded");
	}
	if (player.hasTerrainHeightState)
	{
		lua_pushnumber(lua, player.heightOffGround);
		lua_setfield(lua, -2, "heightOffGround");
	}
	if (player.hasWaterState)
	{
		lua_pushboolean(lua, player.onWater);
		lua_setfield(lua, -2, "onWater");
	}
	if (player.hasLavaState)
	{
		lua_pushboolean(lua, player.onLava);
		lua_setfield(lua, -2, "onLava");
	}
	if (player.hasJetpackState)
	{
		lua_pushboolean(lua, player.jetpackActive);
		lua_setfield(lua, -2, "jetpackActive");
	}
	if (player.hasAnimationState)
	{
		lua_pushinteger(lua, player.animation);
		lua_setfield(lua, -2, "animation");
	}
	if (player.hasAnimationSpeedState)
	{
		lua_pushnumber(lua, player.animationSpeed);
		lua_setfield(lua, -2, "animationSpeed");
	}
	if (player.hasAnimationFrameState)
	{
		lua_pushinteger(lua, player.animationFrame);
		lua_setfield(lua, -2, "animationFrame");
	}
	if (player.hasMiceState)
	{
		lua_pushinteger(lua, player.miceRescued);
		lua_setfield(lua, -2, "miceRescued");
		lua_pushinteger(lua, player.miceTotal);
		lua_setfield(lua, -2, "miceTotal");
		lua_pushinteger(lua, player.drowningMiceRescued);
		lua_setfield(lua, -2, "drowningMiceRescued");
		lua_pushinteger(lua, player.drowningMiceRequired);
		lua_setfield(lua, -2, "drowningMiceRequired");
	}
	if (player.hasChildObjectState)
	{
		lua_pushinteger(lua, player.childObjectCount);
		lua_setfield(lua, -2, "childObjectCount");
	}
	if (player.hasEggState)
	{
		int eggCount = player.eggCount;
		if (eggCount < 0) eggCount = 0;
		if (eggCount > PANGEA_SCRIPT_PLAYER_EGG_CAPACITY) eggCount = PANGEA_SCRIPT_PLAYER_EGG_CAPACITY;
		lua_createtable(lua, eggCount, 0);
		for (int i = 0; i < eggCount; i++)
		{
			lua_createtable(lua, 0, 2);
			lua_pushinteger(lua, player.eggs[i]); lua_setfield(lua, -2, "recovered");
			lua_pushinteger(lua, player.eggRequired[i]); lua_setfield(lua, -2, "required");
			lua_rawseti(lua, -2, i + 1);
		}
		lua_setfield(lua, -2, "eggs");
	}
	if (player.hasRaceState)
	{
		lua_pushinteger(lua, player.lapNum); lua_setfield(lua, -2, "lapNum");
		lua_pushinteger(lua, player.checkpointNum); lua_setfield(lua, -2, "checkpointNum");
		lua_pushinteger(lua, player.placement); lua_setfield(lua, -2, "placement");
		lua_pushboolean(lua, player.raceComplete); lua_setfield(lua, -2, "raceComplete");
	}
	if (player.hasVehicleState)
	{
		lua_pushinteger(lua, player.vehicleType); lua_setfield(lua, -2, "vehicleType");
		lua_pushnumber(lua, player.vehicleMaxSpeed); lua_setfield(lua, -2, "vehicleMaxSpeed");
		lua_pushnumber(lua, player.vehicleAcceleration); lua_setfield(lua, -2, "vehicleAcceleration");
		lua_pushnumber(lua, player.vehicleTraction); lua_setfield(lua, -2, "vehicleTraction");
		lua_pushnumber(lua, player.vehicleSuspension); lua_setfield(lua, -2, "vehicleSuspension");
	}
	if (player.hasTeamState)
	{
		lua_pushinteger(lua, player.team); lua_setfield(lua, -2, "team");
	}
	if (player.hasCaptureState)
	{
		lua_pushboolean(lua, player.carryingFlag); lua_setfield(lua, -2, "carryingFlag");
		lua_pushinteger(lua, player.captureScore); lua_setfield(lua, -2, "captureScore");
	}
	if (player.hasTagState)
	{
		lua_pushboolean(lua, player.tagged); lua_setfield(lua, -2, "tagged");
		lua_pushnumber(lua, player.tagTimeRemaining); lua_setfield(lua, -2, "tagTimeRemaining");
	}
	if (player.hasLevelFlowState)
	{
		lua_pushinteger(lua, player.sceneNum); lua_setfield(lua, -2, "sceneNum");
		lua_pushinteger(lua, player.areaNum); lua_setfield(lua, -2, "areaNum");
		lua_pushboolean(lua, player.areaComplete); lua_setfield(lua, -2, "areaComplete");
	}
	if (player.hasLevelCompletionState)
	{
		lua_pushboolean(lua, player.levelComplete);
		lua_setfield(lua, -2, "levelComplete");
	}
	if (player.hasCameraState)
	{
		push_vector(lua, player.camera.x, player.camera.y, player.camera.z);
		lua_setfield(lua, -2, "camera");
	}
	return 1;
}

static int lua_player_race_results(lua_State* lua)
{
	PangeaScriptBackend* backend = current_backend(lua);
	int playerCount = backend->gameInfo.getPlayerCount ? backend->gameInfo.getPlayerCount() : 0;
	bool hasRaceState = false;
	int resultCount = 0;
	lua_createtable(lua, playerCount, 0);
	for (int playerNum = 0; playerNum < playerCount; playerNum++)
	{
		PangeaScriptPlayerSnapshot player = {0};
		if (!backend->gameInfo.getPlayer || !backend->gameInfo.getPlayer(playerNum, &player) || !player.active || !player.hasRaceState)
			continue;
		hasRaceState = true;
		resultCount++;
		lua_createtable(lua, 0, 5);
		lua_pushinteger(lua, playerNum); lua_setfield(lua, -2, "playerNum");
		lua_pushinteger(lua, player.lapNum); lua_setfield(lua, -2, "lapNum");
		lua_pushinteger(lua, player.checkpointNum); lua_setfield(lua, -2, "checkpointNum");
		lua_pushinteger(lua, player.placement); lua_setfield(lua, -2, "placement");
		lua_pushboolean(lua, player.raceComplete); lua_setfield(lua, -2, "raceComplete");
		lua_rawseti(lua, -2, resultCount);
	}
	if (!hasRaceState)
	{
		lua_pop(lua, 1);
		lua_pushnil(lua);
	}
	return 1;
}

static void record_objective_result(PangeaScriptBackend* backend, const PangeaScriptPlayerEventContext* context)
{
	int freeIndex = -1;
	if (!backend || !context) return;
	for (int index = 0; index < PANGEA_LUA_OBJECTIVE_RESULT_CAPACITY; index++)
	{
		PangeaScriptObjectiveResult* result = &backend->objectiveResults[index];
		if (!result->active && freeIndex < 0) freeIndex = index;
		if (result->active && result->levelNum == context->levelNum && result->playerNum == context->playerNum)
		{
			result->outcome = context->eventValue;
			return;
		}
	}
	if (freeIndex >= 0)
	{
		backend->objectiveResults[freeIndex] = (PangeaScriptObjectiveResult){true, context->levelNum, context->playerNum, context->eventValue};
	}
}

static int lua_player_objective_results(lua_State* lua)
{
	PangeaScriptBackend* backend = current_backend(lua);
	int resultCount = 0;
	lua_createtable(lua, 0, 0);
	for (int index = 0; index < PANGEA_LUA_OBJECTIVE_RESULT_CAPACITY; index++)
	{
		const PangeaScriptObjectiveResult* result = &backend->objectiveResults[index];
		if (!result->active) continue;
		lua_createtable(lua, 0, 3);
		lua_pushinteger(lua, result->levelNum); lua_setfield(lua, -2, "levelNum");
		lua_pushinteger(lua, result->playerNum); lua_setfield(lua, -2, "playerNum");
		lua_pushinteger(lua, result->outcome); lua_setfield(lua, -2, "outcome");
		lua_rawseti(lua, -2, ++resultCount);
	}
	if (resultCount == 0)
	{
		lua_pop(lua, 1);
		lua_pushnil(lua);
	}
	return 1;
}

static void record_checkpoint_result(PangeaScriptBackend* backend, const PangeaScriptPlayerEventContext* context)
{
	int freeIndex = -1;
	if (!backend || !context) return;
	for (int index = 0; index < PANGEA_LUA_CHECKPOINT_RESULT_CAPACITY; index++)
	{
		PangeaScriptCheckpointResult* result = &backend->checkpointResults[index];
		if (!result->active && freeIndex < 0) freeIndex = index;
		if (result->active && result->levelNum == context->levelNum && result->playerNum == context->playerNum)
		{
			result->checkpoint = context->eventValue;
			return;
		}
	}
	if (freeIndex >= 0)
	{
		backend->checkpointResults[freeIndex] = (PangeaScriptCheckpointResult){true, context->levelNum, context->playerNum, context->eventValue};
	}
}

static int lua_player_checkpoint_results(lua_State* lua)
{
	PangeaScriptBackend* backend = current_backend(lua);
	int resultCount = 0;
	lua_createtable(lua, 0, 0);
	for (int index = 0; index < PANGEA_LUA_CHECKPOINT_RESULT_CAPACITY; index++)
	{
		const PangeaScriptCheckpointResult* result = &backend->checkpointResults[index];
		if (!result->active) continue;
		lua_createtable(lua, 0, 3);
		lua_pushinteger(lua, result->levelNum); lua_setfield(lua, -2, "levelNum");
		lua_pushinteger(lua, result->playerNum); lua_setfield(lua, -2, "playerNum");
		lua_pushinteger(lua, result->checkpoint); lua_setfield(lua, -2, "checkpoint");
		lua_rawseti(lua, -2, ++resultCount);
	}
	if (resultCount == 0)
	{
		lua_pop(lua, 1);
		lua_pushnil(lua);
	}
	return 1;
}

static int lua_player_set_health(lua_State* lua)
{
	PangeaScriptBackend* backend = current_backend(lua);
	int playerNum = (int) luaL_checkinteger(lua, 1);
	float health = (float) luaL_checknumber(lua, 2);
	PangeaScriptPlayerSnapshot player = {0};
	PangeaScriptObjectHandle target = {playerNum, 0};
	PangeaScriptStatus status = PANGEA_SCRIPT_OK;
	if (!isfinite((double)health) || health < 0.0f || health > 1.0f)
	{
		PangeaScript_RecordCommand("pangea.player.setHealth", target, PANGEA_SCRIPT_BAD_ARGUMENT);
		lua_pushboolean(lua, false);
		return 1;
	}
	if (!get_active_player(backend, playerNum, &player) || !player.hasHealth || !backend->gameInfo.setPlayerHealth)
		status = PANGEA_SCRIPT_RUNTIME_ERROR;
	else
		status = backend->gameInfo.setPlayerHealth(playerNum, health);
	PangeaScript_RecordCommand("pangea.player.setHealth", target, status);
	lua_pushboolean(lua, status == PANGEA_SCRIPT_OK);
	return 1;
}

static int lua_player_set_lives(lua_State* lua)
{
	PangeaScriptBackend* backend = current_backend(lua);
	int playerNum = (int) luaL_checkinteger(lua, 1);
	lua_Integer lives = luaL_checkinteger(lua, 2);
	PangeaScriptPlayerSnapshot player = {0};
	PangeaScriptObjectHandle target = {playerNum, 0};
	PangeaScriptStatus status = PANGEA_SCRIPT_OK;
	if (lives < 0 || lives > INT_MAX)
	{
		PangeaScript_RecordCommand("pangea.player.setLives", target, PANGEA_SCRIPT_BAD_ARGUMENT);
		lua_pushboolean(lua, false);
		return 1;
	}
	if (!get_active_player(backend, playerNum, &player) || !player.hasLives || !backend->gameInfo.setPlayerLives)
		status = PANGEA_SCRIPT_RUNTIME_ERROR;
	else
		status = backend->gameInfo.setPlayerLives(playerNum, (int) lives);
	PangeaScript_RecordCommand("pangea.player.setLives", target, status);
	lua_pushboolean(lua, status == PANGEA_SCRIPT_OK);
	return 1;
}

static int lua_player_set_score(lua_State* lua)
{
	PangeaScriptBackend* backend = current_backend(lua);
	int playerNum = (int) luaL_checkinteger(lua, 1);
	int64_t score = (int64_t) luaL_checkinteger(lua, 2);
	PangeaScriptPlayerSnapshot player = {0};
	PangeaScriptObjectHandle target = {playerNum, 0};
	PangeaScriptStatus status = PANGEA_SCRIPT_OK;
	if (score < 0 || score > UINT32_MAX)
	{
		PangeaScript_RecordCommand("pangea.player.setScore", target, PANGEA_SCRIPT_BAD_ARGUMENT);
		lua_pushboolean(lua, false);
		return 1;
	}
	if (!get_active_player(backend, playerNum, &player) || !player.hasScore || !backend->gameInfo.setPlayerScore)
		status = PANGEA_SCRIPT_RUNTIME_ERROR;
	else
		status = backend->gameInfo.setPlayerScore(playerNum, score);
	PangeaScript_RecordCommand("pangea.player.setScore", target, status);
	lua_pushboolean(lua, status == PANGEA_SCRIPT_OK);
	return 1;
}

static int lua_player_set_weapon_quantity(lua_State* lua)
{
	PangeaScriptBackend* backend = current_backend(lua);
	int playerNum = (int) luaL_checkinteger(lua, 1);
	int weaponType = (int) luaL_checkinteger(lua, 2);
	int quantity = (int) luaL_checkinteger(lua, 3);
	PangeaScriptPlayerSnapshot player = {0};
	PangeaScriptObjectHandle target = {playerNum, 0};
	PangeaScriptStatus status = PANGEA_SCRIPT_OK;
	if (weaponType < 0 || weaponType >= PANGEA_SCRIPT_PLAYER_INVENTORY_CAPACITY || quantity < 0 || quantity > 999)
	{
		PangeaScript_RecordCommand("pangea.player.setWeaponQuantity", target, PANGEA_SCRIPT_BAD_ARGUMENT);
		lua_pushboolean(lua, false);
		return 1;
	}
	if (!get_active_player(backend, playerNum, &player) || !player.hasWeaponState || !backend->gameInfo.setPlayerWeaponQuantity)
		status = PANGEA_SCRIPT_RUNTIME_ERROR;
	else
		status = backend->gameInfo.setPlayerWeaponQuantity(playerNum, weaponType, quantity);
	PangeaScript_RecordCommand("pangea.player.setWeaponQuantity", target, status);
	lua_pushboolean(lua, status == PANGEA_SCRIPT_OK);
	return 1;
}

static int lua_player_set_key(lua_State* lua)
{
	PangeaScriptBackend* backend = current_backend(lua);
	int playerNum = (int) luaL_checkinteger(lua, 1);
	int keyId = (int) luaL_checkinteger(lua, 2);
	bool enabled = lua_toboolean(lua, 3) != 0;
	PangeaScriptPlayerSnapshot player = {0};
	PangeaScriptObjectHandle target = {playerNum, 0};
	PangeaScriptStatus status = PANGEA_SCRIPT_OK;
	if (keyId < 0 || keyId >= PANGEA_SCRIPT_PLAYER_KEY_CAPACITY || !lua_isboolean(lua, 3))
	{
		PangeaScript_RecordCommand("pangea.player.setKey", target, PANGEA_SCRIPT_BAD_ARGUMENT);
		lua_pushboolean(lua, false);
		return 1;
	}
	if (!get_active_player(backend, playerNum, &player) || !player.hasKeyState || !backend->gameInfo.setPlayerKey)
		status = PANGEA_SCRIPT_RUNTIME_ERROR;
	else
		status = backend->gameInfo.setPlayerKey(playerNum, keyId, enabled);
	PangeaScript_RecordCommand("pangea.player.setKey", target, status);
	lua_pushboolean(lua, status == PANGEA_SCRIPT_OK);
	return 1;
}

static bool read_clover_color(lua_State* lua, int index, int* outColor)
{
	const char* color = lua_tostring(lua, index);
	if (!color || !outColor) return false;
	if (strcmp(color, "green") == 0) *outColor = 0;
	else if (strcmp(color, "blue") == 0) *outColor = 1;
	else if (strcmp(color, "gold") == 0) *outColor = 2;
	else return false;
	return true;
}

static int lua_player_set_clover_count(lua_State* lua)
{
	PangeaScriptBackend* backend = current_backend(lua);
	int playerNum = (int) luaL_checkinteger(lua, 1);
	int color = -1;
	int count = (int) luaL_checkinteger(lua, 3);
	PangeaScriptPlayerSnapshot player = {0};
	PangeaScriptObjectHandle target = {playerNum, 0};
	PangeaScriptStatus status = PANGEA_SCRIPT_OK;
	if (!read_clover_color(lua, 2, &color) || count < 0 || count > 999)
	{
		PangeaScript_RecordCommand("pangea.player.setCloverCount", target, PANGEA_SCRIPT_BAD_ARGUMENT);
		lua_pushboolean(lua, false);
		return 1;
	}
	if (!get_active_player(backend, playerNum, &player) || !player.hasCollectibleState || !backend->gameInfo.setPlayerCloverCount)
		status = PANGEA_SCRIPT_RUNTIME_ERROR;
	else
		status = backend->gameInfo.setPlayerCloverCount(playerNum, color, count);
	PangeaScript_RecordCommand("pangea.player.setCloverCount", target, status);
	lua_pushboolean(lua, status == PANGEA_SCRIPT_OK);
	return 1;
}

static int lua_player_set_shield_active(lua_State* lua)
{
	PangeaScriptBackend* backend = current_backend(lua);
	int playerNum = (int) luaL_checkinteger(lua, 1);
	bool active = lua_toboolean(lua, 2) != 0;
	PangeaScriptPlayerSnapshot player = {0};
	PangeaScriptObjectHandle target = {playerNum, 0};
	PangeaScriptStatus status = PANGEA_SCRIPT_OK;
	if (!lua_isboolean(lua, 2))
	{
		PangeaScript_RecordCommand("pangea.player.setShieldActive", target, PANGEA_SCRIPT_BAD_ARGUMENT);
		lua_pushboolean(lua, false);
		return 1;
	}
	if (!get_active_player(backend, playerNum, &player) || !player.hasShieldState || !backend->gameInfo.setPlayerShieldActive)
		status = PANGEA_SCRIPT_RUNTIME_ERROR;
	else
		status = backend->gameInfo.setPlayerShieldActive(playerNum, active);
	PangeaScript_RecordCommand("pangea.player.setShieldActive", target, status);
	lua_pushboolean(lua, status == PANGEA_SCRIPT_OK);
	return 1;
}

static int lua_player_heal(lua_State* lua)
{
	PangeaScriptBackend* backend = current_backend(lua);
	int playerNum = (int) luaL_checkinteger(lua, 1);
	float amount = (float) luaL_checknumber(lua, 2);
	PangeaScriptPlayerSnapshot player = {0};
	PangeaScriptObjectHandle target = {playerNum, 0};
	PangeaScriptStatus status = PANGEA_SCRIPT_OK;
	if (!isfinite((double)amount) || amount < 0.0f || amount > 1.0f)
	{
		PangeaScript_RecordCommand("pangea.player.heal", target, PANGEA_SCRIPT_BAD_ARGUMENT);
		lua_pushboolean(lua, false);
		return 1;
	}
	if (!get_active_player(backend, playerNum, &player) || !backend->gameInfo.setPlayerHealth || !player.hasHealth || !isfinite((double)player.health))
	{
		PangeaScript_RecordCommand("pangea.player.heal", target, PANGEA_SCRIPT_RUNTIME_ERROR);
		lua_pushboolean(lua, false);
		return 1;
	}
	float health = player.health + amount;
	if (health > 1.0f) health = 1.0f;
	status = backend->gameInfo.setPlayerHealth(playerNum, health);
	PangeaScript_RecordCommand("pangea.player.heal", target, status);
	lua_pushboolean(lua, status == PANGEA_SCRIPT_OK);
	return 1;
}

static int lua_player_set_invulnerable(lua_State* lua)
{
	PangeaScriptBackend* backend = current_backend(lua);
	int playerNum = (int) luaL_checkinteger(lua, 1);
	float durationSeconds = (float) luaL_checknumber(lua, 2);
	PangeaScriptPlayerSnapshot player = {0};
	PangeaScriptObjectHandle target = {playerNum, 0};
	PangeaScriptStatus status = PANGEA_SCRIPT_OK;
	if (!isfinite((double)durationSeconds) || durationSeconds < 0.0f || durationSeconds > 3600.0f)
	{
		PangeaScript_RecordCommand("pangea.player.setInvulnerable", target, PANGEA_SCRIPT_BAD_ARGUMENT);
		lua_pushboolean(lua, false);
		return 1;
	}
	if (!get_active_player(backend, playerNum, &player) || !backend->gameInfo.setPlayerInvulnerable)
		status = PANGEA_SCRIPT_RUNTIME_ERROR;
	else
		status = backend->gameInfo.setPlayerInvulnerable(playerNum, durationSeconds);
	PangeaScript_RecordCommand("pangea.player.setInvulnerable", target, status);
	lua_pushboolean(lua, status == PANGEA_SCRIPT_OK);
	return 1;
}

static int lua_player_set_position(lua_State* lua)
{
	PangeaScriptBackend* backend = current_backend(lua);
	int playerNum = (int) luaL_checkinteger(lua, 1);
	PangeaScriptVector3 position = {0};
	PangeaScriptPlayerSnapshot player = {0};
	PangeaScriptObjectHandle target = {playerNum, 0};
	PangeaScriptStatus status = PANGEA_SCRIPT_OK;
	if (!read_vector(lua, 2, &position))
	{
		PangeaScript_RecordCommand("pangea.player.setPosition", target, PANGEA_SCRIPT_BAD_ARGUMENT);
		lua_pushboolean(lua, false);
		return 1;
	}
	if (!get_active_player(backend, playerNum, &player) || !backend->gameInfo.setPlayerPosition)
		status = PANGEA_SCRIPT_RUNTIME_ERROR;
	else
		status = backend->gameInfo.setPlayerPosition(playerNum, &position);
	PangeaScript_RecordCommand("pangea.player.setPosition", target, status);
	lua_pushboolean(lua, status == PANGEA_SCRIPT_OK);
	return 1;
}

static int lua_player_set_velocity(lua_State* lua)
{
	PangeaScriptBackend* backend = current_backend(lua);
	int playerNum = (int) luaL_checkinteger(lua, 1);
	PangeaScriptVector3 velocity = {0};
	PangeaScriptPlayerSnapshot player = {0};
	PangeaScriptObjectHandle target = {playerNum, 0};
	PangeaScriptStatus status = PANGEA_SCRIPT_OK;
	if (!read_vector(lua, 2, &velocity))
	{
		PangeaScript_RecordCommand("pangea.player.setVelocity", target, PANGEA_SCRIPT_BAD_ARGUMENT);
		lua_pushboolean(lua, false);
		return 1;
	}
	if (!get_active_player(backend, playerNum, &player) || !backend->gameInfo.setPlayerVelocity)
		status = PANGEA_SCRIPT_RUNTIME_ERROR;
	else
		status = backend->gameInfo.setPlayerVelocity(playerNum, &velocity);
	PangeaScript_RecordCommand("pangea.player.setVelocity", target, status);
	lua_pushboolean(lua, status == PANGEA_SCRIPT_OK);
	return 1;
}

static int lua_player_set_form(lua_State* lua)
{
	PangeaScriptBackend* backend = current_backend(lua);
	const char* formName = lua_tostring(lua, 2);
	PangeaScriptPlayerSnapshot player = {0};
	PangeaScriptObjectHandle target = {(int) luaL_checkinteger(lua, 1), 0};
	PangeaScriptPlayerForm form;
	PangeaScriptStatus status = PANGEA_SCRIPT_BAD_ARGUMENT;
	if (!formName || (strcmp(formName, "bug") != 0 && strcmp(formName, "ball") != 0))
	{
		PangeaScript_RecordCommand("pangea.player.setForm", target, status);
		lua_pushboolean(lua, false);
		return 1;
	}
	form = strcmp(formName, "ball") == 0 ? PANGEA_SCRIPT_PLAYER_FORM_BALL : PANGEA_SCRIPT_PLAYER_FORM_BUG;
	if (backend->gameInfo.capabilities.playerForm && get_active_player(backend, target.id, &player) && player.hasForm && backend->gameInfo.setPlayerForm)
		status = backend->gameInfo.setPlayerForm(target.id, form);
	else
		status = PANGEA_SCRIPT_RUNTIME_ERROR;
	PangeaScript_RecordCommand("pangea.player.setForm", target, status);
	lua_pushboolean(lua, status == PANGEA_SCRIPT_OK);
	return 1;
}

typedef enum PlayerCommandResultKind
{
	PLAYER_COMMAND_SET_HEALTH,
	PLAYER_COMMAND_SET_LIVES,
	PLAYER_COMMAND_SET_SCORE,
	PLAYER_COMMAND_SET_SHIELD_ACTIVE,
	PLAYER_COMMAND_HEAL,
	PLAYER_COMMAND_SET_INVULNERABLE,
	PLAYER_COMMAND_SET_POSITION,
	PLAYER_COMMAND_SET_VELOCITY,
} PlayerCommandResultKind;

static int lua_player_command_result(lua_State* lua, PlayerCommandResultKind kind)
{
	PangeaScriptBackend* backend = current_backend(lua);
	int playerNum = -1;
	PangeaScriptPlayerSnapshot player = {0};
	PangeaScriptStatus status = PANGEA_SCRIPT_OK;
	const char* commandId = "";
	const char* invalidMessage = "Player command arguments are invalid";
	const char* unavailableMessage = "Player command is unsupported by the active adapter";
	float value = 0.0f;
	int64_t integerValue = 0;
	PangeaScriptVector3 position = {0};
	if (kind == PLAYER_COMMAND_SET_HEALTH) commandId = "pangea.player.setHealth";
	else if (kind == PLAYER_COMMAND_SET_LIVES) commandId = "pangea.player.setLives";
	else if (kind == PLAYER_COMMAND_SET_SCORE) commandId = "pangea.player.setScore";
	else if (kind == PLAYER_COMMAND_SET_SHIELD_ACTIVE) commandId = "pangea.player.setShieldActive";
	else if (kind == PLAYER_COMMAND_HEAL) commandId = "pangea.player.heal";
	else if (kind == PLAYER_COMMAND_SET_INVULNERABLE) commandId = "pangea.player.setInvulnerable";
	else if (kind == PLAYER_COMMAND_SET_POSITION) commandId = "pangea.player.setPosition";
	else commandId = "pangea.player.setVelocity";
	if (!lua_isinteger(lua, 1))
	{
		return record_player_command_result(lua, commandId, PANGEA_SCRIPT_BAD_ARGUMENT, "Player index must be an integer", playerNum);
	}
	playerNum = (int) lua_tointeger(lua, 1);

	if (kind == PLAYER_COMMAND_SET_POSITION || kind == PLAYER_COMMAND_SET_VELOCITY)
	{
		if (!read_vector(lua, 2, &position))
		{
			return record_player_command_result(lua, commandId, PANGEA_SCRIPT_BAD_ARGUMENT, "Player position must contain finite x, y, and z values", playerNum);
		}
	}
	else
	{
		if ((kind == PLAYER_COMMAND_SET_LIVES || kind == PLAYER_COMMAND_SET_SCORE) && !lua_isinteger(lua, 2))
		{
			return record_player_command_result(lua, commandId, PANGEA_SCRIPT_BAD_ARGUMENT, invalidMessage, playerNum);
		}
		if (kind == PLAYER_COMMAND_SET_SHIELD_ACTIVE && !lua_isboolean(lua, 2))
		{
			return record_player_command_result(lua, commandId, PANGEA_SCRIPT_BAD_ARGUMENT, invalidMessage, playerNum);
		}
		if (kind != PLAYER_COMMAND_SET_SHIELD_ACTIVE && !lua_isnumber(lua, 2))
		{
			return record_player_command_result(lua, commandId, PANGEA_SCRIPT_BAD_ARGUMENT, invalidMessage, playerNum);
		}
		if (kind == PLAYER_COMMAND_SET_LIVES || kind == PLAYER_COMMAND_SET_SCORE)
			integerValue = (int64_t) lua_tointeger(lua, 2);
		value = (float) lua_tonumber(lua, 2);
		if ((kind == PLAYER_COMMAND_SET_LIVES && (integerValue < 0 || integerValue > 32767)) || (kind == PLAYER_COMMAND_SET_SCORE && (integerValue < 0 || integerValue > UINT32_MAX)) || (kind != PLAYER_COMMAND_SET_LIVES && kind != PLAYER_COMMAND_SET_SCORE && (!isfinite((double)value) || value < 0.0f || (kind == PLAYER_COMMAND_SET_HEALTH && value > 1.0f) || (kind == PLAYER_COMMAND_HEAL && value > 1.0f) || (kind == PLAYER_COMMAND_SET_INVULNERABLE && value > 3600.0f))))
		{
			return record_player_command_result(lua, commandId, PANGEA_SCRIPT_BAD_ARGUMENT, invalidMessage, playerNum);
		}
	}
	if (!get_active_player(backend, playerNum, &player) || !player.active)
		status = PANGEA_SCRIPT_BAD_ARGUMENT;
	else if (kind == PLAYER_COMMAND_SET_HEALTH || kind == PLAYER_COMMAND_HEAL)
	{
		if (!player.hasHealth || !isfinite((double)player.health) || !backend->gameInfo.setPlayerHealth)
			status = PANGEA_SCRIPT_RUNTIME_ERROR;
		else
		{
			float health = kind == PLAYER_COMMAND_SET_HEALTH ? value : player.health + value;
			if (kind == PLAYER_COMMAND_HEAL && health > 1.0f) health = 1.0f;
			status = backend->gameInfo.setPlayerHealth(playerNum, health);
		}
	}
	else if (kind == PLAYER_COMMAND_SET_LIVES)
	{
		if (!player.hasLives || !backend->gameInfo.setPlayerLives) status = PANGEA_SCRIPT_RUNTIME_ERROR;
		else status = backend->gameInfo.setPlayerLives(playerNum, (int) integerValue);
	}
	else if (kind == PLAYER_COMMAND_SET_SCORE)
	{
		if (!player.hasScore || !backend->gameInfo.setPlayerScore) status = PANGEA_SCRIPT_RUNTIME_ERROR;
		else status = backend->gameInfo.setPlayerScore(playerNum, integerValue);
	}
	else if (kind == PLAYER_COMMAND_SET_SHIELD_ACTIVE)
	{
		if (!player.hasShieldState || !backend->gameInfo.setPlayerShieldActive) status = PANGEA_SCRIPT_RUNTIME_ERROR;
		else status = backend->gameInfo.setPlayerShieldActive(playerNum, lua_toboolean(lua, 2) != 0);
	}
	else if (kind == PLAYER_COMMAND_SET_INVULNERABLE)
	{
		if (!backend->gameInfo.setPlayerInvulnerable) status = PANGEA_SCRIPT_RUNTIME_ERROR;
		else status = backend->gameInfo.setPlayerInvulnerable(playerNum, value);
	}
	else if (kind == PLAYER_COMMAND_SET_POSITION && !backend->gameInfo.setPlayerPosition)
		status = PANGEA_SCRIPT_RUNTIME_ERROR;
	else if (kind == PLAYER_COMMAND_SET_POSITION)
		status = backend->gameInfo.setPlayerPosition(playerNum, &position);
	else if (!backend->gameInfo.setPlayerVelocity)
		status = PANGEA_SCRIPT_RUNTIME_ERROR;
	else
		status = backend->gameInfo.setPlayerVelocity(playerNum, &position);

	if (status == PANGEA_SCRIPT_OK)
		return record_player_command_result(lua, commandId, status, "", playerNum);
	if (status == PANGEA_SCRIPT_BAD_ARGUMENT)
		return record_player_command_result(lua, commandId, status, "Player index is inactive or unavailable", playerNum);
	return record_player_command_result(lua, commandId, status, unavailableMessage, playerNum);
}

static int lua_player_set_health_result(lua_State* lua)
{
	return lua_player_command_result(lua, PLAYER_COMMAND_SET_HEALTH);
}

static int lua_player_set_lives_result(lua_State* lua)
{
	return lua_player_command_result(lua, PLAYER_COMMAND_SET_LIVES);
}

static int lua_player_set_score_result(lua_State* lua)
{
	return lua_player_command_result(lua, PLAYER_COMMAND_SET_SCORE);
}

static int lua_player_set_shield_active_result(lua_State* lua)
{
	return lua_player_command_result(lua, PLAYER_COMMAND_SET_SHIELD_ACTIVE);
}

static int lua_player_set_weapon_quantity_result(lua_State* lua)
{
	PangeaScriptBackend* backend = current_backend(lua);
	int playerNum = -1;
	int weaponType = -1;
	int quantity = -1;
	PangeaScriptPlayerSnapshot player = {0};
	PangeaScriptStatus status = PANGEA_SCRIPT_OK;
	if (!lua_isinteger(lua, 1) || !lua_isinteger(lua, 2) || !lua_isinteger(lua, 3))
	{
		return record_player_command_result(lua, "pangea.player.setWeaponQuantity", PANGEA_SCRIPT_BAD_ARGUMENT, "Player inventory arguments are invalid", playerNum);
	}
	playerNum = (int) lua_tointeger(lua, 1);
	weaponType = (int) lua_tointeger(lua, 2);
	quantity = (int) lua_tointeger(lua, 3);
	if (weaponType < 0 || weaponType >= PANGEA_SCRIPT_PLAYER_INVENTORY_CAPACITY || quantity < 0 || quantity > 999)
		status = PANGEA_SCRIPT_BAD_ARGUMENT;
	else if (!get_active_player(backend, playerNum, &player) || !player.active)
		status = PANGEA_SCRIPT_BAD_ARGUMENT;
	else if (!player.hasWeaponState || !backend->gameInfo.setPlayerWeaponQuantity)
		status = PANGEA_SCRIPT_RUNTIME_ERROR;
	else
		status = backend->gameInfo.setPlayerWeaponQuantity(playerNum, weaponType, quantity);
	if (status == PANGEA_SCRIPT_OK)
		return record_player_command_result(lua, "pangea.player.setWeaponQuantity", status, "", playerNum);
	if (status == PANGEA_SCRIPT_BAD_ARGUMENT)
		return record_player_command_result(lua, "pangea.player.setWeaponQuantity", status, "Player inventory arguments are invalid or unavailable", playerNum);
	return record_player_command_result(lua, "pangea.player.setWeaponQuantity", status, "Player inventory mutation is unsupported by the active adapter", playerNum);
}

static int lua_player_set_key_result(lua_State* lua)
{
	PangeaScriptBackend* backend = current_backend(lua);
	int playerNum = -1;
	int keyId = -1;
	PangeaScriptPlayerSnapshot player = {0};
	PangeaScriptStatus status = PANGEA_SCRIPT_OK;
	if (!lua_isinteger(lua, 1) || !lua_isinteger(lua, 2) || !lua_isboolean(lua, 3))
	{
		return record_player_command_result(lua, "pangea.player.setKey", PANGEA_SCRIPT_BAD_ARGUMENT, "Player key arguments are invalid", playerNum);
	}
	playerNum = (int) lua_tointeger(lua, 1);
	keyId = (int) lua_tointeger(lua, 2);
	bool enabled = lua_toboolean(lua, 3) != 0;
	if (keyId < 0 || keyId >= PANGEA_SCRIPT_PLAYER_KEY_CAPACITY)
		status = PANGEA_SCRIPT_BAD_ARGUMENT;
	else if (!get_active_player(backend, playerNum, &player) || !player.active)
		status = PANGEA_SCRIPT_BAD_ARGUMENT;
	else if (!player.hasKeyState || !backend->gameInfo.setPlayerKey)
		status = PANGEA_SCRIPT_RUNTIME_ERROR;
	else
		status = backend->gameInfo.setPlayerKey(playerNum, keyId, enabled);
	if (status == PANGEA_SCRIPT_OK)
		return record_player_command_result(lua, "pangea.player.setKey", status, "", playerNum);
	if (status == PANGEA_SCRIPT_BAD_ARGUMENT)
		return record_player_command_result(lua, "pangea.player.setKey", status, "Player key arguments are invalid or unavailable", playerNum);
	return record_player_command_result(lua, "pangea.player.setKey", status, "Player key mutation is unsupported by the active adapter", playerNum);
}

static int lua_player_set_clover_count_result(lua_State* lua)
{
	PangeaScriptBackend* backend = current_backend(lua);
	int playerNum = -1;
	int color = -1;
	int count = -1;
	PangeaScriptPlayerSnapshot player = {0};
	PangeaScriptStatus status = PANGEA_SCRIPT_OK;
	if (!lua_isinteger(lua, 1) || !lua_isstring(lua, 2) || !lua_isinteger(lua, 3) || !read_clover_color(lua, 2, &color))
	{
		return record_player_command_result(lua, "pangea.player.setCloverCount", PANGEA_SCRIPT_BAD_ARGUMENT, "Player clover arguments are invalid", playerNum);
	}
	playerNum = (int) lua_tointeger(lua, 1);
	count = (int) lua_tointeger(lua, 3);
	if (count < 0 || count > 999)
		status = PANGEA_SCRIPT_BAD_ARGUMENT;
	else if (!get_active_player(backend, playerNum, &player) || !player.active)
		status = PANGEA_SCRIPT_BAD_ARGUMENT;
	else if (!player.hasCollectibleState || !backend->gameInfo.setPlayerCloverCount)
		status = PANGEA_SCRIPT_RUNTIME_ERROR;
	else
		status = backend->gameInfo.setPlayerCloverCount(playerNum, color, count);
	if (status == PANGEA_SCRIPT_OK)
		return record_player_command_result(lua, "pangea.player.setCloverCount", status, "", playerNum);
	if (status == PANGEA_SCRIPT_BAD_ARGUMENT)
		return record_player_command_result(lua, "pangea.player.setCloverCount", status, "Player clover arguments are invalid or unavailable", playerNum);
	return record_player_command_result(lua, "pangea.player.setCloverCount", status, "Player clover mutation is unsupported by the active adapter", playerNum);
}

static int lua_player_heal_result(lua_State* lua)
{
	return lua_player_command_result(lua, PLAYER_COMMAND_HEAL);
}

static int lua_player_set_invulnerable_result(lua_State* lua)
{
	return lua_player_command_result(lua, PLAYER_COMMAND_SET_INVULNERABLE);
}

static int lua_player_set_position_result(lua_State* lua)
{
	return lua_player_command_result(lua, PLAYER_COMMAND_SET_POSITION);
}

static int lua_player_set_velocity_result(lua_State* lua)
{
	return lua_player_command_result(lua, PLAYER_COMMAND_SET_VELOCITY);
}

static int lua_player_list(lua_State* lua)
{
	PangeaScriptBackend* backend = current_backend(lua);
	const char* kind = "all";
	if (lua_istable(lua, 1))
	{
		lua_getfield(lua, 1, "kind");
		if (lua_type(lua, -1) == LUA_TSTRING) kind = lua_tostring(lua, -1);
		lua_pop(lua, 1);
	}
	lua_newtable(lua);
	int count = backend->gameInfo.getPlayerCount ? backend->gameInfo.getPlayerCount() : 0;
	int output = 0;
	for (int i = 0; i < count && i < 64; i++)
	{
		PangeaScriptPlayerSnapshot player = {0};
		PangeaScriptInputSnapshot input = {0};
		if (!get_active_player(backend, i, &player)) continue;
		bool local = !player.ai && (player.hasIdentity ? player.local : PangeaScript_GetInput(i, &input));
		if (strcmp(kind, "all") && !(strcmp(kind, "human") == 0 && !player.ai) &&
			!(strcmp(kind, "ai") == 0 && player.ai) && !(strcmp(kind, "localHuman") == 0 && local)) continue;
		lua_pushlightuserdata(lua, backend); lua_pushcclosure(lua, lua_player_get, 1);
		lua_pushinteger(lua, i); lua_call(lua, 1, 1);
		lua_rawseti(lua, -2, ++output);
	}
	return 1;
}

static int lua_level_current(lua_State* lua)
{
	lua_pushinteger(lua, current_backend(lua)->currentLevelNum);
	return 1;
}

static int lua_level_state(lua_State* lua)
{
	(void)push_object_registry_table(lua, "PangeaObjectStates", (PangeaScriptObjectHandle){0}, true);
	return 1;
}

static int lua_level_capture_checkpoint(lua_State* lua)
{
	char error[512]={0};
	bool captured=capture_checkpoint_state(current_backend(lua),(PangeaScriptObjectHandle){0},error,sizeof(error));
	push_object_command_result(lua,captured ? PANGEA_SCRIPT_OK : PANGEA_SCRIPT_BAD_ARGUMENT,error,false,(PangeaScriptObjectHandle){0});
	return 1;
}

static int lua_level_restore_checkpoint(lua_State* lua)
{
	lua_pushboolean(lua, PangeaScriptBackend_RestoreObjectCheckpointState(current_backend(lua), (PangeaScriptObjectHandle){0}));
	return 1;
}

static int lua_time_frame(lua_State* lua)
{
	lua_pushinteger(lua, current_backend(lua)->currentFrameNum);
	return 1;
}

static int lua_time_delta(lua_State* lua)
{
	lua_pushnumber(lua, current_backend(lua)->currentDeltaSeconds);
	return 1;
}

static int lua_time_level(lua_State* lua)
{
	lua_pushnumber(lua, current_backend(lua)->currentLevelTimeSeconds);
	return 1;
}

static int schedule_timer(lua_State* lua, bool repeating)
{
	PangeaScriptBackend* backend = current_backend(lua);
	float delaySeconds = lua_type(lua,1)==LUA_TNUMBER ? (float)lua_tonumber(lua,1) : NAN;
	if (!lua_isfunction(lua,2) || !isfinite(delaySeconds) || delaySeconds < 0.0f ||
		(repeating && delaySeconds == 0.0f) || !isfinite(backend->currentLevelTimeSeconds+delaySeconds))
	{
		lua_pushnil(lua);
		push_object_command_result(lua,PANGEA_SCRIPT_BAD_ARGUMENT,"Timer requires a callback and finite nonnegative delay; repeating intervals must be positive",false,(PangeaScriptObjectHandle){0});
		return 2;
	}
	int id = PangeaScriptTimers_Schedule(&backend->timers, lua, 2, backend->currentLevelTimeSeconds,
		delaySeconds, repeating, backend->hasCurrentObject, backend->currentObject);
	if (id) lua_pushinteger(lua, id); else lua_pushnil(lua);
	push_object_command_result(lua,id ? PANGEA_SCRIPT_OK : PANGEA_SCRIPT_BUDGET_EXCEEDED,id ? "" : "Script timer capacity exceeded",false,(PangeaScriptObjectHandle){0});
	return 2;
}

static int lua_time_after(lua_State* lua) { return schedule_timer(lua, false); }

static int lua_time_every(lua_State* lua) { return schedule_timer(lua, true); }

static int lua_api_require_version(lua_State* lua)
{
	int minimum = (int) luaL_checkinteger(lua, 1);
	int maximum = (int) luaL_optinteger(lua, 2, minimum);
	if (minimum > maximum) return luaL_error(lua, "minimum API version must not exceed maximum");
	if (PANGEA_LUA_API_VERSION < minimum || PANGEA_LUA_API_VERSION > maximum)
		return luaL_error(lua, "incompatible Pangea API version: runtime=%d requested=%d..%d", PANGEA_LUA_API_VERSION, minimum, maximum);
	lua_pushboolean(lua, true);
	return 1;
}

static int lua_time_cancel(lua_State* lua)
{
	PangeaScriptBackend* backend = current_backend(lua);
	int timerId = (int) luaL_checkinteger(lua, 1);
	lua_pushboolean(lua, PangeaScriptTimers_Cancel(&backend->timers, lua, timerId));
	return 1;
}

static int lua_time_is_active(lua_State* lua)
{
	PangeaScriptBackend* backend = current_backend(lua);
	int timerId = (int) luaL_checkinteger(lua, 1);
	lua_pushboolean(lua, PangeaScriptTimers_IsActive(&backend->timers, timerId));
	return 1;
}

static int lua_task_wait(lua_State* lua)
{
	float delaySeconds = (float) luaL_checknumber(lua, 1);
	if (!isfinite(delaySeconds) || delaySeconds < 0.0f)
		return luaL_error(lua, "task delay must be finite and zero or greater");
	lua_settop(lua, 1);
	return lua_yield(lua, 1);
}

static PangeaScriptStatus resume_task(PangeaScriptBackend* backend, int taskIndex, char* error, int errorCapacity)
{
	lua_State* thread = backend->tasks[taskIndex].thread;
	DiagnosticScope diagnostic = begin_diagnostic_scope(backend, thread, 1, "task");
	if (!admit_frame_instructions(backend, error, errorCapacity))
	{
		record_diagnostic_failure(backend, "budget-exceeded", error);
		end_diagnostic_scope(backend, diagnostic);
		return PANGEA_SCRIPT_BUDGET_EXCEEDED;
	}
	backend->lastHookExecuted = true;
	int resultCount = 0;
	backend->tasks[taskIndex].running = true;
	if (!backend->callbackDepth) backend->remainingInstructions=backend->limits.eventInstructions;
	backend->callbackDepth++;
	/* Retain the hook after yielding: scripts can directly resume saved threads. */
	lua_sethook(thread, instruction_budget_hook, LUA_MASKCOUNT, 100);
	int status = lua_resume(thread, backend->lua, 0, &resultCount);
	if (status != LUA_OK && status != LUA_YIELD)
		record_diagnostic_failure(backend, status == LUA_ERRMEM || strstr(lua_tostring(thread, -1) ? lua_tostring(thread, -1) : "", "instruction budget") ? "budget-exceeded" : "callback-error", lua_tostring(thread, -1));
	end_diagnostic_scope(backend, diagnostic);
	backend->callbackDepth--;
	backend->tasks[taskIndex].running = false;
	if (status == LUA_YIELD)
	{
		if (!backend->tasks[taskIndex].active)
		{
			luaL_unref(backend->lua, LUA_REGISTRYINDEX, backend->tasks[taskIndex].threadReference);
			backend->tasks[taskIndex].threadReference = LUA_NOREF;
			lua_settop(thread, 0);
			return PANGEA_SCRIPT_OK;
		}
		if (resultCount != 1 || !lua_isnumber(thread, -1) || !isfinite((double) lua_tonumber(thread, -1)) || lua_tonumber(thread, -1) < 0.0)
		{
			copy_error(error, errorCapacity, "pangea.task.wait must yield one finite, non-negative delay");
			luaL_unref(backend->lua, LUA_REGISTRYINDEX, backend->tasks[taskIndex].threadReference);
			backend->tasks[taskIndex].threadReference = LUA_NOREF;
			backend->tasks[taskIndex].active = false;
			lua_settop(thread, 0);
			return PANGEA_SCRIPT_RUNTIME_ERROR;
		}
		backend->tasks[taskIndex].dueTimeSeconds = backend->currentLevelTimeSeconds + (float) lua_tonumber(thread, -1);
		lua_settop(thread, 0);
		return PANGEA_SCRIPT_OK;
	}
	if (status == LUA_OK)
	{
		luaL_unref(backend->lua, LUA_REGISTRYINDEX, backend->tasks[taskIndex].threadReference);
		backend->tasks[taskIndex].threadReference = LUA_NOREF;
		backend->tasks[taskIndex].active = false;
		return PANGEA_SCRIPT_OK;
	}
	const char* message = lua_tostring(thread, -1);
	luaL_traceback(backend->lua, thread, message ? message : "Lua task error", 1);
	copy_error(error, errorCapacity, lua_tostring(backend->lua, -1));
	lua_pop(backend->lua, 1);
	lua_settop(thread, 0);
	luaL_unref(backend->lua, LUA_REGISTRYINDEX, backend->tasks[taskIndex].threadReference);
	backend->tasks[taskIndex].threadReference = LUA_NOREF;
	backend->tasks[taskIndex].active = false;
	if (status == LUA_ERRMEM) return PANGEA_SCRIPT_BUDGET_EXCEEDED;
	return strstr(error ? error : "", "instruction budget") ? PANGEA_SCRIPT_BUDGET_EXCEEDED : PANGEA_SCRIPT_RUNTIME_ERROR;
}

static int lua_task_start(lua_State* lua)
{
	PangeaScriptBackend* backend = current_backend(lua);
	if (!lua_isfunction(lua,1))
	{
		lua_pushnil(lua);
		push_object_command_result(lua,PANGEA_SCRIPT_BAD_ARGUMENT,"Task requires a callback",false,(PangeaScriptObjectHandle){0});
		return 2;
	}
	if (backend->nextTaskId==INT_MAX)
	{
		lua_pushnil(lua);
		push_object_command_result(lua,PANGEA_SCRIPT_BUDGET_EXCEEDED,"Task identifier capacity exceeded",false,(PangeaScriptObjectHandle){0});
		return 2;
	}
	for (int i = 0; i < (int)(sizeof(backend->tasks) / sizeof(backend->tasks[0])); i++)
	{
		if (backend->tasks[i].active || backend->tasks[i].running) continue;
		backend->nextTaskId++;
		if (backend->nextTaskId <= 0) backend->nextTaskId = 1;
		lua_State* thread = lua_newthread(lua);
		int threadReference = luaL_ref(lua, LUA_REGISTRYINDEX);
		lua_pushvalue(lua, 1);
		lua_xmove(lua, thread, 1);
		backend->tasks[i].active = true;
		backend->tasks[i].id = backend->nextTaskId;
		backend->tasks[i].threadReference = threadReference;
		backend->tasks[i].thread = thread;
		backend->tasks[i].hasOwner = backend->hasCurrentObject;
		backend->tasks[i].owner = backend->currentObject;
		char taskError[512] = {0};
		PangeaScriptStatus taskStatus = resume_task(backend, i, taskError, sizeof(taskError));
		if (taskStatus != PANGEA_SCRIPT_OK)
			return luaL_error(lua, "%s", taskError[0] ? taskError : "task failed while starting");
		lua_pushinteger(lua, backend->tasks[i].id);
		push_object_command_result(lua,PANGEA_SCRIPT_OK,"",false,(PangeaScriptObjectHandle){0});
		return 2;
	}
	lua_pushnil(lua);
	push_object_command_result(lua,PANGEA_SCRIPT_BUDGET_EXCEEDED,"Script task capacity exceeded",false,(PangeaScriptObjectHandle){0});
	return 2;
}

static int lua_task_cancel(lua_State* lua)
{
	PangeaScriptBackend* backend = current_backend(lua);
	int taskId = (int) luaL_checkinteger(lua, 1);
	for (int i = 0; i < (int)(sizeof(backend->tasks) / sizeof(backend->tasks[0])); i++)
	{
		if (!backend->tasks[i].active || backend->tasks[i].id != taskId) continue;
		if (!backend->tasks[i].running)
		{
			luaL_unref(lua, LUA_REGISTRYINDEX, backend->tasks[i].threadReference);
			backend->tasks[i].threadReference = LUA_NOREF;
		}
		backend->tasks[i].active = false;
		lua_pushboolean(lua, true);
		return 1;
	}
	lua_pushboolean(lua, false);
	return 1;
}

static int lua_task_is_active(lua_State* lua)
{
	PangeaScriptBackend* backend = current_backend(lua);
	int taskId = (int) luaL_checkinteger(lua, 1);
	for (int i = 0; i < (int)(sizeof(backend->tasks) / sizeof(backend->tasks[0])); i++)
		if (backend->tasks[i].active && backend->tasks[i].id == taskId) { lua_pushboolean(lua, true); return 1; }
	lua_pushboolean(lua, false);
	return 1;
}

static int subscribe_event(lua_State* lua, bool once)
{
	PangeaScriptBackend* backend = current_backend(lua);
	size_t length=0;
	const char* eventName = lua_type(lua,1)==LUA_TSTRING ? lua_tolstring(lua,1,&length) : NULL;
	if (!eventName || !length || length>=64 || strlen(eventName)!=length || !lua_isfunction(lua,2))
	{
		lua_pushnil(lua);
		push_object_command_result(lua,PANGEA_SCRIPT_BAD_ARGUMENT,"Subscription requires a 1-63 byte event name and callback",false,(PangeaScriptObjectHandle){0});
		return 2;
	}
	int id = PangeaScriptEvents_Subscribe(&backend->events, lua, eventName, 2,
		once, backend->hasCurrentObject, backend->currentObject);
	if (id) lua_pushinteger(lua, id); else lua_pushnil(lua);
	push_object_command_result(lua,id ? PANGEA_SCRIPT_OK : PANGEA_SCRIPT_BUDGET_EXCEEDED,id ? "" : "Script event subscription capacity exceeded",false,(PangeaScriptObjectHandle){0});
	return 2;
}

static int lua_events_is_active(lua_State* lua)
{
	lua_Integer value=lua_isinteger(lua,1) ? lua_tointeger(lua,1) : 0;
	int id=value>0 && value<=INT_MAX ? (int)value : 0;
	for (int i=0;i<PANGEA_SCRIPT_EVENT_CAPACITY;i++)
	{
		const PangeaScriptSubscription* entry=PangeaScriptEvents_Get(&current_backend(lua)->events,i);
		if (entry->active && entry->id==id) { lua_pushboolean(lua,true); return 1; }
	}
	lua_pushboolean(lua,false);
	return 1;
}

static int lua_events_on(lua_State* lua) { return subscribe_event(lua, false); }

static int lua_events_once(lua_State* lua) { return subscribe_event(lua, true); }

static int lua_events_off(lua_State* lua)
{
	PangeaScriptBackend* backend = current_backend(lua);
	lua_Integer value=lua_isinteger(lua,1) ? lua_tointeger(lua,1) : 0;
	int subscriptionId=value>0 && value<=INT_MAX ? (int)value : 0;
	lua_pushboolean(lua, PangeaScriptEvents_Cancel(&backend->events, lua, subscriptionId));
	return 1;
}

typedef struct ScriptEventExecution
{
	PangeaScriptBackend* backend;
	lua_State* lua;
} ScriptEventExecution;

static PangeaScriptStatus dispatch_event(void* context, const char* eventName,
	bool hasOwner, PangeaScriptObjectHandle owner, char* error, int errorCapacity)
{
	ScriptEventExecution* execution = context;
	PangeaScriptBackend* backend = execution->backend;
	bool previousHasObject = backend->hasCurrentObject;
	PangeaScriptObjectHandle previousObject = backend->currentObject;
	backend->hasCurrentObject = hasOwner;
	backend->currentObject = owner;
	snprintf(backend->pendingCallback, sizeof(backend->pendingCallback), "event:%s", eventName);
	PangeaScriptStatus status = protected_call(execution->lua, 1, 0, PANGEA_LUA_EVENT_BUDGET, error, errorCapacity);
	backend->hasCurrentObject = previousHasObject;
	backend->currentObject = previousObject;
	return status;
}

static int lua_events_emit(lua_State* lua)
{
	PangeaScriptBackend* backend = current_backend(lua);
	int argumentCount=lua_gettop(lua);
	const char* eventName = luaL_checkstring(lua, 1);
	int delivered = 0;
	char eventError[512] = {0};
	ScriptEventExecution execution = {.backend = backend, .lua = lua};
	PangeaScriptStatus status = PangeaScriptEvents_Emit(&backend->events, lua, eventName,
		argumentCount >= 2 ? 2 : 0, dispatch_event, &execution, &delivered, eventError, sizeof(eventError));
	if (status != PANGEA_SCRIPT_OK) return luaL_error(lua, "%s", eventError);
	lua_pushinteger(lua, delivered);
	return 1;
}

static uint32_t next_random(PangeaScriptBackend* backend)
{
	uint32_t value = backend->randomState ? backend->randomState : 0x6d2b79f5u;
	value ^= value << 13;
	value ^= value >> 17;
	value ^= value << 5;
	backend->randomState = value;
	return value;
}

static int lua_random_number(lua_State* lua)
{
	PangeaScriptBackend* backend = current_backend(lua);
	lua_pushnumber(lua, (lua_Number) next_random(backend) / (lua_Number) UINT32_MAX);
	return 1;
}

static int lua_random_integer(lua_State* lua)
{
	PangeaScriptBackend* backend = current_backend(lua);
	lua_Integer minimum = luaL_checkinteger(lua, 1);
	lua_Integer maximum = luaL_checkinteger(lua, 2);
	if (maximum < minimum) return luaL_error(lua, "maximum must be greater than or equal to minimum");
	uint64_t range = (uint64_t)(maximum - minimum) + 1;
	lua_pushinteger(lua, minimum + (lua_Integer)(next_random(backend) % range));
	return 1;
}

static int lua_random_seed(lua_State* lua)
{
	PangeaScriptBackend* backend = current_backend(lua);
	backend->randomState = (uint32_t) luaL_checkinteger(lua, 1);
	if (!backend->randomState) backend->randomState = 0x6d2b79f5u;
	return 0;
}

static int lua_capabilities(lua_State* lua)
{
	PangeaScriptBackend* backend = current_backend(lua);
	lua_createtable(lua, 0, 24);
	PangeaPresentation_PushCapabilities(lua);
	const PangeaScriptGameplayOps* gameplay=backend->gameInfo.gameplay;
	lua_createtable(lua,0,7);
	lua_pushboolean(lua,gameplay && gameplay->getInput); lua_setfield(lua,-2,"input");
	lua_pushboolean(lua,gameplay && gameplay->sampleTerrain); lua_setfield(lua,-2,"terrain");
	lua_pushboolean(lua,gameplay && gameplay->sampleTile); lua_setfield(lua,-2,"tile");
	lua_pushboolean(lua,gameplay && gameplay->overlapBox); lua_setfield(lua,-2,"overlap");
	lua_pushboolean(lua,gameplay && gameplay->getState); lua_setfield(lua,-2,"states");
	lua_pushboolean(lua,gameplay && gameplay->complete); lua_setfield(lua,-2,"completion");
	lua_pushboolean(lua,true); lua_setfield(lua,-2,"attachments");
	lua_setfield(lua,-2,"gameplay");
	lua_pushinteger(lua, PANGEA_SCRIPT_CONTRACT_VERSION); lua_setfield(lua, -2, "contractVersion");
	lua_pushinteger(lua, PANGEA_LUA_API_VERSION); lua_setfield(lua, -2, "apiVersion");
	lua_pushinteger(lua, (lua_Integer)PangeaScript_GetRuntimeFingerprint()); lua_setfield(lua, -2, "runtimeFingerprint");
	lua_pushboolean(lua, true); lua_setfield(lua, -2, "levelSettings");
	lua_pushboolean(lua, true); lua_setfield(lua, -2, "objectMutation");
	lua_pushboolean(lua, true); lua_setfield(lua, -2, "objectPosition");
	lua_pushboolean(lua, backend->gameInfo.spawnNative != NULL); lua_setfield(lua, -2, "spawnNative");
	lua_pushboolean(lua, backend->gameInfo.spawnScripted != NULL); lua_setfield(lua, -2, "spawnScripted");
	lua_pushboolean(lua, true); lua_setfield(lua, -2, "objectQueries");
	lua_pushboolean(lua, true); lua_setfield(lua, -2, "timers");
	lua_pushboolean(lua, true); lua_setfield(lua, -2, "tasks");
	lua_pushboolean(lua, true); lua_setfield(lua, -2, "events");
	lua_pushboolean(lua, backend->gameInfo.getPlayerCount != NULL && backend->gameInfo.getPlayer != NULL); lua_setfield(lua, -2, "playerLookup");
	lua_pushboolean(lua, backend->gameInfo.loadPersistent != NULL && backend->gameInfo.savePersistent != NULL); lua_setfield(lua, -2, "persistence");
	lua_pushboolean(lua, backend->gameInfo.capabilities.terrainItems); lua_setfield(lua, -2, "terrainItems");
	lua_pushboolean(lua, backend->gameInfo.capabilities.splineItems); lua_setfield(lua, -2, "splineItems");
	lua_pushboolean(lua, backend->gameInfo.capabilities.mapItems); lua_setfield(lua, -2, "mapItems");
	lua_pushboolean(lua, backend->gameInfo.capabilities.pickupScoreEffects); lua_setfield(lua, -2, "pickupScoreEffects");
	lua_pushboolean(lua, backend->gameInfo.capabilities.objectCollision); lua_setfield(lua, -2, "objectCollision");
	lua_pushboolean(lua, backend->gameInfo.capabilities.playerScore); lua_setfield(lua, -2, "playerScore");
	lua_pushboolean(lua, backend->gameInfo.capabilities.playerLives); lua_setfield(lua, -2, "playerLives");
	lua_pushboolean(lua, backend->gameInfo.capabilities.playerInventory); lua_setfield(lua, -2, "playerInventory");
	lua_pushboolean(lua, backend->gameInfo.capabilities.weaponScoreEffects); lua_setfield(lua, -2, "weaponScoreEffects");
	lua_pushboolean(lua, backend->gameInfo.capabilities.playerForm); lua_setfield(lua, -2, "playerForm");
	lua_pushboolean(lua, backend->gameInfo.setPlayerHealth != NULL || backend->gameInfo.setPlayerLives != NULL || backend->gameInfo.setPlayerScore != NULL || backend->gameInfo.setPlayerWeaponQuantity != NULL || backend->gameInfo.setPlayerKey != NULL || backend->gameInfo.setPlayerCloverCount != NULL || backend->gameInfo.setPlayerShieldActive != NULL || backend->gameInfo.setPlayerInvulnerable != NULL || backend->gameInfo.setPlayerPosition != NULL || backend->gameInfo.setPlayerVelocity != NULL || backend->gameInfo.setPlayerForm != NULL); lua_setfield(lua, -2, "playerCommands");
	lua_pushboolean(lua, backend->gameInfo.setPlayerInvulnerable != NULL); lua_setfield(lua, -2, "playerInvulnerability");
	lua_pushinteger(lua, backend->limits.memoryBytes); lua_setfield(lua, -2, "memoryLimitBytes");
	lua_pushinteger(lua, backend->limits.loadInstructions); lua_setfield(lua, -2, "loadInstructionBudget");
	lua_pushinteger(lua, backend->limits.eventInstructions); lua_setfield(lua, -2, "eventInstructionBudget");
	lua_pushinteger(lua, backend->limits.frameInstructions); lua_setfield(lua, -2, "frameInstructionBudget");
	lua_pushinteger(lua, backend->limits.aggregateFrameInstructions); lua_setfield(lua, -2, "aggregateFrameInstructionBudget");
	lua_pushinteger(lua, PANGEA_SCRIPT_TIMER_CAPACITY); lua_setfield(lua, -2, "timerLimit");
	lua_pushinteger(lua, (lua_Integer)(sizeof(backend->tasks) / sizeof(backend->tasks[0]))); lua_setfield(lua, -2, "taskLimit");
	lua_pushinteger(lua, PANGEA_SCRIPT_EVENT_CAPACITY); lua_setfield(lua, -2, "subscriptionLimit");
	return 1;
}

static int lua_diagnostics(lua_State* lua)
{
	PangeaScriptBackend* backend = current_backend(lua);
	int activeTimers = PangeaScriptTimers_Count(&backend->timers);
	int activeTasks = 0;
	int activeSubscriptions = PangeaScriptEvents_Count(&backend->events);
	int activePersistentEntries = 0;
	for (int i = 0; i < (int)(sizeof(backend->tasks) / sizeof(backend->tasks[0])); i++)
		if (backend->tasks[i].active) activeTasks++;
	for (int i = 0; i < PANGEA_LUA_PERSISTENCE_MAX_ENTRIES; i++)
		if (backend->persistence[i].active) activePersistentEntries++;
	lua_createtable(lua, 0, 17);
	PangeaScriptStatusInfo statusInfo;
	PangeaScript_GetStatusInfo(&statusInfo);
	lua_pushinteger(lua, statusInfo.commandRejections); lua_setfield(lua, -2, "commandRejections");
	lua_pushinteger(lua, statusInfo.callbackFailures); lua_setfield(lua, -2, "callbackFailures");
	lua_pushinteger(lua, (lua_Integer) backend->allocatedBytes); lua_setfield(lua, -2, "memoryUsedBytes");
	lua_pushinteger(lua, (lua_Integer) backend->memoryLimitBytes); lua_setfield(lua, -2, "memoryLimitBytes");
	lua_pushinteger(lua, activeTimers); lua_setfield(lua, -2, "activeTimers");
	lua_pushinteger(lua, activeTasks); lua_setfield(lua, -2, "activeTasks");
	lua_pushinteger(lua, activeSubscriptions); lua_setfield(lua, -2, "activeSubscriptions");
	lua_pushinteger(lua, (lua_Integer) backend->currentFrameNum); lua_setfield(lua, -2, "frameNum");
	PangeaScriptCommandTrace trace;
	PangeaScript_GetCommandTrace(&trace);
	lua_pushinteger(lua, (lua_Integer) trace.commandCount); lua_setfield(lua, -2, "commandCount");
	lua_pushinteger(lua, (lua_Integer) trace.hash); lua_setfield(lua, -2, "commandHash");
	lua_pushboolean(lua, trace.overflow); lua_setfield(lua, -2, "commandTraceOverflow");
	lua_createtable(lua, (int) trace.entryCount, 0);
	for (int index = 0; index < (int) trace.entryCount; index++)
	{
		PangeaScriptCommandTraceEntry entry;
		if (!PangeaScript_GetCommandTraceEntry(index, &entry))
			continue;
		lua_createtable(lua, 0, 6);
		lua_pushstring(lua, entry.commandId); lua_setfield(lua, -2, "id");
		lua_pushstring(lua, entry.applicationPhase); lua_setfield(lua, -2, "applicationPhase");
		lua_pushinteger(lua, (lua_Integer) entry.order); lua_setfield(lua, -2, "order");
		lua_pushinteger(lua, entry.target.id); lua_setfield(lua, -2, "objectId");
		lua_pushinteger(lua, (lua_Integer) entry.target.generation); lua_setfield(lua, -2, "generation");
		lua_pushinteger(lua, entry.status); lua_setfield(lua, -2, "status");
		lua_rawseti(lua, -2, index + 1);
	}
	lua_setfield(lua, -2, "commandTrace");
	PangeaScriptLifecycleTrace lifecycleTrace;
	PangeaScript_GetLifecycleTrace(&lifecycleTrace);
	lua_pushinteger(lua, (lua_Integer) lifecycleTrace.eventCount); lua_setfield(lua, -2, "lifecycleEventCount");
	lua_pushboolean(lua, lifecycleTrace.overflow); lua_setfield(lua, -2, "lifecycleTraceOverflow");
	lua_createtable(lua, (int) lifecycleTrace.entryCount, 0);
	for (int index = 0; index < (int) lifecycleTrace.entryCount; index++)
	{
		PangeaScriptLifecycleTraceEntry entry;
		if (!PangeaScript_GetLifecycleTraceEntry(index, &entry))
			continue;
		lua_createtable(lua, 0, 6);
		lua_pushstring(lua, entry.eventId); lua_setfield(lua, -2, "id");
		lua_pushstring(lua, entry.applicationPhase); lua_setfield(lua, -2, "applicationPhase");
		lua_pushinteger(lua, (lua_Integer) entry.order); lua_setfield(lua, -2, "order");
		lua_pushinteger(lua, entry.target.id); lua_setfield(lua, -2, "objectId");
		lua_pushinteger(lua, (lua_Integer) entry.target.generation); lua_setfield(lua, -2, "generation");
		lua_pushinteger(lua, entry.status); lua_setfield(lua, -2, "status");
		lua_rawseti(lua, -2, index + 1);
	}
	lua_setfield(lua, -2, "lifecycleTrace");
	lua_pushinteger(lua, backend->persistentBytes); lua_setfield(lua, -2, "persistentBytes");
	lua_pushinteger(lua, activePersistentEntries); lua_setfield(lua, -2, "persistentEntries");
	return 1;
}

static void set_function(lua_State* lua, const char* name, lua_CFunction function)
{
	lua_pushcfunction(lua, function); lua_setfield(lua, -2, name);
}

#include "pangea_player_operations_lua.inc"

static void set_backend_function(lua_State* lua, const char* name, lua_CFunction function, PangeaScriptBackend* backend)
{
	lua_pushlightuserdata(lua, backend);
	lua_pushcclosure(lua, function, 1);
	lua_setfield(lua, -2, name);
}

static int load_pangea_module(lua_State* lua)
{
	lua_pushvalue(lua, lua_upvalueindex(1));
	return 1;
}

static void open_library(lua_State* lua, const char* name, lua_CFunction function)
{
	luaL_requiref(lua, name, function, 1);
	lua_pop(lua, 1);
}

static void open_safe_libraries(lua_State* lua)
{
	open_library(lua, LUA_GNAME, luaopen_base);
	open_library(lua, LUA_LOADLIBNAME, luaopen_package);
	open_library(lua, LUA_COLIBNAME, luaopen_coroutine);
	open_library(lua, LUA_TABLIBNAME, luaopen_table);
	open_library(lua, LUA_STRLIBNAME, luaopen_string);
	open_library(lua, LUA_MATHLIBNAME, luaopen_math);
	open_library(lua, LUA_UTF8LIBNAME, luaopen_utf8);
}

static void push_supported_hooks(lua_State* lua, const char* gameId)
{
	#define PANGEA_SCRIPT_HOOK_NAME(name) name,
	static const char* ottoMaticHooks[] = {PANGEA_SCRIPT_OTTO_MATIC_HOOK_LIST(PANGEA_SCRIPT_HOOK_NAME)};
	static const char* bugdomHooks[] = {PANGEA_SCRIPT_BUGDOM_HOOK_LIST(PANGEA_SCRIPT_HOOK_NAME)};
	static const char* bugdom2Hooks[] = {PANGEA_SCRIPT_BUGDOM2_HOOK_LIST(PANGEA_SCRIPT_HOOK_NAME)};
	static const char* nanosaurHooks[] = {PANGEA_SCRIPT_NANOSAUR_HOOK_LIST(PANGEA_SCRIPT_HOOK_NAME)};
	static const char* nanosaur2Hooks[] = {PANGEA_SCRIPT_NANOSAUR2_HOOK_LIST(PANGEA_SCRIPT_HOOK_NAME)};
	static const char* croMagRallyHooks[] = {PANGEA_SCRIPT_CRO_MAG_RALLY_HOOK_LIST(PANGEA_SCRIPT_HOOK_NAME)};
	static const char* billyFrontierHooks[] = {PANGEA_SCRIPT_BILLY_FRONTIER_HOOK_LIST(PANGEA_SCRIPT_HOOK_NAME)};
	static const char* mightyMikeHooks[] = {PANGEA_SCRIPT_MIGHTY_MIKE_HOOK_LIST(PANGEA_SCRIPT_HOOK_NAME)};
	#undef PANGEA_SCRIPT_HOOK_NAME
	const char* const* hooks = NULL;
	int count = 0;
	if (strcmp(gameId, "OttoMatic-Android") == 0) { hooks = ottoMaticHooks; count = (int)(sizeof(ottoMaticHooks) / sizeof(ottoMaticHooks[0])); }
	else if (strcmp(gameId, "Bugdom-android") == 0) { hooks = bugdomHooks; count = (int)(sizeof(bugdomHooks) / sizeof(bugdomHooks[0])); }
	else if (strcmp(gameId, "Bugdom2-Android") == 0) { hooks = bugdom2Hooks; count = (int)(sizeof(bugdom2Hooks) / sizeof(bugdom2Hooks[0])); }
	else if (strcmp(gameId, "Nanosaur-android") == 0) { hooks = nanosaurHooks; count = (int)(sizeof(nanosaurHooks) / sizeof(nanosaurHooks[0])); }
	else if (strcmp(gameId, "Nanosaur2-Android") == 0) { hooks = nanosaur2Hooks; count = (int)(sizeof(nanosaur2Hooks) / sizeof(nanosaur2Hooks[0])); }
	else if (strcmp(gameId, "CroMagRally-Android") == 0) { hooks = croMagRallyHooks; count = (int)(sizeof(croMagRallyHooks) / sizeof(croMagRallyHooks[0])); }
	else if (strcmp(gameId, "BillyFrontier-Android") == 0) { hooks = billyFrontierHooks; count = (int)(sizeof(billyFrontierHooks) / sizeof(billyFrontierHooks[0])); }
	else if (strcmp(gameId, "MightyMike-Android") == 0) { hooks = mightyMikeHooks; count = (int)(sizeof(mightyMikeHooks) / sizeof(mightyMikeHooks[0])); }
	lua_createtable(lua, count, 0);
	for (int i = 0; i < count; i++)
	{
		lua_pushstring(lua, hooks[i]);
		lua_rawseti(lua, -2, i + 1);
	}
}

#include "pangea_script_object_services_lua.inc"
#include "pangea_spatial_lua.inc"
#include "pangea_encounter_services_lua.inc"

static void push_game_hooks(lua_State* lua,const PangeaScriptGameInfo* game)
{
	if (!game->supportedHooks || game->supportedHookCount<=0 || game->supportedHookCount>64)
	{
		push_supported_hooks(lua,game->gameId);
		return;
	}
	lua_createtable(lua,game->supportedHookCount,0);
	for (int i=0;i<game->supportedHookCount;i++)
	{
		lua_pushstring(lua,game->supportedHooks[i]);
		lua_rawseti(lua,-2,i+1);
	}
}

static void install_pangea(PangeaScriptBackend* backend)
{
	lua_State* lua = backend->lua;
	const PangeaScriptGameInfo* gameInfo = &backend->gameInfo;
	lua_getglobal(lua, "package");
	lua_pushstring(lua, "Data/Scripts/dist/modules/?.lua;Data/Scripts/dist/?.lua");
	lua_setfield(lua, -2, "path");
	lua_pop(lua, 1);
	lua_createtable(lua, 0, 6);
	PangeaPresentation_InstallLua(lua);
	lua_createtable(lua,0,1); set_function(lua,"get",lua_input_get); lua_setfield(lua,-2,"input");
	lua_createtable(lua,0,6); set_function(lua,"sampleTerrain",lua_world_sample_terrain); set_function(lua,"sampleTile",lua_world_sample_tile); set_function(lua,"categories",lua_world_categories); set_function(lua,"overlapBox",lua_world_overlap_box); set_function(lua,"raycast",lua_world_raycast); set_function(lua,"sweepBox",lua_world_sweep_box); lua_setfield(lua,-2,"world");
	lua_createtable(lua, 0, 7); lua_pushinteger(lua, PANGEA_SCRIPT_CONTRACT_VERSION); lua_setfield(lua, -2, "contractVersion"); lua_pushinteger(lua, PANGEA_LUA_API_VERSION); lua_setfield(lua, -2, "apiVersion"); lua_pushinteger(lua, PANGEA_LUA_API_VERSION); lua_setfield(lua, -2, "version"); lua_pushinteger(lua, PANGEA_LUA_MIN_API_VERSION); lua_setfield(lua, -2, "minimumVersion"); set_function(lua, "requireVersion", lua_api_require_version); set_backend_function(lua, "capabilities", lua_capabilities, backend); set_backend_function(lua, "diagnostics", lua_diagnostics, backend); lua_setfield(lua, -2, "api");
	lua_createtable(lua, 0, 3);
	for (int level = PANGEA_LOG_INFO; level <= PANGEA_LOG_ERROR; level++)
	{
		lua_pushinteger(lua, level); lua_pushcclosure(lua, lua_log, 1);
		lua_setfield(lua, -2, level == PANGEA_LOG_INFO ? "info" : level == PANGEA_LOG_WARN ? "warn" : "error");
	}
	lua_setfield(lua, -2, "log");
	lua_createtable(lua, 0, 3); set_function(lua, "native", lua_spawn_native); set_function(lua, "nativeResult", lua_spawn_native_result); set_function(lua, "scripted", lua_spawn_scripted); lua_setfield(lua, -2, "spawn");
	lua_createtable(lua, 0, 40); set_function(lua, "exists", lua_object_exists); set_function(lua, "all", lua_object_all); set_function(lua, "findByTag", lua_object_find_by_tag); set_function(lua, "nearest", lua_object_nearest); set_function(lua, "position", lua_object_position); set_function(lua, "velocity", lua_object_velocity); set_function(lua, "rotation", lua_object_rotation); set_function(lua, "scale", lua_object_scale); set_function(lua, "animation", lua_object_animation); set_function(lua, "animationSpeed", lua_object_animation_speed); set_function(lua, "active", lua_object_active); set_function(lua, "health", lua_object_health); set_function(lua, "collisionEnabled", lua_object_collision_enabled); set_function(lua, "source", lua_object_source); set_function(lua, "setPosition", lua_object_set_position); set_function(lua, "setPositionResult", lua_object_set_position_result); set_function(lua, "setPositionOffset", lua_object_set_position_offset); set_function(lua, "setPositionOffsetResult", lua_object_set_position_offset_result); set_function(lua, "setVelocity", lua_object_set_velocity); set_function(lua, "setVelocityResult", lua_object_set_velocity_result); set_function(lua, "setRotation", lua_object_set_rotation); set_function(lua, "setRotationResult", lua_object_set_rotation_result); set_function(lua, "setScale", lua_object_set_scale); set_function(lua, "setScaleResult", lua_object_set_scale_result); set_function(lua, "setAnimation", lua_object_set_animation); set_function(lua, "setAnimationResult", lua_object_set_animation_result); set_function(lua, "setCollisionEnabled", lua_object_set_collision_enabled); set_function(lua, "setCollisionEnabledResult", lua_object_set_collision_enabled_result); set_function(lua, "setActive", lua_object_set_active); set_function(lua, "setActiveResult", lua_object_set_active_result); set_function(lua, "type", lua_object_type); set_function(lua, "category", lua_object_category); set_function(lua, "tags", lua_object_tags); set_function(lua, "hasTag", lua_object_has_tag); set_function(lua, "state", lua_object_state); set_backend_function(lua, "captureCheckpoint", lua_object_capture_checkpoint, backend); set_backend_function(lua, "restoreCheckpoint", lua_object_restore_checkpoint, backend); set_function(lua, "delete", lua_object_delete); set_function(lua, "deleteResult", lua_object_delete_result); lua_setfield(lua, -2, "object");
	lua_getfield(lua, -1, "object"); set_function(lua, "damage", lua_object_damage); lua_setfield(lua, -2, "object");
	lua_getfield(lua, -1, "object"); set_function(lua, "animationFrame", lua_object_animation_frame); lua_setfield(lua, -2, "object");
	lua_createtable(lua, 0, 2); set_function(lua, "setting", lua_level_setting); set_backend_function(lua, "current", lua_level_current, backend); lua_setfield(lua, -2, "level");
	lua_createtable(lua, 0, 7); set_backend_function(lua, "frame", lua_time_frame, backend); set_backend_function(lua, "delta", lua_time_delta, backend); set_backend_function(lua, "level", lua_time_level, backend); set_backend_function(lua, "after", lua_time_after, backend); set_backend_function(lua, "every", lua_time_every, backend); set_backend_function(lua, "cancel", lua_time_cancel, backend); set_backend_function(lua, "isActive", lua_time_is_active, backend); lua_setfield(lua, -2, "time");
	lua_createtable(lua, 0, 4); set_backend_function(lua, "start", lua_task_start, backend); set_function(lua, "wait", lua_task_wait); set_backend_function(lua, "cancel", lua_task_cancel, backend); set_backend_function(lua, "isActive", lua_task_is_active, backend); lua_setfield(lua, -2, "task");
	lua_createtable(lua, 0, 5); set_backend_function(lua, "on", lua_events_on, backend); set_backend_function(lua, "once", lua_events_once, backend); set_backend_function(lua, "off", lua_events_off, backend); set_backend_function(lua, "isActive", lua_events_is_active, backend); set_backend_function(lua, "emit", lua_events_emit, backend); lua_setfield(lua, -2, "events");
	lua_createtable(lua, 0, 3); set_backend_function(lua, "number", lua_random_number, backend); set_backend_function(lua, "integer", lua_random_integer, backend); set_backend_function(lua, "seed", lua_random_seed, backend); lua_setfield(lua, -2, "random");
	lua_createtable(lua, 0, 3); set_backend_function(lua, "get", lua_persistence_get, backend); set_backend_function(lua, "set", lua_persistence_set, backend); set_backend_function(lua, "delete", lua_persistence_delete, backend); lua_setfield(lua, -2, "persistence");
	lua_createtable(lua, 0, 28); set_backend_function(lua, "count", lua_player_count, backend); set_backend_function(lua, "get", lua_player_get, backend); set_backend_function(lua, "raceResults", lua_player_race_results, backend); set_backend_function(lua, "objectiveResults", lua_player_objective_results, backend); set_backend_function(lua, "checkpointResults", lua_player_checkpoint_results, backend); set_backend_function(lua, "setHealth", lua_player_set_health, backend); set_backend_function(lua, "setHealthResult", lua_player_set_health_result, backend); set_backend_function(lua, "setLives", lua_player_set_lives, backend); set_backend_function(lua, "setLivesResult", lua_player_set_lives_result, backend); set_backend_function(lua, "setScore", lua_player_set_score, backend); set_backend_function(lua, "setScoreResult", lua_player_set_score_result, backend); set_backend_function(lua, "setWeaponQuantity", lua_player_set_weapon_quantity, backend); set_backend_function(lua, "setWeaponQuantityResult", lua_player_set_weapon_quantity_result, backend); set_backend_function(lua, "setKey", lua_player_set_key, backend); set_backend_function(lua, "setKeyResult", lua_player_set_key_result, backend); set_backend_function(lua, "setCloverCount", lua_player_set_clover_count, backend); set_backend_function(lua, "setCloverCountResult", lua_player_set_clover_count_result, backend); set_backend_function(lua, "setShieldActive", lua_player_set_shield_active, backend); set_backend_function(lua, "setShieldActiveResult", lua_player_set_shield_active_result, backend); set_backend_function(lua, "heal", lua_player_heal, backend); set_backend_function(lua, "healResult", lua_player_heal_result, backend); set_backend_function(lua, "setInvulnerable", lua_player_set_invulnerable, backend); set_backend_function(lua, "setInvulnerableResult", lua_player_set_invulnerable_result, backend); set_backend_function(lua, "setPosition", lua_player_set_position, backend); set_backend_function(lua, "setPositionResult", lua_player_set_position_result, backend); set_backend_function(lua, "setVelocity", lua_player_set_velocity, backend); set_backend_function(lua, "setVelocityResult", lua_player_set_velocity_result, backend); set_backend_function(lua, "setForm", lua_player_set_form, backend); lua_setfield(lua, -2, "player");
	lua_createtable(lua, 0, 4); lua_pushstring(lua, gameInfo->gameId); lua_setfield(lua, -2, "id"); lua_pushstring(lua, gameInfo->gameName); lua_setfield(lua, -2, "name"); push_game_hooks(lua, gameInfo); lua_setfield(lua, -2, "supportedHooks"); lua_createtable(lua, 0, 0); lua_setfield(lua, -2, "tags"); lua_setfield(lua, -2, "game");
	lua_getfield(lua,-1,"object"); set_function(lua,"scriptControlled",lua_object_script_controlled); set_function(lua,"setScriptControlled",lua_object_set_script_controlled); set_function(lua,"setScriptControlledResult",lua_object_set_script_controlled_result); set_function(lua,"setHealth",lua_object_set_health); set_function(lua,"setHealthResult",lua_object_set_health_result); set_function(lua,"setDamage",lua_object_set_damage); set_function(lua,"setDamageResult",lua_object_set_damage_result); lua_setfield(lua,-2,"object");
	lua_getfield(lua,-1,"object"); set_function(lua,"jointPosition",lua_object_joint_position); set_function(lua,"attach",lua_object_attach); set_function(lua,"detach",lua_object_detach); lua_setfield(lua,-2,"object");
	lua_getfield(lua,-1,"object"); set_function(lua,"bounds",lua_object_bounds); set_function(lua,"moveKinematic",lua_object_move_kinematic); lua_setfield(lua,-2,"object");
	lua_getfield(lua,-1,"player"); set_function(lua,"stateFields",lua_player_state_fields); set_function(lua,"getState",lua_player_get_state); set_function(lua,"setState",lua_player_set_state); lua_setfield(lua,-2,"player");
	lua_getfield(lua,-1,"level"); set_function(lua,"complete",lua_level_complete); lua_setfield(lua,-2,"level");
	lua_getfield(lua,-1,"level"); set_function(lua,"rulesControlled",lua_level_rules_controlled); set_function(lua,"setRulesControlled",lua_level_set_rules_controlled); lua_setfield(lua,-2,"level");
	install_player_operations(lua);
	install_object_services(lua);
	lua_createtable(lua, 0, 2); set_function(lua, "findGround", lua_spatial_find_ground); set_function(lua, "crossing", lua_spatial_crossing); lua_setfield(lua, -2, "spatial");
	lua_createtable(lua, 0, 2); set_backend_function(lua, "apply", lua_combat_apply, backend); set_backend_function(lua, "attacks", lua_combat_attacks, backend); lua_setfield(lua, -2, "combat");
	lua_getfield(lua, -1, "spawn"); set_function(lua, "catalog", lua_spawn_catalog); set_backend_function(lua, "canSpawn", lua_spawn_can_spawn, backend); lua_setfield(lua, -2, "spawn");
	lua_getfield(lua, -1, "level"); set_function(lua, "state", lua_level_state); set_backend_function(lua, "captureCheckpoint", lua_level_capture_checkpoint, backend); set_backend_function(lua, "restoreCheckpoint", lua_level_restore_checkpoint, backend); lua_setfield(lua, -2, "level");
	lua_getfield(lua, -1, "player"); set_backend_function(lua, "list", lua_player_list, backend); lua_setfield(lua, -2, "player");
	lua_createtable(lua, 0, 1); set_backend_function(lua, "create", lua_resource_create, backend); lua_setfield(lua, -2, "resources");
	lua_getglobal(lua, "package"); lua_getfield(lua, -1, "preload");
	set_backend_function(lua, "pangea.resources", lua_resource_library, backend); lua_pop(lua, 2);
	lua_getfield(lua, -1, "object"); set_function(lua, "setOpacity", lua_object_set_opacity); set_function(lua, "setOpacityResult", lua_object_set_opacity_result); lua_setfield(lua, -2, "object");
	lua_pushvalue(lua, -1); lua_setglobal(lua, "pangea");
	lua_getglobal(lua, "package"); lua_getfield(lua, -1, "preload"); lua_pushvalue(lua, -3); lua_pushcclosure(lua, load_pangea_module, 1); lua_setfield(lua, -2, "pangea"); lua_pop(lua, 3);
	lua_pushlightuserdata(lua, backend); lua_pushcclosure(lua, lua_resource_library, 1); lua_call(lua, 0, 1);
	lua_getglobal(lua, "pangea"); lua_pushvalue(lua, -2); lua_setfield(lua, -2, "resources"); lua_pop(lua, 1);
	lua_getglobal(lua, "package"); lua_getfield(lua, -1, "loaded"); lua_pushvalue(lua, -3); lua_setfield(lua, -2, "pangea.resources"); lua_pop(lua, 3);
}

static int sandbox_setmetatable(lua_State* lua)
{
	if (lua_istable(lua, 2))
	{
		lua_pushliteral(lua, "__gc");
		lua_rawget(lua, 2);
		bool finalizer = !lua_isnil(lua, -1);
		lua_pop(lua, 1);
		/* Lua disables instruction hooks inside __gc, so these cannot be budgeted. */
		if (finalizer) return luaL_error(lua, "script __gc finalizers are unsupported; use lifecycle hooks for cleanup");
	}
	int arguments = lua_gettop(lua);
	lua_pushvalue(lua, lua_upvalueindex(1));
	lua_insert(lua, 1);
	lua_call(lua, arguments, LUA_MULTRET);
	return lua_gettop(lua);
}

static void propagate_instruction_exhaustion(lua_State* lua)
{
	PangeaScriptBackend* backend = *(PangeaScriptBackend**)lua_getextraspace(lua);
	if (backend->hasFrameBudget && backend->remainingFrameInstructions <= 0)
		luaL_error(lua, "script aggregate frame instruction budget exceeded");
	if (backend->remainingInstructions <= 0)
		luaL_error(lua, "script instruction budget exceeded");
}

static int finish_sandbox_protected_call(lua_State* lua, int status, lua_KContext context)
{
	(void)status; (void)context;
	propagate_instruction_exhaustion(lua);
	return lua_gettop(lua);
}

static int sandbox_protected_call(lua_State* lua)
{
	propagate_instruction_exhaustion(lua);
	int arguments = lua_gettop(lua);
	lua_pushvalue(lua, lua_upvalueindex(1));
	lua_insert(lua, 1);
	lua_callk(lua, arguments, LUA_MULTRET, 0, finish_sandbox_protected_call);
	return finish_sandbox_protected_call(lua, LUA_OK, 0);
}

static int sandbox_xpcall(lua_State* lua)
{
	luaL_checktype(lua, 2, LUA_TFUNCTION);
	/* Quota errors must escape before an arbitrary error handler can consume them. */
	lua_pushvalue(lua, 2);
	lua_pushcclosure(lua, sandbox_protected_call, 1);
	lua_replace(lua, 2);
	return sandbox_protected_call(lua);
}

static int sandbox_coroutine_resume(lua_State* lua)
{
	propagate_instruction_exhaustion(lua);
	luaL_checktype(lua, 1, LUA_TTHREAD);
	lua_State* thread = lua_tothread(lua, 1);
	PangeaScriptBackend* backend = *(PangeaScriptBackend**)lua_getextraspace(lua);
	int taskIndex = -1;
	bool previousHasObject = backend->hasCurrentObject;
	PangeaScriptObjectHandle previousObject = backend->currentObject;
	for (int i = 0; i < (int)(sizeof(backend->tasks) / sizeof(backend->tasks[0])); i++)
	{
		if (!backend->tasks[i].active || backend->tasks[i].running || backend->tasks[i].thread != thread) continue;
		taskIndex = i;
		backend->tasks[i].running = true;
		backend->hasCurrentObject = backend->tasks[i].hasOwner;
		backend->currentObject = backend->tasks[i].owner;
		break;
	}
	if (lua_gethook(thread) != instruction_budget_hook)
		lua_sethook(thread, instruction_budget_hook, LUA_MASKCOUNT, 100);
	DiagnosticScope diagnostic = begin_diagnostic_scope(backend, thread, 0, taskIndex >= 0 ? "task" : "coroutine.resume");
	int arguments = lua_gettop(lua);
	lua_pushvalue(lua, lua_upvalueindex(1));
	lua_insert(lua, 1);
	/* coroutine.resume returns yielded values; it never yields the caller. */
	int status = lua_pcall(lua, arguments, LUA_MULTRET, 0);
	if (status != LUA_OK || (lua_gettop(lua) >= 2 && !lua_toboolean(lua, 1)))
		record_diagnostic_failure(backend, backend->remainingInstructions <= 0 || (backend->hasFrameBudget && backend->remainingFrameInstructions <= 0) ? "budget-exceeded" : "callback-error", lua_tostring(lua, -1));
	end_diagnostic_scope(backend, diagnostic);
	backend->hasCurrentObject = previousHasObject;
	backend->currentObject = previousObject;
	if (taskIndex >= 0)
	{
		backend->tasks[taskIndex].running = false;
		if (status == LUA_OK && backend->tasks[taskIndex].active && lua_status(thread) == LUA_YIELD)
		{
			bool validDelay = lua_gettop(lua) == 2 && lua_isnumber(lua, 2) &&
				isfinite((double)lua_tonumber(lua, 2)) && lua_tonumber(lua, 2) >= 0;
			if (validDelay)
				backend->tasks[taskIndex].dueTimeSeconds = backend->currentLevelTimeSeconds + (float)lua_tonumber(lua, 2);
			else
			{
				backend->tasks[taskIndex].active = false;
				lua_settop(lua, 0);
				lua_pushboolean(lua, false);
				lua_pushliteral(lua, "pangea.task.wait must yield one finite, non-negative delay");
			}
		}
		if (!backend->tasks[taskIndex].active || lua_status(thread) != LUA_YIELD)
		{
			luaL_unref(lua, LUA_REGISTRYINDEX, backend->tasks[taskIndex].threadReference);
			backend->tasks[taskIndex].threadReference = LUA_NOREF;
			backend->tasks[taskIndex].active = false;
		}
	}
	propagate_instruction_exhaustion(lua);
	if (status != LUA_OK) return lua_error(lua);
	return lua_gettop(lua);
}

static int sandbox_coroutine_close(lua_State* lua)
{
	propagate_instruction_exhaustion(lua);
	luaL_checktype(lua, 1, LUA_TTHREAD);
	lua_State* thread = lua_tothread(lua, 1);
	PangeaScriptBackend* backend = *(PangeaScriptBackend**)lua_getextraspace(lua);
	int taskIndex = -1;
	bool previousHasObject = backend->hasCurrentObject;
	PangeaScriptObjectHandle previousObject = backend->currentObject;
	for (int i = 0; i < (int)(sizeof(backend->tasks) / sizeof(backend->tasks[0])); i++)
	{
		if (!backend->tasks[i].active || backend->tasks[i].running || backend->tasks[i].thread != thread) continue;
		taskIndex = i;
		backend->tasks[i].running = true;
		backend->hasCurrentObject = backend->tasks[i].hasOwner;
		backend->currentObject = backend->tasks[i].owner;
		break;
	}
	if (lua_gethook(thread) != instruction_budget_hook)
		lua_sethook(thread, instruction_budget_hook, LUA_MASKCOUNT, 100);
	DiagnosticScope diagnostic = begin_diagnostic_scope(backend, thread, 0, "task.close");
	int arguments = lua_gettop(lua);
	lua_pushvalue(lua, lua_upvalueindex(1));
	lua_insert(lua, 1);
	int status = lua_pcall(lua, arguments, LUA_MULTRET, 0);
	if (status != LUA_OK || (lua_gettop(lua) >= 2 && !lua_toboolean(lua, 1)))
		record_diagnostic_failure(backend, backend->remainingInstructions <= 0 || (backend->hasFrameBudget && backend->remainingFrameInstructions <= 0) ? "budget-exceeded" : "callback-error", lua_tostring(lua, -1));
	end_diagnostic_scope(backend, diagnostic);
	backend->hasCurrentObject = previousHasObject;
	backend->currentObject = previousObject;
	if (taskIndex >= 0)
	{
		backend->tasks[taskIndex].running = false;
		backend->tasks[taskIndex].active = false;
		luaL_unref(lua, LUA_REGISTRYINDEX, backend->tasks[taskIndex].threadReference);
		backend->tasks[taskIndex].threadReference = LUA_NOREF;
	}
	propagate_instruction_exhaustion(lua);
	if (status != LUA_OK) return lua_error(lua);
	return lua_gettop(lua);
}

static void wrap_sandbox_protected_call(lua_State* lua, int table, const char* name, lua_CFunction wrapper)
{
	int index = lua_absindex(lua, table);
	lua_getfield(lua, index, name);
	lua_pushcclosure(lua, wrapper, 1);
	lua_setfield(lua, index, name);
}

static void sandbox_lua(lua_State* lua)
{
	lua_pushglobaltable(lua);
	wrap_sandbox_protected_call(lua, -1, "pcall", sandbox_protected_call);
	wrap_sandbox_protected_call(lua, -1, "xpcall", sandbox_xpcall);
	lua_pop(lua, 1);
	lua_getglobal(lua, "coroutine");
	wrap_sandbox_protected_call(lua, -1, "resume", sandbox_coroutine_resume);
	wrap_sandbox_protected_call(lua, -1, "close", sandbox_coroutine_close);
	lua_pop(lua, 1);
	lua_getglobal(lua, "setmetatable");
	lua_pushcclosure(lua, sandbox_setmetatable, 1);
	lua_setglobal(lua, "setmetatable");
	const char* blockedGlobals[] = {"debug", "dofile", "io", "loadfile", "os"};
	for (int i = 0; i < (int)(sizeof(blockedGlobals) / sizeof(blockedGlobals[0])); i++)
	{
		lua_pushnil(lua);
		lua_setglobal(lua, blockedGlobals[i]);
	}
	lua_getglobal(lua, "package");
	lua_pushstring(lua, ""); lua_setfield(lua, -2, "cpath");
	lua_pushnil(lua); lua_setfield(lua, -2, "loadlib");
	lua_pop(lua, 1);
	lua_getglobal(lua, "math");
	lua_pushnil(lua); lua_setfield(lua, -2, "random");
	lua_pushnil(lua); lua_setfield(lua, -2, "randomseed");
	lua_pop(lua, 1);
}

static int reject_staged_mutation(lua_State* lua)
{
	PangeaScriptBackend* backend = *(PangeaScriptBackend**)lua_getextraspace(lua);
	if (backend->stagingNativeGuard)
		return luaL_error(lua, "native mutations during reload must run in a lifecycle hook");
	int arguments = lua_gettop(lua);
	lua_pushvalue(lua, lua_upvalueindex(1));
	lua_insert(lua, 1);
	lua_call(lua, arguments, LUA_MULTRET);
	return lua_gettop(lua);
}

static bool native_mutation(const char* module, const char* name)
{
	if (!strcmp(module, "spawn")) return strcmp(name,"catalog") && strcmp(name,"canSpawn");
	if (!strcmp(module, "object"))
		return !strncmp(name, "set", 3) || !strncmp(name, "delete", 6) || !strcmp(name, "acquireControl") || !strcmp(name, "releaseControl") || !strcmp(name, "releaseOwnership") || !strcmp(name, "damage") || !strcmp(name, "restoreCheckpoint") || !strcmp(name, "attach") || !strcmp(name, "detach") || !strcmp(name, "moveKinematic");
	if (!strcmp(module, "player"))
	{
		if (!strncmp(name, "set", 3) || !strncmp(name, "heal", 4) || !strcmp(name, "relations")) return true;
		for (int i = 0; i < PANGEA_SCRIPT_OP_COUNT; i++)
			if (!strcmp(name, PangeaScript_GetOperationName((PangeaScriptPlayerOperation)i))) return true;
		return false;
	}
	if (!strcmp(module, "level")) return !strcmp(name, "complete") || !strcmp(name, "setRulesControlled") || !strcmp(name,"restoreCheckpoint");
	if (!strcmp(module, "combat")) return !strcmp(name,"apply");
	if (!strcmp(module, "world")) return !strcmp(name, "overlapBox") || !strcmp(name, "raycast") || !strcmp(name, "sweepBox");
	if (!strcmp(module, "persistence")) return !strcmp(name, "set") || !strcmp(name, "delete");
	return !strcmp(module, "ui") || !strcmp(module, "dialogue") || !strcmp(module, "audio") || !strcmp(module, "effects");
}

static void guard_native_mutations(lua_State* lua)
{
	lua_getglobal(lua, "pangea");
	const char* modules[] = {"spawn", "object", "player", "level", "world", "persistence", "ui", "dialogue", "audio", "effects", "combat"};
	for (size_t i = 0; i < sizeof(modules) / sizeof(modules[0]); i++)
	{
		lua_getfield(lua, -1, modules[i]);
		lua_pushnil(lua);
		while (lua_next(lua, -2))
		{
			const char* name = lua_tostring(lua, -2);
			if (name && lua_isfunction(lua, -1) && native_mutation(modules[i], name))
			{
				lua_pushvalue(lua, -2);
				lua_pushvalue(lua, -2);
				lua_pushcclosure(lua, reject_staged_mutation, 1);
				lua_rawset(lua, -5);
			}
			lua_pop(lua, 1);
		}
		lua_pop(lua, 1);
	}
	lua_pop(lua, 1);
}

static int initialize_lua(lua_State* lua)
{
	PangeaScriptBackend* backend = *(PangeaScriptBackend**)lua_getextraspace(lua);
	open_safe_libraries(lua);
	sandbox_lua(lua);
	install_pangea(backend);
	guard_native_mutations(lua);
	if (backend->gameInfo.installModules) backend->gameInfo.installModules(lua);
	return 0;
}

bool PangeaScriptBackend_CanMutate(lua_State* lua)
{
	PangeaScriptBackend* backend=*(PangeaScriptBackend**)lua_getextraspace(lua);
	return backend && !backend->stagingNativeGuard;
}

static void close_lua(PangeaScriptBackend* backend)
{
	if (!backend->lua) return;
	PangeaScriptBackend_ClearResourceGroups(backend, (PangeaScriptObjectHandle){0}, "runtime-unload");
	backend->stagingNativeGuard = true;
	backend->remainingInstructions = backend->limits.eventInstructions;
	backend->callbackDepth = 1;
	lua_sethook(backend->lua, instruction_budget_hook, LUA_MASKCOUNT, 100);
	lua_close(backend->lua);
	backend->lua = NULL;
	backend->callbackDepth = 0;
}

static bool reset_lua(PangeaScriptBackend* backend)
{
	close_lua(backend);

	backend->allocatedBytes = 0;
	backend->limits=runtime_limits(&backend->gameInfo);
	backend->memoryLimitBytes = backend->limits.memoryBytes;
	backend->randomState = 0x6d2b79f5u;
	backend->currentLevelNum = 0;
	backend->currentFrameNum = 0;
	backend->currentDeltaSeconds = 0.0f;
	backend->currentLevelTimeSeconds = 0.0f;
	backend->hasCurrentObject = false;
	backend->currentObject = (PangeaScriptObjectHandle){0};
	backend->callbackDepth=0;
	backend->hasFrameBudget = false;
	backend->remainingFrameInstructions = 0;
	backend->hasActiveLocation = false;
	backend->activeUsageIndex = -1;
	snprintf(backend->pendingCallback, sizeof(backend->pendingCallback), "%s", "module");
	memset(&backend->frameDiagnostics, 0, sizeof(backend->frameDiagnostics));
	backend->frameDiagnostics.level = -1;
	backend->hasPreviousFrameDiagnostics = false;
	backend->nextTaskId = 0;
	backend->persistentBytes = 0;
	memset(&backend->timers, 0, sizeof(backend->timers));
	memset(backend->tasks, 0, sizeof(backend->tasks));
	memset(&backend->events, 0, sizeof(backend->events));
	memset(backend->persistence, 0, sizeof(backend->persistence));
	memset(backend->objectiveResults, 0, sizeof(backend->objectiveResults));
	memset(backend->checkpointResults, 0, sizeof(backend->checkpointResults));
	backend->lua = lua_newstate(limited_allocator, backend);
	backend->entryReference = LUA_NOREF;
	if (!backend->lua)
	{
		return false;
	}
	*(PangeaScriptBackend**)lua_getextraspace(backend->lua)=backend;

	lua_pushcfunction(backend->lua, initialize_lua);
	if (lua_pcall(backend->lua, 0, 0, 0) != LUA_OK)
	{
		close_lua(backend);
		return false;
	}
	return true;
}

static bool push_hook(PangeaScriptBackend* backend, const char* name)
{
	snprintf(backend->pendingCallback, sizeof(backend->pendingCallback), "%s", name);
	lua_rawgeti(backend->lua, LUA_REGISTRYINDEX, backend->entryReference);
	if (!lua_istable(backend->lua,-1)) { lua_pop(backend->lua,1); return false; }
	lua_pushstring(backend->lua,name);
	lua_rawget(backend->lua,-2);
	lua_remove(backend->lua, -2);
	if (lua_isfunction(backend->lua, -1)) return true;
	lua_pop(backend->lua, 1); return false;
}

static void clear_timers(PangeaScriptBackend* backend)
{
	PangeaScriptTimers_Clear(&backend->timers, backend->lua);
}

static void clear_tasks(PangeaScriptBackend* backend)
{
	for (int i = 0; i < (int)(sizeof(backend->tasks) / sizeof(backend->tasks[0])); i++)
	{
		if (backend->tasks[i].active)
			luaL_unref(backend->lua, LUA_REGISTRYINDEX, backend->tasks[i].threadReference);
		backend->tasks[i].active = false;
	}
}

static const char* hook_name(PangeaScriptBackend* backend, PangeaScriptHook hook)
{
	static const char* names[] = {"onGameStart", "onLevelLoad", "onLevelStart", "onFrame", "onLevelComplete", "onLevelUnload", "onGameShutdown", "onTerrainItem", "onSplineItem", "onMapItem", "onObjectFrame", "onSave", "onLoad"};
	static const char* raceNames[] = {"onGameStart", "onRaceLoad", "onRaceStart", "onRaceFrame", "onRaceComplete", "onRaceUnload", "onGameShutdown", "onTerrainItem", "onSplineItem", "onMapItem", "onObjectFrame", "onSave", "onLoad"};
	static const char* areaNames[] = {"onGameStart", "onAreaLoad", "onAreaStart", "onAreaFrame", "onAreaComplete", "onAreaUnload", "onGameShutdown", "onTerrainItem", "onSplineItem", "onMapItem", "onObjectFrame", "onSave", "onLoad"};
	const char* const* selected = names;
	if (strstr(backend->gameInfo.gameId, "CroMag")) selected = raceNames;
	else if (strstr(backend->gameInfo.gameId, "Billy") || strstr(backend->gameInfo.gameId, "MightyMike")) selected = areaNames;
	return hook >= 0 && hook < (int)(sizeof(names) / sizeof(names[0])) ? selected[hook] : "";
}

static void push_base_context(PangeaScriptBackend* backend, int levelNum)
{
	lua_State* lua = backend->lua;
	if (backend->currentLevelNum != levelNum)
	{
		memset(backend->objectiveResults, 0, sizeof(backend->objectiveResults));
		memset(backend->checkpointResults, 0, sizeof(backend->checkpointResults));
	}
	backend->currentLevelNum = levelNum;
	lua_createtable(lua, 0, 8);
	lua_pushstring(lua, backend->gameInfo.gameId); lua_setfield(lua, -2, "gameId");
	lua_pushstring(lua, backend->gameInfo.gameName); lua_setfield(lua, -2, "gameName");
	lua_pushinteger(lua, levelNum); lua_setfield(lua, -2, "levelNum");
}

static void push_mode_context(lua_State* lua, const char* mode, bool networked, const char* trackName)
{
	if (mode)
	{
		lua_pushstring(lua, mode);
		lua_setfield(lua, -2, "mode");
	}
	lua_pushboolean(lua, networked);
	lua_setfield(lua, -2, "networked");
	if (trackName)
	{
		lua_pushstring(lua, trackName);
		lua_setfield(lua, -2, "trackName");
	}
}

static void push_area_names(lua_State* lua, const char* sceneName, const char* areaName)
{
	if (sceneName)
	{
		lua_pushstring(lua, sceneName);
		lua_setfield(lua, -2, "sceneName");
	}
	if (areaName)
	{
		lua_pushstring(lua, areaName);
		lua_setfield(lua, -2, "areaName");
	}
}

static void push_params(lua_State* lua, const unsigned char* params, int count)
{
	lua_createtable(lua, count, 0); for (int i = 0; i < count; i++) { lua_pushinteger(lua, params[i]); lua_rawseti(lua, -2, i + 1); } lua_setfield(lua, -2, "params");
}

PangeaScriptBackend* PangeaScriptBackend_Create(const PangeaScriptGameInfo* gameInfo)
{
	if (!gameInfo) return NULL;
	PangeaScriptBackend* backend = calloc(1, sizeof(*backend)); if (!backend) return NULL;
	backend->frameDiagnostics.level = -1;
	backend->activeUsageIndex = -1;
	backend->gameInfo = *gameInfo;
	if (!reset_lua(backend))
	{
		free(backend);
		return NULL;
	}
	return backend;
}

void PangeaScriptBackend_Destroy(PangeaScriptBackend* backend) { if (backend) { close_lua(backend); free(backend); } }

typedef struct LuaLoadRequest
{
	const char* source;
	PangeaScriptStatus status;
} LuaLoadRequest;

static int load_candidate(lua_State* lua)
{
	LuaLoadRequest* request = lua_touserdata(lua, 1);
	PangeaScriptBackend* backend = *(PangeaScriptBackend**)lua_getextraspace(lua);
	int status = luaL_loadbuffer(lua, request->source, strlen(request->source), "@Data/Scripts/dist/main.lua");
	if (status != LUA_OK)
	{
		request->status = status == LUA_ERRMEM ? PANGEA_SCRIPT_BUDGET_EXCEEDED : PANGEA_SCRIPT_PARSE_ERROR;
		return lua_error(lua);
	}
	lua_call(lua, 0, 1);
	if (!lua_istable(lua, -1))
	{
		request->status = PANGEA_SCRIPT_PARSE_ERROR;
		return luaL_error(lua, "Lua bundle must return an entry table");
	}
	backend->entryReference = luaL_ref(lua, LUA_REGISTRYINDEX);
	return 0;
}

static PangeaScriptStatus load_transaction(PangeaScriptBackend* backend, const char* source, bool guardNative, char* error, int errorCapacity)
{
	if (!backend || !source) return PANGEA_SCRIPT_BAD_ARGUMENT;
	PangeaScriptBackend* snapshots = malloc(2 * sizeof(*backend));
	if (!snapshots)
	{
		copy_error(error, errorCapacity, "Unable to stage the Lua replacement");
		return PANGEA_SCRIPT_RUNTIME_ERROR;
	}
	if (!guardNative)
	{
		PangeaPresentation_Reset();
		PangeaDialogue_ClearDefinitions();
		PangeaScript_ResetCommandTrace();
	}
	snapshots[0] = *backend;
	backend->lua = NULL;
	if (!reset_lua(backend))
	{
		*backend = snapshots[0];
		free(snapshots);
		copy_error(error, errorCapacity, "Unable to allocate the Lua state");
		return PANGEA_SCRIPT_RUNTIME_ERROR;
	}
	backend->stagingNativeGuard = guardNative;
	LuaLoadRequest request = {.source = source, .status = PANGEA_SCRIPT_OK};
	lua_pushcfunction(backend->lua, load_candidate);
	lua_pushlightuserdata(backend->lua, &request);
	PangeaScriptStatus status = protected_call(backend->lua, 1, 0, PANGEA_LUA_LOAD_BUDGET, error, errorCapacity);
	if (status != PANGEA_SCRIPT_OK)
	{
		close_lua(backend);
		*backend = snapshots[0];
		free(snapshots);
		return request.status != PANGEA_SCRIPT_OK ? request.status : status;
	}
	backend->stagingNativeGuard = false;
	if (guardNative)
	{
		backend->hasFrameBudget = snapshots[0].hasFrameBudget;
		backend->budgetLevelNum = snapshots[0].budgetLevelNum;
		backend->budgetFrameNum = snapshots[0].budgetFrameNum;
		backend->remainingFrameInstructions = snapshots[0].remainingFrameInstructions;
		backend->frameDiagnostics = snapshots[0].frameDiagnostics;
		backend->previousFrameDiagnostics = snapshots[0].previousFrameDiagnostics;
		backend->hasPreviousFrameDiagnostics = snapshots[0].hasPreviousFrameDiagnostics;
	}
	snapshots[1] = *backend;
	*backend = snapshots[0];
	backend->stagingNativeGuard = guardNative;
	close_lua(backend);
	*backend = snapshots[1];
	free(snapshots);
	if (guardNative)
	{
		PangeaPresentation_Reset();
		PangeaDialogue_ClearDefinitions();
		PangeaScript_ResetCommandTrace();
	}
	return PANGEA_SCRIPT_OK;
}

PangeaScriptStatus PangeaScriptBackend_Stage(const PangeaScriptBackend* backend, const char* source, PangeaScriptBackend** candidate, char* error, int errorCapacity)
{
	if (!backend || !source || !candidate) return PANGEA_SCRIPT_BAD_ARGUMENT;
	*candidate = PangeaScriptBackend_Create(&backend->gameInfo);
	if (!*candidate)
	{
		copy_error(error, errorCapacity, "Unable to allocate the staged Lua state");
		return PANGEA_SCRIPT_RUNTIME_ERROR;
	}
	(*candidate)->stagingNativeGuard = true;
	LuaLoadRequest request = {.source = source, .status = PANGEA_SCRIPT_OK};
	lua_pushcfunction((*candidate)->lua, load_candidate);
	lua_pushlightuserdata((*candidate)->lua, &request);
	PangeaScriptStatus status = protected_call((*candidate)->lua, 1, 0, PANGEA_LUA_LOAD_BUDGET, error, errorCapacity);
	if (status == PANGEA_SCRIPT_OK)
	{
		(*candidate)->hasFrameBudget = backend->hasFrameBudget;
		(*candidate)->budgetLevelNum = backend->budgetLevelNum;
		(*candidate)->budgetFrameNum = backend->budgetFrameNum;
		(*candidate)->remainingFrameInstructions = backend->remainingFrameInstructions;
		(*candidate)->frameDiagnostics = backend->frameDiagnostics;
		(*candidate)->previousFrameDiagnostics = backend->previousFrameDiagnostics;
		(*candidate)->hasPreviousFrameDiagnostics = backend->hasPreviousFrameDiagnostics;
		return PANGEA_SCRIPT_OK;
	}
	PangeaScriptBackend_Destroy(*candidate);
	*candidate = NULL;
	return request.status != PANGEA_SCRIPT_OK ? request.status : status;
}

void PangeaScriptBackend_Activate(PangeaScriptBackend* backend, const PangeaScriptBackend* previous)
{
	if (!backend) return;
	if (previous)
	{
		/* Retirement callbacks run after staging and spend the committed frame allowance. */
		backend->hasFrameBudget = previous->hasFrameBudget;
		backend->budgetLevelNum = previous->budgetLevelNum;
		backend->budgetFrameNum = previous->budgetFrameNum;
		backend->remainingFrameInstructions = previous->remainingFrameInstructions;
		backend->frameDiagnostics = previous->frameDiagnostics;
		backend->previousFrameDiagnostics = previous->previousFrameDiagnostics;
		backend->hasPreviousFrameDiagnostics = previous->hasPreviousFrameDiagnostics;
	}
	backend->stagingNativeGuard = false;
	PangeaPresentation_Reset();
	PangeaDialogue_ClearDefinitions();
	PangeaScript_ResetCommandTrace();
}

PangeaScriptStatus PangeaScriptBackend_Load(PangeaScriptBackend* backend, const char* source, char* error, int errorCapacity)
{
	return load_transaction(backend, source, false, error, errorCapacity);
}

PangeaScriptStatus PangeaScriptBackend_Reload(PangeaScriptBackend* backend, const char* source, char* error, int errorCapacity)
{
	return load_transaction(backend, source, true, error, errorCapacity);
}

#define PangeaScriptBackend_CallLevelHook call_level_impl
#define PangeaScriptBackend_CallFrameHook call_frame_impl
#define PangeaScriptBackend_CallTerrainItemHook call_terrain_impl
#define PangeaScriptBackend_CallSplineItemHook call_spline_impl
#define PangeaScriptBackend_CallMapItemHook call_map_impl
#define PangeaScriptBackend_CallObjectFrameHook call_object_impl
#define PangeaScriptBackend_CallTriggerHook call_trigger_impl
#define PangeaScriptBackend_CallPickupHook call_pickup_impl
#define PangeaScriptBackend_CallWeaponHitHook call_weapon_impl
#define PangeaScriptBackend_CallDamageHook call_damage_impl
#define PangeaScriptBackend_CallDamageAppliedHook call_damage_applied_impl
#define PangeaScriptBackend_CallPlayerEvent call_player_impl

PangeaScriptStatus PangeaScriptBackend_CallLevelHook(PangeaScriptBackend* backend, PangeaScriptHook hook, const PangeaScriptLevelContext* context, char* error, int errorCapacity)
{
	if (!backend || !context) return PANGEA_SCRIPT_BAD_ARGUMENT;
	if (hook == PANGEA_SCRIPT_HOOK_LEVEL_UNLOAD)
	{
		PangeaScriptBackend_ResetObjectStates(backend);
		backend->currentFrameNum = 0;
		backend->currentDeltaSeconds = 0.0f;
		backend->currentLevelTimeSeconds = 0.0f;
	}
	if (!push_hook(backend, hook_name(backend, hook))) return PANGEA_SCRIPT_OK;
	push_base_context(backend, context->levelNum); lua_pushstring(backend->lua, context->levelName ? context->levelName : ""); lua_setfield(backend->lua, -2, "levelName"); push_mode_context(backend->lua, context->mode, context->networked, context->trackName); push_area_names(backend->lua, context->sceneName, context->areaName); if (context->playerMode) { lua_pushstring(backend->lua, context->playerMode); lua_setfield(backend->lua, -2, "playerMode"); } if (context->hasModeState) { lua_pushinteger(backend->lua, context->modePhase); lua_setfield(backend->lua, -2, "modePhase"); lua_pushinteger(backend->lua, context->modeWave); lua_setfield(backend->lua, -2, "modeWave"); lua_pushnumber(backend->lua, context->modeTimer); lua_setfield(backend->lua, -2, "modeTimer"); } if (context->hasModeDetails) { lua_pushinteger(backend->lua, context->modeSequenceIndex); lua_setfield(backend->lua, -2, "modeSequenceIndex"); lua_pushinteger(backend->lua, context->modeSequenceLength); lua_setfield(backend->lua, -2, "modeSequenceLength"); lua_pushinteger(backend->lua, context->modeEnemyCount); lua_setfield(backend->lua, -2, "modeEnemyCount"); lua_pushinteger(backend->lua, context->modeReflex); lua_setfield(backend->lua, -2, "modeReflex"); lua_pushboolean(backend->lua, context->modeCanAdvance); lua_setfield(backend->lua, -2, "modeCanAdvance"); } return protected_call(backend->lua, 1, 0, PANGEA_LUA_EVENT_BUDGET, error, errorCapacity);

}

static PangeaScriptStatus dispatch_timer(void* context, bool hasOwner,
	PangeaScriptObjectHandle owner, char* error, int errorCapacity)
{
	PangeaScriptBackend* backend = context;
	bool previousHasObject = backend->hasCurrentObject;
	PangeaScriptObjectHandle previousObject = backend->currentObject;
	backend->hasCurrentObject = hasOwner;
	backend->currentObject = owner;
	snprintf(backend->pendingCallback, sizeof(backend->pendingCallback), "%s", "timer");
	PangeaScriptStatus status = protected_call(backend->lua, 0, 0, PANGEA_LUA_EVENT_BUDGET, error, errorCapacity);
	backend->hasCurrentObject = previousHasObject;
	backend->currentObject = previousObject;
	return status;
}

static PangeaScriptStatus call_due_timers(PangeaScriptBackend* backend, char* error, int errorCapacity)
{
	return PangeaScriptTimers_DispatchDue(&backend->timers, backend->lua, backend->currentLevelTimeSeconds,
		dispatch_timer, backend, error, errorCapacity);
}

static PangeaScriptStatus call_due_tasks(PangeaScriptBackend* backend, char* error, int errorCapacity)
{
	for (int i = 0; i < (int)(sizeof(backend->tasks) / sizeof(backend->tasks[0])); i++)
	{
		if (!backend->tasks[i].active || backend->tasks[i].dueTimeSeconds > backend->currentLevelTimeSeconds) continue;
		bool previousHasObject = backend->hasCurrentObject;
		PangeaScriptObjectHandle previousObject = backend->currentObject;
		backend->hasCurrentObject = backend->tasks[i].hasOwner;
		backend->currentObject = backend->tasks[i].owner;
		PangeaScriptStatus status = resume_task(backend, i, error, errorCapacity);
		backend->hasCurrentObject = previousHasObject;
		backend->currentObject = previousObject;
		if (status != PANGEA_SCRIPT_OK) return status;
	}
	return PANGEA_SCRIPT_OK;
}

static PangeaScriptStatus call_dialogue_events(PangeaScriptBackend* backend, char* error, int errorCapacity)
{
	PangeaDialogueEvent event;
	for (int delivered=0; delivered<32 && PangeaDialogue_Poll(&event); delivered++)
	{
		if (!push_hook(backend,"onDialogueResult")) continue;
		lua_State* lua=backend->lua;
		lua_createtable(lua,0,5);
		lua_pushstring(lua,event.id); lua_setfield(lua,-2,"dialogueId");
		lua_pushstring(lua,event.choice); lua_setfield(lua,-2,"choiceId");
		lua_pushstring(lua,event.reason); lua_setfield(lua,-2,"reason");
		lua_pushinteger(lua,event.player); lua_setfield(lua,-2,"playerNum");
		lua_createtable(lua,0,2);
		lua_pushinteger(lua,event.handle.id); lua_setfield(lua,-2,"id");
		lua_pushinteger(lua,event.handle.generation); lua_setfield(lua,-2,"generation");
		lua_setfield(lua,-2,"handle");
		PangeaScriptStatus status=protected_call(lua,1,0,PANGEA_LUA_EVENT_BUDGET,error,errorCapacity);
		if (status!=PANGEA_SCRIPT_OK) return status;
	}
	return PANGEA_SCRIPT_OK;
}

static PangeaScriptStatus call_resource_events(PangeaScriptBackend* backend, char* error, int capacity)
{
	lua_State* lua = backend->lua;
	int top = lua_gettop(lua);
	lua_getfield(lua, LUA_REGISTRYINDEX, "PangeaResourceLibrary");
	PangeaScriptStatus status = PANGEA_SCRIPT_OK;
	if (lua_istable(lua, -1))
	{
		lua_getfield(lua,-1,"_pending");
		bool pending=lua_toboolean(lua,-1);
		lua_pop(lua,1);
		if (!pending && !PangeaScript_HasObjectNotices()) { lua_settop(lua,top); return PANGEA_SCRIPT_OK; }
		lua_getfield(lua, -1, "_update");
		if (lua_isfunction(lua, -1))
		{
			bool previousExecuted=backend->lastHookExecuted;
			status = protected_call(lua, 0, 1, PANGEA_LUA_EVENT_BUDGET, error, capacity);
			if (status==PANGEA_SCRIPT_OK) backend->lastHookExecuted=previousExecuted || lua_toboolean(lua,-1);
		}
	}
	lua_settop(lua, top);
	return status;
}

PangeaScriptStatus PangeaScriptBackend_CallFrameHook(PangeaScriptBackend* backend, const PangeaScriptFrameContext* context, char* error, int errorCapacity)
{
	if (!backend || !context) return PANGEA_SCRIPT_BAD_ARGUMENT;
	backend->currentFrameNum = context->frameNum; backend->currentDeltaSeconds = context->deltaSeconds; backend->currentLevelTimeSeconds = context->levelTimeSeconds;
	backend->currentLevelNum = context->levelNum;
	PangeaScriptStatus resourceStatus = call_resource_events(backend, error, errorCapacity);
	if (resourceStatus != PANGEA_SCRIPT_OK) return resourceStatus;
	PangeaPresentation_Update(context->deltaSeconds);
	PangeaScriptStatus presentationStatus=call_dialogue_events(backend,error,errorCapacity);
	if (presentationStatus!=PANGEA_SCRIPT_OK) return presentationStatus;
	PangeaScriptStatus timerStatus = call_due_timers(backend, error, errorCapacity);
	if (timerStatus != PANGEA_SCRIPT_OK) return timerStatus;
	PangeaScriptStatus taskStatus = call_due_tasks(backend, error, errorCapacity);
	if (taskStatus != PANGEA_SCRIPT_OK) return taskStatus;
	if (!push_hook(backend, hook_name(backend, PANGEA_SCRIPT_HOOK_FRAME))) return PANGEA_SCRIPT_OK;
	push_base_context(backend, context->levelNum); if (context->levelName) { lua_pushstring(backend->lua, context->levelName); lua_setfield(backend->lua, -2, "levelName"); } if (context->playerMode) { lua_pushstring(backend->lua, context->playerMode); lua_setfield(backend->lua, -2, "playerMode"); } push_mode_context(backend->lua, context->mode, context->networked, context->trackName); push_area_names(backend->lua, context->sceneName, context->areaName); lua_pushinteger(backend->lua, context->frameNum); lua_setfield(backend->lua, -2, "frameNum"); lua_pushnumber(backend->lua, context->deltaSeconds); lua_setfield(backend->lua, -2, "deltaSeconds"); lua_pushnumber(backend->lua, context->levelTimeSeconds); lua_setfield(backend->lua, -2, "levelTimeSeconds"); if (context->hasModeState) { lua_pushinteger(backend->lua, context->modePhase); lua_setfield(backend->lua, -2, "modePhase"); lua_pushinteger(backend->lua, context->modeWave); lua_setfield(backend->lua, -2, "modeWave"); lua_pushnumber(backend->lua, context->modeTimer); lua_setfield(backend->lua, -2, "modeTimer"); } if (context->hasModeDetails) { lua_pushinteger(backend->lua, context->modeSequenceIndex); lua_setfield(backend->lua, -2, "modeSequenceIndex"); lua_pushinteger(backend->lua, context->modeSequenceLength); lua_setfield(backend->lua, -2, "modeSequenceLength"); lua_pushinteger(backend->lua, context->modeEnemyCount); lua_setfield(backend->lua, -2, "modeEnemyCount"); lua_pushinteger(backend->lua, context->modeReflex); lua_setfield(backend->lua, -2, "modeReflex"); lua_pushboolean(backend->lua, context->modeCanAdvance); lua_setfield(backend->lua, -2, "modeCanAdvance"); } return protected_call(backend->lua, 1, 0, PANGEA_LUA_FRAME_BUDGET, error, errorCapacity);
}

PangeaScriptStatus PangeaScriptBackend_CallTerrainItemHook(PangeaScriptBackend* backend, PangeaScriptTerrainItemContext* context, char* error, int errorCapacity)
{
	if (!backend || !context) return PANGEA_SCRIPT_BAD_ARGUMENT;
	if (!push_hook(backend, "onTerrainItem")) return PANGEA_SCRIPT_OK;
	push_base_context(backend, context->levelNum); push_mode_context(backend->lua, context->mode, context->networked, context->trackName); lua_pushinteger(backend->lua, context->itemType); lua_setfield(backend->lua, -2, "itemType"); lua_pushinteger(backend->lua, context->playerNum); lua_setfield(backend->lua, -2, "playerNum"); push_vector(backend->lua, context->x, 0.0f, context->z); lua_setfield(backend->lua, -2, "position"); lua_pushinteger(backend->lua, context->flags); lua_setfield(backend->lua, -2, "flags"); push_params(backend->lua, context->params, context->paramCount);
	PangeaScriptStatus status = protected_call(backend->lua, 1, 1, PANGEA_LUA_EVENT_BUDGET, error, errorCapacity); if (status != PANGEA_SCRIPT_OK) return status;
	status = validate_hook_result(backend->lua, "onTerrainItem", error, errorCapacity); if (status != PANGEA_SCRIPT_OK) return status;
	status = validate_result_fields(backend->lua, "onTerrainItem", kItemResultFields, 3, error, errorCapacity); if (status != PANGEA_SCRIPT_OK) return status;
	if (lua_istable(backend->lua, -1)) { lua_getfield(backend->lua, -1, "handled"); context->handled = lua_toboolean(backend->lua, -1); lua_pop(backend->lua, 1); lua_getfield(backend->lua, -1, "markInUse"); context->markInUse = lua_toboolean(backend->lua, -1); lua_pop(backend->lua, 1); lua_getfield(backend->lua, -1, "remappedItemType"); if (lua_isinteger(backend->lua, -1)) context->remappedItemType = (int) lua_tointeger(backend->lua, -1); lua_pop(backend->lua, 1); } lua_pop(backend->lua, 1); return status;
}

PangeaScriptStatus PangeaScriptBackend_CallSplineItemHook(PangeaScriptBackend* backend, PangeaScriptSplineItemContext* context, char* error, int errorCapacity)
{
	if (!backend || !context) return PANGEA_SCRIPT_BAD_ARGUMENT;
	if (!push_hook(backend, "onSplineItem")) return PANGEA_SCRIPT_OK;
	push_base_context(backend, context->levelNum);
	push_mode_context(backend->lua, context->mode, context->networked, context->trackName);
	lua_pushinteger(backend->lua, context->itemType);
	lua_setfield(backend->lua, -2, "itemType");
	lua_pushinteger(backend->lua, context->splineNum);
	lua_setfield(backend->lua, -2, "splineNum");
	lua_pushnumber(backend->lua, context->placement);
	lua_setfield(backend->lua, -2, "placement");
	push_params(backend->lua, context->params, context->paramCount);
	PangeaScriptStatus status = protected_call(backend->lua, 1, 1, PANGEA_LUA_EVENT_BUDGET, error, errorCapacity);
	if (status == PANGEA_SCRIPT_OK) status = validate_hook_result(backend->lua, "onSplineItem", error, errorCapacity);
	if (status == PANGEA_SCRIPT_OK) status = validate_result_fields(backend->lua, "onSplineItem", kItemResultFields, 2, error, errorCapacity);
	if (status == PANGEA_SCRIPT_OK && lua_istable(backend->lua, -1))
	{
		lua_getfield(backend->lua, -1, "handled");
		context->handled = lua_toboolean(backend->lua, -1);
		lua_pop(backend->lua, 1);
		lua_getfield(backend->lua, -1, "markInUse");
		context->markInUse = lua_toboolean(backend->lua, -1);
		lua_pop(backend->lua, 1);
	}
	if (status == PANGEA_SCRIPT_OK) lua_pop(backend->lua, 1);
	return status;
}

PangeaScriptStatus PangeaScriptBackend_CallMapItemHook(PangeaScriptBackend* backend, PangeaScriptMapItemContext* context, char* error, int errorCapacity)
{
	if (!backend || !context) return PANGEA_SCRIPT_BAD_ARGUMENT;
	if (!push_hook(backend, "onMapItem")) return PANGEA_SCRIPT_OK;
	push_base_context(backend, context->levelNum);
	lua_pushinteger(backend->lua, context->itemType);
	lua_setfield(backend->lua, -2, "itemType");
	lua_pushinteger(backend->lua, context->sceneNum);
	lua_setfield(backend->lua, -2, "scene");
	lua_pushinteger(backend->lua, context->areaNum);
	lua_setfield(backend->lua, -2, "area");
	push_area_names(backend->lua, context->sceneName, context->areaName);
	push_vector2(backend->lua, context->x, context->y);
	lua_setfield(backend->lua, -2, "position");
	push_params(backend->lua, context->params, context->paramCount);
	PangeaScriptStatus status = protected_call(backend->lua, 1, 1, PANGEA_LUA_EVENT_BUDGET, error, errorCapacity);
	if (status == PANGEA_SCRIPT_OK) status = validate_hook_result(backend->lua, "onMapItem", error, errorCapacity);
	if (status == PANGEA_SCRIPT_OK) status = validate_result_fields(backend->lua, "onMapItem", kItemResultFields, 2, error, errorCapacity);
	if (status == PANGEA_SCRIPT_OK && lua_istable(backend->lua, -1))
	{
		lua_getfield(backend->lua, -1, "handled");
		context->handled = lua_toboolean(backend->lua, -1);
		lua_pop(backend->lua, 1);
		lua_getfield(backend->lua, -1, "markInUse");
		context->markInUse = lua_toboolean(backend->lua, -1);
		lua_pop(backend->lua, 1);
	}
	if (status == PANGEA_SCRIPT_OK) lua_pop(backend->lua, 1);
	return status;
}

PangeaScriptStatus PangeaScriptBackend_CallObjectFrameHook(PangeaScriptBackend* backend, const PangeaScriptObjectFrameContext* context, PangeaScriptObjectFrameResult* result, char* error, int errorCapacity)
{
	if (!backend || !context || !result) return PANGEA_SCRIPT_BAD_ARGUMENT;
	if (!push_hook(backend, "onObjectFrame")) return PANGEA_SCRIPT_OK;
	push_base_context(backend, context->levelNum);
	lua_pushinteger(backend->lua, context->frameNum);
	lua_setfield(backend->lua, -2, "frameNum");
	lua_pushnumber(backend->lua, context->deltaSeconds);
	lua_setfield(backend->lua, -2, "deltaSeconds");
	lua_pushnumber(backend->lua, context->levelTimeSeconds);
	lua_setfield(backend->lua, -2, "levelTimeSeconds");
	push_handle(backend->lua, context->object);
	lua_setfield(backend->lua, -2, "object");
	push_vector(backend->lua, context->position.x, context->position.y, context->position.z);
	lua_setfield(backend->lua, -2, "position");
	{
		PangeaScriptVector3 velocity;
		if (PangeaScript_GetObjectVelocity(context->object, &velocity))
		{
			push_vector(backend->lua, velocity.x, velocity.y, velocity.z);
			lua_setfield(backend->lua, -2, "velocity");
		}
	}
	{
		bool collisionEnabled;
		if (PangeaScript_GetObjectCollisionEnabled(context->object, &collisionEnabled))
		{
			lua_pushboolean(backend->lua, collisionEnabled);
			lua_setfield(backend->lua, -2, "collisionEnabled");
		}
	}
	lua_pushstring(backend->lua, context->objectType ? context->objectType : "");
	lua_setfield(backend->lua, -2, "objectType");
	lua_pushstring(backend->lua, context->definitionId ? context->definitionId : "");
	lua_setfield(backend->lua, -2, "definitionId");
	lua_pushstring(backend->lua, context->event ? context->event : "frame");
	lua_setfield(backend->lua, -2, "event");
	if (context->hasEventValue)
	{
		lua_pushinteger(backend->lua, context->eventValue);
		lua_setfield(backend->lua, -2, "eventValue");
	}
	if (context->animationMarker)
	{
		lua_pushinteger(backend->lua, context->animationMarker->clip); lua_setfield(backend->lua, -2, "animationIndex");
		lua_pushinteger(backend->lua, context->animationMarker->type); lua_setfield(backend->lua, -2, "animationEventType");
		lua_pushinteger(backend->lua, context->animationMarker->tick); lua_setfield(backend->lua, -2, "animationTick");
	}
	if (context->hasOther)
		push_handle(backend->lua, context->other);
	else
		lua_pushnil(backend->lua);
	lua_setfield(backend->lua, -2, "other");
	lua_pushinteger(backend->lua, context->sideBits);
	lua_setfield(backend->lua, -2, "sideBits");
	lua_createtable(backend->lua, context->tagCount, 0);
	for (int i = 0; i < context->tagCount; i++)
	{
		lua_pushstring(backend->lua, context->tags[i]);
		lua_rawseti(backend->lua, -2, i + 1);
	}
	lua_setfield(backend->lua, -2, "tags");
	bool previousHasObject = backend->hasCurrentObject;
	PangeaScriptObjectHandle previousObject = backend->currentObject;
	backend->hasCurrentObject = true;
	backend->currentObject = context->object;
	PangeaScriptStatus status = protected_call(backend->lua, 1, 1, PANGEA_LUA_FRAME_BUDGET, error, errorCapacity);
	backend->hasCurrentObject = previousHasObject;
	backend->currentObject = previousObject;
	if (status == PANGEA_SCRIPT_OK && !lua_isnil(backend->lua, -1))
	{
		copy_error(error, errorCapacity, "onObjectFrame must return nil; use pangea.object commands for mutations");
		status = PANGEA_SCRIPT_BAD_ARGUMENT;
	}
	if (status == PANGEA_SCRIPT_OK) lua_pop(backend->lua, 1);
	return status;
}

static bool read_optional_boolean(lua_State* lua, int tableIndex, const char* field, bool* value)
{
	lua_getfield(lua, tableIndex, field);
	bool present = lua_isboolean(lua, -1);
	if (present) *value = lua_toboolean(lua, -1);
	lua_pop(lua, 1);
	return present;
}

static void read_common_result(lua_State* lua, bool* handled, int* scoreDelta)
{
	read_optional_boolean(lua, -1, "handled", handled);
	lua_getfield(lua, -1, "scoreDelta");
	if (lua_isinteger(lua, -1)) *scoreDelta = (int) lua_tointeger(lua, -1);
	lua_pop(lua, 1);
}

PangeaScriptStatus PangeaScriptBackend_CallTriggerHook(PangeaScriptBackend* backend, const PangeaScriptTriggerContext* context, PangeaScriptTriggerResult* result, char* error, int errorCapacity)
{
	if (!backend || !context || !result) return PANGEA_SCRIPT_BAD_ARGUMENT;
	if (!push_hook(backend, "onTriggerEnter")) return PANGEA_SCRIPT_OK;
	push_base_context(backend, context->levelNum);
	lua_pushinteger(backend->lua, context->playerNum); lua_setfield(backend->lua, -2, "playerNum");
	lua_pushstring(backend->lua, context->triggerId ? context->triggerId : ""); lua_setfield(backend->lua, -2, "triggerId");
	lua_pushinteger(backend->lua, context->triggerType); lua_setfield(backend->lua, -2, "triggerType");
	lua_pushinteger(backend->lua, context->otherType); lua_setfield(backend->lua, -2, "otherType");
	lua_pushinteger(backend->lua, context->sideBits); lua_setfield(backend->lua, -2, "sideBits");
	lua_pushinteger(backend->lua, context->otherFlags); lua_setfield(backend->lua, -2, "otherFlags");
	push_handle(backend->lua, context->self); lua_setfield(backend->lua, -2, "self");
	push_handle(backend->lua, context->other); lua_setfield(backend->lua, -2, "other");
	push_vector(backend->lua, context->position.x, context->position.y, context->position.z); lua_setfield(backend->lua, -2, "position");
	PangeaScriptStatus status = protected_call(backend->lua, 1, 1, PANGEA_LUA_EVENT_BUDGET, error, errorCapacity);
	if (status != PANGEA_SCRIPT_OK) return status;
	status = validate_hook_result(backend->lua, "onTriggerEnter", error, errorCapacity); if (status != PANGEA_SCRIPT_OK) return status;
	status = validate_result_fields(backend->lua, "onTriggerEnter", kTriggerResultFields, 7, error, errorCapacity); if (status != PANGEA_SCRIPT_OK) return status;
	if (lua_istable(backend->lua, -1))
	{
		read_common_result(backend->lua, &result->handled, &result->scoreDelta);
		result->hasSolid = read_optional_boolean(backend->lua, -1, "solid", &result->solid);
		read_optional_boolean(backend->lua, -1, "deleteSelf", &result->deleteSelf);
		read_optional_boolean(backend->lua, -1, "deleteOther", &result->deleteOther);
		lua_getfield(backend->lua, -1, "damagePlayer"); if (lua_isnumber(backend->lua, -1)) result->damagePlayer = (float) lua_tonumber(backend->lua, -1); lua_pop(backend->lua, 1);
		lua_getfield(backend->lua, -1, "healthDelta"); if (lua_isnumber(backend->lua, -1)) result->healthDelta = (float) lua_tonumber(backend->lua, -1); lua_pop(backend->lua, 1);
	}
	lua_pop(backend->lua, 1);
	return status;
}

PangeaScriptStatus PangeaScriptBackend_CallPickupHook(PangeaScriptBackend* backend, const PangeaScriptPickupContext* context, PangeaScriptPickupResult* result, char* error, int errorCapacity)
{
	if (!backend || !context || !result) return PANGEA_SCRIPT_BAD_ARGUMENT;
	if (!push_hook(backend, "onPickupCollected")) return PANGEA_SCRIPT_OK;
	push_base_context(backend, context->levelNum);
	lua_pushinteger(backend->lua, context->playerNum); lua_setfield(backend->lua, -2, "playerNum");
	lua_pushstring(backend->lua, context->pickupId ? context->pickupId : ""); lua_setfield(backend->lua, -2, "pickupId");
	lua_pushinteger(backend->lua, context->pickupType); lua_setfield(backend->lua, -2, "pickupType");
	lua_pushinteger(backend->lua, context->pickupVariant); lua_setfield(backend->lua, -2, "pickupVariant");
	lua_pushnumber(backend->lua, context->amount); lua_setfield(backend->lua, -2, "amount");
	push_handle(backend->lua, context->pickup); lua_setfield(backend->lua, -2, "pickup");
	push_handle(backend->lua, context->player); lua_setfield(backend->lua, -2, "player");
	push_vector(backend->lua, context->position.x, context->position.y, context->position.z); lua_setfield(backend->lua, -2, "position");
	PangeaScriptStatus status = protected_call(backend->lua, 1, 1, PANGEA_LUA_EVENT_BUDGET, error, errorCapacity);
	if (status != PANGEA_SCRIPT_OK) return status;
	status = validate_hook_result(backend->lua, "onPickupCollected", error, errorCapacity); if (status != PANGEA_SCRIPT_OK) return status;
	status = validate_result_fields(backend->lua, "onPickupCollected", kPickupResultFields, 4, error, errorCapacity); if (status != PANGEA_SCRIPT_OK) return status;
	if (lua_istable(backend->lua, -1))
	{
		read_common_result(backend->lua, &result->handled, &result->scoreDelta);
		result->hasConsumePickup = read_optional_boolean(backend->lua, -1, "consumePickup", &result->consumePickup);
		lua_getfield(backend->lua, -1, "healthDelta"); if (lua_isnumber(backend->lua, -1)) result->healthDelta = (float) lua_tonumber(backend->lua, -1); lua_pop(backend->lua, 1);
	}
	lua_pop(backend->lua, 1);
	return status;
}

PangeaScriptStatus PangeaScriptBackend_CallWeaponHitHook(PangeaScriptBackend* backend, const PangeaScriptWeaponHitContext* context, PangeaScriptWeaponHitResult* result, char* error, int errorCapacity)
{
	if (!backend || !context || !result) return PANGEA_SCRIPT_BAD_ARGUMENT;
	result->hasDamage = false;
	result->damage = context->damage;
	if (!push_hook(backend, "onWeaponHit")) return PANGEA_SCRIPT_OK;
	push_base_context(backend, context->levelNum);
	lua_pushinteger(backend->lua, context->playerNum); lua_setfield(backend->lua, -2, "playerNum");
	lua_pushstring(backend->lua, context->weaponId ? context->weaponId : ""); lua_setfield(backend->lua, -2, "weaponId");
	lua_pushstring(backend->lua, context->attackKind ? context->attackKind : "native-hit"); lua_setfield(backend->lua, -2, "attackKind");
	lua_pushinteger(backend->lua, context->weaponType); lua_setfield(backend->lua, -2, "weaponType");
	lua_pushinteger(backend->lua, context->targetType); lua_setfield(backend->lua, -2, "targetType");
	lua_pushinteger(backend->lua, context->targetFlags); lua_setfield(backend->lua, -2, "targetFlags");
	lua_pushnumber(backend->lua, context->damage); lua_setfield(backend->lua, -2, "damage");
	push_handle(backend->lua, context->weapon); lua_setfield(backend->lua, -2, "weapon");
	push_handle(backend->lua, context->target); lua_setfield(backend->lua, -2, "target");
	push_vector(backend->lua, context->position.x, context->position.y, context->position.z); lua_setfield(backend->lua, -2, "position");
	PangeaScriptStatus status = protected_call(backend->lua, 1, 1, PANGEA_LUA_EVENT_BUDGET, error, errorCapacity);
	if (status != PANGEA_SCRIPT_OK) return status;
	status = validate_hook_result(backend->lua, "onWeaponHit", error, errorCapacity); if (status != PANGEA_SCRIPT_OK) return status;
	status = validate_result_fields(backend->lua, "onWeaponHit", kWeaponResultFields, 5, error, errorCapacity); if (status != PANGEA_SCRIPT_OK) return status;
	result->damage = context->damage;
	if (lua_istable(backend->lua, -1))
	{
		read_common_result(backend->lua, &result->handled, &result->scoreDelta);
		result->hasApplyDamage = read_optional_boolean(backend->lua, -1, "applyDamage", &result->applyDamage);
		read_optional_boolean(backend->lua, -1, "destroyTarget", &result->destroyTarget);
		lua_getfield(backend->lua, -1, "damage");
		if (lua_isnumber(backend->lua, -1))
		{
			result->hasDamage = true;
			result->damage = (float)lua_tonumber(backend->lua, -1);
		}
		lua_pop(backend->lua, 1);
	}
	if (status == PANGEA_SCRIPT_OK && (!isfinite(result->damage) || result->damage < 0.0f))
	{
		copy_error(error, errorCapacity, "onWeaponHit result field 'damage' must be finite and non-negative");
		status = PANGEA_SCRIPT_RUNTIME_ERROR;
	}
	lua_pop(backend->lua, 1);
	return status;
}

PangeaScriptStatus PangeaScriptBackend_CallDamageHook(PangeaScriptBackend* backend, const PangeaScriptDamageContext* context, PangeaScriptDamageResult* result, char* error, int errorCapacity)
{
	if (!backend || !context || !result) return PANGEA_SCRIPT_BAD_ARGUMENT;
	if (!push_hook(backend, "onDamage")) return PANGEA_SCRIPT_OK;
	push_base_context(backend, context->levelNum);
	lua_pushstring(backend->lua,context->attackKind ? context->attackKind : "native-hit"); lua_setfield(backend->lua,-2,"attackKind");
	lua_pushinteger(backend->lua, context->playerNum); lua_setfield(backend->lua, -2, "playerNum");
	lua_pushinteger(backend->lua, context->cause); lua_setfield(backend->lua, -2, "cause");
	lua_pushnumber(backend->lua, context->damage); lua_setfield(backend->lua, -2, "damage");
	push_optional_handle(backend->lua, context->source); lua_setfield(backend->lua, -2, "source");
	push_handle(backend->lua, context->target); lua_setfield(backend->lua, -2, "target");
	push_vector(backend->lua, context->position.x, context->position.y, context->position.z); lua_setfield(backend->lua, -2, "position");
	PangeaScriptStatus status = protected_call(backend->lua, 1, 1, PANGEA_LUA_EVENT_BUDGET, error, errorCapacity);
	if (status != PANGEA_SCRIPT_OK) return status;
	status = validate_hook_result(backend->lua, "onDamage", error, errorCapacity);
	if (status == PANGEA_SCRIPT_OK) status = validate_result_fields(backend->lua, "onDamage", kDamageResultFields, 3, error, errorCapacity);
	if (status == PANGEA_SCRIPT_OK && lua_istable(backend->lua, -1))
	{
		read_optional_boolean(backend->lua, -1, "handled", &result->handled);
		result->hasApplyDamage = read_optional_boolean(backend->lua, -1, "applyDamage", &result->applyDamage);
		lua_getfield(backend->lua, -1, "damage");
		if (lua_isnumber(backend->lua, -1))
		{
			result->hasDamage = true;
			result->damage = (float)lua_tonumber(backend->lua, -1);
		}
		lua_pop(backend->lua, 1);
	}
	if (status == PANGEA_SCRIPT_OK && result->hasDamage && result->damage < 0.0f)
	{
		copy_error(error, errorCapacity, "onDamage result field 'damage' must be non-negative");
		status = PANGEA_SCRIPT_RUNTIME_ERROR;
	}
	if (status == PANGEA_SCRIPT_OK || result->hasDamage) lua_pop(backend->lua, 1);
	return status;
}

PangeaScriptStatus PangeaScriptBackend_CallDamageAppliedHook(PangeaScriptBackend* backend, const PangeaScriptDamageContext* context, char* error, int errorCapacity)
{
	if (!backend || !context) return PANGEA_SCRIPT_BAD_ARGUMENT;
	if (!push_hook(backend, "onDamageApplied")) return PANGEA_SCRIPT_OK;
	push_base_context(backend, context->levelNum);
	lua_pushstring(backend->lua,context->attackKind ? context->attackKind : "native-hit"); lua_setfield(backend->lua,-2,"attackKind");
	lua_pushinteger(backend->lua, context->playerNum); lua_setfield(backend->lua, -2, "playerNum");
	lua_pushinteger(backend->lua, context->cause); lua_setfield(backend->lua, -2, "cause");
	lua_pushnumber(backend->lua, context->damage); lua_setfield(backend->lua, -2, "damage");
	push_optional_handle(backend->lua, context->source); lua_setfield(backend->lua, -2, "source");
	push_handle(backend->lua, context->target); lua_setfield(backend->lua, -2, "target");
	push_vector(backend->lua, context->position.x, context->position.y, context->position.z); lua_setfield(backend->lua, -2, "position");
	return protected_call(backend->lua, 1, 0, PANGEA_LUA_EVENT_BUDGET, error, errorCapacity);
}

static bool is_supported_player_event(const char* event)
{
	return event && (strcmp(event, "onDeath") == 0 || strcmp(event, "onPlayerSpawn") == 0 || strcmp(event, "onPlayerRespawn") == 0 || strcmp(event, "onCheckpointReached") == 0 || strcmp(event, "onLapComplete") == 0 || strcmp(event, "onRaceFinish") == 0 || strcmp(event, "onObjectiveComplete") == 0);
}

PangeaScriptStatus PangeaScriptBackend_CallPlayerEvent(PangeaScriptBackend* backend, const PangeaScriptPlayerEventContext* context, const char* event, char* error, int errorCapacity)
{
	if (!backend || !context || !is_supported_player_event(event)) return PANGEA_SCRIPT_BAD_ARGUMENT;
	if (strcmp(event, "onCheckpointReached") == 0) record_checkpoint_result(backend, context);
	if (strcmp(event, "onObjectiveComplete") == 0) record_objective_result(backend, context);
	if (!push_hook(backend, event)) return PANGEA_SCRIPT_OK;
	push_base_context(backend, context->levelNum);
	lua_pushinteger(backend->lua, context->playerNum); lua_setfield(backend->lua, -2, "playerNum");
	push_handle(backend->lua, context->player); lua_setfield(backend->lua, -2, "player");
	if (strcmp(event, "onDeath") == 0)
	{
		lua_pushinteger(backend->lua, context->eventValue); lua_setfield(backend->lua, -2, "eventValue");
	}
	else
	{
		if (strcmp(event, "onCheckpointReached") == 0 || strcmp(event, "onLapComplete") == 0 || strcmp(event, "onRaceFinish") == 0 || strcmp(event, "onObjectiveComplete") == 0)
		{
			lua_pushinteger(backend->lua, context->eventValue); lua_setfield(backend->lua, -2, "eventValue");
		}
		push_vector(backend->lua, context->position.x, context->position.y, context->position.z);
		lua_setfield(backend->lua, -2, "position");
		if (backend->gameInfo.getPlayer)
		{
			PangeaScriptPlayerSnapshot player = {0};
			if (backend->gameInfo.getPlayer(context->playerNum, &player) && player.hasVelocity)
			{
				push_vector(backend->lua, player.velocity.x, player.velocity.y, player.velocity.z);
				lua_setfield(backend->lua, -2, "velocity");
			}
			if (backend->gameInfo.getPlayer(context->playerNum, &player) && player.hasCollisionEnabled)
			{
				lua_pushboolean(backend->lua, player.collisionEnabled);
				lua_setfield(backend->lua, -2, "collisionEnabled");
			}
			if (backend->gameInfo.getPlayer(context->playerNum, &player) && player.hasRotation)
			{
				push_vector(backend->lua, player.rotation.x, player.rotation.y, player.rotation.z);
				lua_setfield(backend->lua, -2, "rotation");
			}
		}
	}
	bool previousHasObject = backend->hasCurrentObject;
	PangeaScriptObjectHandle previousObject = backend->currentObject;
	backend->hasCurrentObject = context->player.id > 0 && context->player.generation > 0;
	backend->currentObject = context->player;
	PangeaScriptStatus status = protected_call(backend->lua, 1, 0, PANGEA_LUA_EVENT_BUDGET, error, errorCapacity);
	backend->hasCurrentObject = previousHasObject;
	backend->currentObject = previousObject;
	return status;
}

#include "pangea_script_hook_boundary.inc"

bool PangeaScriptBackend_GetCallbackOwner(const PangeaScriptBackend* backend, PangeaScriptObjectHandle* outOwner)
{
	if (!backend || !outOwner || !backend->callbackDepth) return false;
	*outOwner = backend->hasCurrentObject ? backend->currentObject : (PangeaScriptObjectHandle){0};
	return true;
}

const char* PangeaScriptBackend_GetCallbackSource(const PangeaScriptBackend* backend)
{
	return backend && backend->hasActiveLocation ? backend->activeLocation.source : "";
}
